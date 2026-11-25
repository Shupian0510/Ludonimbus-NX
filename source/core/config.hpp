// The app's settings and sync records, kept as JSON on the SD card
// (`sdmc:/switch/ludonimbus/config.json`).
#pragma once

#include <map>
#include <string>

struct GameRecord {
    /// The version this game last synced to (uploaded or downloaded).
    std::string last_synced_id;
    /// `save_fingerprint` of the saves right after that sync.
    std::string fingerprint;
};

struct Config {
    /// This Switch's id, made once (the PC knows it by this).
    std::string device_id;
    std::string device_name = "Switch";
    /// The paired PC.
    std::string pc_host;
    int pc_port = 47716;
    std::string pc_name;
    std::string pc_fingerprint;
    std::string token;
    /// The Switch user whose saves are synced (32 hex digits).
    std::string user;
    /// Per game and user: `<title id>@<user>`.
    std::map<std::string, GameRecord> games;

    bool paired() const { return !token.empty() && !pc_host.empty() && !pc_fingerprint.empty(); }
};

/// Load the settings (defaults when the file is missing); makes the device
/// id the first time.
Config config_load(const std::string& path);
bool config_save(const Config& c, const std::string& path);
