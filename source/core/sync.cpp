#include "sync.hpp"

#include <chrono>
#include <map>
#include <thread>

namespace {

/// Give up waiting for a download after this long.
const int DOWNLOAD_WAIT_SECONDS = 15 * 60;

}  // namespace

GameRecord& SyncEngine::record(uint64_t title) {
    return cfg_.games[title_hex(title) + "@" + cfg_.user];
}

bool SyncEngine::refresh(std::vector<Row>& rows, std::string& err) {
    rows.clear();
    for (const auto& g : store_.games()) {
        Row r;
        r.game = g;
        Files files;
        std::string read_err;
        if (!store_.read(g.title, files, read_err)) {
            r.readable = false;
            r.note = read_err;
        } else {
            GameRecord& rec = record(g.title);
            r.changed = rec.fingerprint.empty() || save_fingerprint(files) != rec.fingerprint;
        }
        rows.push_back(r);
    }
    return ask(rows, err);
}

bool SyncEngine::recheck(std::vector<Row>& rows, std::string& err) {
    return ask(rows, err);
}

bool SyncEngine::ask(std::vector<Row>& rows, std::string& err) {
    std::vector<StatusItem> items;
    for (const auto& r : rows) {
        if (r.readable) items.push_back(StatusItem{r.game.title, record(r.game.title).last_synced_id, r.changed});
    }
    std::vector<GameStatus> status;
    fresh_ = true;
    if (!items.empty() && !client_.status(items, version_, status, fresh_, pc_error_)) {
        err = client_.error;
        fresh_ = true;
        return false;
    }
    std::map<uint64_t, GameStatus> by_title;
    for (auto& s : status) by_title[s.title] = s;
    for (auto& r : rows) {
        auto it = by_title.find(r.game.title);
        if (it != by_title.end()) {
            r.remote = it->second;
            if (r.game.name.empty()) r.game.name = r.remote.name;
        }
        if (r.game.name.empty()) r.game.name = title_hex(r.game.title);
    }
    return true;
}

bool SyncEngine::checking(const std::vector<Row>& rows) const {
    if (!fresh_) return true;
    for (const auto& r : rows)
        if (r.remote.pending) return true;
    return false;
}

bool SyncEngine::upload(Row& row, const std::string& parent, UploadKind kind, std::string& err) {
    Files files;
    if (!store_.read(row.game.title, files, err)) return false;
    if (files.empty()) {
        err = "no save files";
        return false;
    }
    std::string id;
    if (!client_.upload(row.game.title, files, parent, row.game.name, kind, id)) {
        if (client_.conflict) {
            // Someone saved a newer version since the list was loaded.
            row.remote.status = "conflict";
            row.remote.head = client_.conflict_head;
            err = "The cloud has a newer version now: choose which to keep.";
        } else {
            err = client_.error;
        }
        return false;
    }
    GameRecord& rec = record(row.game.title);
    rec.last_synced_id = id;
    rec.fingerprint = save_fingerprint(files);
    config_save(cfg_, config_path_);
    row.changed = false;
    row.remote.status = "synced";
    row.remote.head.id = id;
    row.remote.pending = true;
    row.note = "Saved on the PC, which uploads it to the cloud";
    return true;
}

bool SyncEngine::download(Row& row, const std::string& id, bool always_backup, std::string& err) {
    GameRecord& rec = record(row.game.title);
    Files mine;
    std::string read_err;
    bool have = store_.read(row.game.title, mine, read_err) && !mine.empty();
    // Keep this device's saves in the cloud before they are overwritten
    // (a version the cloud already has isn't stored twice).
    if (have && (always_backup || row.changed || rec.last_synced_id.empty())) {
        if (progress) progress("Keeping this Switch's saves as a backup version");
        std::string backup_id;
        if (!client_.upload(row.game.title, mine, rec.last_synced_id, row.game.name, UploadKind::Backup, backup_id)) {
            err = "couldn't keep a backup first, nothing was changed: " + client_.error;
            return false;
        }
    }
    std::string job;
    if (!client_.start_download(row.game.title, id, job)) {
        err = client_.error;
        return false;
    }
    for (;;) {
        std::string state;
        int seconds = 0;
        if (!client_.job_state(job, state, seconds)) {
            err = client_.error;
            return false;
        }
        if (state == "done") break;
        if (state == "failed") {
            err = "the PC couldn't get it from the cloud: " + client_.error;
            return false;
        }
        if (seconds > DOWNLOAD_WAIT_SECONDS) {
            err = "the cloud took too long; try again later";
            return false;
        }
        if (progress && !progress("Getting the save from the cloud (" + std::to_string(seconds) + " s)")) {
            err = "Stopped waiting; sync again to try once more";
            return false;
        }
        std::this_thread::sleep_for(std::chrono::seconds(1));
    }
    if (progress) progress("Writing the save");
    Files files;
    if (!client_.job_file(job, files)) {
        err = client_.error;
        return false;
    }
    if (files.empty()) {
        err = "this version has no saves for this game";
        return false;
    }
    if (!store_.write(row.game.title, files, err)) return false;
    rec.last_synced_id = id;
    rec.fingerprint = save_fingerprint(files);
    config_save(cfg_, config_path_);
    row.changed = false;
    row.remote.status = "synced";
    row.note = "Downloaded";
    return true;
}

bool SyncEngine::sync(Row& row, Choice choice, std::string& err) {
    const std::string& st = row.remote.status;
    if (st == "synced") {
        row.note = "Already in sync";
        return true;
    }
    if (st == "upload" || st == "localNewer") return upload(row, record(row.game.title).last_synced_id, UploadKind::Normal, err);
    if (st == "cloudNewer") return download(row, row.remote.head.id, false, err);
    if (st == "conflict") {
        if (choice == Choice::UseCloud) return download(row, row.remote.head.id, true, err);
        // On top of the cloud's newest version; that one stays in the history.
        if (choice == Choice::UseDevice) return upload(row, "", UploadKind::Force, err);
        err = "both changed: choose which to keep";
        return false;
    }
    if (st == "checking") {
        err = "Still checking with the cloud, try again in a moment";
        return false;
    }
    err = !row.note.empty() ? row.note : !pc_error_.empty() ? "The PC can't reach the cloud: " + pc_error_ : "unknown status";
    return false;
}

bool SyncEngine::restore(Row& row, const std::string& id, std::string& err) {
    if (!download(row, id, true, err)) return false;
    // The restored saves become the newest version, so the next sync keeps them.
    if (!upload(row, "", UploadKind::Force, err)) return false;
    row.note = "Restored";
    return true;
}
