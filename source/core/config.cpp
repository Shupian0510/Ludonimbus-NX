#include "config.hpp"

#include "util.hpp"

#include <cstdio>
#include <jansson.h>
#include <sys/stat.h>

namespace {

std::string str(json_t* o, const char* key, const std::string& def = "") {
    const char* v = json_string_value(json_object_get(o, key));
    return v ? v : def;
}

void make_parents(const std::string& path) {
    for (size_t i = 1; i < path.size(); i++) {
        if (path[i] == '/' && path[i - 1] != ':') mkdir(path.substr(0, i).c_str(), 0777);
    }
}

}  // namespace

Config config_load(const std::string& path) {
    Config c;
    json_error_t err;
    json_t* j = json_load_file(path.c_str(), 0, &err);
    if (j) {
        c.device_id = str(j, "deviceId");
        c.device_name = str(j, "deviceName", "Switch");
        c.pc_host = str(j, "pcHost");
        if (json_integer_value(json_object_get(j, "pcPort")) > 0) c.pc_port = (int)json_integer_value(json_object_get(j, "pcPort"));
        c.pc_name = str(j, "pcName");
        c.pc_fingerprint = str(j, "pcFingerprint");
        c.token = str(j, "token");
        c.user = str(j, "user");
        const char* key;
        json_t* v;
        json_object_foreach(json_object_get(j, "games"), key, v) {
            c.games[key] = GameRecord{str(v, "lastSyncedId"), str(v, "fingerprint")};
        }
        json_decref(j);
    }
    if (c.device_id.empty()) {
        uint8_t raw[12];
        random_bytes(raw, sizeof raw);
        c.device_id = "nx-" + hex(raw, sizeof raw);
        config_save(c, path);
    }
    return c;
}

bool config_save(const Config& c, const std::string& path) {
    json_t* j = json_object();
    json_object_set_new(j, "deviceId", json_string(c.device_id.c_str()));
    json_object_set_new(j, "deviceName", json_string(c.device_name.c_str()));
    json_object_set_new(j, "pcHost", json_string(c.pc_host.c_str()));
    json_object_set_new(j, "pcPort", json_integer(c.pc_port));
    json_object_set_new(j, "pcName", json_string(c.pc_name.c_str()));
    json_object_set_new(j, "pcFingerprint", json_string(c.pc_fingerprint.c_str()));
    json_object_set_new(j, "token", json_string(c.token.c_str()));
    json_object_set_new(j, "user", json_string(c.user.c_str()));
    json_t* games = json_object();
    for (const auto& [key, g] : c.games) {
        json_t* v = json_object();
        json_object_set_new(v, "lastSyncedId", json_string(g.last_synced_id.c_str()));
        json_object_set_new(v, "fingerprint", json_string(g.fingerprint.c_str()));
        json_object_set_new(games, key.c_str(), v);
    }
    json_object_set_new(j, "games", games);
    make_parents(path);
    // Write a temporary file first so a crash never leaves half a file.
    std::string tmp = path + ".tmp";
    bool ok = json_dump_file(j, tmp.c_str(), JSON_INDENT(2)) == 0;
    json_decref(j);
    if (ok) {
        remove(path.c_str());
        ok = rename(tmp.c_str(), path.c_str()) == 0;
    }
    return ok;
}
