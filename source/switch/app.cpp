#include "app.hpp"

#include "core/sealed.hpp"
#include "core/strings.hpp"
#include "switch_store.hpp"

#include <borealis.hpp>
#include <chrono>
#include <cstdio>
#include <thread>
#ifdef __SWITCH__
#include <arpa/inet.h>
#include <switch.h>
#endif

std::string row_key(const Row& r) {
    return title_hex(r.game.title) + "@" + r.user;
}

App& App::get() {
    static App app;
    return app;
}

void App::init(const std::string& version) {
    version_ = version;
    cfg = config_load(CONFIG_PATH);
    if (cfg.version != version) {
        updated_ = !cfg.version.empty();
        cfg.version = version;
        config_save(cfg, CONFIG_PATH);
    }
    std::string json;
    CloudSettings s;
    if (unseal_file(CLOUD_PATH, json) && parse_cloud_settings(json, s)) shown_.cloud = s.describe();
    shown_.name = cfg.name.empty() ? cfg.device_name : cfg.name;
    shown_.pc_name = cfg.pc_name;
    shown_.pc_host = cfg.pc_host;
    shown_.link_mode = cfg.link;
    shown_.updates = cfg.updates;
}

Shown App::shown() {
    std::lock_guard<std::mutex> g(lock_);
    return shown_;
}

std::shared_ptr<Bytes> App::icon(uint64_t title) {
    std::lock_guard<std::mutex> g(lock_);
    auto it = icons_.find(title);
    return it == icons_.end() ? nullptr : it->second;
}

void App::run(std::function<void()> work, std::function<void()> done) {
    brls::async([this, work, done] {
        work();
        publish();
        brls::sync([this, done] {
            if (done) done();
            if (after_task) after_task();
        });
    });
}

void App::make_engine() {
    engine_ = std::make_unique<SyncEngine>(
        client_, cfg, CONFIG_PATH, version_,
        [] {
            std::vector<UserInfo> out;
            for (const auto& u : switch_users()) out.push_back(UserInfo{uid_hex(u.uid), u.name});
            return out;
        },
        [](const std::string& uid, bool first) -> std::unique_ptr<SaveStore> {
            AccountUid u{};
            parse_uid(uid, u);
            return std::make_unique<SwitchStore>(u, first);
        });
    engine_->progress = [this](const std::string& what) {
        brls::sync([this, what] {
            if (on_progress) on_progress(what);
        });
        return true;
    };
}

bool App::ask_pc(int connect_ms) {
    client_.host = cfg.pc_host;
    client_.port = cfg.pc_port;
    client_.fingerprint = cfg.pc_fingerprint;
    client_.token = cfg.token;
    std::string name;
    bool pairing = false;
    // A PC that is off never answers: don't wait long.
    if (!client_.hello(name, pairing, connect_ms)) {
        link_error_ = client_.error;
        return false;
    }
    if (client_.protocol < PROTOCOL_MIN || client_.protocol > PROTOCOL) {
        link_error_ = client_.protocol < PROTOCOL_MIN ? text::tr("pc_too_old", "Ludonimbus on the PC is too old for this app: update it")
                                                      : text::tr("app_too_old", "This app is too old for Ludonimbus on the PC: update it");
        return false;
    }
    if (!name.empty() && name != cfg.pc_name) {
        cfg.pc_name = name;
        config_save(cfg, CONFIG_PATH);
    }
    // How to reach the cloud while the PC is away (protocol 4): kept sealed
    // on the SD card, or forgotten when the owner turned it off.
    std::string json;
    CloudSettings s;
    switch (client_.cloud_settings(json)) {
        case CloudAnswer::Given:
            if (parse_cloud_settings(json, s) && seal_to_file(json, CLOUD_PATH)) {
                direct_state_ = DirectState::On;
                std::lock_guard<std::mutex> g(lock_);
                shown_.cloud = s.describe();
            }
            break;
        case CloudAnswer::Off:
            remove(CLOUD_PATH);
            direct_state_ = DirectState::Off;
            break;
        case CloudAnswer::Unsupported:
            remove(CLOUD_PATH);
            direct_state_ = DirectState::Unsupported;
            direct_note_ = client_.error;
            break;
        case CloudAnswer::TooOld:
            direct_state_ = DirectState::TooOld;
            break;
        case CloudAnswer::Unpaired:
            mark_unpaired();
            return false;
        case CloudAnswer::Failed:
            break;
    }
    unpaired_ = false;
    if (direct_state_ != DirectState::On) {
        std::lock_guard<std::mutex> g(lock_);
        if (direct_state_ == DirectState::Off || direct_state_ == DirectState::Unsupported) shown_.cloud.clear();
    }
    return true;
}

bool App::use_pc() {
    if (!ask_pc(4000)) return false;
    engine_->use(client_);
    link_ = Link::Pc;
    return true;
}

bool App::use_cloud() {
    std::string json;
    CloudSettings s;
    if (!unseal_file(CLOUD_PATH, json) || !parse_cloud_settings(json, s)) return false;
    if (!http_) http_ = make_http(CA_PATH, "Ludonimbus-NX/" + version_);
    store_ = make_store(s, *http_);
    if (!store_) return false;
    direct_ = std::make_unique<DirectClient>(*store_, s, cfg);
    engine_->use(*direct_);
    link_ = Link::Direct;
    std::lock_guard<std::mutex> g(lock_);
    shown_.cloud = s.describe();
    return true;
}

void App::read_and_ask() {
    std::string err;
    status_ = engine_->refresh(rows_, err) ? "" : err;
    std::lock_guard<std::mutex> g(lock_);
    for (auto& r : rows_) {
        if (r.game.icon.empty()) continue;
        if (!icons_.count(r.game.title)) icons_[r.game.title] = std::make_shared<Bytes>(std::move(r.game.icon));
        r.game.icon.clear();
    }
}

void App::publish() {
    // A request through the PC came back 401: the PC forgot this Switch.
    if (link_ == Link::Pc && client_.unpaired) mark_unpaired();
    Shown s;
    s.link = link_;
    s.unpaired = unpaired_;
    s.link_error = link_error_;
    s.pc_name = cfg.pc_name;
    s.pc_host = cfg.pc_host;
    s.direct = direct_state_;
    s.direct_note = direct_note_;
    s.rows = rows_;
    s.status = status_;
    s.name = cfg.name.empty() ? cfg.device_name : cfg.name;
    s.link_mode = cfg.link;
    s.updates = cfg.updates;
    if (engine_) {
        for (const auto& r : rows_) s.undoable[row_key(r)] = engine_->can_undo(r);
        s.checking = link_ != Link::Offline && engine_->checking(rows_);
        s.several = engine_->several_users();
        s.pc_error = engine_->pc_error();
        s.last_replaced = engine_->last_replaced;
    }
    std::lock_guard<std::mutex> g(lock_);
    s.cloud = shown_.cloud;
    shown_ = std::move(s);
}

Row* App::row(const std::string& key) {
    for (auto& r : rows_)
        if (row_key(r) == key) return &r;
    return nullptr;
}

bool App::use_cloud_only() {
    // Saves don't go through the PC, but it decides whether this Switch may
    // reach the cloud: one that was removed, or had direct access turned
    // off, deletes the cloud's sign-in (Google can't end that one alone), and
    // its backups would wait in an inbox the PC no longer takes in. A PC that
    // is off or elsewhere changes nothing, and isn't waited for long.
    ask_pc(1500);
    link_error_.clear();
    if (use_cloud()) return true;
    // Without the settings the PC gives once, the Switch can't.
    bool unsupported = direct_state_ == DirectState::Unsupported && !direct_note_.empty();
    link_error_ = unpaired_ ? text::UNPAIRED() : unsupported ? direct_note_ : text::NO_CLOUD_YET();
    return false;
}

void App::mark_unpaired() {
    // The PC forgot this Switch: nothing syncs until it is paired again, and
    // the cloud settings the PC gave it are withdrawn with it.
    unpaired_ = true;
    link_ = Link::Offline;
    link_error_ = text::UNPAIRED();
    rows_.clear();
    remove(CLOUD_PATH);
    direct_state_ = DirectState::Unknown;
    std::lock_guard<std::mutex> g(lock_);
    shown_.cloud.clear();
}

bool App::connect_now() {
    if (!engine_) make_engine();
    link_error_.clear();
    status_.clear();
    bool ok;
    if (cfg.link == "cloud") {
        ok = use_cloud_only();
    } else if (cfg.link == "pc") {
        ok = use_pc();
    } else {
        ok = use_pc() || use_cloud();
    }
    if (ok) {
        read_and_ask();
    } else {
        link_ = Link::Offline;
        rows_.clear();
    }
    return ok;
}

void App::connect(std::function<void()> done) {
    run([this] { connect_now(); }, done);
}

void App::refresh(std::function<void()> done) {
    run(
        [this] {
            if (!engine_) make_engine();
            link_error_.clear();
            status_.clear();
            if (cfg.link == "cloud") {
                if (link_ != Link::Direct && !use_cloud_only()) {
                    link_ = Link::Offline;
                    rows_.clear();
                    return;
                }
                read_and_ask();
                return;
            }
            // The PC first, every time: it may have forgotten this Switch, or
            // turned direct cloud access on or off since.
            if (use_pc()) {
                read_and_ask();
                // The PC went away right after answering: the cloud, if this Switch may.
                if (cfg.link == "auto" && link_ == Link::Pc && !status_.empty() && client_.protocol >= 4 && use_cloud()) read_and_ask();
                return;
            }
            if (cfg.link == "pc" || !use_cloud()) {
                link_ = Link::Offline;
                rows_.clear();
                return;
            }
            read_and_ask();
        },
        done);
}

void App::set_link(const std::string& mode, std::function<void()> done) {
    run(
        [this, mode] {
            cfg.link = mode == "pc" || mode == "cloud" ? mode : "auto";
            config_save(cfg, CONFIG_PATH);
            link_ = Link::None;
            if (!engine_) make_engine();
            connect_now();
        },
        done);
}

void App::set_updates(bool on) {
    run(
        [this, on] {
            cfg.updates = on;
            config_save(cfg, CONFIG_PATH);
        },
        nullptr);
}

void App::recheck(std::function<void()> done) {
    run(
        [this] {
            if (!engine_ || link_ == Link::Offline) return;
            std::string err;
            status_ = engine_->recheck(rows_, err) ? "" : err;
        },
        done);
}

bool App::wait_for_check(const std::string& key) {
    // `key`: one game; empty: every game.
    auto checking = [this, &key] {
        for (const auto& r : rows_)
            if ((key.empty() || row_key(r) == key) && r.readable && r.remote.status == "checking") return true;
        return false;
    };
    // The PC answers at once from what it knows; a game it hasn't listed in
    // the cloud yet is "checking" until it has (seconds on a slow cloud).
    for (int i = 0; i < 30 && checking(); i++) {
        if (engine_->progress) engine_->progress(text::WAITING_FOR_PC());
        std::this_thread::sleep_for(std::chrono::seconds(2));
        std::string err;
        if (!engine_->recheck(rows_, err)) {
            status_ = err;
            return false;
        }
    }
    return true;
}

void App::backup(const std::string& key, std::function<void(bool, std::string)> done) {
    auto ok = std::make_shared<bool>(false);
    auto msg = std::make_shared<std::string>();
    run(
        [this, key, ok, msg] {
            if (!row(key)) return;
            if (!wait_for_check(key)) {
                *msg = status_;
                return;
            }
            Row* r = row(key);
            if (!r) return;
            std::string err;
            *ok = engine_->backup(*r, err);
            if (!*ok) r->note = err;
            *msg = *ok ? r->note : err;
        },
        [done, ok, msg] { done(*ok, *msg); });
}

void App::backup_all(std::function<void(int, int)> done) {
    auto counts = std::make_shared<std::pair<int, int>>(0, 0);
    run(
        [this, counts] {
            if (!wait_for_check("")) return;
            for (auto& r : rows_) {
                const std::string& st = r.remote.status;
                if (!r.readable || !(st == "upload" || st == "localNewer" || st == "conflict")) continue;
                std::string err;
                if (engine_->backup(r, err)) {
                    counts->first++;
                } else {
                    r.note = err;
                    counts->second++;
                }
            }
        },
        [done, counts] { done(counts->first, counts->second); });
}

void App::sources(const std::string& key, std::function<void(bool, Sources, std::string)> done) {
    auto ok = std::make_shared<bool>(false);
    auto list = std::make_shared<Sources>();
    auto err = std::make_shared<std::string>();
    run(
        [this, key, ok, list, err] {
            Row* r = row(key);
            if (r) *ok = engine_->sources(*r, *list, *err);
        },
        [done, ok, list, err] { done(*ok, *list, *err); });
}

void App::take(const std::string& key, Sources list, Source item, std::function<void(bool, std::string)> done) {
    auto ok = std::make_shared<bool>(false);
    auto msg = std::make_shared<std::string>();
    run(
        [this, key, list, item, ok, msg] {
            Row* r = row(key);
            if (!r) return;
            std::string err;
            *ok = engine_->take(*r, list, item, err);
            if (!*ok) r->note = err;
            *msg = *ok ? r->note : err;
        },
        [done, ok, msg] { done(*ok, *msg); });
}

void App::undo(const std::string& key, std::function<void(bool, std::string)> done) {
    auto ok = std::make_shared<bool>(false);
    auto msg = std::make_shared<std::string>();
    run(
        [this, key, ok, msg] {
            Row* r = row(key);
            if (!r) return;
            std::string err;
            *ok = engine_->undo(*r, err);
            if (!*ok) r->note = err;
            *msg = *ok ? r->note : err;
        },
        [done, ok, msg] { done(*ok, *msg); });
}

/// Where to ask for PCs: the whole network, this network's own broadcast
/// address (some Wi-Fi drops 255.255.255.255), and the PC this Switch was
/// paired with, straight (still known after the PC forgot the Switch).
static std::vector<std::string> discovery_targets(const std::string& known_pc) {
    std::vector<std::string> out{"255.255.255.255"};
#ifdef __SWITCH__
    if (R_SUCCEEDED(nifmInitialize(NifmServiceType_User))) {
        u32 ip = 0, mask = 0, gateway = 0, dns1 = 0, dns2 = 0;
        if (R_SUCCEEDED(nifmGetCurrentIpConfigInfo(&ip, &mask, &gateway, &dns1, &dns2)) && ip != 0) {
            // Network byte order, like in_addr.
            if (mask == 0) mask = htonl(0xFFFFFF00u);
            in_addr b{};
            b.s_addr = (ip & mask) | ~mask;
            out.push_back(inet_ntoa(b));
        }
        nifmExit();
    }
#endif
    if (!known_pc.empty()) out.push_back(known_pc);
    return out;
}

void App::discover(std::function<void(std::vector<FoundPc>)> done) {
    auto found = std::make_shared<std::vector<FoundPc>>();
    std::string known = shown().pc_host;
    brls::async([found, done, known] {
        *found = ::discover(3000, discovery_targets(known));
        brls::sync([found, done] { done(*found); });
    });
}

void App::hello(FoundPc pc, std::function<void(Hello)> done) {
    auto h = std::make_shared<Hello>();
    brls::async([pc, h, done] {
        Client c;
        c.host = pc.host;
        c.port = pc.port;
        h->ok = c.hello(h->name, h->pairing, 6000);
        h->fingerprint = c.fingerprint;
        h->protocol = c.protocol;
        h->error = c.error;
        if (h->ok && !pc.fingerprint.empty() && pc.fingerprint != c.fingerprint) {
            h->ok = false;
            h->error = text::tr("cert_mismatch", "The PC answered with another certificate than it announced. Not paired.");
        }
        brls::sync([h, done] { done(*h); });
    });
}

void App::pair(FoundPc pc, std::string fingerprint, std::string code, std::function<void(bool, std::string)> done) {
    auto ok = std::make_shared<bool>(false);
    auto msg = std::make_shared<std::string>();
    run(
        [this, pc, fingerprint, code, ok, msg] {
            Client c;
            c.host = pc.host;
            c.port = pc.port;
            c.fingerprint = fingerprint;
            std::string name;
            *ok = c.pair(code, cfg.device_id, cfg.device_name, name);
            if (!*ok) {
                *msg = c.error;
                return;
            }
            cfg.pc_host = pc.host;
            cfg.pc_port = pc.port;
            cfg.pc_name = name;
            cfg.pc_fingerprint = c.fingerprint;
            cfg.token = c.token;
            // A PC was just paired: the cloud settings of the old one are
            // gone (below), so "only the cloud" couldn't connect.
            if (cfg.link == "cloud") cfg.link = "auto";
            config_save(cfg, CONFIG_PATH);
            *msg = name;
            // Another PC: what this Switch knew of the old one's cloud is gone.
            remove(CLOUD_PATH);
            link_ = Link::None;
            unpaired_ = false;
            direct_state_ = DirectState::Unknown;
            std::lock_guard<std::mutex> g(lock_);
            shown_.cloud.clear();
        },
        [done, ok, msg] { done(*ok, *msg); });
}
