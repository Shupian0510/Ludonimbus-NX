// Ludonimbus for the Switch (Atmosphere homebrew): syncs this Switch's saves
// through Ludonimbus on a PC on the same network (docs/nx-protocol.md in
// the main repository). Text-console interface for now.
#include "core/config.hpp"
#include "core/net.hpp"
#include "core/protocol.hpp"
#include "core/sync.hpp"
#include "switch_store.hpp"

#include <cctype>
#include <cstdio>
#include <string>
#include <switch.h>
#include <vector>

namespace {

const char* CONFIG_PATH = "sdmc:/switch/ludonimbus/config.json";
const char* VERSION = "0.1.0";
const int VISIBLE = 30;

PadState pad;

const char* RESET = "\x1b[0m";
const char* GREEN = "\x1b[32m";
const char* YELLOW = "\x1b[33m";
const char* RED = "\x1b[31m";
const char* CYAN = "\x1b[36m";
const char* DIM = "\x1b[37m";
const char* INVERT = "\x1b[7m";

void clear() {
    printf("\x1b[2J\x1b[1;1H");
}

void flush() {
    consoleUpdate(nullptr);
}

/// Wait for one of `mask` (any button when 0). Returns the buttons pressed.
u64 wait_keys(u64 mask = 0) {
    while (appletMainLoop()) {
        padUpdate(&pad);
        u64 k = padGetButtonsDown(&pad);
        if (k && (!mask || (k & mask))) return k;
        consoleUpdate(nullptr);
    }
    return HidNpadButton_Plus;
}

/// Wait for a button for up to `ms`; 0 when none was pressed.
u64 wait_keys_for(u64 ms) {
    u64 until = armGetSystemTick() + armNsToTicks(ms * 1000000ULL);
    while (appletMainLoop()) {
        padUpdate(&pad);
        u64 k = padGetButtonsDown(&pad);
        if (k) return k;
        if (armGetSystemTick() >= until) return 0;
        consoleUpdate(nullptr);
    }
    return HidNpadButton_Plus;
}

/// Shows what a long step is doing; B stops waiting.
bool show_progress(const std::string& what) {
    clear();
    printf("\n  %s...\n\n  %sB stop waiting (the PC carries on)%s\n", what.c_str(), DIM, RESET);
    flush();
    padUpdate(&pad);
    return !(padGetButtons(&pad) & HidNpadButton_B);
}

void working(const std::string& what) {
    clear();
    printf("\n  %s...\n", what.c_str());
    flush();
}

void message(const std::string& title, const std::string& text) {
    clear();
    printf("\n  %s\n\n  %s\n\n  %sPress A to continue.%s\n", title.c_str(), text.c_str(), DIM, RESET);
    flush();
    wait_keys(HidNpadButton_A | HidNpadButton_B);
}

/// Pick one of `items`; -1 when cancelled with B.
int choose(const std::string& title, const std::vector<std::string>& items, const std::string& hint) {
    int sel = 0;
    for (;;) {
        clear();
        printf("\n  %s\n\n", title.c_str());
        for (size_t i = 0; i < items.size(); i++) {
            printf("  %s %s %s\n", (int)i == sel ? INVERT : "", items[i].c_str(), RESET);
        }
        printf("\n  %s%s%s\n\n  %sA select   B back%s\n", DIM, hint.c_str(), RESET, DIM, RESET);
        flush();
        u64 k = wait_keys();
        if (k & (HidNpadButton_AnyUp)) sel = sel > 0 ? sel - 1 : (int)items.size() - 1;
        if (k & (HidNpadButton_AnyDown)) sel = (sel + 1) % (int)items.size();
        if (k & HidNpadButton_A) return sel;
        if (k & (HidNpadButton_B | HidNpadButton_Plus)) return -1;
    }
}

/// The system keyboard; false when cancelled.
bool keyboard(const char* guide, bool numbers, int max_len, std::string& out) {
    SwkbdConfig kbd;
    char buf[64] = {0};
    if (R_FAILED(swkbdCreate(&kbd, 0))) return false;
    swkbdConfigMakePresetDefault(&kbd);
    swkbdConfigSetGuideText(&kbd, guide);
    swkbdConfigSetStringLenMax(&kbd, max_len);
    if (numbers) {
        swkbdConfigSetType(&kbd, SwkbdType_NumPad);
        swkbdConfigSetLeftOptionalSymbolKey(&kbd, ".");
    }
    Result rc = swkbdShow(&kbd, buf, sizeof buf);
    swkbdClose(&kbd);
    if (R_FAILED(rc) || !buf[0]) return false;
    out = buf;
    return true;
}

std::string short_fingerprint(const std::string& fp) {
    std::string out;
    for (size_t i = 0; i < 16 && i < fp.size(); i++) {
        if (i && i % 4 == 0) out += ' ';
        out += fp[i];
    }
    return out;
}

/// `2026-11-24T21:30:12.5Z` → `2026-11-24 21:30 UTC`.
std::string when(const std::string& iso) {
    if (iso.size() < 16) return iso;
    std::string s = iso.substr(0, 16);
    s[10] = ' ';
    return s + " UTC";
}

bool pick_user(Config& cfg) {
    auto users = switch_users();
    if (users.empty()) {
        message("No users", "This Switch has no user accounts.");
        return false;
    }
    std::vector<std::string> names;
    for (const auto& u : users) names.push_back(u.name.empty() ? uid_hex(u.uid) : u.name);
    int i = choose("Whose saves should Ludonimbus sync?", names, "Device saves of every game are synced too.");
    if (i < 0) return false;
    cfg.user = uid_hex(users[i].uid);
    config_save(cfg, CONFIG_PATH);
    return true;
}

bool pair(Config& cfg) {
    working("Looking for Ludonimbus on your network");
    auto pcs = discover(2500);
    std::vector<std::string> items;
    for (const auto& p : pcs) items.push_back(p.name + "  (" + p.host + ")");
    items.push_back("Enter the PC's address...");
    int i = choose("Pair with a PC", items,
                   "On the PC: Ludonimbus > Settings > Switch > turn on, then 'Pair a new Switch'.");
    if (i < 0) return false;
    FoundPc pc;
    if (i == (int)pcs.size()) {
        if (!keyboard("The address Ludonimbus shows on the PC, e.g. 192.168.1.20", true, 15, pc.host)) return false;
        pc.port = 47716;
    } else {
        pc = pcs[i];
    }
    Client c;
    c.host = pc.host;
    c.port = pc.port;
    std::string name;
    bool pairing = false;
    working("Connecting to " + pc.host);
    if (!c.hello(name, pairing)) {
        message("Can't reach the PC", c.error);
        return false;
    }
    if (c.protocol != PROTOCOL) {
        message("Versions don't match",
                c.protocol < PROTOCOL ? "Ludonimbus on the PC is too old for this app: update it." : "This app is too old for Ludonimbus on the PC: update it.");
        return false;
    }
    if (!pc.fingerprint.empty() && pc.fingerprint != c.fingerprint) {
        message("Certificate mismatch", "The PC answered with another certificate than it announced. Not paired.");
        return false;
    }
    clear();
    printf("\n  PC: %s (%s)\n\n  Certificate: %s%s%s\n\n", name.c_str(), pc.host.c_str(), CYAN, short_fingerprint(c.fingerprint).c_str(), RESET);
    printf("  Check that these 16 characters match the certificate fingerprint\n  Ludonimbus shows on the PC (Settings > Switch).\n\n");
    if (!pairing) printf("  %sThe PC isn't pairing: press 'Pair a new Switch' there first.%s\n\n", YELLOW, RESET);
    printf("  %sA they match, enter the pairing code   B cancel%s\n", DIM, RESET);
    flush();
    if (!(wait_keys(HidNpadButton_A | HidNpadButton_B) & HidNpadButton_A)) return false;
    std::string code;
    if (!keyboard("The 6-digit pairing code shown on the PC", true, 6, code)) return false;
    working("Pairing");
    if (!c.pair(code, cfg.device_id, cfg.device_name, name)) {
        message("Not paired", c.error);
        return false;
    }
    cfg.pc_host = pc.host;
    cfg.pc_port = pc.port;
    cfg.pc_name = name;
    cfg.pc_fingerprint = c.fingerprint;
    cfg.token = c.token;
    config_save(cfg, CONFIG_PATH);
    message("Paired", "This Switch now syncs through " + name + ".");
    return true;
}

/// The game's name as the console font can show it (it has no CJK).
std::string shown(const Row& r) {
    if (!r.game.display.empty()) return r.game.display;
    std::string a = ascii_only(r.game.name);
    int letters = 0;
    for (char c : a) letters += isalnum((unsigned char)c) ? 1 : 0;
    return letters >= 3 ? a : title_hex(r.game.title);
}

const char* status_text(const Row& r, const char** color) {
    const std::string& s = r.remote.status;
    if (!r.readable) return *color = RED, "can't read";
    if (s == "synced" && r.remote.pending) return *color = CYAN, "uploading...";
    if (s == "synced") return *color = GREEN, "synced";
    if (s == "checking") return *color = DIM, "checking...";
    if (s == "unknown") return *color = RED, "can't check";
    if (s == "localNewer") return *color = YELLOW, "newer here";
    if (s == "cloudNewer") return *color = YELLOW, "newer in cloud";
    if (s == "conflict") return *color = RED, "both changed";
    if (s == "upload") return *color = CYAN, "not in cloud yet";
    return *color = RED, r.note.empty() ? "?" : "error";
}

/// Sync one game; on a conflict (also one found while uploading) ask which
/// to keep. False when cancelled.
bool sync_row(SyncEngine& eng, Row& r) {
    for (int round = 0; round < 2; round++) {
        Choice choice = Choice::Auto;
        if (r.remote.status == "conflict") {
            clear();
            printf("\n  %s\n\n  Both this Switch and the cloud have new saves of this game.\n", shown(r).c_str());
            printf("  Cloud: %s, %s\n\n", ascii_only(r.remote.head.device_name).c_str(), when(r.remote.head.created_at).c_str());
            printf("  A use the cloud's  (this Switch's saves are kept as a backup version)\n");
            printf("  X keep this Switch's  (the cloud's stays in the version history)\n");
            printf("  B cancel\n");
            flush();
            u64 k = wait_keys(HidNpadButton_A | HidNpadButton_X | HidNpadButton_B);
            if (k & HidNpadButton_B) return false;
            choice = (k & HidNpadButton_A) ? Choice::UseCloud : Choice::UseDevice;
        }
        working("Syncing " + shown(r));
        std::string err;
        if (eng.sync(r, choice, err)) return true;
        r.note = err;
        // The cloud moved on since the list was loaded: ask now.
        if (!(choice == Choice::Auto && r.remote.status == "conflict")) return true;
    }
    return true;
}

void versions(Client& c, SyncEngine& eng, Row& r) {
    working("Getting the versions of " + shown(r));
    std::vector<Snapshot> list;
    std::string head;
    if (!c.snapshots(r.game.title, list, head)) {
        message("Can't get the versions", c.error);
        return;
    }
    if (list.empty()) {
        message(shown(r), "The cloud has no versions of this game yet.");
        return;
    }
    std::vector<std::string> items;
    for (const auto& s : list) {
        char line[160];
        snprintf(line, sizeof line, "%s  %-16.16s %3d files%s%s", when(s.created_at).c_str(), ascii_only(s.device_name).c_str(), s.file_count,
                 s.id == head ? "  (newest)" : "", s.trigger == "pre-restore" || s.trigger == "conflict-keep" ? "  (backup)" : "");
        items.push_back(line);
    }
    int i = choose(shown(r) + ": versions", items, "Restoring keeps this Switch's current saves in the cloud first.");
    if (i < 0) return;
    clear();
    printf("\n  Restore the version of %s saved by %s?\n\n  %sA restore   B cancel%s\n", when(list[i].created_at).c_str(), ascii_only(list[i].device_name).c_str(), DIM, RESET);
    flush();
    if (!(wait_keys(HidNpadButton_A | HidNpadButton_B) & HidNpadButton_A)) return;
    working("Restoring");
    std::string err;
    if (!eng.restore(r, list[i].id, err)) message("Not restored", err);
}

void refresh(SyncEngine& eng, std::vector<Row>& rows, std::string& status) {
    working("Reading saves and asking the PC");
    std::string err;
    status = eng.refresh(rows, err) ? "" : err;
}

}  // namespace

int main(int argc, char** argv) {
    consoleInit(nullptr);
    padConfigureInput(1, HidNpadStyleSet_NpadStandard);
    padInitializeDefault(&pad);
    socketInitializeDefault();
    if (R_FAILED(accountInitialize(AccountServiceType_Administrator))) accountInitialize(AccountServiceType_Application);
    nsInitialize();
    bool applet = appletGetAppletType() != AppletType_Application;

    Config cfg = config_load(CONFIG_PATH);
    AccountUid uid;
    bool ok = (parse_uid(cfg.user, uid) || (pick_user(cfg) && parse_uid(cfg.user, uid))) && (cfg.paired() || pair(cfg));

    if (ok) {
        Client client;
        client.host = cfg.pc_host;
        client.port = cfg.pc_port;
        client.fingerprint = cfg.pc_fingerprint;
        client.token = cfg.token;
        SwitchStore store(uid);
        SyncEngine eng(client, store, cfg, CONFIG_PATH, VERSION);
        eng.progress = show_progress;
        std::vector<Row> rows;
        std::string status;
        refresh(eng, rows, status);
        int sel = 0, top = 0;
        while (appletMainLoop()) {
            clear();
            printf("\n  %sLudonimbus %s%s   PC: %s (%s)\n", CYAN, VERSION, RESET, ascii_only(cfg.pc_name).c_str(), cfg.pc_host.c_str());
            printf("  -------------------------------------------------------------------------\n");
            if (rows.empty()) printf("\n  No saves found for this user.\n");
            if (sel >= (int)rows.size()) sel = rows.empty() ? 0 : (int)rows.size() - 1;
            if (sel < top) top = sel;
            if (sel >= top + VISIBLE) top = sel - VISIBLE + 1;
            for (int i = top; i < (int)rows.size() && i < top + VISIBLE; i++) {
                const char* color;
                const char* st = status_text(rows[i], &color);
                printf("  %s %-52.52s %s%-16s%s %s\n", i == sel ? INVERT : "", shown(rows[i]).c_str(), color, st, RESET, i == sel ? "" : "");
            }
            printf("  -------------------------------------------------------------------------\n");
            if (!rows.empty() && !rows[sel].note.empty()) printf("  %s\n", rows[sel].note.substr(0, 76).c_str());
            if (!status.empty()) printf("  %s%s%s\n", RED, status.substr(0, 76).c_str(), RESET);
            if (!eng.pc_error().empty()) printf("  %sThe PC can't reach the cloud: %s%s\n", RED, eng.pc_error().substr(0, 48).c_str(), RESET);
            else if (eng.checking(rows)) printf("  %sThe PC is checking with the cloud / uploading...%s\n", DIM, RESET);
            printf("  %sA sync  Y sync all  X versions  R refresh  - settings  + exit%s\n", DIM, RESET);
            if (applet) printf("  %sAlbum mode: memory is limited. For big saves, open Ludonimbus by holding R\n  while starting a game.%s\n", DIM, RESET);
            flush();

            // While the PC is still checking or uploading, ask again every
            // two seconds (without reading the saves again).
            u64 k = eng.checking(rows) ? wait_keys_for(2000) : wait_keys();
            if (!k) {
                std::string err;
                if (!eng.recheck(rows, err)) status = err;
                continue;
            }
            if (k & HidNpadButton_Plus) break;
            if (k & HidNpadButton_AnyUp && sel > 0) sel--;
            if (k & HidNpadButton_AnyDown && sel + 1 < (int)rows.size()) sel++;
            if (k & HidNpadButton_R) refresh(eng, rows, status);
            if (k & HidNpadButton_A && !rows.empty()) sync_row(eng, rows[sel]);
            if (k & HidNpadButton_X && !rows.empty()) versions(client, eng, rows[sel]);
            if (k & HidNpadButton_Y) {
                int done = 0, skipped = 0;
                for (auto& r : rows) {
                    const std::string& st = r.remote.status;
                    if (st != "upload" && st != "localNewer" && st != "cloudNewer") {
                        skipped += st == "conflict";
                        continue;
                    }
                    working("Syncing " + shown(r));
                    std::string err;
                    if (eng.sync(r, Choice::Auto, err)) done++;
                    else r.note = err;
                }
                status = std::to_string(done) + " synced" + (skipped ? ", " + std::to_string(skipped) + " with both sides changed (choose one by one)" : "");
            }
            if (k & HidNpadButton_Minus) {
                int i = choose("Settings", {"Pair with another PC", "Change user", "Back"}, "Device id: " + cfg.device_id);
                if (i == 0 && pair(cfg)) {
                    client.host = cfg.pc_host;
                    client.port = cfg.pc_port;
                    client.fingerprint = cfg.pc_fingerprint;
                    client.token = cfg.token;
                    refresh(eng, rows, status);
                }
                if (i == 1 && pick_user(cfg) && parse_uid(cfg.user, uid)) {
                    store = SwitchStore(uid);
                    refresh(eng, rows, status);
                }
            }
        }
    }

    nsExit();
    accountExit();
    socketExit();
    consoleExit(nullptr);
    return 0;
}
