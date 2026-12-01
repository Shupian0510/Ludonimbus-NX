// The cloud itself while the PC is away (docs/nx-protocol.md, protocol 4):
// backups go into this Switch's inbox as the zip an upload over the network
// would send, with its query in the zip's comment; how each game stands and
// what can be taken come from the outbox the PC writes for it. The save
// lines, their history and conflicts stay with the PC.
#pragma once

#include "cloud.hpp"
#include "config.hpp"
#include "protocol.hpp"

#include <map>
#include <string>
#include <vector>

/// One entry of the outbox: the newest version of one user's saves of a game.
struct OutboxEntry {
    uint64_t title = 0;
    std::string user;
    std::string id;
    std::string created_at;
    std::string device;
    std::string device_id;
    long long size = 0;
    /// Its zip, from the top of Ludonimbus's folder.
    std::string zip;
};

bool parse_outbox(const std::string& json, std::vector<OutboxEntry>& out);

class DirectClient : public Remote {
public:
    DirectClient(CloudStore& store, CloudSettings settings, const Config& cfg) : store_(store), s_(std::move(settings)), cfg_(cfg) {}

    bool status(const std::vector<UserInfo>& users, const std::vector<StatusItem>& items, const std::string& client_version, StatusAnswer& out) override;
    /// Only the newest version of the user's line: the history and the
    /// other versions of the game are taken while the PC is on.
    bool sources(uint64_t title, const std::string& user, Sources& out) override;
    /// Into the inbox: the id is `inbox:<ULID>` until the PC took it in.
    bool upload(uint64_t title, const Files& files, const Upload& how, std::string& id) override;
    bool start_download(uint64_t title, const std::string& id, const std::string& user, const std::string& line, const std::string& base,
                        std::string& job) override;
    bool job_state(const std::string& job, std::string& state, int& seconds) override;
    bool job_file(const std::string& job, Files& out) override;
    /// From `seen.json`.
    bool inbox(std::map<std::string, InboxResult>& out) override;
    bool direct() const override { return true; }

    /// How a game stands from its outbox entry (none: the PC exported
    /// nothing for it yet) and the version this Switch last synced to.
    static std::string status_of(const OutboxEntry* e, const std::string& last, bool changed);
    /// Who made a version: this | switch | other.
    std::string made_by(const std::string& device_id) const;

private:
    CloudStore& store_;
    CloudSettings s_;
    const Config& cfg_;
    std::vector<OutboxEntry> outbox_;
    bool outbox_read_ = false;

    bool read_outbox();
    const OutboxEntry* entry(uint64_t title, const std::string& user) const;
};
