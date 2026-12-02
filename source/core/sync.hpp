// Backing up this device's saves through the PC, or straight to the cloud
// while the PC is away, and taking saves back (docs/nx-protocol.md,
// protocols 3 and 4). One row per user and game. Backing up only adds a
// version in the cloud and never overwrites anything; a save is written
// onto this device only when the user picks one, after a copy of what is
// there has been kept in the cloud.
#pragma once

#include "config.hpp"
#include "protocol.hpp"
#include "store.hpp"

#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

struct Row {
    LocalGame game;
    /// Whose saves: the user's id and nickname.
    std::string user;
    std::string nickname;
    GameStatus remote;
    /// The saves could be read (else `note` says why).
    bool readable = true;
    /// Changed on this device since its last sync.
    bool changed = false;
    /// What happened in the last action on this game.
    std::string note;
};

class SyncEngine {
public:
    /// This device's user accounts.
    using Users = std::function<std::vector<UserInfo>()>;
    /// Where a user's saves are. `first`: the first user that syncs, whose
    /// list also has the games that have only a device save.
    using StoreFor = std::function<std::unique_ptr<SaveStore>(const std::string& uid, bool first)>;

    SyncEngine(Remote& client, Config& cfg, std::string config_path, std::string client_version, Users users, StoreFor store_for)
        : client_(&client),
          cfg_(cfg),
          config_path_(std::move(config_path)),
          version_(std::move(client_version)),
          users_of_(std::move(users)),
          store_for_(std::move(store_for)) {}

    /// Called while waiting for the PC (a download): what's going on.
    /// Return false to stop waiting (the PC carries on by itself).
    std::function<bool(const std::string&)> progress;

    /// Talk to another remote from now on (the PC came back, or went away).
    void use(Remote& client) { client_ = &client; }
    Remote& remote() { return *client_; }
    /// Straight to the cloud, without the PC.
    bool direct() const { return client_->direct(); }

    /// Read the saves of the users the PC syncs and ask how each stands.
    bool refresh(std::vector<Row>& rows, std::string& err);
    /// Ask again without reading the saves (while `checking()`).
    bool recheck(std::vector<Row>& rows, std::string& err);
    /// The PC is still checking with the cloud, or still uploading this
    /// device's saves: ask again in a moment.
    bool checking(const std::vector<Row>& rows) const;
    /// The PC's last problem with the cloud.
    const std::string& pc_error() const { return pc_error_; }
    /// More than one user syncs (the list says whose each row is).
    bool several_users() const;

    /// A: put this user's saves of the game in the cloud, when anything is
    /// new. Never refused: when another device saved meanwhile, both stay.
    bool backup(Row& row, std::string& err);
    /// X: what this user can take for the game, by where it comes from.
    bool sources(const Row& row, Sources& out, std::string& err);
    /// Write `item` onto this device, after keeping the saves here in the
    /// cloud; it becomes this user's newest version.
    bool take(Row& row, const Sources& list, const Source& item, std::string& err);
    /// The last save taken onto this device can be put back: the saves
    /// haven't changed since.
    bool can_undo(const Row& row) const;
    bool undo(Row& row, std::string& err);

    /// What was replaced last, for the header (empty: nothing).
    std::string last_replaced;
    /// The row of `last_replaced`: (title, user).
    uint64_t last_title = 0;
    std::string last_user;

private:
    Remote* client_;
    Config& cfg_;
    std::string config_path_;
    std::string version_;
    Users users_of_;
    StoreFor store_for_;
    std::vector<UserInfo> users_;
    std::map<std::string, std::unique_ptr<SaveStore>> stores_;
    bool fresh_ = true;
    std::string pc_error_;

    bool synced(const std::string& uid) const;
    SaveStore& store(const std::string& uid, bool first);
    SaveStore& store_of(const Row& row);
    GameRecord& record(const Row& row);
    void read_rows(std::vector<Row>& rows);
    bool ask(std::vector<Row>& rows, std::string& err);
    /// Match backups in the inbox (`inbox:<ULID>`) to the versions they
    /// became; a refused one goes back to the version before it.
    void resolve_inbox(std::vector<Row>& rows);
    /// Remember a new version of the row's game (`inbox:<ULID>` too).
    void synced_to(GameRecord& rec, const std::string& id);
    bool fetch(const Row& row, const std::string& id, const std::string& line, const std::string& base, Files& out, std::string& err);
};
