// Where a device keeps its saves: the Switch's save data (switch_store.cpp)
// or folders in the host tests.
#pragma once

#include "util.hpp"

#include <string>
#include <vector>

struct LocalGame {
    uint64_t title = 0;
    std::string name;
    std::string version;
    /// The selected user has an account save / the game has a device save.
    bool account = false;
    bool device = false;
};

class SaveStore {
public:
    virtual ~SaveStore() = default;
    /// Games with saves (of the selected user, plus device saves).
    virtual std::vector<LocalGame> games() = 0;
    /// All save files of a game, under `nxsave-<id>/` and `nxdevice-<id>/`.
    virtual bool read(uint64_t title, Files& out, std::string& err) = 0;
    /// Make the game's saves exactly `files` (only the roots present in
    /// `files` are touched), committed as a whole.
    virtual bool write(uint64_t title, const Files& files, std::string& err) = 0;
};
