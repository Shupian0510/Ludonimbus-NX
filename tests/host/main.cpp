// Plays two Switches against a running PC (the real HTTPS server, see
// crates/core/src/nxlan.rs in the main repo; protocol 3): discovery,
// pinning, pairing; two users on one Switch, each backed up on a line of
// its own; a second Switch whose user has the same nickname taking the
// first one's saves (with a copy of its own kept), backing up beside newer
// progress (the line forks), undoing a taken save; and what the owner sets
// on the PC: renaming a Switch, separating a user, leaving one out.
//
//   host_test <pc address> <pairing code> <work dir>
//
// The environment names how to reach the PC's side: NX_CODE_FILE holds the
// pairing code the PC shows now (a new one after each pairing), and NX_CTL
// is a pipe that takes the owner's settings ("rename <id> <name>",
// "separate <id> <uid>", "unsync <id> <uid>").
#include "config.hpp"
#include "folder_store.hpp"
#include "net.hpp"
#include "protocol.hpp"
#include "sync.hpp"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <thread>

namespace fs = std::filesystem;

static int failures = 0;

static void check(bool ok, const std::string& what) {
    printf("%s %s\n", ok ? "ok  " : "FAIL", what.c_str());
    if (!ok) failures++;
}

static void put(const fs::path& p, const std::string& text) {
    fs::create_directories(p.parent_path());
    std::ofstream(p, std::ios::binary) << text;
}

static std::string get(const fs::path& p) {
    std::ifstream in(p, std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(in)), {});
}

static const uint64_t T = 0x0100770008dd8000ULL;
static const std::string U1 = "0123456789abcdef0123456789abcde1", U2 = "0123456789abcdef0123456789abcde2";
static const std::string V1 = "fedcba9876543210fedcba9876543210";

static Row* row_of(std::vector<Row>& rows, const std::string& user) {
    for (auto& r : rows)
        if (r.game.title == T && r.user == user) return &r;
    return nullptr;
}

static std::string status_of(std::vector<Row>& rows, const std::string& user) {
    Row* r = row_of(rows, user);
    return r ? r->remote.status : "(no row)";
}

/// Read the saves, then ask until the PC has checked everything and
/// uploaded what it holds, as the app does while showing the list.
static bool settle(SyncEngine& eng, std::vector<Row>& rows, std::string& err) {
    if (!eng.refresh(rows, err)) return false;
    for (int i = 0; i < 300 && eng.checking(rows); i++) {
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        if (!eng.recheck(rows, err)) return false;
    }
    return !eng.checking(rows);
}

/// Tell the PC's side what the owner sets in its Switch panel.
static void owner(const std::string& line) {
    const char* ctl = getenv("NX_CTL");
    if (!ctl) return;
    std::ofstream(ctl, std::ios::app) << line << "\n";
    // The PC reads it right away.
    std::this_thread::sleep_for(std::chrono::milliseconds(500));
}

/// The pairing code the PC shows now, once it is another than `used`.
static std::string next_code(const std::string& used) {
    const char* file = getenv("NX_CODE_FILE");
    for (int i = 0; file && i < 50; i++) {
        std::string code = get(file);
        if (!code.empty() && code != used) return code;
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
    return "";
}

/// A Switch: its settings, its users' saves, its sync engine.
struct Switch {
    std::string cfg_path;
    Config cfg;
    fs::path saves;
    std::vector<UserInfo> users;
    std::unique_ptr<SyncEngine> eng;
    std::vector<Row> rows;
};

static void start(Switch& s, Client& c, int& waits) {
    s.eng = std::make_unique<SyncEngine>(
        c, s.cfg, s.cfg_path, "host-test", [&s] { return s.users; },
        [&s](const std::string& uid, bool first) -> std::unique_ptr<SaveStore> { return std::make_unique<FolderStore>((s.saves / uid).string(), first); });
    s.eng->progress = [&](const std::string&) {
        waits++;
        return true;
    };
}

static const Source* source_in(const Sources& list, const std::string& group) {
    for (const auto& s : list.items)
        if (s.group == group) return &s;
    return nullptr;
}

int main(int argc, char** argv) {
    if (argc != 4) {
        fprintf(stderr, "usage: host_test <pc address> <pairing code> <work dir>\n");
        return 2;
    }
    std::string host = argv[1], code = argv[2];
    fs::path work = argv[3];
    std::string err;
    int waits = 0;

    // Discovery and pinning.
    auto found = discover(1500, host);
    check(found.size() == 1 && found[0].port == 47716 && found[0].fingerprint.size() == 64, "discovery answers with port and fingerprint");
    if (found.empty()) return 1;
    HttpResponse wrong = https_request(host, 47716, "GET", "/nx/v1/hello", std::string(64, '0'), "", {});
    check(wrong.status == 0 && !wrong.error.empty(), "a different certificate fingerprint is refused: " + wrong.error);

    // Switch A pairs; it has two users.
    Switch a;
    a.cfg_path = (work / "a.json").string();
    a.cfg = config_load(a.cfg_path);
    a.saves = work / "switch-a";
    a.users = {{U1, "Shupian"}, {U2, "Kid"}};
    put(a.saves / U1 / "0100770008dd8000/nxsave/save.bin", "shupian rank 50");
    put(a.saves / U1 / "0100770008dd8000/nxsave/sub/opts.bin", "options");
    put(a.saves / U1 / "0100770008dd8000/nxdevice/dev.bin", "device data");
    put(a.saves / U2 / "0100770008dd8000/nxsave/save.bin", "kid rank 3");
    Client ca;
    ca.host = host;
    std::string pc_name;
    bool pairing = false;
    bool said_hello = ca.hello(pc_name, pairing);
    check(said_hello && pairing && ca.protocol == PROTOCOL, "hello (pairing in progress, protocol " + std::to_string(ca.protocol) + "), PC " + pc_name);
    check(ca.fingerprint == found[0].fingerprint, "the certificate is the one discovery announced");
    bool wrong_paired = ca.pair("999999x", a.cfg.device_id, "Switch", pc_name);
    check(!wrong_paired, "a wrong code doesn't pair: " + ca.error);
    bool paired = ca.pair(code, a.cfg.device_id, "Switch", pc_name);
    check(paired, "A paired with " + pc_name + " " + ca.error);
    a.cfg.pc_host = host;
    a.cfg.pc_fingerprint = ca.fingerprint;
    a.cfg.token = ca.token;
    config_save(a.cfg, a.cfg_path);
    start(a, ca, waits);

    // Both users' saves: nothing in the cloud yet.
    bool settled = settle(*a.eng, a.rows, err);
    check(settled && status_of(a.rows, U1) == "upload" && status_of(a.rows, U2) == "upload",
          "each user's saves need backing up: " + status_of(a.rows, U1) + " / " + status_of(a.rows, U2) + " " + err);
    check(a.eng->several_users() && a.cfg.users[U1].line == "Switch · Shupian", "both users sync, each on a line of its own: " + a.cfg.users[U1].line);
    check(a.cfg.name == "Switch", "the PC tells the Switch its name: " + a.cfg.name);

    // A: back up. In sync at once, the PC uploads it to the cloud.
    check(a.eng->backup(*row_of(a.rows, U1), err) && row_of(a.rows, U1)->remote.pending, "backed up Shupian's (the PC holds it for the cloud) " + err);
    check(a.eng->backup(*row_of(a.rows, U2), err), "backed up Kid's " + err);
    settle(*a.eng, a.rows, err);
    check(status_of(a.rows, U1) == "synced" && status_of(a.rows, U2) == "synced" && !row_of(a.rows, U1)->remote.pending,
          "both backed up and in the cloud: " + status_of(a.rows, U1));
    bool again = a.eng->backup(*row_of(a.rows, U1), err);
    check(again && row_of(a.rows, U1)->note == "Already backed up", "backing up again does nothing: " + row_of(a.rows, U1)->note);

    // Switch B pairs; its user has the same nickname: the same player.
    Switch b;
    b.cfg_path = (work / "b.json").string();
    b.cfg = config_load(b.cfg_path);
    b.saves = work / "switch-b";
    b.users = {{V1, "shupian"}};
    put(b.saves / V1 / "0100770008dd8000/nxsave/old.bin", "an old save");
    Client cb;
    cb.host = host;
    cb.hello(pc_name, pairing);
    std::string code_b = next_code(code);
    check(cb.pair(code_b, b.cfg.device_id, "Switch", pc_name), "B paired with a new code " + cb.error);
    b.cfg.pc_host = host;
    b.cfg.pc_fingerprint = cb.fingerprint;
    b.cfg.token = cb.token;
    config_save(b.cfg, b.cfg_path);
    start(b, cb, waits);
    owner("rename " + b.cfg.device_id + " Bedroom");
    settle(*b.eng, b.rows, err);
    check(b.cfg.name == "Bedroom", "the name the owner gave B on the PC: " + b.cfg.name);
    Row* rb = row_of(b.rows, V1);
    check(rb && rb->remote.status == "conflict" && rb->remote.from == "switch" && rb->remote.head.device_name == "Switch",
          "B never backed up and has saves; A's are another Switch's: " + status_of(b.rows, V1) + " from " + (rb ? rb->remote.from : ""));

    // B takes A's: its own is kept in the cloud first.
    Sources list;
    check(b.eng->sources(*rb, list, err) && source_in(list, "switch") && !list.forked, "B can take A's newest " + err);
    if (const Source* from_a = source_in(list, "switch")) {
        check(b.eng->take(*rb, list, *from_a, err), "B took A's " + err);
    }
    check(get(b.saves / V1 / "0100770008dd8000/nxsave/save.bin") == "shupian rank 50", "B has A's save");
    check(!fs::exists(b.saves / V1 / "0100770008dd8000/nxsave/old.bin"), "its old file is gone (kept in the cloud)");
    check(get(b.saves / V1 / "0100770008dd8000/nxdevice/dev.bin") == "device data", "the device save came along");
    check(b.eng->can_undo(*rb) && !b.eng->last_replaced.empty(), "it can be undone: " + b.eng->last_replaced);
    settle(*b.eng, b.rows, err);
    check(status_of(b.rows, V1) == "synced", "B is in sync: " + status_of(b.rows, V1));

    // Undo: B's old save is back, and the newest version again.
    rb = row_of(b.rows, V1);
    check(b.eng->undo(*rb, err), "undone " + err);
    check(get(b.saves / V1 / "0100770008dd8000/nxsave/old.bin") == "an old save" && !fs::exists(b.saves / V1 / "0100770008dd8000/nxsave/save.bin"),
          "B's own save is back");
    settle(*b.eng, b.rows, err);
    check(status_of(b.rows, V1) == "synced", "and backed up: " + status_of(b.rows, V1));
    settle(*a.eng, a.rows, err);
    Row* ra = row_of(a.rows, U1);
    check(ra->remote.status == "cloudNewer" && ra->remote.from == "switch" && ra->remote.head.device_name == "Bedroom",
          "A hears of B's newer progress: " + ra->remote.status + " by " + ra->remote.head.device_name);

    // Both play on and back up: the line forks instead of either upload
    // being refused.
    put(a.saves / U1 / "0100770008dd8000/nxsave/save.bin", "shupian rank 51");
    put(b.saves / V1 / "0100770008dd8000/nxsave/old.bin", "an old save, played on");
    settle(*a.eng, a.rows, err);
    check(status_of(a.rows, U1) == "conflict", "A changed and B saved meanwhile: " + status_of(a.rows, U1));
    bool beside = a.eng->backup(*row_of(a.rows, U1), err);
    check(beside && ca.forked, "A backs up anyway, beside B's: " + row_of(a.rows, U1)->note + " " + err);
    settle(*b.eng, b.rows, err);
    check(status_of(b.rows, V1) == "conflict" && row_of(b.rows, V1)->remote.head.device_name == "Switch", "B hears of A's: " + status_of(b.rows, V1));
    check(b.eng->sources(*row_of(b.rows, V1), list, err) && list.forked, "the line has forked " + err);

    // On the PC the owner separates B's user: a line of its own from now on.
    owner("separate " + b.cfg.device_id + " " + V1);
    settle(*b.eng, b.rows, err);
    check(b.cfg.users[V1].separate && status_of(b.rows, V1) == "upload", "separated: nothing on its own line yet: " + status_of(b.rows, V1));
    // And leaves the kid out on A: only Shupian's saves are read and asked for.
    owner("unsync " + a.cfg.device_id + " " + U2);
    settle(*a.eng, a.rows, err);
    check(!row_of(a.rows, U2) && row_of(a.rows, U1) && !a.eng->several_users(), "the kid's saves are left out");
    check(waits > 0, "long steps reported their progress (" + std::to_string(waits) + " updates)");

    printf(failures ? "\n%d FAILED\n" : "\nall passed\n", failures);
    return failures ? 1 : 0;
}
