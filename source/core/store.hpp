// Where a device keeps its saves: the Switch's save data (switch_store.cpp)
// or folders in the host tests.
#pragma once

#include "util.hpp"

#include <string>
#include <vector>

struct LocalGame {
    uint64_t title = 0;
    /// In the system's language (what the PC shows).
    std::string name;
    /// As the console font can show it: plain ASCII (the game's English
    /// name when it has one); empty: made from `name` (see `ascii_only`).
    std::string display;
    std::string version;
    /// The selected user has an account save / the game has a device save.
    bool account = false;
    bool device = false;
    /// The game's icon (JPEG), where the system has it.
    Bytes icon;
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
