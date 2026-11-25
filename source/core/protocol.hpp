// The calls of docs/nx-protocol.md (protocol 1) to the paired PC.
#pragma once

#include "util.hpp"

#include <string>
#include <vector>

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
    /// upload | synced | localNewer | cloudNewer | conflict
    std::string status;
    Snapshot head;  // empty id: the cloud has none
};

struct StatusItem {
    uint64_t title = 0;
    std::string last_synced_id;
    bool changed = false;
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

    /// `GET /nx/v1/hello`. Fills `fingerprint` when it was empty.
    bool hello(std::string& pc_name, bool& pairing);
    /// `POST /nx/v1/pair`: fills `token` on success.
    bool pair(const std::string& code, const std::string& device_id, const std::string& device_name, std::string& pc_name);
    bool status(const std::vector<StatusItem>& items, const std::string& client_version, std::vector<GameStatus>& out);
    bool snapshots(uint64_t title, std::vector<Snapshot>& out, std::string& head_id);
    bool download(uint64_t title, const std::string& id, Files& out);
    /// Upload a game's saves; `backup`: only as a backup version (before a
    /// download overwrites them). Returns the version id.
    bool upload(uint64_t title, const Files& files, const std::string& parent, const std::string& name, bool backup, std::string& id);
};
