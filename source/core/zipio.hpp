// Just enough zip for exchanging one game's saves with the PC: writing
// stored entries, reading stored and deflated ones (no zip64, no
// encryption). Saves are small, so everything stays in memory.
#pragma once

#include "util.hpp"

/// `comment`: the archive's comment (an inbox backup carries its upload's
/// query there, docs/nx-protocol.md).
Bytes zip_write(const Files& files, const std::string& comment = "");
bool zip_read(const uint8_t* data, size_t size, Files& out, std::string& err);
/// The archive's comment ("" when it has none or isn't a zip).
std::string zip_comment(const uint8_t* data, size_t size);
