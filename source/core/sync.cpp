#include "sync.hpp"

#include <map>

GameRecord& SyncEngine::record(uint64_t title) {
    return cfg_.games[title_hex(title) + "@" + cfg_.user];
}

bool SyncEngine::refresh(std::vector<Row>& rows, std::string& err) {
    rows.clear();
    std::vector<StatusItem> items;
    for (const auto& g : store_.games()) {
        Files files;
        std::string read_err;
        if (!store_.read(g.title, files, read_err)) {
            Row r;
            r.game = g;
            r.note = read_err;
            rows.push_back(r);
            continue;
        }
        GameRecord& rec = record(g.title);
        Row r;
        r.game = g;
        r.changed = rec.fingerprint.empty() || save_fingerprint(files) != rec.fingerprint;
        rows.push_back(r);
        items.push_back(StatusItem{g.title, rec.last_synced_id, r.changed});
    }
    std::vector<GameStatus> status;
    if (!items.empty() && !client_.status(items, version_, status)) {
        err = client_.error;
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

bool SyncEngine::upload(Row& row, const std::string& parent, std::string& err) {
    Files files;
    if (!store_.read(row.game.title, files, err)) return false;
    if (files.empty()) {
        err = "no save files";
        return false;
    }
    std::string id;
    if (!client_.upload(row.game.title, files, parent, row.game.name, false, id)) {
        err = client_.error;
        return false;
    }
    GameRecord& rec = record(row.game.title);
    rec.last_synced_id = id;
    rec.fingerprint = save_fingerprint(files);
    config_save(cfg_, config_path_);
    row.changed = false;
    row.remote.status = "synced";
    row.remote.head.id = id;
    row.note = "Uploaded";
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
        std::string backup_id;
        if (!client_.upload(row.game.title, mine, rec.last_synced_id, row.game.name, true, backup_id)) {
            err = "couldn't keep a backup first, nothing was changed: " + client_.error;
            return false;
        }
    }
    Files files;
    if (!client_.download(row.game.title, id, files)) {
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
    if (st == "upload" || st == "localNewer") return upload(row, record(row.game.title).last_synced_id, err);
    if (st == "cloudNewer") return download(row, row.remote.head.id, false, err);
    if (st == "conflict") {
        if (choice == Choice::UseCloud) return download(row, row.remote.head.id, true, err);
        // Builds on the cloud's newest version; that one stays in the history.
        if (choice == Choice::UseDevice) return upload(row, "", err);
        err = "both changed: choose which to keep";
        return false;
    }
    err = row.note.empty() ? "unknown status" : row.note;
    return false;
}

bool SyncEngine::restore(Row& row, const std::string& id, std::string& err) {
    if (!download(row, id, true, err)) return false;
    // The restored saves become the newest version, so the next sync keeps them.
    if (!upload(row, "", err)) return false;
    row.note = "Restored";
    return true;
}
