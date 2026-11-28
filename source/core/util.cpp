#include "util.hpp"

#include <algorithm>
#include <cstdio>
#include <mbedtls/sha256.h>
#include <zlib.h>

#ifdef __SWITCH__
#include <switch.h>
#else
#include <sys/random.h>
#endif

std::string hex(const uint8_t* p, size_t n) {
    static const char* digits = "0123456789abcdef";
    std::string out;
    out.reserve(n * 2);
    for (size_t i = 0; i < n; i++) {
        out += digits[p[i] >> 4];
        out += digits[p[i] & 15];
    }
    return out;
}

std::string sha256_hex(const uint8_t* p, size_t n) {
    unsigned char out[32];
    mbedtls_sha256_ret(p, n, out, 0);
    return hex(out, sizeof out);
}

uint32_t crc32_of(const uint8_t* p, size_t n) {
    return (uint32_t)crc32(0L, p, (uInt)n);
}

void random_bytes(void* buf, size_t n) {
#ifdef __SWITCH__
    randomGet(buf, n);
#else
    auto* b = (uint8_t*)buf;
    while (n > 0) {
        ssize_t got = getrandom(b, n, 0);
        if (got <= 0) continue;
        b += got;
        n -= (size_t)got;
    }
#endif
}

std::string title_hex(uint64_t title) {
    char buf[17];
    snprintf(buf, sizeof buf, "%016llx", (unsigned long long)title);
    return buf;
}

bool parse_title(const std::string& s, uint64_t& out) {
    if (s.size() != 16) return false;
    uint64_t v = 0;
    for (char c : s) {
        int d;
        if (c >= '0' && c <= '9') d = c - '0';
        else if (c >= 'a' && c <= 'f') d = c - 'a' + 10;
        else if (c >= 'A' && c <= 'F') d = c - 'A' + 10;
        else return false;
        v = (v << 4) | (uint64_t)d;
    }
    out = v;
    return true;
}

std::string save_root(uint64_t title) {
    return "nxsave-" + title_hex(title);
}

std::string device_root(uint64_t title) {
    return "nxdevice-" + title_hex(title);
}

std::string ascii_only(const std::string& s) {
    std::string out;
    bool gap = false;
    for (unsigned char c : s) {
        if (c >= 0x20 && c < 0x7f) {
            if (gap && !out.empty() && out.back() != ' ' && c != ' ') out += ' ';
            gap = false;
            out += (char)c;
        } else {
            gap = true;
        }
    }
    size_t a = out.find_first_not_of(' '), b = out.find_last_not_of(' ');
    return a == std::string::npos ? "" : out.substr(a, b - a + 1);
}

std::string url_encode(const std::string& s) {
    std::string out;
    char buf[4];
    for (unsigned char c : s) {
        if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') {
            out += (char)c;
        } else {
            snprintf(buf, sizeof buf, "%%%02X", c);
            out += buf;
        }
    }
    return out;
}

std::string save_fingerprint(const Files& files) {
    std::vector<std::string> lines;
    lines.reserve(files.size());
    char buf[64];
    for (const auto& f : files) {
        snprintf(buf, sizeof buf, "\t%zu\t%08x", f.second.size(), crc32_of(f.second.data(), f.second.size()));
        lines.push_back(f.first + buf);
    }
    std::sort(lines.begin(), lines.end());
    std::string all;
    for (const auto& l : lines) all += l + "\n";
    return sha256_hex((const uint8_t*)all.data(), all.size()).substr(0, 32);
}
