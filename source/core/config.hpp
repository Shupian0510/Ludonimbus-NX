// The app's settings and sync records, kept as JSON on the SD card
// (`sdmc:/switch/ludonimbus/config.json`).
#pragma once

#include <map>
#include <string>

struct GameRecord {
    /// The version this game last synced to (uploaded or taken):
    /// `inbox:<ULID>` for a backup in the inbox the PC hasn't taken in yet.
    std::string last_synced_id;
    /// The version before such a backup, put back if the PC refuses it.
    std::string inbox_parent;
    /// `save_fingerprint` of the saves right after that sync.
    std::string fingerprint;
    /// The last time a save was taken onto this Switch: the copy of the
    /// saves before it (a version in the cloud), where the taken one came
    /// from, and the saves right after. Undoing puts the copy back, while
    /// the saves are still those.
    std::string undo_kept;
    std::string undo_from;
    std::string undo_fingerprint;
};

/// A user of this Switch as the PC last said: the owner sets on the PC
/// whether its saves are backed up and which save line they are on.
struct UserPref {
    std::string nickname;
    bool sync = true;
    bool separate = false;
    std::string line;
};

struct Config {
    /// This Switch's id, made once (the PC knows it by this).
    std::string device_id;
    /// The name sent when pairing.
    std::string device_name = "Switch";
    /// The name the owner gave it on the PC (shown; empty until known).
    std::string name;
    /// The paired PC.
    std::string pc_host;
    int pc_port = 47716;
    std::string pc_name;
    std::string pc_fingerprint;
    std::string token;
    /// How this Switch syncs, as the user chose in Settings: `auto` (the PC
    /// when it answers, else the cloud), `pc` (only the PC), `cloud` (only
    /// the cloud, with the settings the PC gave once).
    std::string link = "auto";
    /// Ask GitHub for a newer version when the app opens.
    bool updates = true;
    /// The version that ran last (empty: none that kept it).
    std::string version;
    /// By user id (32 hex digits).
    std::map<std::string, UserPref> users;
    /// Per game and user: `<title id>@<user>`.
    std::map<std::string, GameRecord> games;

    bool paired() const { return !token.empty() && !pc_host.empty() && !pc_fingerprint.empty(); }
};

/// Load the settings (defaults when the file is missing); makes the device
/// id the first time.
Config config_load(const std::string& path);
bool config_save(const Config& c, const std::string& path);
