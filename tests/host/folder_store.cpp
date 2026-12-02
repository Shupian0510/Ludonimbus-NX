#include "folder_store.hpp"

#include <filesystem>
#include <fstream>

namespace fs = std::filesystem;

std::vector<LocalGame> FolderStore::games() {
    std::vector<LocalGame> out;
    std::error_code ec;
    for (const auto& e : fs::directory_iterator(root_, ec)) {
        LocalGame g;
        if (!e.is_directory() || !parse_title(e.path().filename().string(), g.title)) continue;
        g.account = fs::is_directory(e.path() / "nxsave");
        g.device = fs::is_directory(e.path() / "nxdevice");
        if (g.account || (g.device && device_only_)) out.push_back(g);
    }
    return out;
}

bool FolderStore::read(uint64_t title, Files& out, std::string& err) {
    out.clear();
    fs::path base = fs::path(root_) / title_hex(title);
    for (const auto& [sub, root] : {std::pair<std::string, std::string>{"nxsave", save_root(title)}, {"nxdevice", device_root(title)}}) {
        fs::path dir = base / sub;
        if (!fs::is_directory(dir)) continue;
        for (const auto& e : fs::recursive_directory_iterator(dir)) {
            if (!e.is_regular_file()) continue;
            std::ifstream in(e.path(), std::ios::binary);
            Bytes data((std::istreambuf_iterator<char>(in)), {});
            out.emplace_back(root + "/" + fs::relative(e.path(), dir).generic_string(), std::move(data));
        }
    }
    (void)err;
    return true;
}

bool FolderStore::write(uint64_t title, const Files& files, std::string& err) {
    fs::path base = fs::path(root_) / title_hex(title);
    for (const auto& [sub, root] : {std::pair<std::string, std::string>{"nxsave", save_root(title)}, {"nxdevice", device_root(title)}}) {
        std::string prefix = root + "/";
        bool any = false;
        for (const auto& f : files) any |= f.first.rfind(prefix, 0) == 0;
        if (!any) continue;
        fs::path dir = base / sub;
        fs::remove_all(dir);
        for (const auto& f : files) {
            if (f.first.rfind(prefix, 0) != 0) continue;
            fs::path p = dir / f.first.substr(prefix.size());
            fs::create_directories(p.parent_path());
            std::ofstream o(p, std::ios::binary);
            o.write((const char*)f.second.data(), (std::streamsize)f.second.size());
            if (!o) {
                err = "can't write " + p.string();
                return false;
            }
        }
    }
    return true;
}
