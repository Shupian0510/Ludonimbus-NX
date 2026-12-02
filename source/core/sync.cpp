#include "sync.hpp"

#include "strings.hpp"

#include <chrono>
#include <map>
#include <set>
#include <thread>

namespace {

/// Give up waiting for a download after this long.
const int DOWNLOAD_WAIT_SECONDS = 15 * 60;

}  // namespace

bool SyncEngine::synced(const std::string& uid) const {
    auto it = cfg_.users.find(uid);
    // The PC decides which users sync: straight to the cloud, only the ones
    // it told about.
    if (it == cfg_.users.end()) return !client_->direct();
    return it->second.sync;
}

SaveStore& SyncEngine::store(const std::string& uid, bool first) {
    std::string key = uid + (first ? "+" : "");
    auto it = stores_.find(key);
    if (it == stores_.end()) it = stores_.emplace(key, store_for_(uid, first)).first;
    return *it->second;
}

SaveStore& SyncEngine::store_of(const Row& row) {
    for (const auto& u : users_) {
        if (!synced(u.uid)) continue;
        return store(row.user, u.uid == row.user);
    }
    return store(row.user, false);
}

GameRecord& SyncEngine::record(const Row& row) {
    return cfg_.games[title_hex(row.game.title) + "@" + row.user];
}

void SyncEngine::synced_to(GameRecord& rec, const std::string& id) {
    rec.inbox_parent = is_inbox_id(id) ? rec.last_synced_id : "";
    rec.last_synced_id = id;
}

bool SyncEngine::several_users() const {
    int n = 0;
    for (const auto& u : users_) n += synced(u.uid) ? 1 : 0;
    return n > 1;
}

void SyncEngine::read_rows(std::vector<Row>& rows) {
    rows.clear();
    bool first = true;
    for (const auto& u : users_) {
        if (!synced(u.uid)) continue;
        SaveStore& s = store(u.uid, first);
        first = false;
        for (const auto& g : s.games()) {
            Row r;
            r.game = g;
            r.user = u.uid;
            r.nickname = u.nickname;
            Files files;
            std::string read_err;
            if (!s.read(g.title, files, read_err)) {
                r.readable = false;
                r.note = read_err;
            } else {
                GameRecord& rec = record(r);
                r.changed = rec.fingerprint.empty() || save_fingerprint(files) != rec.fingerprint;
            }
            rows.push_back(r);
        }
    }
}

bool SyncEngine::refresh(std::vector<Row>& rows, std::string& err) {
    users_ = users_of_();
    auto wanted = [&] {
        std::set<std::string> out;
        for (const auto& u : users_)
            if (synced(u.uid)) out.insert(u.uid);
        return out;
    };
    std::set<std::string> before = wanted();
    read_rows(rows);
    if (!ask(rows, err)) return false;
    // The owner changed on the PC which users sync: read those.
    if (wanted() != before) {
        read_rows(rows);
        return ask(rows, err);
    }
    return true;
}

bool SyncEngine::recheck(std::vector<Row>& rows, std::string& err) {
    return ask(rows, err);
}

void SyncEngine::resolve_inbox(std::vector<Row>& rows) {
    bool any = false;
    for (const auto& g : cfg_.games) any |= is_inbox_id(g.second.last_synced_id) || is_inbox_id(g.second.undo_kept);
    if (!any) return;
    std::map<std::string, InboxResult> seen;
    // Not known now (the cloud or the PC can't be asked): next time.
    if (!client_->inbox(seen) || seen.empty()) return;
    bool dirty = false;
    for (auto& [key, rec] : cfg_.games) {
        // A refused backup goes back to the one before it, which may be
        // waiting in the inbox too.
        for (int depth = 0; depth < 8 && is_inbox_id(rec.last_synced_id); depth++) {
            auto it = seen.find(inbox_file(rec.last_synced_id));
            if (it == seen.end()) break;
            dirty = true;
            if (it->second.ok && !it->second.id.empty()) {
                rec.last_synced_id = it->second.id;
                rec.inbox_parent.clear();
                break;
            }
            rec.last_synced_id = rec.inbox_parent;
            rec.inbox_parent.clear();
            // Counts as changed here: backed up again next time.
            rec.fingerprint.clear();
            for (auto& r : rows) {
                if (title_hex(r.game.title) + "@" + r.user != key) continue;
                r.changed = true;
                r.note = text::refused(it->second.error.empty() ? "?" : it->second.error);
            }
        }
        if (is_inbox_id(rec.undo_kept)) {
            auto it = seen.find(inbox_file(rec.undo_kept));
            if (it != seen.end()) {
                dirty = true;
                if (it->second.ok && !it->second.id.empty()) {
                    rec.undo_kept = it->second.id;
                } else {
                    rec.undo_kept.clear();
                    rec.undo_from.clear();
                    rec.undo_fingerprint.clear();
                }
            }
        }
    }
    if (dirty) config_save(cfg_, config_path_);
}

bool SyncEngine::ask(std::vector<Row>& rows, std::string& err) {
    resolve_inbox(rows);
    std::vector<StatusItem> items;
    for (const auto& r : rows) {
        if (!r.readable) continue;
        const GameRecord& rec = record(r);
        // A backup still in the inbox: asked about as of the version before it.
        std::string last = rec.last_synced_id;
        if (is_inbox_id(last)) last = is_inbox_id(rec.inbox_parent) ? "" : rec.inbox_parent;
        items.push_back(StatusItem{r.game.title, r.user, last, r.changed});
    }
    StatusAnswer a;
    fresh_ = true;
    if (!client_->status(users_, items, version_, a)) {
        err = client_->error;
        return false;
    }
    fresh_ = a.fresh;
    pc_error_ = a.pc_error;
    bool dirty = false;
    if (!a.device_name.empty() && a.device_name != cfg_.name) {
        cfg_.name = a.device_name;
        dirty = true;
    }
    for (const auto& u : a.users) {
        UserPref& p = cfg_.users[u.uid];
        if (p.nickname != u.nickname || p.sync != u.sync || p.separate != u.separate || p.line != u.line) {
            p = UserPref{u.nickname, u.sync, u.separate, u.line};
            dirty = true;
        }
    }
    if (dirty) config_save(cfg_, config_path_);
    std::map<std::string, GameStatus> by_row;
    for (auto& s : a.games) by_row[title_hex(s.title) + "@" + s.user] = s;
    for (auto& r : rows) {
        auto it = by_row.find(title_hex(r.game.title) + "@" + r.user);
        if (it != by_row.end()) {
            r.remote = it->second;
            if (r.game.name.empty()) r.game.name = r.remote.name;
        }
        if (r.game.name.empty()) r.game.name = title_hex(r.game.title);
        // Its newest backup waits in the inbox for the PC: backed up.
        if (r.readable && !r.changed && is_inbox_id(record(r).last_synced_id)) {
            r.remote.status = "synced";
            r.remote.from = "this";
            r.remote.in_inbox = true;
        }
    }
    return true;
}

bool SyncEngine::checking(const std::vector<Row>& rows) const {
    if (!fresh_) return true;
    for (const auto& r : rows)
        if (r.remote.pending) return true;
    return false;
}

bool SyncEngine::backup(Row& row, std::string& err) {
    const std::string& st = row.remote.status;
    if (st == "checking") {
        err = text::STILL_CHECKING();
        return false;
    }
    if (st == "unknown" || st.empty()) {
        err = !pc_error_.empty() ? text::PC_CANT_REACH() + pc_error_ : text::UNKNOWN_STATUS();
        return false;
    }
    if (!row.changed && (st == "synced" || st == "cloudNewer")) {
        row.note = st == "synced" ? text::ALREADY_BACKED_UP() : text::NOTHING_NEW();
        return true;
    }
    Files files;
    if (!store_of(row).read(row.game.title, files, err)) return false;
    if (files.empty()) {
        err = text::NO_SAVE_FILES();
        return false;
    }
    GameRecord& rec = record(row);
    Upload how;
    how.user = row.user;
    how.parent = rec.last_synced_id;
    how.name = row.game.name;
    how.kind = UploadKind::Fork;
    std::string id;
    if (!client_->upload(row.game.title, files, how, id)) {
        err = client_->error;
        return false;
    }
    synced_to(rec, id);
    rec.fingerprint = save_fingerprint(files);
    config_save(cfg_, config_path_);
    row.changed = false;
    row.remote.status = "synced";
    row.remote.head.id = id;
    row.remote.from = "this";
    row.remote.in_inbox = is_inbox_id(id);
    row.remote.pending = !row.remote.in_inbox;
    row.note = client_->direct() ? text::BACKED_UP_INBOX() : client_->forked ? text::BACKED_UP_BESIDE() : text::BACKED_UP_NOTE();
    return true;
}

bool SyncEngine::sources(const Row& row, Sources& out, std::string& err) {
    if (!client_->sources(row.game.title, row.user, out)) {
        err = client_->error;
        return false;
    }
    return true;
}

bool SyncEngine::fetch(const Row& row, const std::string& id, const std::string& line, const std::string& base, Files& out, std::string& err) {
    std::string job;
    if (!client_->start_download(row.game.title, id, row.user, line, base, job)) {
        err = client_->error;
        return false;
    }
    for (;;) {
        std::string state;
        int seconds = 0;
        if (!client_->job_state(job, state, seconds)) {
            err = client_->error;
            return false;
        }
        if (state == "done") break;
        if (state == "failed") {
            err = text::PC_COULDNT_GET() + client_->error;
            return false;
        }
        if (seconds > DOWNLOAD_WAIT_SECONDS) {
            err = text::TOO_LONG();
            return false;
        }
        if (progress && !progress(text::getting(seconds))) {
            err = text::STOPPED_WAITING();
            return false;
        }
        std::this_thread::sleep_for(std::chrono::seconds(1));
    }
    if (!client_->job_file(job, out)) {
        err = client_->error;
        return false;
    }
    if (out.empty()) {
        err = text::EMPTY_VERSION();
        return false;
    }
    return true;
}

bool SyncEngine::take(Row& row, const Sources& list, const Source& item, std::string& err) {
    SaveStore& s = store_of(row);
    GameRecord& rec = record(row);
    // Keep what is here in the cloud first (a version the cloud already has
    // isn't stored twice).
    Files mine;
    std::string read_err, kept;
    if (s.read(row.game.title, mine, read_err) && !mine.empty()) {
        if (progress) progress(text::KEEPING());
        Upload b;
        b.user = row.user;
        b.parent = rec.last_synced_id;
        b.name = row.game.name;
        b.kind = UploadKind::Backup;
        if (!client_->upload(row.game.title, mine, b, kept)) {
            err = text::KEEP_FAILED() + client_->error;
            return false;
        }
    }
    bool own = item.line == list.line;
    Files files;
    if (!fetch(row, item.id, own ? "" : item.line, item.convert ? kept : "", files, err)) return false;
    if (progress) progress(text::WRITING());
    if (!s.write(row.game.title, files, err)) return false;
    // What the saves are now, as the store kept them.
    Files now;
    if (!s.read(row.game.title, now, read_err) || now.empty()) now = files;
    std::string fp = save_fingerprint(now);
    std::string label = item.label.empty() ? item.device_name : item.label;
    rec.undo_kept = kept;
    rec.undo_from = label;
    rec.undo_fingerprint = fp;
    std::string id = item.id;
    // Not simply the newest version of the player's line: it becomes that,
    // so the next back up goes on from it.
    if (!(own && item.id == list.head_id && !list.forked)) {
        Upload f;
        f.user = row.user;
        f.name = row.game.name;
        f.kind = UploadKind::Force;
        f.from = item.id;
        f.from_line = own ? "" : item.line;
        f.how = item.convert ? "convert" : own ? "restore" : "copy";
        if (!client_->upload(row.game.title, now, f, id)) {
            // Written: the saves count as changed here and are backed up later.
            err = client_->error;
            config_save(cfg_, config_path_);
            row.changed = true;
            return false;
        }
        row.remote.pending = !is_inbox_id(id);
    }
    synced_to(rec, id);
    rec.fingerprint = fp;
    config_save(cfg_, config_path_);
    row.changed = false;
    row.remote.status = "synced";
    row.remote.head.id = id;
    row.remote.from = "this";
    row.remote.has_newer = false;
    row.note = text::replaced(row.game.display.empty() ? ascii_only(row.game.name) : row.game.display, label);
    last_replaced = row.note;
    last_title = row.game.title;
    last_user = row.user;
    return true;
}

bool SyncEngine::can_undo(const Row& row) const {
    auto it = cfg_.games.find(title_hex(row.game.title) + "@" + row.user);
    return it != cfg_.games.end() && !it->second.undo_kept.empty() && !row.changed && it->second.fingerprint == it->second.undo_fingerprint;
}

bool SyncEngine::undo(Row& row, std::string& err) {
    if (!can_undo(row)) {
        err = text::CANT_UNDO();
        return false;
    }
    SaveStore& s = store_of(row);
    GameRecord& rec = record(row);
    Files files;
    if (!fetch(row, rec.undo_kept, "", "", files, err)) return false;
    if (progress) progress(text::WRITING());
    if (!s.write(row.game.title, files, err)) return false;
    Files now;
    std::string read_err;
    if (!s.read(row.game.title, now, read_err) || now.empty()) now = files;
    std::string kept = rec.undo_kept;
    rec.undo_kept.clear();
    rec.undo_from.clear();
    rec.undo_fingerprint.clear();
    // The saves from before are the newest version again.
    Upload f;
    f.user = row.user;
    f.name = row.game.name;
    f.kind = UploadKind::Force;
    f.from = kept;
    f.how = "restore";
    std::string id;
    if (!client_->upload(row.game.title, now, f, id)) {
        err = client_->error;
        config_save(cfg_, config_path_);
        row.changed = true;
        return false;
    }
    synced_to(rec, id);
    rec.fingerprint = save_fingerprint(now);
    config_save(cfg_, config_path_);
    row.changed = false;
    row.remote.status = "synced";
    row.remote.head.id = id;
    row.remote.in_inbox = is_inbox_id(id);
    row.remote.pending = !row.remote.in_inbox;
    row.note = text::UNDONE();
    if (last_title == row.game.title && last_user == row.user) last_replaced.clear();
    return true;
}
