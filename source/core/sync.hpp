// Syncing this device's saves with the PC (docs/nx-protocol.md): the PC
// says what each game needs; this does it, keeping a backup in the cloud
// before anything on this device is overwritten.
#pragma once

#include "config.hpp"
#include "protocol.hpp"
#include "store.hpp"

#include <functional>
#include <string>
#include <vector>

struct Row {
    LocalGame game;
    GameStatus remote;
    /// The saves could be read (else `note` says why).
    bool readable = true;
    /// Changed on this device since its last sync.
    bool changed = false;
    /// What happened in the last action on this game.
    std::string note;
};

enum class Choice {
    /// Do what the status calls for; nothing on a conflict.
    Auto,
    /// Conflict: take the cloud's (this device's saves are kept as a backup version).
    UseCloud,
    /// Conflict: keep this device's (the cloud's stays in the version history).
    UseDevice,
};

class SyncEngine {
public:
    SyncEngine(Client& client, SaveStore& store, Config& cfg, std::string config_path, std::string client_version)
        : client_(client), store_(store), cfg_(cfg), config_path_(std::move(config_path)), version_(std::move(client_version)) {}

    /// Called while waiting for the PC (a download): what's going on.
    /// Return false to stop waiting (the PC carries on by itself).
    std::function<bool(const std::string&)> progress;

    /// Read this device's saves and ask the PC how each game stands.
    bool refresh(std::vector<Row>& rows, std::string& err);
    /// Ask again without reading the saves (while `checking()`).
    bool recheck(std::vector<Row>& rows, std::string& err);
    /// The PC is still checking with the cloud, or still uploading this
    /// device's saves: ask again in a moment.
    bool checking(const std::vector<Row>& rows) const;
    /// The PC's last problem with the cloud.
    const std::string& pc_error() const { return pc_error_; }

    /// Upload or download as the status says (`choice` for conflicts). When
    /// the cloud turns out to have moved on, the row becomes a conflict.
    bool sync(Row& row, Choice choice, std::string& err);
    /// Put an older version on this device and make it the newest version,
    /// as restoring does on a PC.
    bool restore(Row& row, const std::string& id, std::string& err);

private:
    Client& client_;
    SaveStore& store_;
    Config& cfg_;
    std::string config_path_;
    std::string version_;
    bool fresh_ = true;
    std::string pc_error_;

    GameRecord& record(uint64_t title);
    bool ask(std::vector<Row>& rows, std::string& err);
    bool upload(Row& row, const std::string& parent, UploadKind kind, std::string& err);
    bool download(Row& row, const std::string& id, bool always_backup, std::string& err);
};
