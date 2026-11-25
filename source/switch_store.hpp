// The Switch's own save data, through libnx: the selected user's account
// saves and the games' device saves, read and written with the normal file
// functions on a mounted save, committed at the end.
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
    explicit SwitchStore(AccountUid user) : user_(user) {}
    std::vector<LocalGame> games() override;
    bool read(uint64_t title, Files& out, std::string& err) override;
    bool write(uint64_t title, const Files& files, std::string& err) override;

private:
    AccountUid user_;
};
