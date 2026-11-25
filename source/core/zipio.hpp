// Just enough zip for exchanging one game's saves with the PC: writing
// stored entries, reading stored and deflated ones (no zip64, no
// encryption). Saves are small, so everything stays in memory.
#pragma once

#include "util.hpp"

Bytes zip_write(const Files& files);
bool zip_read(const uint8_t* data, size_t size, Files& out, std::string& err);
