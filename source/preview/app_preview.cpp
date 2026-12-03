// The app's state with made-up data, for looking at the screens on a
// computer (PLATFORM_DESKTOP builds only; never in the .nro). Pick what it
// shows with LN_PREVIEW=pc|direct|offline|unpaired|pair and LN_SCREEN=list|
// game|take|settings|busy|confirm.
#include "app.hpp"
#include "core/strings.hpp"
#include "updater.hpp"

#include <borealis.hpp>
#include <cstdlib>
#include <fstream>

std::string row_key(const Row& r) {
    return title_hex(r.game.title) + "@" + r.user;
}

App& App::get() {
    static App app;
    return app;
}

namespace {

std::string mode() {
    const char* m = getenv("LN_PREVIEW");
    return m ? m : "pc";
}

const std::string HUNTER = "0123456789abcdef0123456789abcdef", KID = "fedcba9876543210fedcba9876543210";

Row make(uint64_t title, const std::string& name, const std::string& user, const std::string& nick, const std::string& status,
         const std::string& from = "this", const std::string& device = "", bool pending = false, bool inbox = false, bool changed = false) {
    Row r;
    r.game.title = title;
    r.game.name = name;
    r.game.version = "1.2.0";
    r.user = user;
    r.nickname = nick;
    r.changed = changed;
    r.remote.status = status;
    r.remote.from = from;
    r.remote.head.id = status == "upload" ? "" : "01M8RBTJHFZZVV96GXXKEZGE9W";
    r.remote.head.device_name = device.empty() ? "客厅的 Switch" : device;
    r.remote.head.created_at = "2026-12-01T09:30:12Z";
    r.remote.pending = pending;
    r.remote.in_inbox = inbox;
    return r;
}

std::vector<Row> rows_for(const std::string& m) {
    std::vector<Row> rows;
    bool direct = m == "direct";
    rows.push_back(make(0x0100770008dd8000ULL, "怪物猎人 XX Nintendo Switch Ver.", HUNTER, "Hunter", "synced", "this", "", false, direct));
    rows.push_back(make(0x01006a800016e000ULL, "任天堂明星大乱斗 特别版", HUNTER, "Hunter", "cloudNewer", "switch", "卧室的 Switch"));
    rows.push_back(make(0x0100f43008c44000ULL, "Pokémon Legends: Z-A", HUNTER, "Hunter", "localNewer", "this", "", false, false, true));
    rows.push_back(make(0x01002da013484000ULL, "塞尔达传说 御天之剑 HD", HUNTER, "Hunter", direct ? "synced" : "synced", "this", "", !direct, false));
    rows.push_back(make(0x0100ae00096ea000ULL, "塞尔达无双 灾厄启示录", HUNTER, "Hunter", "conflict", "other", "DESKTOP-PC", false, false, true));
    rows.push_back(make(0x010019a01e2f2000ULL, "Metroid Prime 4: Beyond", HUNTER, "Hunter", "upload", "", "", false, false, true));
    Row newer = make(0x0100000011d90000ULL, "Stardew Valley", HUNTER, "Hunter", "synced");
    newer.remote.has_newer = true;
    newer.remote.newer.label = "Steam";
    newer.remote.newer.device_name = "DESKTOP-PC";
    rows.push_back(newer);
    rows.push_back(make(0x0100770008dd8000ULL, "怪物猎人 XX Nintendo Switch Ver.", KID, "Kid", "upload", "", "", false, false, true));
    rows.push_back(make(0x010003f003a34000ULL, "Pokémon Let's Go, Pikachu!", KID, "Kid", "synced"));
    return rows;
}

}  // namespace

void App::init(const std::string& version) {
    version_ = version;
    cfg.device_id = "nx-1a2b3c4d5e6f7a8b9c0d1e2f";
    cfg.device_name = "Switch";
    cfg.name = "客厅的 Switch";
    if (mode() != "pair") {
        cfg.pc_host = "192.168.1.20";
        cfg.pc_name = "DESKTOP-PC";
        cfg.pc_fingerprint = "a1b2c3d4e5f60718293a4b5c6d7e8f90a1b2c3d4e5f60718293a4b5c6d7e8f90";
        cfg.token = "t";
    }
    shown_.name = cfg.name;
    shown_.pc_name = cfg.pc_name;
    shown_.pc_host = cfg.pc_host;
    // LN_LINK=auto|pc|cloud: how the user chose to sync.
    shown_.link_mode = getenv("LN_LINK") ? getenv("LN_LINK") : "auto";
}

Shown App::shown() {
    std::lock_guard<std::mutex> g(lock_);
    return shown_;
}

std::shared_ptr<Bytes> App::icon(uint64_t title) {
    static std::shared_ptr<Bytes> logo = [] {
        std::ifstream in("resources/img/logo.png", std::ios::binary);
        return std::make_shared<Bytes>((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    }();
    return logo->empty() ? nullptr : logo;
}

void App::run(std::function<void()> work, std::function<void()> done) {
    brls::async([this, work, done] {
        work();
        brls::sync([done] {
            if (done) done();
        });
    });
}

void App::publish() {}
void App::make_engine() {}
bool App::use_pc() { return true; }
bool App::use_cloud() { return true; }
void App::read_and_ask() {}
Row* App::row(const std::string&) { return nullptr; }

void App::connect(std::function<void()> done) {
    run(
        [this] {
            std::string m = mode();
            bool away = m == "offline" || m == "unpaired";
            std::lock_guard<std::mutex> g(lock_);
            shown_.rows = away ? std::vector<Row>{} : rows_for(m);
            shown_.several = true;
            shown_.cloud = m == "pc" || m == "direct" ? "WebDAV (dav.jianguoyun.com)" : "";
            shown_.direct = m == "pc" ? DirectState::On : DirectState::Unknown;
            shown_.link = m == "direct" ? Link::Direct : away ? Link::Offline : Link::Pc;
            shown_.unpaired = m == "unpaired";
            shown_.link_error = m == "unpaired" ? text::UNPAIRED() : "can't connect to 192.168.1.20:47716 (Connection timed out)";
            shown_.checking = false;
            for (const auto& r : shown_.rows) shown_.undoable[row_key(r)] = r.remote.status == "synced" && r.user == HUNTER;
        },
        done);
}

void App::refresh(std::function<void()> done) { connect(done); }
void App::recheck(std::function<void()> done) { run([] {}, done); }
void App::set_updates(bool on) {
    run([this, on] {
        std::lock_guard<std::mutex> g(lock_);
        shown_.updates = on;
    }, nullptr);
}

// LN_UPDATE=latest|found|failed: what GitHub says.
Updater& Updater::get() {
    static Updater u;
    return u;
}
void Updater::init(const std::string&, const std::string&) {}
UpdateState Updater::state() {
    std::lock_guard<std::mutex> g(lock_);
    return state_;
}
void Updater::check(std::function<void()> done) {
    std::string u = getenv("LN_UPDATE") ? getenv("LN_UPDATE") : "latest";
    {
        std::lock_guard<std::mutex> g(lock_);
        state_.kind = u == "found" ? UpdateState::Found : u == "failed" ? UpdateState::Failed : UpdateState::Latest;
        state_.version = "0.5.0";
        state_.error = text::update_no_answer("Connection timed out");
    }
    if (done) brls::delay(600, done);
}
void Updater::download(std::function<void(int)> progress, std::function<void(std::string)>) { progress(45); }
void Updater::stop() {}
void Updater::apply() {}

void App::set_link(const std::string& mode, std::function<void()> done) {
    run(
        [this, mode] {
            std::lock_guard<std::mutex> g(lock_);
            shown_.link_mode = mode;
            shown_.link = mode == "cloud" ? Link::Direct : Link::Pc;
        },
        done);
}

void App::backup(const std::string& key, std::function<void(bool, std::string)> done) {
    run([] {}, [done] { done(true, "已备份：电脑会把它传到云端"); });
}

void App::backup_all(std::function<void(int, int)> done) {
    run([] {}, [done] { done(3, 0); });
}

void App::sources(const std::string& key, std::function<void(bool, Sources, std::string)> done) {
    Sources s;
    s.line = "own";
    auto add = [&](const std::string& group, const std::string& label, const std::string& device, const std::string& at, bool head, bool convert) {
        Source x;
        x.id = "01M8RBTJHFZZVV96GXXKEZGE9" + std::to_string(s.items.size());
        x.line = group == "platform" ? "pc" : "own";
        x.group = group;
        x.label = label;
        x.device_name = device;
        x.created_at = at;
        x.head = head;
        x.convert = convert;
        s.items.push_back(x);
    };
    add("this", "", "客厅的 Switch", "2026-12-01T09:30:12Z", false, false);
    add("kept", "取回前保留", "客厅的 Switch", "2026-11-30T21:02:00Z", false, false);
    add("switch", "卧室的 Switch", "卧室的 Switch", "2026-12-01T11:45:00Z", true, false);
    add("platform", "Ryujinx", "DESKTOP-PC", "2026-11-29T20:10:00Z", false, false);
    add("platform", "Steam", "DESKTOP-PC", "2026-11-28T18:00:00Z", false, true);
    add("auto", "", "客厅的 Switch", "2026-11-27T08:00:00Z", false, false);
    add("auto", "", "卧室的 Switch", "2026-11-26T22:30:00Z", false, false);
    run([] {}, [done, s] { done(true, s, ""); });
}

void App::take(const std::string&, Sources, Source, std::function<void(bool, std::string)> done) {
    run([] {}, [done] { done(true, "怪物猎人 XX 已换成卧室的 Switch 的存档"); });
}

void App::undo(const std::string&, std::function<void(bool, std::string)> done) {
    run([] {}, [done] { done(true, "已撤销：原来的存档换回来了"); });
}

void App::discover(std::function<void(std::vector<FoundPc>)> done) {
    run([] {},
        [done] {
            FoundPc pc;
            pc.host = "192.168.1.20";
            pc.port = 47716;
            pc.name = "DESKTOP-PC";
            done({pc});
        });
}

void App::hello(FoundPc pc, std::function<void(Hello)> done) {
    run([] {},
        [done] {
            Hello h;
            h.ok = true;
            h.name = "DESKTOP-PC";
            h.fingerprint = "a1b2c3d4e5f60718293a4b5c6d7e8f90";
            h.pairing = true;
            h.protocol = 4;
            done(h);
        });
}

void App::pair(FoundPc, std::string, std::string, std::function<void(bool, std::string)> done) {
    run([] {}, [done] { done(true, "DESKTOP-PC"); });
}
