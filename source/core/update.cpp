#include "update.hpp"

#include "strings.hpp"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <jansson.h>
#include <sys/stat.h>

namespace {

const char* const LATEST = "https://api.github.com/repos/Shupian0510/Ludonimbus-NX/releases/latest";
/// Where a release's files are: nothing from elsewhere is installed.
const std::string FILES = "https://github.com/Shupian0510/Ludonimbus-NX/releases/download/";
const std::string PROGRAM = "ludonimbus.nro";
/// No build of this app comes near it (0.3.0 is 9 MB).
const size_t LARGEST = 64 * 1024 * 1024;

bool numbers(const std::string& v, int out[3]) {
    int end = 0;
    if (sscanf(v.c_str(), "%d.%d.%d%n", &out[0], &out[1], &out[2], &end) != 3) return false;
    return (size_t)end == v.size() && out[0] >= 0 && out[1] >= 0 && out[2] >= 0;
}

std::string str(json_t* o, const char* key) {
    const char* v = json_string_value(json_object_get(o, key));
    return v ? v : "";
}

bool exists(const std::string& path) {
    struct stat st;
    return stat(path.c_str(), &st) == 0;
}

bool read_file(const std::string& path, Bytes& out) {
    FILE* f = fopen(path.c_str(), "rb");
    if (!f) return false;
    out.clear();
    static uint8_t buf[64 * 1024];
    size_t n;
    while ((n = fread(buf, 1, sizeof buf, f)) > 0) out.insert(out.end(), buf, buf + n);
    bool ok = !ferror(f);
    fclose(f);
    return ok;
}

std::string old_path(const std::string& program) {
    return program + ".old";
}

}  // namespace

bool newer_version(const std::string& version, const std::string& than) {
    int a[3], b[3];
    if (!numbers(version, a) || !numbers(than, b)) return false;
    for (int i = 0; i < 3; i++)
        if (a[i] != b[i]) return a[i] > b[i];
    return false;
}

bool parse_release(const std::string& json, Release& out, std::string& error) {
    out = Release();
    json_error_t err;
    json_t* j = json_loadb(json.data(), json.size(), 0, &err);
    if (!j) {
        error = text::UPDATE_BAD_ANSWER();
        return false;
    }
    std::string tag = str(j, "tag_name");
    int v[3];
    bool ours = !json_is_true(json_object_get(j, "draft")) && !json_is_true(json_object_get(j, "prerelease")) && !tag.empty() && tag[0] == 'v' &&
                numbers(tag.substr(1), v);
    if (ours) out.version = tag.substr(1);
    size_t i;
    json_t* a;
    json_array_foreach(json_object_get(j, "assets"), i, a) {
        if (!ours || str(a, "name") != PROGRAM) continue;
        std::string url = str(a, "browser_download_url"), digest = str(a, "digest");
        json_int_t size = json_integer_value(json_object_get(a, "size"));
        if (url.rfind(FILES, 0) != 0 || size <= 0 || (size_t)size > LARGEST) continue;
        if (digest.rfind("sha256:", 0) != 0 || digest.size() != 7 + 64) continue;
        out.url = url;
        out.size = (size_t)size;
        out.sha256 = digest.substr(7);
    }
    json_decref(j);
    if (out.url.empty()) {
        error = text::UPDATE_BAD_ANSWER();
        return false;
    }
    return true;
}

bool latest_release(Http& http, Release& out, std::string& error) {
    HttpRequest r;
    r.url = LATEST;
    r.headers = {{"Accept", "application/vnd.github+json"}};
    r.follow = true;
    HttpResult got = http.send(r);
    if (got.status != 200) {
        error = got.status ? text::update_no_answer("GitHub " + std::to_string(got.status)) : text::update_no_answer(got.error);
        return false;
    }
    return parse_release(got.text(), out, error);
}

bool is_release_program(const Bytes& b, const Release& r) {
    if (b.size() != r.size || b.size() < 0x80 || memcmp(b.data() + 0x10, "NRO0", 4) != 0) return false;
    return sha256_hex(b.data(), b.size()) == r.sha256;
}

bool download_release(Http& http, const Release& r, Bytes& out, std::string& error) {
    HttpRequest q;
    q.url = r.url;
    q.follow = true;
    HttpResult got = http.send(q);
    if (got.status != 200) {
        error = got.status ? text::update_no_answer("GitHub " + std::to_string(got.status)) : text::update_no_answer(got.error);
        return false;
    }
    if (!is_release_program(got.body, r)) {
        error = text::UPDATE_DAMAGED();
        return false;
    }
    out = std::move(got.body);
    return true;
}

std::string update_path(const std::string& program) {
    return program + ".new";
}

bool stage_update(const std::string& program, const Bytes& b, const Release& r, std::string& error) {
    std::string to = update_path(program);
    remove(to.c_str());
    FILE* f = fopen(to.c_str(), "wb");
    bool ok = f != nullptr;
    if (f) {
        ok = fwrite(b.data(), 1, b.size(), f) == b.size();
        ok = fclose(f) == 0 && ok;
    }
    Bytes back;
    if (!ok || !read_file(to, back) || !is_release_program(back, r)) {
        remove(to.c_str());
        error = text::UPDATE_CANT_WRITE();
        return false;
    }
    return true;
}

bool apply_update(const std::string& program) {
    std::string with = update_path(program), old = old_path(program);
    if (!exists(with) || !exists(program)) return false;
    // The SD card's file system doesn't rename onto a file that is there.
    remove(old.c_str());
    if (rename(program.c_str(), old.c_str()) != 0) return false;
    if (rename(with.c_str(), program.c_str()) != 0) {
        rename(old.c_str(), program.c_str());
        return false;
    }
    remove(old.c_str());
    return true;
}

bool tidy_update(const std::string& program) {
    std::string with = update_path(program), old = old_path(program);
    bool failed = exists(with);
    if (failed) remove(with.c_str());
    if (exists(program) && exists(old)) remove(old.c_str());
    return failed;
}
