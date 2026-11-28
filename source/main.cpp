// Ludonimbus for the Switch (Atmosphere homebrew): backs up this Switch's
// saves through Ludonimbus on a PC on the same network, and takes saves back
// from the cloud when the user picks one (docs/nx-protocol.md in the main
// repository). Text-console interface for now; every text is in
// core/strings.hpp.
#include "core/config.hpp"
#include "core/net.hpp"
#include "core/protocol.hpp"
#include "core/strings.hpp"
#include "core/sync.hpp"
#include "switch_store.hpp"

#include <cctype>
#include <cstdio>
#include <memory>
#include <string>
#include <switch.h>
#include <vector>

namespace {

const char* CONFIG_PATH = "sdmc:/switch/ludonimbus/config.json";
const char* VERSION = "0.2.0";
const int VISIBLE = 28;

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
    printf("\n  %s...\n\n  %s%s%s\n", what.c_str(), DIM, text::STOP_WAITING, RESET);
    flush();
    padUpdate(&pad);
    return !(padGetButtons(&pad) & HidNpadButton_B);
}

void working(const std::string& what) {
    clear();
    printf("\n  %s...\n", what.c_str());
    flush();
}

void message(const std::string& title, const std::string& body) {
    clear();
    printf("\n  %s\n\n  %s\n\n  %s%s%s\n", title.c_str(), body.c_str(), DIM, text::PRESS_A, RESET);
    flush();
    wait_keys(HidNpadButton_A | HidNpadButton_B);
}

/// Pick one of `items`; -1 when cancelled with B.
int choose(const std::string& title, const std::vector<std::string>& items, const std::string& hint) {
    int sel = 0, top = 0;
    for (;;) {
        clear();
        printf("\n  %s\n\n", title.c_str());
        if (sel < top) top = sel;
        if (sel >= top + VISIBLE) top = sel - VISIBLE + 1;
        for (int i = top; i < (int)items.size() && i < top + VISIBLE; i++) {
            printf("  %s %s %s\n", i == sel ? INVERT : "", items[i].c_str(), RESET);
        }
        printf("\n  %s%s%s\n\n  %s%s%s\n", DIM, hint.c_str(), RESET, DIM, text::SELECT_KEYS, RESET);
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

/// A name as the console font can show it (it has no CJK), or `fallback`.
std::string ascii_or(const std::string& s, const std::string& fallback) {
    std::string a = ascii_only(s);
    return a.empty() ? fallback : a;
}

bool pair(Config& cfg) {
    working(text::LOOKING);
    auto pcs = discover(2500);
    std::vector<std::string> items;
    for (const auto& p : pcs) items.push_back(ascii_or(p.name, "PC") + "  (" + p.host + ")");
    items.push_back(text::ENTER_ADDRESS);
    int i = choose(text::PAIR_TITLE, items, text::PAIR_HINT);
    if (i < 0) return false;
    FoundPc pc;
    if (i == (int)pcs.size()) {
        if (!keyboard(text::ADDRESS_GUIDE, true, 15, pc.host)) return false;
        pc.port = 47716;
    } else {
        pc = pcs[i];
    }
    Client c;
    c.host = pc.host;
    c.port = pc.port;
    std::string name;
    bool pairing = false;
    working(text::connecting(pc.host));
    if (!c.hello(name, pairing)) {
        message(text::CANT_REACH, c.error);
        return false;
    }
    if (c.protocol != PROTOCOL) {
        message(text::VERSIONS_DIFFER, c.protocol < PROTOCOL ? text::PC_TOO_OLD : text::APP_TOO_OLD);
        return false;
    }
    if (!pc.fingerprint.empty() && pc.fingerprint != c.fingerprint) {
        message(text::CERT_MISMATCH, text::CERT_MISMATCH_TEXT);
        return false;
    }
    clear();
    printf("\n  PC: %s (%s)\n\n  Certificate: %s%s%s\n\n", ascii_or(name, "PC").c_str(), pc.host.c_str(), CYAN, short_fingerprint(c.fingerprint).c_str(), RESET);
    printf("  %s\n\n", text::CHECK_FINGERPRINT);
    if (!pairing) printf("  %s%s%s\n\n", YELLOW, text::NOT_PAIRING, RESET);
    printf("  %s%s%s\n", DIM, text::PAIR_KEYS, RESET);
    flush();
    if (!(wait_keys(HidNpadButton_A | HidNpadButton_B) & HidNpadButton_A)) return false;
    std::string code;
    if (!keyboard(text::CODE_GUIDE, true, 6, code)) return false;
    working(text::PAIRING);
    if (!c.pair(code, cfg.device_id, cfg.device_name, name)) {
        message(text::NOT_PAIRED, c.error);
        return false;
    }
    cfg.pc_host = pc.host;
    cfg.pc_port = pc.port;
    cfg.pc_name = name;
    cfg.pc_fingerprint = c.fingerprint;
    cfg.token = c.token;
    config_save(cfg, CONFIG_PATH);
    message(text::PAIRED, text::paired_with(ascii_or(name, "the PC")));
    return true;
}

/// The game's name as the console font can show it.
std::string shown(const Row& r) {
    if (!r.game.display.empty()) return r.game.display;
    std::string a = ascii_only(r.game.name);
    int letters = 0;
    for (char c : a) letters += isalnum((unsigned char)c) ? 1 : 0;
    return letters >= 3 ? a : title_hex(r.game.title);
}

/// What another version is, for the user: `Ryujinx on DESKTOP`.
std::string newer_what(const Newer& n) {
    std::string dev = ascii_only(n.device_name);
    return ascii_or(n.label, "PC") + (dev.empty() ? "" : " on " + dev);
}

/// The status in the list.
std::string status_text(const Row& r, const char** color) {
    const GameStatus& g = r.remote;
    const std::string& s = g.status;
    if (!r.readable) return *color = RED, text::CANT_READ;
    if (s == "checking") return *color = DIM, text::CHECKING;
    if (s == "unknown") return *color = RED, text::CANT_CHECK;
    if (s == "upload") return *color = CYAN, text::NOT_BACKED_UP;
    if (s == "localNewer") return *color = YELLOW, text::SWITCH_NEWER;
    if (s == "conflict") return *color = RED, text::BOTH_CHANGED;
    if (s == "cloudNewer" && g.from == "switch") return *color = YELLOW, text::newer_on(ascii_or(g.head.device_name, "Switch"));
    if (s == "cloudNewer") return *color = YELLOW, text::CLOUD_NEWER;
    if (s == "synced" && g.pending) return *color = CYAN, text::UPLOADING;
    if (s == "synced" && g.has_newer) return *color = YELLOW, text::newer_on(ascii_or(g.newer.label, "PC"));
    if (s == "synced") return *color = GREEN, text::BACKED_UP;
    return *color = RED, r.note.empty() ? "?" : text::STATUS_ERROR;
}

/// The line under the list for the selected game: what happened last, or
/// what its status means.
std::string status_long(const Row& r) {
    if (!r.note.empty()) return r.note;
    const GameStatus& g = r.remote;
    if (g.status == "cloudNewer" && g.from == "switch") return text::other_switch_newer(ascii_or(g.head.device_name, "Switch"));
    if (g.status == "cloudNewer") return text::CLOUD_NEWER_LONG;
    if (g.status == "conflict") return text::BOTH_CHANGED_LONG;
    if (g.status == "synced" && g.has_newer) return text::pc_newer(newer_what(g.newer));
    return "";
}

/// One save to take, as a line of the menu.
std::string source_line(const Source& s, const std::string& what) {
    char line[200];
    snprintf(line, sizeof line, "%-30.30s %s %3d files%s%s", what.c_str(), when(s.created_at).c_str(), s.file_count, s.head ? "  " : "",
             s.head ? text::NEWEST : "");
    std::string out = line;
    if (s.convert) out += std::string("  [") + text::NEEDS_CONVERSION + "]";
    return out;
}

/// X: pick a save of this game from the cloud, confirm, write it.
void take(SyncEngine& eng, Row& r) {
    working(text::take_title(shown(r)));
    Sources list;
    std::string err;
    if (!eng.sources(r, list, err)) {
        message(text::NOT_TAKEN, err);
        return;
    }
    // This Switch's newest, the kept ones, other Switches', other versions';
    // the automatic ones folded into one entry.
    std::vector<std::string> items;
    std::vector<int> index;  // item of each entry; -1 the folded ones
    std::vector<int> older;
    for (const char* group : {"this", "kept", "switch", "platform"}) {
        for (size_t i = 0; i < list.items.size(); i++) {
            const Source& s = list.items[i];
            if (s.group != group) continue;
            std::string label = ascii_or(s.label, ascii_or(s.device_name, "?"));
            std::string what = s.group == std::string("this")     ? text::GROUP_THIS
                               : s.group == std::string("kept")   ? std::string(text::GROUP_KEPT) + ": " + label
                               : s.group == std::string("switch") ? std::string(text::GROUP_SWITCH) + ": " + label
                                                                  : label + " (" + ascii_or(s.device_name, "PC") + ")";
            items.push_back(source_line(s, what));
            index.push_back((int)i);
        }
    }
    for (size_t i = 0; i < list.items.size(); i++)
        if (list.items[i].group == "auto") older.push_back((int)i);
    if (!older.empty()) {
        items.push_back(text::group_auto(older.size()));
        index.push_back(-1);
    }
    if (items.empty()) {
        message(shown(r), text::NO_SAVES);
        return;
    }
    int pick = choose(text::take_title(shown(r)), items, text::TAKE_HINT);
    if (pick < 0) return;
    int item = index[pick];
    if (item < 0) {
        std::vector<std::string> rest;
        for (int i : older) rest.push_back(source_line(list.items[i], ascii_or(list.items[i].device_name, "?")));
        int j = choose(text::take_title(shown(r)), rest, text::TAKE_HINT);
        if (j < 0) return;
        item = older[j];
    }
    const Source& s = list.items[item];
    std::string label = ascii_or(s.label, ascii_or(s.device_name, "?"));
    clear();
    printf("\n  %s\n\n  %s, %s\n\n", shown(r).c_str(), label.c_str(), when(s.created_at).c_str());
    printf("  %s\n", text::CONFIRM_OVERWRITE);
    if (s.convert) printf("  %s\n", text::converted_by_rule(label).c_str());
    printf("\n  %s%s%s\n", DIM, text::CONFIRM_KEYS, RESET);
    flush();
    if (!(wait_keys(HidNpadButton_A | HidNpadButton_B) & HidNpadButton_A)) return;
    working(text::KEEPING);
    if (!eng.take(r, list, s, err)) {
        r.note = err;
        message(text::NOT_TAKEN, err);
    }
}

void refresh(SyncEngine& eng, std::vector<Row>& rows, std::string& status) {
    working(text::READING);
    std::string err;
    status = eng.refresh(rows, err) ? "" : err;
}

std::vector<UserInfo> users() {
    std::vector<UserInfo> out;
    for (const auto& u : switch_users()) out.push_back(UserInfo{uid_hex(u.uid), u.name});
    return out;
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
    if (cfg.paired() || pair(cfg)) {
        Client client;
        client.host = cfg.pc_host;
        client.port = cfg.pc_port;
        client.fingerprint = cfg.pc_fingerprint;
        client.token = cfg.token;
        SyncEngine eng(client, cfg, CONFIG_PATH, VERSION, users, [](const std::string& uid, bool first) -> std::unique_ptr<SaveStore> {
            AccountUid u{};
            parse_uid(uid, u);
            return std::make_unique<SwitchStore>(u, first);
        });
        eng.progress = show_progress;
        std::vector<Row> rows;
        std::string status;
        refresh(eng, rows, status);
        int sel = 0, top = 0;
        while (appletMainLoop()) {
            clear();
            std::string me = ascii_or(cfg.name.empty() ? cfg.device_name : cfg.name, "Switch");
            printf("\n  %sLudonimbus %s%s   %s   PC: %s (%s)\n", CYAN, VERSION, RESET, me.c_str(), ascii_or(cfg.pc_name, "PC").c_str(), cfg.pc_host.c_str());
            Row* replaced = nullptr;
            for (auto& r : rows)
                if (r.game.title == eng.last_title && r.user == eng.last_user) replaced = &r;
            if (!eng.last_replaced.empty() && replaced && eng.can_undo(*replaced)) {
                printf("  %s%s   %s%s\n", YELLOW, eng.last_replaced.substr(0, 60).c_str(), text::KEY_UNDO, RESET);
            }
            printf("  -------------------------------------------------------------------------\n");
            if (rows.empty()) printf("\n  %s\n", text::NO_SAVES_HERE);
            if (sel >= (int)rows.size()) sel = rows.empty() ? 0 : (int)rows.size() - 1;
            if (sel < top) top = sel;
            if (sel >= top + VISIBLE) top = sel - VISIBLE + 1;
            bool several = eng.several_users();
            for (int i = top; i < (int)rows.size() && i < top + VISIBLE; i++) {
                const char* color;
                std::string st = status_text(rows[i], &color);
                std::string name = shown(rows[i]);
                if (several) name = "[" + ascii_or(rows[i].nickname, "?").substr(0, 10) + "] " + name;
                printf("  %s %-50.50s %s%-20.20s%s\n", i == sel ? INVERT : "", name.c_str(), color, st.c_str(), RESET);
            }
            printf("  -------------------------------------------------------------------------\n");
            if (!rows.empty()) {
                std::string line = status_long(rows[sel]);
                if (!line.empty()) printf("  %s\n", line.substr(0, 76).c_str());
            }
            if (!status.empty()) printf("  %s%s%s\n", RED, status.substr(0, 76).c_str(), RESET);
            if (!eng.pc_error().empty()) printf("  %s%s%s%s\n", RED, text::PC_CANT_REACH, eng.pc_error().substr(0, 44).c_str(), RESET);
            else if (eng.checking(rows)) printf("  %s%s%s\n", DIM, text::PC_CHECKING, RESET);
            bool undo_here = !rows.empty() && eng.can_undo(rows[sel]);
            printf("  %s%s%s%s\n", DIM, text::KEYS, undo_here ? (std::string("  ") + text::KEY_UNDO).c_str() : "", RESET);
            if (applet) printf("  %s%s%s\n", DIM, text::ALBUM, RESET);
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
            if (k & HidNpadButton_A && !rows.empty()) {
                working(text::backing_up(shown(rows[sel])));
                std::string err;
                if (!eng.backup(rows[sel], err)) rows[sel].note = err;
            }
            if (k & HidNpadButton_X && !rows.empty()) take(eng, rows[sel]);
            if (k & HidNpadButton_L && !rows.empty() && eng.can_undo(rows[sel])) {
                working(text::UNDOING);
                std::string err;
                if (!eng.undo(rows[sel], err)) rows[sel].note = err;
            }
            if (k & HidNpadButton_Y) {
                int done = 0, failed = 0;
                for (auto& r : rows) {
                    const std::string& st = r.remote.status;
                    if (!r.readable || !(st == "upload" || st == "localNewer" || st == "conflict")) continue;
                    working(text::backing_up(shown(r)));
                    std::string err;
                    if (eng.backup(r, err)) {
                        done++;
                    } else {
                        r.note = err;
                        failed++;
                    }
                }
                status = text::backed_up_all(done, failed);
            }
            if (k & HidNpadButton_Minus) {
                int i = choose(text::SETTINGS, {text::PAIR_ANOTHER, text::BACK}, text::settings_hint(cfg.device_id));
                if (i == 0 && pair(cfg)) {
                    client.host = cfg.pc_host;
                    client.port = cfg.pc_port;
                    client.fingerprint = cfg.pc_fingerprint;
                    client.token = cfg.token;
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
