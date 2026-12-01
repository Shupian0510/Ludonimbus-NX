#include "direct.hpp"

#include "strings.hpp"
#include "zipio.hpp"

#include <cstdlib>
#include <jansson.h>

namespace {

std::string str(json_t* o, const char* key) {
    const char* v = json_string_value(json_object_get(o, key));
    return v ? v : "";
}

std::string lower(std::string s) {
    for (auto& c : s) c = (char)tolower((unsigned char)c);
    return s;
}

}  // namespace

bool parse_outbox(const std::string& text, std::vector<OutboxEntry>& out) {
    out.clear();
    json_error_t err;
    json_t* j = json_loads(text.c_str(), 0, &err);
    if (!j) return false;
    size_t i;
    json_t* e;
    json_array_foreach(json_object_get(j, "entries"), i, e) {
        OutboxEntry x;
        if (!parse_title(str(e, "title"), x.title)) continue;
        x.user = lower(str(e, "user"));
        x.id = str(e, "id");
        x.created_at = str(e, "createdAt");
        x.device = str(e, "device");
        x.device_id = str(e, "deviceId");
        x.size = (long long)json_integer_value(json_object_get(e, "size"));
        x.zip = str(e, "zip");
        if (!x.id.empty() && !x.zip.empty()) out.push_back(x);
    }
    json_decref(j);
    return true;
}

bool DirectClient::read_outbox() {
    Bytes b;
    bool missing = false;
    outbox_.clear();
    if (!store_.get(s_.outbox, b, missing)) {
        if (!missing) {
            error = store_.error;
            return false;
        }
        // The PC hasn't exported anything for this Switch yet.
        outbox_read_ = true;
        return true;
    }
    if (!parse_outbox(std::string(b.begin(), b.end()), outbox_)) outbox_.clear();
    outbox_read_ = true;
    return true;
}

const OutboxEntry* DirectClient::entry(uint64_t title, const std::string& user) const {
    std::string u = lower(user);
    for (const auto& e : outbox_)
        if (e.title == title && e.user == u) return &e;
    return nullptr;
}

std::string DirectClient::made_by(const std::string& device_id) const {
    // The PC names a Switch's versions `nx-<its id>`.
    if (device_id == "nx-" + cfg_.device_id) return "this";
    if (device_id.rfind("nx-", 0) == 0) return "switch";
    return "other";
}

std::string DirectClient::status_of(const OutboxEntry* e, const std::string& last, bool changed) {
    if (!e) return last.empty() ? "upload" : changed ? "localNewer" : "synced";
    if (e->id == last) return changed ? "localNewer" : "synced";
    // Version ids are ULIDs: one older than this Switch's last sync means
    // the outbox wasn't written again since.
    if (!last.empty() && e->id < last) return changed ? "localNewer" : "synced";
    if (changed || last.empty()) return "conflict";
    return "cloudNewer";
}

bool DirectClient::status(const std::vector<UserInfo>& users, const std::vector<StatusItem>& items, const std::string& client_version, StatusAnswer& out) {
    error.clear();
    if (!read_outbox()) return false;
    out = StatusAnswer();
    out.fresh = true;
    out.device_name = cfg_.name;
    for (const auto& [uid, p] : cfg_.users) out.users.push_back(UserSetting{uid, p.nickname, p.sync, p.separate, p.line});
    for (const auto& it : items) {
        GameStatus s;
        s.title = it.title;
        s.user = it.user;
        const OutboxEntry* e = entry(it.title, it.user);
        if (e) {
            s.head.id = e->id;
            s.head.device_name = e->device;
            s.head.created_at = e->created_at;
            s.head.total_size = e->size;
            s.from = made_by(e->device_id);
        }
        s.status = status_of(e, it.last_synced_id, it.changed);
        out.games.push_back(s);
    }
    return true;
}

bool DirectClient::sources(uint64_t title, const std::string& user, Sources& out) {
    error.clear();
    if (!outbox_read_ && !read_outbox()) return false;
    out = Sources();
    out.line = "own";
    const OutboxEntry* e = entry(title, user);
    if (!e) return true;
    out.head_id = e->id;
    Source s;
    s.id = e->id;
    s.line = "own";
    std::string by = made_by(e->device_id);
    s.group = by == "this" ? "this" : by == "switch" ? "switch" : "platform";
    s.label = e->device;
    s.device_name = e->device;
    s.created_at = e->created_at;
    s.total_size = e->size;
    s.head = true;
    out.items.push_back(s);
    return true;
}

bool DirectClient::upload(uint64_t title, const Files& files, const Upload& how, std::string& id) {
    error.clear();
    conflict = false;
    forked = false;
    std::string name = ulid();
    json_t* c = json_object();
    char title_upper[17];
    snprintf(title_upper, sizeof title_upper, "%016llX", (unsigned long long)title);
    json_object_set_new(c, "title", json_string(title_upper));
    json_object_set_new(c, "query", json_string(upload_query(how).c_str()));
    char* comment = json_dumps(c, JSON_COMPACT);
    json_decref(c);
    Bytes zip = zip_write(files, comment ? comment : "");
    free(comment);
    if (!store_.put(s_.inbox + "/" + name + ".zip", zip)) {
        error = store_.error;
        return false;
    }
    id = "inbox:" + name;
    return true;
}

bool DirectClient::start_download(uint64_t title, const std::string& id, const std::string& user, const std::string& line, const std::string& base,
                                  std::string& job) {
    error.clear();
    job = id;
    return true;
}

bool DirectClient::job_state(const std::string& job, std::string& state, int& seconds) {
    state = "done";
    seconds = 0;
    return true;
}

bool DirectClient::job_file(const std::string& job, Files& out) {
    error.clear();
    std::string path;
    if (is_inbox_id(job)) {
        // A copy this Switch kept before taking a save, still in its inbox.
        path = s_.inbox + "/" + inbox_file(job);
    } else {
        if (!outbox_read_ && !read_outbox()) return false;
        for (const auto& e : outbox_)
            if (e.id == job) path = e.zip;
    }
    if (path.empty()) {
        error = text::ONLY_WITH_PC();
        return false;
    }
    Bytes zip;
    bool missing = false;
    if (!store_.get(path, zip, missing)) {
        error = missing ? text::ONLY_WITH_PC() : store_.error;
        return false;
    }
    return zip_read(zip.data(), zip.size(), out, error);
}

bool DirectClient::inbox(std::map<std::string, InboxResult>& out) {
    error.clear();
    out.clear();
    Bytes b;
    bool missing = false;
    if (!store_.get(s_.seen, b, missing)) {
        if (missing) return true;
        error = store_.error;
        return false;
    }
    json_error_t err;
    json_t* j = json_loadb((const char*)b.data(), b.size(), 0, &err);
    if (!j) return true;
    parse_inbox_results(json_object_get(j, "files"), out);
    json_decref(j);
    return true;
}
