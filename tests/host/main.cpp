// Plays a Switch against a running PC (the real HTTPS server, see
// crates/core/src/nxlan.rs in the main repo): discovery, pinning, pairing,
// first upload, sync states, an upload refused because the cloud moved on,
// a conflict where the cloud's is taken (with a backup), restoring an older
// version, and a second "Switch" downloading.
//
//   host_test <pc address> <pairing code> <work dir>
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

static Row* row_of(std::vector<Row>& rows, uint64_t title) {
    for (auto& r : rows)
        if (r.game.title == title) return &r;
    return nullptr;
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

int main(int argc, char** argv) {
    if (argc != 4) {
        fprintf(stderr, "usage: host_test <pc address> <pairing code> <work dir>\n");
        return 2;
    }
    std::string host = argv[1], code = argv[2];
    fs::path work = argv[3];
    const uint64_t T = 0x0100770008dd8000ULL;
    fs::path saves = work / "switch-a", saves_b = work / "switch-b";
    put(saves / "0100770008dd8000/nxsave/save.bin", "hunter rank 50");
    put(saves / "0100770008dd8000/nxsave/sub/opts.bin", "options");
    put(saves / "0100770008dd8000/nxdevice/dev.bin", "device data");

    // Discovery and pinning.
    auto found = discover(1500, host);
    check(found.size() == 1 && found[0].port == 47716 && found[0].fingerprint.size() == 64, "discovery answers with port and fingerprint");
    if (found.empty()) return 1;
    HttpResponse wrong = https_request(host, 47716, "GET", "/nx/v1/hello", std::string(64, '0'), "", {});
    check(wrong.status == 0 && !wrong.error.empty(), "a different certificate fingerprint is refused: " + wrong.error);

    // Pairing.
    std::string cfg_path = (work / "a.json").string();
    Config cfg = config_load(cfg_path);
    cfg.user = "0123456789abcdef0123456789abcdef";
    Client c;
    c.host = host;
    std::string pc_name;
    bool pairing = false;
    bool said_hello = c.hello(pc_name, pairing);
    check(said_hello && pairing && c.protocol == PROTOCOL, "hello (pairing in progress, protocol " + std::to_string(c.protocol) + "), PC " + pc_name);
    check(c.fingerprint == found[0].fingerprint, "the certificate is the one discovery announced");
    bool wrong_paired = c.pair("999999x", cfg.device_id, "Switch", pc_name);
    check(!wrong_paired, "a wrong code doesn't pair: " + c.error);
    bool paired = c.pair(code, cfg.device_id, "Switch", pc_name);
    check(paired, "paired with " + pc_name + " " + c.error);
    cfg.pc_host = host;
    cfg.pc_fingerprint = c.fingerprint;
    cfg.token = c.token;
    config_save(cfg, cfg_path);

    // The first answer comes at once, then the PC finishes checking.
    FolderStore store(saves.string());
    SyncEngine eng(c, store, cfg, cfg_path, "host-test");
    int waits = 0;
    eng.progress = [&](const std::string&) {
        waits++;
        return true;
    };
    std::vector<Row> rows;
    std::string err;
    bool refreshed = eng.refresh(rows, err);
    check(refreshed && row_of(rows, T), "the PC answers at once " + err);
    bool settled = settle(eng, rows, err);
    check(settled && row_of(rows, T)->remote.status == "upload", "a new game needs an upload " + err);

    // First upload: in sync at once, the PC uploads it to the cloud.
    {
        bool done = eng.sync(*row_of(rows, T), Choice::Auto, err);
        check(done && row_of(rows, T)->remote.pending, "uploaded (the PC holds it for the cloud) " + err);
    }
    std::string first = cfg.games[std::string("0100770008dd8000@") + cfg.user].last_synced_id;
    settle(eng, rows, err);
    check(row_of(rows, T)->remote.status == "synced" && !row_of(rows, T)->remote.pending, "synced and in the cloud: " + row_of(rows, T)->remote.status);

    // Played on: localNewer → upload.
    put(saves / "0100770008dd8000/nxsave/save.bin", "hunter rank 51");
    settle(eng, rows, err);
    check(row_of(rows, T)->remote.status == "localNewer", "changed here: " + row_of(rows, T)->remote.status);
    {
        bool done = eng.sync(*row_of(rows, T), Choice::Auto, err);
        check(done, "uploaded again " + err);
    }
    std::string second = cfg.games[std::string("0100770008dd8000@") + cfg.user].last_synced_id;

    // Writing on top of an old version is refused: the cloud moved on.
    {
        Files files;
        std::string read_err, id;
        store.read(T, files, read_err);
        bool stale = c.upload(T, files, first, "x", UploadKind::Normal, id);
        check(!stale && c.conflict && c.conflict_head.id == second, "an upload on top of an old version is a conflict " + c.error);
    }

    // A second Switch downloads it.
    fs::create_directories(saves_b / "0100770008dd8000/nxsave");
    put(saves_b / "0100770008dd8000/nxsave/old.bin", "an old save");
    std::string cfg_b_path = (work / "b.json").string();
    Config cfg_b = cfg;
    cfg_b.games.clear();
    FolderStore store_b(saves_b.string());
    SyncEngine eng_b(c, store_b, cfg_b, cfg_b_path, "host-test");
    eng_b.progress = eng.progress;
    std::vector<Row> rows_b;
    settle(eng_b, rows_b, err);
    check(row_of(rows_b, T)->remote.status == "conflict", "never synced here and has saves: conflict (" + row_of(rows_b, T)->remote.status + ")");
    {
        bool done = eng_b.sync(*row_of(rows_b, T), Choice::UseCloud, err);
        check(done, "took the cloud's " + err);
    }
    check(get(saves_b / "0100770008dd8000/nxsave/save.bin") == "hunter rank 51", "the second Switch has the newest save");
    check(!fs::exists(saves_b / "0100770008dd8000/nxsave/old.bin"), "its old file is gone (kept as a backup version)");
    check(get(saves_b / "0100770008dd8000/nxdevice/dev.bin") == "device data", "device save came along");
    std::vector<Snapshot> list;
    std::string head;
    bool listed = c.snapshots(T, list, head);
    check(listed && list.size() == 3, "3 versions (2 uploads + the backup): " + std::to_string(list.size()));
    bool backup = false;
    for (const auto& s : list) backup |= s.trigger == "pre-restore";
    check(backup, "the second Switch's old save is a backup version");

    // Restoring the first version makes it the newest.
    settle(eng, rows, err);
    {
        bool done = eng.restore(*row_of(rows, T), first, err);
        check(done, "restored the first version " + err);
    }
    check(get(saves / "0100770008dd8000/nxsave/save.bin") == "hunter rank 50", "first version's save is back");
    settle(eng, rows, err);
    check(row_of(rows, T)->remote.status == "synced", "and it's the newest version now: " + row_of(rows, T)->remote.status);
    settle(eng_b, rows_b, err);
    check(row_of(rows_b, T)->remote.status == "cloudNewer", "the other Switch sees it as newer: " + row_of(rows_b, T)->remote.status);
    check(waits > 0, "downloads reported their progress (" + std::to_string(waits) + " updates)");

    printf(failures ? "\n%d FAILED\n" : "\nall passed\n", failures);
    return failures ? 1 : 0;
}
