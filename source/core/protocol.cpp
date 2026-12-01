#include "protocol.hpp"

#include "net.hpp"
#include "strings.hpp"
#include "zipio.hpp"

#include <cstdlib>
#include <cstring>
#include <jansson.h>

namespace {

std::string str(json_t* o, const char* key) {
    const char* v = json_string_value(json_object_get(o, key));
    return v ? v : "";
}

Snapshot snapshot_of(json_t* s) {
    Snapshot out;
    if (!json_is_object(s)) return out;
    out.id = str(s, "id");
    out.device_name = str(s, "deviceName");
    out.created_at = str(s, "createdAt");
    out.trigger = str(s, "trigger");
    out.comment = str(s, "comment");
    out.file_count = (int)json_integer_value(json_object_get(s, "fileCount"));
    out.total_size = (long long)json_integer_value(json_object_get(s, "totalSize"));
    return out;
}

Bytes body_of(json_t* j) {
    char* s = json_dumps(j, JSON_COMPACT);
    Bytes b(s, s + strlen(s));
    free(s);
    return b;
}

}  // namespace

/// The error message of a failed request.
static std::string failure(const HttpResponse& r) {
    if (!r.error.empty()) return r.error;
    // The PC forgot this Switch (unpaired on the PC): pairing again is the way back.
    if (r.status == 401) return text::UNPAIRED();
    json_error_t err;
    json_t* j = json_loadb((const char*)r.body.data(), r.body.size(), 0, &err);
    std::string m = j ? str(j, "error") : "";
    if (j) json_decref(j);
    return "PC answered " + std::to_string(r.status) + (m.empty() ? "" : ": " + m);
}

/// Parse a JSON answer; sets `error` when the request failed.
static json_t* json_answer(const HttpResponse& r, std::string& error) {
    if (r.status != 200) {
        error = failure(r);
        return nullptr;
    }
    json_error_t err;
    json_t* j = json_loadb((const char*)r.body.data(), r.body.size(), 0, &err);
    if (!j) error = "bad answer from the PC";
    return j;
}

std::string upload_query(const Upload& how) {
    std::string q = "name=" + url_encode(how.name);
    if (!how.user.empty()) q += "&user=" + url_encode(how.user);
    if (!how.parent.empty()) q += "&parent=" + url_encode(how.parent);
    if (how.kind == UploadKind::Backup) q += "&backup=1";
    if (how.kind == UploadKind::Force) q += "&force=1";
    if (how.kind == UploadKind::Fork) q += "&fork=1";
    if (!how.from.empty()) q += "&from=" + url_encode(how.from);
    if (!how.from_line.empty()) q += "&fromLine=" + url_encode(how.from_line);
    if (!how.how.empty()) q += "&how=" + url_encode(how.how);
    return q;
}

bool Client::hello(std::string& pc_name, bool& pairing, int connect_ms) {
    error.clear();
    HttpResponse r = https_request(host, port, "GET", "/nx/v1/hello", fingerprint, "", {}, "application/json", connect_ms);
    json_t* j = json_answer(r, error);
    if (!j) return false;
    pc_name = str(j, "name");
    pairing = json_is_true(json_object_get(j, "pairing"));
    protocol = (int)json_integer_value(json_object_get(j, "protocol"));
    json_decref(j);
    if (fingerprint.empty()) fingerprint = r.fingerprint;
    return true;
}

bool Client::pair(const std::string& code, const std::string& device_id, const std::string& device_name, std::string& pc_name) {
    error.clear();
    json_t* b = json_object();
    json_object_set_new(b, "code", json_string(code.c_str()));
    json_object_set_new(b, "id", json_string(device_id.c_str()));
    json_object_set_new(b, "name", json_string(device_name.c_str()));
    HttpResponse r = https_request(host, port, "POST", "/nx/v1/pair", fingerprint, "", body_of(b));
    json_decref(b);
    json_t* j = json_answer(r, error);
    if (!j) return false;
    token = str(j, "token");
    pc_name = str(j, "name");
    json_decref(j);
    if (token.empty()) {
        error = "the PC gave no token";
        return false;
    }
    return true;
}

bool Client::status(const std::vector<UserInfo>& users, const std::vector<StatusItem>& items, const std::string& client_version, StatusAnswer& out) {
    error.clear();
    json_t* us = json_array();
    for (const auto& u : users) {
        json_t* o = json_object();
        json_object_set_new(o, "uid", json_string(u.uid.c_str()));
        json_object_set_new(o, "nickname", json_string(u.nickname.c_str()));
        json_array_append_new(us, o);
    }
    json_t* games = json_array();
    for (const auto& it : items) {
        json_t* g = json_object();
        json_object_set_new(g, "title", json_string(title_hex(it.title).c_str()));
        json_object_set_new(g, "user", json_string(it.user.c_str()));
        if (!it.last_synced_id.empty()) json_object_set_new(g, "lastSyncedId", json_string(it.last_synced_id.c_str()));
        json_object_set_new(g, "changed", json_boolean(it.changed));
        json_array_append_new(games, g);
    }
    json_t* b = json_object();
    json_object_set_new(b, "users", us);
    json_object_set_new(b, "games", games);
    HttpResponse r = https_request(host, port, "POST", "/nx/v1/status?client=" + url_encode(client_version), fingerprint, token, body_of(b));
    unpaired = r.status == 401;
    json_decref(b);
    json_t* j = json_answer(r, error);
    if (!j) return false;
    if (!json_object_get(j, "users")) {
        json_decref(j);
        error = "Ludonimbus on the PC is too old for this app: update it";
        return false;
    }
    out = StatusAnswer();
    out.fresh = json_is_true(json_object_get(j, "fresh"));
    out.pc_error = str(j, "error");
    out.device_name = str(json_object_get(j, "device"), "name");
    size_t i;
    json_t* v;
    json_array_foreach(json_object_get(j, "users"), i, v) {
        UserSetting u;
        u.uid = str(v, "uid");
        u.nickname = str(v, "nickname");
        u.sync = json_is_true(json_object_get(v, "sync"));
        u.separate = json_is_true(json_object_get(v, "separate"));
        u.line = str(v, "line");
        out.users.push_back(u);
    }
    json_array_foreach(json_object_get(j, "games"), i, v) {
        GameStatus s;
        if (!parse_title(str(v, "title"), s.title)) continue;
        s.user = str(v, "user");
        s.key = str(v, "key");
        s.name = str(v, "name");
        s.status = str(v, "status");
        s.head = snapshot_of(json_object_get(v, "head"));
        s.from = str(v, "from");
        s.pending = json_is_true(json_object_get(v, "pending"));
        json_t* n = json_object_get(v, "newer");
        if (json_is_object(n)) {
            s.has_newer = true;
            s.newer.id = str(n, "id");
            s.newer.label = str(n, "label");
            s.newer.device_name = str(n, "deviceName");
            s.newer.created_at = str(n, "createdAt");
            s.newer.convert = json_is_true(json_object_get(n, "convert"));
        }
        out.games.push_back(s);
    }
    json_decref(j);
    return true;
}

bool Client::sources(uint64_t title, const std::string& user, Sources& out) {
    error.clear();
    HttpResponse r = https_request(host, port, "GET", "/nx/v1/games/" + title_hex(title) + "/sources?user=" + url_encode(user), fingerprint, token, {});
    unpaired = r.status == 401;
    json_t* j = json_answer(r, error);
    if (!j) return false;
    out = Sources();
    out.line = str(j, "line");
    out.head_id = str(j, "headId");
    out.forked = json_is_true(json_object_get(j, "forked"));
    size_t i;
    json_t* s;
    json_array_foreach(json_object_get(j, "items"), i, s) {
        Source x;
        x.id = str(s, "id");
        x.line = str(s, "line");
        x.group = str(s, "group");
        x.label = str(s, "label");
        x.device_name = str(s, "deviceName");
        x.created_at = str(s, "createdAt");
        x.trigger = str(s, "trigger");
        x.file_count = (int)json_integer_value(json_object_get(s, "fileCount"));
        x.total_size = (long long)json_integer_value(json_object_get(s, "totalSize"));
        x.convert = json_is_true(json_object_get(s, "convert"));
        x.head = json_is_true(json_object_get(s, "head"));
        if (!x.id.empty()) out.items.push_back(x);
    }
    json_decref(j);
    return true;
}

bool Client::start_download(uint64_t title, const std::string& id, const std::string& user, const std::string& line, const std::string& base,
                            std::string& job) {
    error.clear();
    json_t* b = json_object();
    json_object_set_new(b, "title", json_string(title_hex(title).c_str()));
    json_object_set_new(b, "id", json_string(id.c_str()));
    if (!user.empty()) json_object_set_new(b, "user", json_string(user.c_str()));
    if (!line.empty()) json_object_set_new(b, "line", json_string(line.c_str()));
    if (!base.empty()) json_object_set_new(b, "base", json_string(base.c_str()));
    HttpResponse r = https_request(host, port, "POST", "/nx/v1/downloads", fingerprint, token, body_of(b));
    unpaired = r.status == 401;
    json_decref(b);
    json_t* j = json_answer(r, error);
    if (!j) return false;
    job = str(j, "job");
    json_decref(j);
    if (job.empty()) error = "bad answer from the PC";
    return !job.empty();
}

bool Client::job_state(const std::string& job, std::string& state, int& seconds) {
    error.clear();
    HttpResponse r = https_request(host, port, "GET", "/nx/v1/jobs/" + job, fingerprint, token, {});
    unpaired = r.status == 401;
    json_t* j = json_answer(r, error);
    if (!j) return false;
    state = str(j, "state");
    seconds = (int)json_integer_value(json_object_get(j, "seconds"));
    if (state == "failed") error = str(j, "error");
    json_decref(j);
    return true;
}

bool Client::job_file(const std::string& job, Files& out) {
    error.clear();
    HttpResponse r = https_request(host, port, "GET", "/nx/v1/jobs/" + job + "/file", fingerprint, token, {});
    unpaired = r.status == 401;
    if (r.status != 200) {
        error = failure(r);
        return false;
    }
    return zip_read(r.body.data(), r.body.size(), out, error);
}

bool Client::upload(uint64_t title, const Files& files, const Upload& how, std::string& id) {
    error.clear();
    conflict = false;
    forked = false;
    conflict_head = Snapshot();
    std::string path = "/nx/v1/games/" + title_hex(title) + "/snapshots?" + upload_query(how);
    HttpResponse r = https_request(host, port, "POST", path, fingerprint, token, zip_write(files), "application/zip");
    unpaired = r.status == 401;
    if (r.status == 409) {
        json_error_t err;
        json_t* c = json_loadb((const char*)r.body.data(), r.body.size(), 0, &err);
        conflict = true;
        if (c) {
            conflict_head = snapshot_of(json_object_get(c, "head"));
            json_decref(c);
        }
        error = "the cloud has a newer version";
        return false;
    }
    json_t* j = json_answer(r, error);
    if (!j) return false;
    id = str(j, "id");
    forked = json_is_true(json_object_get(j, "forked"));
    json_decref(j);
    return !id.empty();
}

bool parse_inbox_results(json_t* files, std::map<std::string, InboxResult>& out) {
    out.clear();
    const char* name;
    json_t* v;
    json_object_foreach(files, name, v) {
        InboxResult r;
        r.ok = json_is_true(json_object_get(v, "ok"));
        r.id = str(v, "id");
        r.error = str(v, "error");
        out[name] = r;
    }
    return true;
}

bool Client::inbox(std::map<std::string, InboxResult>& out) {
    error.clear();
    out.clear();
    // A PC of protocol 3 has no inboxes.
    if (protocol && protocol < 4) return true;
    HttpResponse r = https_request(host, port, "POST", "/nx/v1/inbox", fingerprint, token, {});
    unpaired = r.status == 401;
    json_t* j = json_answer(r, error);
    if (!j) return false;
    parse_inbox_results(json_object_get(j, "files"), out);
    json_decref(j);
    return true;
}

CloudAnswer Client::cloud_settings(std::string& json) {
    error.clear();
    if (protocol && protocol < 4) return CloudAnswer::TooOld;
    HttpResponse r = https_request(host, port, "GET", "/nx/v1/cloud", fingerprint, token, {});
    unpaired = r.status == 401;
    if (r.status == 200) {
        json = r.text();
        return CloudAnswer::Given;
    }
    error = failure(r);
    if (r.status == 401) return CloudAnswer::Unpaired;
    if (r.status == 403) return CloudAnswer::Off;
    if (r.status == 409) {
        json_error_t err;
        json_t* j = json_loadb((const char*)r.body.data(), r.body.size(), 0, &err);
        if (j) {
            error = str(j, "error");
            json_decref(j);
        }
        return CloudAnswer::Unsupported;
    }
    if (r.status == 404) return CloudAnswer::TooOld;
    return CloudAnswer::Failed;
}
