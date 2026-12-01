// The cloud's sign-in a Switch keeps on its SD card (protocol 4), sealed
// with a key only this console has: AES-256-GCM under a key made from the
// console's own (device-unique) key through the security processor. A
// copy of the SD card alone doesn't open it.
#pragma once

#include "util.hpp"

#include <string>

/// This console's 32-byte key for sealing (platform code: SPL on a
/// Switch, a fixed key in the host tests). `strong`: made by the security
/// processor (else from the console's ids, which other homebrew on it
/// could read too).
bool device_key(uint8_t out[32], bool& strong);

/// `LNS1` + nonce + ciphertext + tag.
bool seal(const std::string& plain, Bytes& out);
bool unseal(const Bytes& sealed, std::string& plain);

/// Sealed into a file and back (false when missing or not this console's).
bool seal_to_file(const std::string& plain, const std::string& path);
bool unseal_file(const std::string& path, std::string& plain);
