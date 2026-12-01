// What the app knows and does, apart from what it shows: the paired PC on
// the network, or the cloud itself while the PC is away (protocol 4), and
// the sync engine with its rows. Network and save work runs on borealis's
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
    bool paired() const { return cfg.paired(); }

    /// The latest copy of the state.
    Shown shown();
    /// A game's icon (JPEG), if the system has one.
    std::shared_ptr<Bytes> icon(uint64_t title);

    /// The PC if it answers, else the cloud; then read the saves.
    void connect(std::function<void()> done);
    /// Read the saves again and ask how each stands.
    void refresh(std::function<void()> done);
    /// Ask again without reading the saves (while the PC is still checking).
    void recheck(std::function<void()> done);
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

private:
    std::string version_;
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
    DirectState direct_state_ = DirectState::Unknown;
    std::string direct_note_, status_;

    void run(std::function<void()> work, std::function<void()> done);
    void make_engine();
    bool use_pc();
    bool use_cloud();
    void read_and_ask();
    void publish();
    Row* row(const std::string& key);
};
