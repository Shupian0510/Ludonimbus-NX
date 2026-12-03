// What the app knows and does, apart from what it shows: the paired PC on
// the network, or the cloud itself (protocol 4) while the PC is away or
// when the user chose it in Settings, and the sync engine with its rows. Network and save work runs on borealis's
// worker thread, one task after the other; each task's result is handed to
// the UI thread as a copy (`shown`), so the UI never reads what the worker
// is changing.
#pragma once

#include "core/config.hpp"
#include "core/direct.hpp"
#include "core/net.hpp"
#include "core/protocol.hpp"
#include "core/sync.hpp"

#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

/// Through what this Switch syncs right now.
enum class Link {
    /// Not connected yet.
    None,
    /// The PC on the network.
    Pc,
    /// The cloud itself (protocol 4).
    Direct,
    /// Neither: `link_error` says why.
    Offline,
};

/// What the PC said about this Switch reaching the cloud itself.
enum class DirectState { Unknown, On, Off, Unsupported, TooOld };

/// A copy of the app's state for the UI.
struct Shown {
    Link link = Link::None;
    std::string link_error;
    std::string pc_name, pc_host;
    DirectState direct = DirectState::Unknown;
    std::string direct_note;
    /// The stored cloud settings, described (empty: none).
    std::string cloud;
    std::vector<Row> rows;
    /// Rows that can be undone, by key.
    std::map<std::string, bool> undoable;
    std::string status;
    std::string pc_error;
    bool checking = false;
    bool several = false;
    std::string last_replaced;
    std::string name;
    /// How the user chose to sync: `auto`, `pc` or `cloud` (`Config::link`).
    std::string link_mode = "auto";
    /// The PC said it doesn't know this Switch any more: pair again.
    bool unpaired = false;
    /// Ask GitHub for a newer version when the app opens (`Config::updates`).
    bool updates = true;
};

std::string row_key(const Row& r);

class App {
public:
    static App& get();

    Config cfg;
    static constexpr const char* CONFIG_PATH = "sdmc:/switch/ludonimbus/config.json";
    static constexpr const char* CLOUD_PATH = "sdmc:/switch/ludonimbus/cloud.bin";
    static constexpr const char* CA_PATH = "romfs:/certs/cacert.pem";

    void init(const std::string& version);
    /// This version runs for the first time, after another one (set by `init`).
    bool updated() const { return updated_; }
    bool paired() const { return cfg.paired(); }

    /// The latest copy of the state.
    Shown shown();
    /// A game's icon (JPEG), if the system has one.
    std::shared_ptr<Bytes> icon(uint64_t title);

    /// Connect the way the user chose (the PC, the cloud, or the PC if it
    /// answers and else the cloud); then read the saves.
    void connect(std::function<void()> done);
    /// Read the saves again and ask how each stands.
    void refresh(std::function<void()> done);
    /// Ask again without reading the saves (while the PC is still checking).
    void recheck(std::function<void()> done);
    /// Whether to ask GitHub for a newer version when the app opens.
    void set_updates(bool on);
    /// Sync through `mode` (`auto`, `pc`, `cloud`) from now on, and connect so.
    void set_link(const std::string& mode, std::function<void()> done);
    /// Back up one game. While the PC is still checking it with the cloud,
    /// this waits for the answer (up to a minute) instead of refusing.
    void backup(const std::string& key, std::function<void(bool, std::string)> done);
    void backup_all(std::function<void(int, int)> done);
    void sources(const std::string& key, std::function<void(bool, Sources, std::string)> done);
    void take(const std::string& key, Sources list, Source item, std::function<void(bool, std::string)> done);
    void undo(const std::string& key, std::function<void(bool, std::string)> done);

    /// Pairing: PCs on the network, one's hello, then the code.
    void discover(std::function<void(std::vector<FoundPc>)> done);
    struct Hello {
        bool ok = false;
        std::string name, fingerprint, error;
        bool pairing = false;
        int protocol = 0;
    };
    void hello(FoundPc pc, std::function<void(Hello)> done);
    void pair(FoundPc pc, std::string fingerprint, std::string code, std::function<void(bool, std::string)> done);

    /// What a long step is doing (called on the UI thread).
    std::function<void(const std::string&)> on_progress;
    /// Called on the UI thread after every task, once its own `done` ran:
    /// the screens keep asking the PC while it is still checking, whatever
    /// asked last (a refresh, a backup, taking a save…).
    std::function<void()> after_task;

private:
    std::string version_;
    bool updated_ = false;
    std::mutex lock_;
    Shown shown_;
    std::map<uint64_t, std::shared_ptr<Bytes>> icons_;

    // Worker-only from here on.
    Client client_;
    std::unique_ptr<Http> http_;
    std::unique_ptr<CloudStore> store_;
    std::unique_ptr<DirectClient> direct_;
    std::unique_ptr<SyncEngine> engine_;
    std::vector<Row> rows_;
    Link link_ = Link::None;
    std::string link_error_;
    bool unpaired_ = false;
    DirectState direct_state_ = DirectState::Unknown;
    std::string direct_note_, status_;

    void run(std::function<void()> work, std::function<void()> done);
    void make_engine();
    bool connect_now();
    /// Ask the PC whether it still knows this Switch, and how the Switch may
    /// reach the cloud. False: no answer (within `connect_ms`), or unpaired.
    bool ask_pc(int connect_ms);
    bool use_pc();
    bool use_cloud();
    /// The cloud, for a Switch set to use only it. The PC, if it answers, is
    /// asked first whether the Switch still may.
    bool use_cloud_only();
    /// The PC forgot this Switch (401): offline until paired again.
    void mark_unpaired();
    void read_and_ask();
    bool wait_for_check(const std::string& key);
    void publish();
    Row* row(const std::string& key);
};
