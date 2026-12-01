#include "util.hpp"

#include <algorithm>
#include <cstdio>
#include <ctime>
#include <mbedtls/base64.h>
#include <mbedtls/md.h>
#include <mbedtls/sha256.h>
#include <mutex>
#include <sys/time.h>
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

void sha256(const uint8_t* p, size_t n, uint8_t out[32]) {
    mbedtls_sha256_ret(p, n, out, 0);
}

std::string sha256_hex(const uint8_t* p, size_t n) {
    unsigned char out[32];
    mbedtls_sha256_ret(p, n, out, 0);
    return hex(out, sizeof out);
}

void hmac_sha256(const uint8_t* key, size_t key_len, const uint8_t* data, size_t len, uint8_t out[32]) {
    mbedtls_md_hmac(mbedtls_md_info_from_type(MBEDTLS_MD_SHA256), key, key_len, data, len, out);
}

std::string base64(const uint8_t* p, size_t n) {
    size_t need = 0;
    mbedtls_base64_encode(nullptr, 0, &need, p, n);
    std::string out(need, '\0');
    size_t written = 0;
    mbedtls_base64_encode((unsigned char*)&out[0], need, &written, p, n);
    out.resize(written);
    return out;
}

int64_t now_ms() {
    timeval tv;
    gettimeofday(&tv, nullptr);
    int64_t ms = (int64_t)tv.tv_sec * 1000 + tv.tv_usec / 1000;
#ifdef __SWITCH__
    // The clock may only count seconds: add the milliseconds since that
    // second began from the system tick.
    static int64_t base_s = 0;
    static uint64_t base_tick = 0;
    if (tv.tv_usec == 0) {
        uint64_t tick = armGetSystemTick();
        if (base_s != tv.tv_sec) {
            base_s = tv.tv_sec;
            base_tick = tick;
        }
        int64_t extra = (int64_t)(armTicksToNs(tick - base_tick) / 1000000ULL);
        ms = (int64_t)tv.tv_sec * 1000 + (extra < 1000 ? extra : 999);
    }
#endif
    return ms;
}

std::string ulid() {
    static const char* crockford = "0123456789ABCDEFGHJKMNPQRSTVWXYZ";
    static std::mutex lock;
    static uint8_t last[16] = {0};
    std::lock_guard<std::mutex> guard(lock);
    uint8_t b[16];
    uint64_t ms = (uint64_t)now_ms();
    for (int i = 0; i < 6; i++) b[i] = (uint8_t)(ms >> (8 * (5 - i)));
    random_bytes(b + 6, 10);
    // Not after the last one (the same millisecond, or the clock went
    // back): the last one plus one.
    if (std::lexicographical_compare(b, b + 16, last, last + 16) || std::equal(b, b + 16, last)) {
        std::copy(last, last + 16, b);
        for (int i = 15; i >= 0 && ++b[i] == 0; i--) {
        }
    }
    std::copy(b, b + 16, last);
    // 128 bits as 26 base-32 digits, the first one carrying 3 bits.
    std::string out(26, '0');
    for (int i = 25; i >= 0; i--) {
        int bit = (25 - i) * 5;  // from the low end
        unsigned v = 0;
        for (int k = 0; k < 5; k++) {
            int pos = bit + k;
            if (pos >= 128) break;
            if (b[15 - pos / 8] & (1 << (pos % 8))) v |= 1u << k;
        }
        out[i] = crockford[v];
    }
    return out;
}

std::string amz_date(int64_t ms) {
    time_t t = (time_t)(ms / 1000);
    struct tm tm;
    gmtime_r(&t, &tm);
    char buf[20];
    strftime(buf, sizeof buf, "%Y%m%dT%H%M%SZ", &tm);
    return buf;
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

std::string uri_encode(const std::string& s, bool keep_slash) {
    std::string out;
    char buf[4];
    for (unsigned char c : s) {
        if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~' || (keep_slash && c == '/')) {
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
