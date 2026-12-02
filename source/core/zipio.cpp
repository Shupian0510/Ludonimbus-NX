#include "zipio.hpp"

#include <cstring>
#include <zlib.h>

namespace {

void put16(Bytes& b, uint16_t v) {
    b.push_back((uint8_t)v);
    b.push_back((uint8_t)(v >> 8));
}

void put32(Bytes& b, uint32_t v) {
    for (int i = 0; i < 4; i++) b.push_back((uint8_t)(v >> (8 * i)));
}

uint16_t get16(const uint8_t* p) {
    return (uint16_t)(p[0] | (p[1] << 8));
}

uint32_t get32(const uint8_t* p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

// 1980-01-01, the earliest date a zip can hold.
const uint16_t DOS_DATE = 0x21;
// Names are UTF-8.
const uint16_t FLAG_UTF8 = 0x0800;

}  // namespace

Bytes zip_write(const Files& files, const std::string& comment) {
    Bytes out, central;
    for (const auto& f : files) {
        uint32_t crc = crc32_of(f.second.data(), f.second.size());
        uint32_t size = (uint32_t)f.second.size();
        uint32_t offset = (uint32_t)out.size();
        put32(out, 0x04034b50);
        put16(out, 20);
        put16(out, FLAG_UTF8);
        put16(out, 0);  // stored
        put16(out, 0);
        put16(out, DOS_DATE);
        put32(out, crc);
        put32(out, size);
        put32(out, size);
        put16(out, (uint16_t)f.first.size());
        put16(out, 0);
        out.insert(out.end(), f.first.begin(), f.first.end());
        out.insert(out.end(), f.second.begin(), f.second.end());

        put32(central, 0x02014b50);
        put16(central, 20);
        put16(central, 20);
        put16(central, FLAG_UTF8);
        put16(central, 0);
        put16(central, 0);
        put16(central, DOS_DATE);
        put32(central, crc);
        put32(central, size);
        put32(central, size);
        put16(central, (uint16_t)f.first.size());
        put16(central, 0);
        put16(central, 0);
        put16(central, 0);
        put16(central, 0);
        put32(central, 0);
        put32(central, offset);
        central.insert(central.end(), f.first.begin(), f.first.end());
    }
    uint32_t cd_offset = (uint32_t)out.size();
    out.insert(out.end(), central.begin(), central.end());
    put32(out, 0x06054b50);
    put16(out, 0);
    put16(out, 0);
    put16(out, (uint16_t)files.size());
    put16(out, (uint16_t)files.size());
    put32(out, (uint32_t)central.size());
    put32(out, cd_offset);
    size_t clen = comment.size() < 65535 ? comment.size() : 65535;
    put16(out, (uint16_t)clen);
    out.insert(out.end(), comment.begin(), comment.begin() + clen);
    return out;
}

std::string zip_comment(const uint8_t* data, size_t size) {
    if (size < 22) return "";
    size_t stop = size > 22 + 65535 ? size - 22 - 65535 : 0;
    for (size_t i = size - 22 + 1; i-- > stop;) {
        if (get32(data + i) == 0x06054b50) {
            size_t len = get16(data + i + 20);
            if (i + 22 + len > size) return "";
            return std::string((const char*)data + i + 22, len);
        }
    }
    return "";
}

static bool inflate_raw(const uint8_t* in, size_t in_size, Bytes& out, size_t expected) {
    out.assign(expected, 0);
    z_stream z;
    memset(&z, 0, sizeof z);
    if (inflateInit2(&z, -15) != Z_OK) return false;
    z.next_in = (Bytef*)in;
    z.avail_in = (uInt)in_size;
    z.next_out = out.data();
    z.avail_out = (uInt)expected;
    int r = inflate(&z, Z_FINISH);
    inflateEnd(&z);
    return r == Z_STREAM_END && z.total_out == expected;
}

bool zip_read(const uint8_t* data, size_t size, Files& out, std::string& err) {
    out.clear();
    if (size < 22) {
        err = "not a zip";
        return false;
    }
    // The end of central directory record, searched from the end.
    size_t eocd = size;
    size_t stop = size > 22 + 65535 ? size - 22 - 65535 : 0;
    for (size_t i = size - 22 + 1; i-- > stop;) {
        if (get32(data + i) == 0x06054b50) {
            eocd = i;
            break;
        }
    }
    if (eocd == size) {
        err = "not a zip";
        return false;
    }
    uint16_t count = get16(data + eocd + 10);
    uint32_t cd = get32(data + eocd + 16);
    size_t p = cd;
    for (uint16_t i = 0; i < count; i++) {
        if (p + 46 > size || get32(data + p) != 0x02014b50) {
            err = "bad central directory";
            return false;
        }
        uint16_t method = get16(data + p + 10);
        uint32_t crc = get32(data + p + 16);
        uint32_t csize = get32(data + p + 20);
        uint32_t usize = get32(data + p + 24);
        uint16_t nlen = get16(data + p + 28), xlen = get16(data + p + 30), clen = get16(data + p + 32);
        uint32_t local = get32(data + p + 42);
        if (p + 46 + nlen > size) {
            err = "bad central directory";
            return false;
        }
        std::string name((const char*)data + p + 46, nlen);
        p += 46 + nlen + xlen + clen;
        if (!name.empty() && name.back() == '/') continue;
        if (local + 30 > size || get32(data + local) != 0x04034b50) {
            err = "bad entry " + name;
            return false;
        }
        size_t start = local + 30 + get16(data + local + 26) + get16(data + local + 28);
        if (start + csize > size) {
            err = "truncated entry " + name;
            return false;
        }
        Bytes contents;
        if (method == 0) {
            contents.assign(data + start, data + start + csize);
        } else if (method == 8) {
            if (!inflate_raw(data + start, csize, contents, usize)) {
                err = "can't inflate " + name;
                return false;
            }
        } else {
            err = "unsupported compression in " + name;
            return false;
        }
        if (crc32_of(contents.data(), contents.size()) != crc) {
            err = "checksum mismatch in " + name;
            return false;
        }
        out.emplace_back(std::move(name), std::move(contents));
    }
    return true;
}
