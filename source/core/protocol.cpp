#include "protocol.hpp"

#include "net.hpp"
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

bool Client::hello(std::string& pc_name, bool& pairing) {
    error.clear();
    HttpResponse r = https_request(host, port, "GET", "/nx/v1/hello", fingerprint, "", {});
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

bool Client::status(const std::vector<StatusItem>& items, const std::string& client_version, std::vector<GameStatus>& out, bool& fresh,
                    std::string& pc_error) {
    error.clear();
    json_t* games = json_array();
    for (const auto& it : items) {
        json_t* g = json_object();
        json_object_set_new(g, "title", json_string(title_hex(it.title).c_str()));
        if (!it.last_synced_id.empty()) json_object_set_new(g, "lastSyncedId", json_string(it.last_synced_id.c_str()));
        json_object_set_new(g, "changed", json_boolean(it.changed));
        json_array_append_new(games, g);
    }
    json_t* b = json_object();
    json_object_set_new(b, "games", games);
    HttpResponse r = https_request(host, port, "POST", "/nx/v1/status?client=" + url_encode(client_version), fingerprint, token, body_of(b));
    json_decref(b);
    json_t* j = json_answer(r, error);
    if (!j) return false;
    if (!json_object_get(j, "fresh")) {
        json_decref(j);
        error = "Ludonimbus on the PC is too old for this app: update it";
        return false;
    }
    fresh = json_is_true(json_object_get(j, "fresh"));
    pc_error = str(j, "error");
    out.clear();
    size_t i;
    json_t* g;
    json_array_foreach(json_object_get(j, "games"), i, g) {
        GameStatus s;
        if (!parse_title(str(g, "title"), s.title)) continue;
        s.key = str(g, "key");
        s.name = str(g, "name");
        s.status = str(g, "status");
        s.head = snapshot_of(json_object_get(g, "head"));
        s.pending = json_is_true(json_object_get(g, "pending"));
        out.push_back(s);
    }
    json_decref(j);
    return true;
}

bool Client::snapshots(uint64_t title, std::vector<Snapshot>& out, std::string& head_id) {
    error.clear();
    HttpResponse r = https_request(host, port, "GET", "/nx/v1/games/" + title_hex(title) + "/snapshots", fingerprint, token, {});
    json_t* j = json_answer(r, error);
    if (!j) return false;
    out.clear();
    head_id = str(j, "headId");
    size_t i;
    json_t* s;
    json_array_foreach(json_object_get(j, "snapshots"), i, s) out.push_back(snapshot_of(s));
    json_decref(j);
    return true;
}

bool Client::start_download(uint64_t title, const std::string& id, std::string& job) {
    error.clear();
    json_t* b = json_object();
    json_object_set_new(b, "title", json_string(title_hex(title).c_str()));
    json_object_set_new(b, "id", json_string(id.c_str()));
    HttpResponse r = https_request(host, port, "POST", "/nx/v1/downloads", fingerprint, token, body_of(b));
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
    if (r.status != 200) {
        error = failure(r);
        return false;
    }
    return zip_read(r.body.data(), r.body.size(), out, error);
}

bool Client::upload(uint64_t title, const Files& files, const std::string& parent, const std::string& name, UploadKind kind, std::string& id) {
    error.clear();
    conflict = false;
    conflict_head = Snapshot();
    std::string path = "/nx/v1/games/" + title_hex(title) + "/snapshots?name=" + url_encode(name);
    if (!parent.empty()) path += "&parent=" + url_encode(parent);
    if (kind == UploadKind::Backup) path += "&backup=1";
    if (kind == UploadKind::Force) path += "&force=1";
    HttpResponse r = https_request(host, port, "POST", path, fingerprint, token, zip_write(files), "application/zip");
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
    json_decref(j);
    return !id.empty();
}
