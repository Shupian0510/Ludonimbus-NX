// The calls of docs/nx-protocol.md (protocol 2) to the paired PC.
#pragma once

#include "util.hpp"

#include <string>
#include <vector>

/// The protocol version this app speaks.
const int PROTOCOL = 2;

struct Snapshot {
    std::string id;
    std::string device_name;
    std::string created_at;  // RFC 3339
    std::string trigger;
    std::string comment;
    int file_count = 0;
    long long total_size = 0;
};

/// What the PC says about one game.
struct GameStatus {
    uint64_t title = 0;
    std::string key;
    std::string name;
    /// upload | synced | localNewer | cloudNewer | conflict, or checking
    /// (the PC is asking the cloud) | unknown (the PC couldn't).
    std::string status;
    Snapshot head;  // empty id: the cloud has none
    /// The PC still holds a version of this game for the cloud.
    bool pending = false;
};

struct StatusItem {
    uint64_t title = 0;
    std::string last_synced_id;
    bool changed = false;
};

enum class UploadKind {
    /// On top of `parent`; refused when the cloud has moved on (`conflict`).
    Normal,
    /// Only as a backup version, before a download overwrites the saves.
    Backup,
    /// On top of the cloud's newest version, whatever it is.
    Force,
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
    /// The PC's protocol version (from `hello`).
    int protocol = 0;

    /// `GET /nx/v1/hello`. Fills `fingerprint` when it was empty.
    bool hello(std::string& pc_name, bool& pairing);
    /// `POST /nx/v1/pair`: fills `token` on success.
    bool pair(const std::string& code, const std::string& device_id, const std::string& device_name, std::string& pc_name);
    /// How the PC sees each game, at once. `fresh` false: the PC is still
    /// checking some of it with the cloud, ask again in a moment.
    /// `pc_error`: the PC's last problem with the cloud.
    bool status(const std::vector<StatusItem>& items, const std::string& client_version, std::vector<GameStatus>& out, bool& fresh,
                std::string& pc_error);
    bool snapshots(uint64_t title, std::vector<Snapshot>& out, std::string& head_id);
    /// Upload a game's saves; the PC keeps them and sends them to the cloud
    /// in the background. Returns the version id.
    bool upload(uint64_t title, const Files& files, const std::string& parent, const std::string& name, UploadKind kind, std::string& id);
    /// Downloads: the PC fetches the version from the cloud while this asks
    /// how it's going. `state`: working | done | failed (see `error`).
    bool start_download(uint64_t title, const std::string& id, std::string& job);
    bool job_state(const std::string& job, std::string& state, int& seconds);
    bool job_file(const std::string& job, Files& out);
};
