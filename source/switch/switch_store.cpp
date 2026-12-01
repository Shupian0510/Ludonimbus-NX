#include "switch_store.hpp"

#include "core/strings.hpp"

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
// Save data is kept in blocks of this size.
const s64 BLOCK = 0x4000;

bool plain_ascii(const char* s) {
    if (!*s) return false;
    for (; *s; s++)
        if ((unsigned char)*s < 0x20 || (unsigned char)*s >= 0x7f) return false;
    return true;
}

std::string result_text(Result rc) {
    char buf[32];
    snprintf(buf, sizeof buf, "%04d-%04d", 2000 + R_MODULE(rc), R_DESCRIPTION(rc));
    return buf;
}

/// The game's control data: names, save sizes, icon.
std::unique_ptr<NsApplicationControlData> control_data(uint64_t title, u64& size) {
    auto data = std::make_unique<NsApplicationControlData>();
    size = 0;
    if (R_FAILED(nsGetApplicationControlData(NsApplicationControlSource_Storage, title, data.get(), sizeof(NsApplicationControlData), &size))) {
        return nullptr;
    }
    return data;
}

/// The game's name in the system's language, one plain-ASCII one (for the
/// PC's logs), its version and its icon.
void game_info(LocalGame& g) {
    u64 size = 0;
    auto data = control_data(g.title, size);
    if (!data) return;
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
    if (size > sizeof(NacpStruct)) g.icon.assign(data->icon, data->icon + (size - sizeof(NacpStruct)));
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

/// The save of a game for a user (account saves) or for the console
/// (device saves), from the system's list.
bool find_save(uint64_t title, const AccountUid& uid, FsSaveDataType type, FsSaveDataInfo& out) {
    FsSaveDataInfoReader reader;
    if (R_FAILED(fsOpenSaveDataInfoReader(&reader, FsSaveDataSpaceId_User))) return false;
    FsSaveDataInfo info;
    s64 total = 0;
    bool found = false;
    while (!found && R_SUCCEEDED(fsSaveDataInfoReaderRead(&reader, &info, 1, &total)) && total > 0) {
        if (info.application_id != title || info.save_data_type != type) continue;
        if (type == FsSaveDataType_Account && (info.uid.uid[0] != uid.uid[0] || info.uid.uid[1] != uid.uid[1])) continue;
        out = info;
        found = true;
    }
    fsSaveDataInfoReaderClose(&reader);
    return found;
}

/// Make the save the game would make when started for the first time,
/// with the sizes from its control data.
bool create_save(uint64_t title, const AccountUid& uid, FsSaveDataType type, std::string& err) {
    u64 size = 0;
    auto data = control_data(title, size);
    if (!data) {
        err = text::tr("no_control_data", "This game isn't installed, so it has no save to write into: install it first");
        return false;
    }
    const NacpStruct& nacp = data->nacp;
    FsSaveDataAttribute attr{};
    attr.application_id = title;
    if (type == FsSaveDataType_Account) attr.uid = uid;
    attr.save_data_type = type;
    FsSaveDataCreationInfo crt{};
    crt.save_data_size = (s64)(type == FsSaveDataType_Account ? nacp.user_account_save_data_size : nacp.device_save_data_size);
    crt.journal_size = (s64)(type == FsSaveDataType_Account ? nacp.user_account_save_data_journal_size : nacp.device_save_data_journal_size);
    crt.available_size = 0x4000;
    crt.owner_id = nacp.save_data_owner_id;
    crt.save_data_space_id = FsSaveDataSpaceId_User;
    if (crt.save_data_size <= 0) {
        err = text::tr("no_such_save", "This game keeps no save of this kind on a Switch");
        return false;
    }
    FsSaveDataMetaInfo meta{};
    meta.size = 0x40060;
    meta.type = FsSaveDataMetaType_Thumbnail;
    Result rc = fsCreateSaveDataFileSystem(&attr, &crt, &meta);
    if (R_FAILED(rc)) {
        err = text::tr("cant_create_save", "Couldn't make a save for this game: ") + result_text(rc);
        return false;
    }
    return true;
}

/// What `files` under `prefix` take in a save: whole blocks, a block per
/// entry, and room to spare.
s64 room_for(const std::string& prefix, const Files& files) {
    s64 need = 0x100000;
    for (const auto& f : files) {
        if (f.first.rfind(prefix, 0) != 0) continue;
        need += ((s64)f.second.size() + BLOCK - 1) / BLOCK * BLOCK + BLOCK;
    }
    return need;
}

/// Make sure the save exists and has room for `need` bytes (it isn't
/// mounted here). A save that can't be made bigger is written all the same;
/// the write says if it doesn't fit.
bool prepare(uint64_t title, const AccountUid& uid, FsSaveDataType type, s64 need, std::string& err) {
    FsSaveDataInfo info;
    if (!find_save(title, uid, type, info)) {
        if (!create_save(title, uid, type, err)) return false;
        if (!find_save(title, uid, type, info)) return true;
    }
    FsSaveDataExtraData extra{};
    if (R_FAILED(fsReadSaveDataFileSystemExtraDataBySaveDataSpaceId(&extra, sizeof extra, FsSaveDataSpaceId_User, info.save_data_id))) return true;
    if (extra.data_size >= need) return true;
    s64 size = (need + 0xFFFFF) / 0x100000 * 0x100000;
    fsExtendSaveDataFileSystem(FsSaveDataSpaceId_User, info.save_data_id, size, extra.journal_size);
    return true;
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
            err = text::tr("save_too_small", "The save has no room for ") + f.first;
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
        bool account = info.save_data_type == FsSaveDataType_Account && accountUidIsValid(&info.uid) && info.uid.uid[0] == user_.uid[0] &&
                       info.uid.uid[1] == user_.uid[1];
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
        game_info(g);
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
        if (!prepare(title, user_, FsSaveDataType_Account, room_for(acct, files), err)) return false;
        Result rc = fsdevMountSaveData("lnsave", title, user_);
        if (R_FAILED(rc)) {
            err = text::tr("cant_open_save", "Couldn't open this game's save (is the game running?): ") + result_text(rc);
            return false;
        }
        bool ok = write_into("lnsave", acct, files, err);
        fsdevUnmountDevice("lnsave");
        if (!ok) return false;
    }
    if (has_dev) {
        AccountUid none{};
        if (!prepare(title, none, FsSaveDataType_Device, room_for(dev, files), err)) return false;
        Result rc = fsdevMountDeviceSaveData("lndev", title);
        if (R_FAILED(rc)) {
            err = text::tr("cant_open_save", "Couldn't open this game's save (is the game running?): ") + result_text(rc);
            return false;
        }
        bool ok = write_into("lndev", dev, files, err);
        fsdevUnmountDevice("lndev");
        if (!ok) return false;
    }
    return true;
}
