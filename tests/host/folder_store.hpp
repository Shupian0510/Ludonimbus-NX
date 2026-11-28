// A save store in folders, standing in for one user's save data on a Switch
// in the host tests: `<root>/<title id>/nxsave/…` and
// `<root>/<title id>/nxdevice/…`.
#pragma once

#include "store.hpp"

class FolderStore : public SaveStore {
public:
    /// `device_only`: also list games that have only a device save.
    explicit FolderStore(std::string root, bool device_only = true) : root_(std::move(root)), device_only_(device_only) {}
    std::vector<LocalGame> games() override;
    bool read(uint64_t title, Files& out, std::string& err) override;
    bool write(uint64_t title, const Files& files, std::string& err) override;

private:
    std::string root_;
    bool device_only_;
};
