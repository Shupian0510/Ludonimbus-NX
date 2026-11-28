// Small helpers shared by the Switch app and the host tests.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

using Bytes = std::vector<uint8_t>;
/// Save files: `nxsave-<title id>/…` or `nxdevice-<title id>/…` → contents.
using Files = std::vector<std::pair<std::string, Bytes>>;

std::string hex(const uint8_t* p, size_t n);
std::string sha256_hex(const uint8_t* p, size_t n);
uint32_t crc32_of(const uint8_t* p, size_t n);

/// Random bytes from the system (the Switch's CSRNG, getrandom on Linux).
void random_bytes(void* buf, size_t n);

/// A Switch title id as 16 lowercase hex digits, and back.
std::string title_hex(uint64_t title);
bool parse_title(const std::string& s, uint64_t& out);

/// The two path roots of a game's saves (docs/nx-protocol.md).
std::string save_root(uint64_t title);    // nxsave-<title id>
std::string device_root(uint64_t title);  // nxdevice-<title id>

std::string url_encode(const std::string& s);
/// `s` with everything but printable ASCII dropped (runs of other
/// characters become one space), trimmed.
std::string ascii_only(const std::string& s);

/// A fingerprint of a save's contents (paths, sizes, CRC32s): changes when
/// any file is added, removed or changed. Kept per game after each sync to
/// tell whether the Switch's saves changed since.
std::string save_fingerprint(const Files& files);
