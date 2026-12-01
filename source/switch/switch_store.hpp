// The Switch's own save data, through libnx: one user's account saves and
// the games' device saves, read and written with the normal file functions
// on a mounted save, committed at the end. A game that has no save of this
// user yet gets one, as the game would make it; a save too small for what
// is written is made bigger first.
#pragma once

#include "core/store.hpp"

#include <switch.h>

struct SwitchUser {
    AccountUid uid;
    std::string name;
};

std::vector<SwitchUser> switch_users();
std::string uid_hex(const AccountUid& uid);
bool parse_uid(const std::string& s, AccountUid& out);

class SwitchStore : public SaveStore {
public:
    /// `device_only`: also list games that have a device save but no
    /// account save of this user (given to one user only, so such a game is
    /// listed once).
    SwitchStore(AccountUid user, bool device_only) : user_(user), device_only_(device_only) {}
    std::vector<LocalGame> games() override;
    bool read(uint64_t title, Files& out, std::string& err) override;
    bool write(uint64_t title, const Files& files, std::string& err) override;

private:
    AccountUid user_;
    bool device_only_;
};
