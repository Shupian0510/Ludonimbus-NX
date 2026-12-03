// The app's own updates: what GitHub has as the latest release, whether it
// is newer, the file checked against the release's size and SHA-256, and
// the program on the SD card replaced by it. Nothing here needs a Switch
// (tests/host/unit.cpp).
#pragma once

#include "http.hpp"
#include "util.hpp"

#include <string>

struct Release {
    /// `0.4.0`, without the tag's `v`.
    std::string version;
    /// The program, `ludonimbus.nro`.
    std::string url;
    size_t size = 0;
    /// Lowercase hex, as GitHub computed it when the file was uploaded.
    std::string sha256;
};

/// Whether `version` comes after `than` (`0.10.0` after `0.9.9`). False when
/// either isn't three numbers.
bool newer_version(const std::string& version, const std::string& than);

/// GitHub's answer about a release. False (with `error`) when it has no
/// program of ours to install: a draft, a file from elsewhere, no checksum.
bool parse_release(const std::string& json, Release& out, std::string& error);

/// Ask GitHub for the latest release.
bool latest_release(Http& http, Release& out, std::string& error);

/// Download a release's program and check it.
bool download_release(Http& http, const Release& r, Bytes& out, std::string& error);

/// Whether these bytes are the release's program: its size, its SHA-256,
/// and a Switch program at all.
bool is_release_program(const Bytes& b, const Release& r);

/// The new program, next to the one it will replace.
std::string update_path(const std::string& program);

/// Write the downloaded program next to the one that runs, and read it back
/// to see the SD card kept it whole. Nothing is replaced yet.
bool stage_update(const std::string& program, const Bytes& b, const Release& r, std::string& error);

/// Put the staged program in the place of `program`, which no one may have
/// open. When that fails the old one is put back.
bool apply_update(const std::string& program);

/// At start: remove what an earlier update left. True when one was staged
/// and didn't make it.
bool tidy_update(const std::string& program);
