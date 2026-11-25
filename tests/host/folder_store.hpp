// A save store in folders, standing in for the Switch's save data in the
// host tests: `<root>/<title id>/nxsave/…` and `<root>/<title id>/nxdevice/…`.
#pragma once

#include "store.hpp"

class FolderStore : public SaveStore {
public:
    explicit FolderStore(std::string root) : root_(std::move(root)) {}
    std::vector<LocalGame> games() override;
    bool read(uint64_t title, Files& out, std::string& err) override;
    bool write(uint64_t title, const Files& files, std::string& err) override;

private:
    std::string root_;
};
