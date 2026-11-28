#include "switch_store.hpp"

#include <cstdio>
#include <cstring>
#include <dirent.h>
#include <map>
#include <memory>
#include <sys/stat.h>
#include <unistd.h>

namespace {

// Commit after this much written: a save's journal holds only so much
// before a commit (the cloud has a backup if a later part fails).
const size_t COMMIT_EVERY = 1 << 20;

bool plain_ascii(const char* s) {
    if (!*s) return false;
    for (; *s; s++)
        if ((unsigned char)*s < 0x20 || (unsigned char)*s >= 0x7f) return false;
    return true;
}

/// The game's name in the system's language, and one the console font can
/// show (American / British English first, then any other plain-ASCII one).
void game_names(LocalGame& g) {
    auto data = std::make_unique<NsApplicationControlData>();
    u64 size = 0;
    if (R_FAILED(nsGetApplicationControlData(NsApplicationControlSource_Storage, g.title, data.get(), sizeof(NsApplicationControlData), &size))) {
        return;
    }
    g.version = data->nacp.display_version;
    NacpLanguageEntry* entry = nullptr;
    if (R_SUCCEEDED(nacpGetLanguageEntry(&data->nacp, &entry)) && entry) g.name = entry->name;
    for (const auto& l : data->nacp.lang) {
        if (plain_ascii(l.name)) {
            g.display = l.name;
            break;
        }
    }
    if (g.name.empty()) g.name = g.display;
}

void walk(const std::string& dir, const std::string& rel, const std::string& prefix, Files& out, std::string& err) {
    DIR* d = opendir(dir.c_str());
    if (!d) return;
    while (dirent* e = readdir(d)) {
        std::string name = e->d_name;
        if (name == "." || name == "..") continue;
        std::string path = dir + "/" + name, r = rel.empty() ? name : rel + "/" + name;
        struct stat st;
        if (stat(path.c_str(), &st) != 0) continue;
        if (S_ISDIR(st.st_mode)) {
            walk(path, r, prefix, out, err);
            continue;
        }
        FILE* f = fopen(path.c_str(), "rb");
        if (!f) {
            err = "can't read " + r;
            continue;
        }
        Bytes data((size_t)st.st_size);
        size_t got = st.st_size ? fread(data.data(), 1, data.size(), f) : 0;
        fclose(f);
        if (got != data.size()) {
            err = "can't read " + r;
            continue;
        }
        out.emplace_back(prefix + r, std::move(data));
    }
    closedir(d);
}

/// Remove everything inside `dir` (not `dir` itself).
void clear(const std::string& dir) {
    DIR* d = opendir(dir.c_str());
    if (!d) return;
    while (dirent* e = readdir(d)) {
        std::string name = e->d_name;
        if (name == "." || name == "..") continue;
        std::string path = dir + "/" + name;
        struct stat st;
        if (stat(path.c_str(), &st) == 0 && S_ISDIR(st.st_mode)) {
            clear(path);
            rmdir(path.c_str());
        } else {
            remove(path.c_str());
        }
    }
    closedir(d);
}

void make_parents(const std::string& path) {
    for (size_t i = path.find(":/") + 2; i < path.size(); i++) {
        if (path[i] == '/') mkdir(path.substr(0, i).c_str(), 0777);
    }
}

/// Write the files under `prefix` into the save mounted as `dev`.
bool write_into(const char* dev, const std::string& prefix, const Files& files, std::string& err) {
    std::string root = std::string(dev) + ":";
    clear(root + "/");
    size_t since_commit = 0;
    for (const auto& f : files) {
        if (f.first.rfind(prefix, 0) != 0) continue;
        std::string path = root + "/" + f.first.substr(prefix.size());
        make_parents(path);
        FILE* out = fopen(path.c_str(), "wb");
        if (!out) {
            err = "can't write " + f.first;
            return false;
        }
        size_t put = f.second.empty() ? 0 : fwrite(f.second.data(), 1, f.second.size(), out);
        fclose(out);
        if (put != f.second.size()) {
            err = "the save is too small for " + f.first + " (making saves bigger isn't supported yet)";
            return false;
        }
        since_commit += put;
        if (since_commit >= COMMIT_EVERY) {
            fsdevCommitDevice(dev);
            since_commit = 0;
        }
    }
    if (R_FAILED(fsdevCommitDevice(dev))) {
        err = "couldn't commit the save";
        return false;
    }
    return true;
}

}  // namespace

std::vector<SwitchUser> switch_users() {
    std::vector<SwitchUser> out;
    AccountUid uids[ACC_USER_LIST_SIZE];
    s32 total = 0;
    if (R_FAILED(accountListAllUsers(uids, ACC_USER_LIST_SIZE, &total))) return out;
    for (s32 i = 0; i < total; i++) {
        SwitchUser u{uids[i], ""};
        AccountProfile profile;
        AccountProfileBase base;
        if (R_SUCCEEDED(accountGetProfile(&profile, uids[i]))) {
            if (R_SUCCEEDED(accountProfileGet(&profile, nullptr, &base))) u.name = base.nickname;
            accountProfileClose(&profile);
        }
        out.push_back(u);
    }
    return out;
}

std::string uid_hex(const AccountUid& uid) {
    char buf[33];
    snprintf(buf, sizeof buf, "%016llx%016llx", (unsigned long long)uid.uid[0], (unsigned long long)uid.uid[1]);
    return buf;
}

bool parse_uid(const std::string& s, AccountUid& out) {
    uint64_t a, b;
    if (s.size() != 32 || !parse_title(s.substr(0, 16), a) || !parse_title(s.substr(16), b)) return false;
    out.uid[0] = a;
    out.uid[1] = b;
    return true;
}

std::vector<LocalGame> SwitchStore::games() {
    std::map<uint64_t, LocalGame> found;
    FsSaveDataInfoReader reader;
    if (R_FAILED(fsOpenSaveDataInfoReader(&reader, FsSaveDataSpaceId_User))) return {};
    FsSaveDataInfo info;
    s64 total = 0;
    while (R_SUCCEEDED(fsSaveDataInfoReaderRead(&reader, &info, 1, &total)) && total > 0) {
        bool account = info.save_data_type == FsSaveDataType_Account && accountUidIsValid(&info.uid) &&
                       info.uid.uid[0] == user_.uid[0] && info.uid.uid[1] == user_.uid[1];
        bool device = info.save_data_type == FsSaveDataType_Device;
        if (!account && !device) continue;
        LocalGame& g = found[info.application_id];
        g.title = info.application_id;
        g.account |= account;
        g.device |= device;
    }
    fsSaveDataInfoReaderClose(&reader);
    std::vector<LocalGame> out;
    for (auto& [title, g] : found) {
        // Device saves alone (no account save of this user): for one user.
        if (!g.account && !device_only_) continue;
        game_names(g);
        out.push_back(g);
    }
    return out;
}

bool SwitchStore::read(uint64_t title, Files& out, std::string& err) {
    out.clear();
    err.clear();
    if (R_SUCCEEDED(fsdevMountSaveData("lnsave", title, user_))) {
        walk("lnsave:", "", save_root(title) + "/", out, err);
        fsdevUnmountDevice("lnsave");
    }
    if (R_SUCCEEDED(fsdevMountDeviceSaveData("lndev", title))) {
        walk("lndev:", "", device_root(title) + "/", out, err);
        fsdevUnmountDevice("lndev");
    }
    return err.empty();
}

bool SwitchStore::write(uint64_t title, const Files& files, std::string& err) {
    std::string acct = save_root(title) + "/", dev = device_root(title) + "/";
    bool has_acct = false, has_dev = false;
    for (const auto& f : files) {
        has_acct |= f.first.rfind(acct, 0) == 0;
        has_dev |= f.first.rfind(dev, 0) == 0;
    }
    if (has_acct) {
        if (R_FAILED(fsdevMountSaveData("lnsave", title, user_))) {
            err = "this user has no save of this game yet: start the game once, then sync again";
            return false;
        }
        bool ok = write_into("lnsave", acct, files, err);
        fsdevUnmountDevice("lnsave");
        if (!ok) return false;
    }
    if (has_dev) {
        if (R_FAILED(fsdevMountDeviceSaveData("lndev", title))) {
            err = "this game has no device save here yet: start the game once, then sync again";
            return false;
        }
        bool ok = write_into("lndev", dev, files, err);
        fsdevUnmountDevice("lndev");
        if (!ok) return false;
    }
    return true;
}
