// The calls of docs/nx-protocol.md (protocol 4) to the paired PC, and what
// the sync engine needs from whatever it talks to (`Remote`): the PC on the
// network, or the cloud itself while the PC is away (direct.hpp).
#pragma once

#include "util.hpp"

#include <map>
#include <string>
#include <vector>

/// The protocol version this app speaks. PCs of protocol 3 still work,
/// without direct cloud access.
const int PROTOCOL = 4;
/// The oldest PC protocol this app works with.
const int PROTOCOL_MIN = 3;

struct Snapshot {
    std::string id;
    std::string device_name;
    std::string created_at;  // RFC 3339
    std::string trigger;
    std::string comment;
    int file_count = 0;
    long long total_size = 0;
};

/// Another version of the game (the PC's, another platform's) whose
/// progress is newer than this player's newest save.
struct Newer {
    std::string id;
    /// What it is: `Ryujinx`, `Steam`, `PC`.
    std::string label;
    std::string device_name;
    std::string created_at;
    /// Taken through the game's cross-platform rule.
    bool convert = false;
};

/// What the PC says about one user's saves of one game.
struct GameStatus {
    uint64_t title = 0;
    /// The Switch user (32 hex digits).
    std::string user;
    std::string key;
    std::string name;
    /// upload | synced | localNewer | cloudNewer | conflict, or checking
    /// (the PC is asking the cloud) | unknown (the PC couldn't).
    std::string status;
    Snapshot head;  // empty id: the cloud has none
    /// Who made `head`: this | switch (another Switch) | other.
    std::string from;
    bool has_newer = false;
    Newer newer;
    /// The PC still holds a version of this game for the cloud.
    bool pending = false;
    /// This Switch's newest backup waits in its inbox for the PC (protocol 4).
    bool in_inbox = false;
};

/// A user account on this Switch, as reported to the PC.
struct UserInfo {
    std::string uid;
    std::string nickname;
};

/// What the owner set on the PC for one user.
struct UserSetting {
    std::string uid;
    std::string nickname;
    bool sync = true;
    bool separate = false;
    /// The name of the save line its saves are on.
    std::string line;
};

struct StatusItem {
    uint64_t title = 0;
    std::string user;
    std::string last_synced_id;
    bool changed = false;
};

struct StatusAnswer {
    std::vector<GameStatus> games;
    /// False: the PC is still checking some of it with the cloud; ask again
    /// in a moment.
    bool fresh = true;
    /// The PC's last problem with the cloud.
    std::string pc_error;
    /// This Switch's name, as set on the PC.
    std::string device_name;
    std::vector<UserSetting> users;
};

/// One save the Switch can take (`sources`).
struct Source {
    std::string id;
    /// The save line it is on.
    std::string line;
    /// this | kept | switch | platform | auto
    std::string group;
    std::string label;
    std::string device_name;
    std::string created_at;
    std::string trigger;
    int file_count = 0;
    long long total_size = 0;
    bool convert = false;
    /// The newest version of the player's line.
    bool head = false;
};

struct Sources {
    /// The player's own save line.
    std::string line;
    std::string head_id;
    /// The line has several newest versions (two Switches backed up apart).
    bool forked = false;
    std::vector<Source> items;
};

enum class UploadKind {
    /// On top of `parent`; refused when the cloud has moved on (`conflict`).
    Normal,
    /// Only as a backup version, before a download overwrites the saves.
    Backup,
    /// On top of the cloud's newest version, whatever it is.
    Force,
    /// On top of `parent` even when the cloud moved on (the line forks).
    Fork,
};

struct Upload {
    std::string user;
    std::string parent;
    /// The game's name, for a game the cloud doesn't have yet.
    std::string name;
    UploadKind kind = UploadKind::Normal;
    /// The saves were taken from this version (and line): how = restore |
    /// copy | convert.
    std::string from, from_line, how;
};

/// What became of one of this Switch's backups in its inbox (protocol 4).
struct InboxResult {
    /// Taken into the player's save line, as version `id`.
    bool ok = false;
    std::string id;
    /// Why it was refused.
    std::string error;
};

/// A backup in the inbox before the PC took it in: `inbox:<ULID>`.
inline bool is_inbox_id(const std::string& id) { return id.rfind("inbox:", 0) == 0; }
/// The inbox file of such an id: `<ULID>.zip`.
inline std::string inbox_file(const std::string& id) { return id.substr(6) + ".zip"; }

typedef struct json_t json_t;
/// `{"<ULID>.zip": {"ok", "id", "error"}}` (seen.json's `files`, or the
/// answer of `POST /nx/v1/inbox`).
bool parse_inbox_results(json_t* files, std::map<std::string, InboxResult>& out);

/// The query of an upload over the network, also what an inbox backup
/// carries in its zip comment (docs/nx-protocol.md).
std::string upload_query(const Upload& how);

/// What the sync engine talks to.
class Remote {
public:
    virtual ~Remote() = default;
    /// The last error, for showing.
    std::string error;
    /// The last upload was refused: the cloud has a newer version (`conflict_head`).
    bool conflict = false;
    Snapshot conflict_head;
    /// The last upload went on top of an older version: the line forked.
    bool forked = false;

    /// How each game of each user stands, at once, and what the owner set
    /// for this Switch.
    virtual bool status(const std::vector<UserInfo>& users, const std::vector<StatusItem>& items, const std::string& client_version, StatusAnswer& out) = 0;
    /// The saves of `user` the Switch can take, by where they come from.
    virtual bool sources(uint64_t title, const std::string& user, Sources& out) = 0;
    /// Put a game's saves in the cloud. Returns the version id (`inbox:<ULID>`
    /// while only the inbox has it).
    virtual bool upload(uint64_t title, const Files& files, const Upload& how, std::string& id) = 0;
    /// Downloads: started, asked how they go (`state`: working | done |
    /// failed, see `error`), then fetched. `line`: another save line of the
    /// game (from `sources`); `base`: the user's version whose other files
    /// go along with a converted one.
    virtual bool start_download(uint64_t title, const std::string& id, const std::string& user, const std::string& line, const std::string& base,
                                std::string& job) = 0;
    virtual bool job_state(const std::string& job, std::string& state, int& seconds) = 0;
    virtual bool job_file(const std::string& job, Files& out) = 0;
    /// What became of this Switch's backups in its inbox, by file name
    /// (`<ULID>.zip`).
    virtual bool inbox(std::map<std::string, InboxResult>& out) = 0;
    /// Straight to the cloud, without the PC.
    virtual bool direct() const { return false; }
};

/// What `GET /nx/v1/cloud` answered.
enum class CloudAnswer {
    /// Settings given (`json`).
    Given,
    /// Direct access is off for this Switch on the PC.
    Off,
    /// The cloud can't be reached from a Switch, or Google Drive isn't
    /// signed in for it yet (`error` says which).
    Unsupported,
    /// The PC is older than protocol 4.
    TooOld,
    /// The PC doesn't know this Switch any more (unpaired there).
    Unpaired,
    /// No answer (`error`).
    Failed,
};

class Client : public Remote {
public:
    std::string host;
    int port = 47716;
    /// The pinned certificate fingerprint (empty while pairing).
    std::string fingerprint;
    std::string token;
    /// The PC's protocol version (from `hello`).
    int protocol = 0;
    /// The PC answered the last request that carried the token with 401:
    /// it doesn't know this Switch any more (unpaired on the PC).
    bool unpaired = false;

    /// `GET /nx/v1/hello`. Fills `fingerprint` when it was empty.
    /// `connect_ms`: how long to wait for the PC to answer at all.
    bool hello(std::string& pc_name, bool& pairing, int connect_ms = 5000);
    /// `POST /nx/v1/pair`: fills `token` on success.
    bool pair(const std::string& code, const std::string& device_id, const std::string& device_name, std::string& pc_name);
    bool status(const std::vector<UserInfo>& users, const std::vector<StatusItem>& items, const std::string& client_version, StatusAnswer& out) override;
    bool sources(uint64_t title, const std::string& user, Sources& out) override;
    /// The PC keeps the saves and sends them to the cloud in the background.
    bool upload(uint64_t title, const Files& files, const Upload& how, std::string& id) override;
    /// The PC fetches the version from the cloud while this asks how it's going.
    bool start_download(uint64_t title, const std::string& id, const std::string& user, const std::string& line, const std::string& base,
                        std::string& job) override;
    bool job_state(const std::string& job, std::string& state, int& seconds) override;
    bool job_file(const std::string& job, Files& out) override;
    /// `POST /nx/v1/inbox`: the PC takes this Switch's inbox in now.
    bool inbox(std::map<std::string, InboxResult>& out) override;
    /// `GET /nx/v1/cloud`: how this Switch reaches the cloud itself.
    CloudAnswer cloud_settings(std::string& json);
};
