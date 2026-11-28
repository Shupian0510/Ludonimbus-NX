// The calls of docs/nx-protocol.md (protocol 3) to the paired PC.
#pragma once

#include "util.hpp"

#include <string>
#include <vector>

/// The protocol version this app speaks.
const int PROTOCOL = 3;

struct Snapshot {
    std::string id;
    std::string device_name;
    std::string created_at;  // RFC 3339
    std::string trigger;
    std::string comment;
    int file_count = 0;
    long long total_size = 0;
};

/// Another version of the game (the PC's, another platform's) whose
/// progress is newer than this player's newest save.
struct Newer {
    std::string id;
    /// What it is: `Ryujinx`, `Steam`, `PC`.
    std::string label;
    std::string device_name;
    std::string created_at;
    /// Taken through the game's cross-platform rule.
    bool convert = false;
};

/// What the PC says about one user's saves of one game.
struct GameStatus {
    uint64_t title = 0;
    /// The Switch user (32 hex digits).
    std::string user;
    std::string key;
    std::string name;
    /// upload | synced | localNewer | cloudNewer | conflict, or checking
    /// (the PC is asking the cloud) | unknown (the PC couldn't).
    std::string status;
    Snapshot head;  // empty id: the cloud has none
    /// Who made `head`: this | switch (another Switch) | other.
    std::string from;
    bool has_newer = false;
    Newer newer;
    /// The PC still holds a version of this game for the cloud.
    bool pending = false;
};

/// A user account on this Switch, as reported to the PC.
struct UserInfo {
    std::string uid;
    std::string nickname;
};

/// What the owner set on the PC for one user.
struct UserSetting {
    std::string uid;
    std::string nickname;
    bool sync = true;
    bool separate = false;
    /// The name of the save line its saves are on.
    std::string line;
};

struct StatusItem {
    uint64_t title = 0;
    std::string user;
    std::string last_synced_id;
    bool changed = false;
};

struct StatusAnswer {
    std::vector<GameStatus> games;
    /// False: the PC is still checking some of it with the cloud; ask again
    /// in a moment.
    bool fresh = true;
    /// The PC's last problem with the cloud.
    std::string pc_error;
    /// This Switch's name, as set on the PC.
    std::string device_name;
    std::vector<UserSetting> users;
};

/// One save the Switch can take (`sources`).
struct Source {
    std::string id;
    /// The save line it is on.
    std::string line;
    /// this | kept | switch | platform | auto
    std::string group;
    std::string label;
    std::string device_name;
    std::string created_at;
    std::string trigger;
    int file_count = 0;
    long long total_size = 0;
    bool convert = false;
    /// The newest version of the player's line.
    bool head = false;
};

struct Sources {
    /// The player's own save line.
    std::string line;
    std::string head_id;
    /// The line has several newest versions (two Switches backed up apart).
    bool forked = false;
    std::vector<Source> items;
};

enum class UploadKind {
    /// On top of `parent`; refused when the cloud has moved on (`conflict`).
    Normal,
    /// Only as a backup version, before a download overwrites the saves.
    Backup,
    /// On top of the cloud's newest version, whatever it is.
    Force,
    /// On top of `parent` even when the cloud moved on (the line forks).
    Fork,
};

struct Upload {
    std::string user;
    std::string parent;
    /// The game's name, for a game the cloud doesn't have yet.
    std::string name;
    UploadKind kind = UploadKind::Normal;
    /// The saves were taken from this version (and line): how = restore |
    /// copy | convert.
    std::string from, from_line, how;
};

class Client {
public:
    std::string host;
    int port = 47716;
    /// The pinned certificate fingerprint (empty while pairing).
    std::string fingerprint;
    std::string token;
    /// The last error, for showing.
    std::string error;
    /// The last upload was refused: the cloud has a newer version (`conflict_head`).
    bool conflict = false;
    Snapshot conflict_head;
    /// The last upload went on top of an older version: the line forked.
    bool forked = false;
    /// The PC's protocol version (from `hello`).
    int protocol = 0;

    /// `GET /nx/v1/hello`. Fills `fingerprint` when it was empty.
    bool hello(std::string& pc_name, bool& pairing);
    /// `POST /nx/v1/pair`: fills `token` on success.
    bool pair(const std::string& code, const std::string& device_id, const std::string& device_name, std::string& pc_name);
    /// How the PC sees each game of each user, at once, and what the owner
    /// set for this Switch.
    bool status(const std::vector<UserInfo>& users, const std::vector<StatusItem>& items, const std::string& client_version, StatusAnswer& out);
    /// The saves of `user` the Switch can take, by where they come from.
    bool sources(uint64_t title, const std::string& user, Sources& out);
    /// Upload a game's saves; the PC keeps them and sends them to the cloud
    /// in the background. Returns the version id.
    bool upload(uint64_t title, const Files& files, const Upload& how, std::string& id);
    /// Downloads: the PC fetches the version from the cloud while this asks
    /// how it's going. `line`: another save line of the game (from
    /// `sources`); `base`: the user's version whose other files go along
    /// with a converted one. `state`: working | done | failed (see `error`).
    bool start_download(uint64_t title, const std::string& id, const std::string& user, const std::string& line, const std::string& base,
                        std::string& job);
    bool job_state(const std::string& job, std::string& state, int& seconds);
    bool job_file(const std::string& job, Files& out);
};
