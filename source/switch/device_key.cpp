// This console's key for sealing the cloud's sign-in (core/sealed.hpp): a
// fixed block encrypted by the security processor under a key derived from
// this console's own device key, hashed. The same on every start of this
// console and on no other; never written anywhere. If the security
// processor can't be asked, a key from the console's ids instead.
#include "core/sealed.hpp"

#include <cstring>
#include <mutex>
#include <switch.h>

namespace {

// Arbitrary, fixed: what the key is derived from.
const uint8_t WRAPPED_KEK[16] = {0x4c, 0x75, 0x64, 0x6f, 0x6e, 0x69, 0x6d, 0x62, 0x75, 0x73, 0x2d, 0x6b, 0x65, 0x6b, 0x2d, 0x31};
const uint8_t WRAPPED_KEY[16] = {0x4c, 0x75, 0x64, 0x6f, 0x6e, 0x69, 0x6d, 0x62, 0x75, 0x73, 0x2d, 0x6b, 0x65, 0x79, 0x2d, 0x31};
const char BLOCK[33] = "Ludonimbus settings sealing v1..";

bool from_spl(uint8_t out[32]) {
    if (R_FAILED(splCryptoInitialize())) return false;
    bool ok = false;
    uint8_t sealed_kek[16];
    u32 slot = 0;
    // Option 1: derived from this console's device key.
    if (R_SUCCEEDED(splCryptoGenerateAesKek(WRAPPED_KEK, 0, 1, sealed_kek)) && R_SUCCEEDED(splCryptoLockAesEngine(&slot))) {
        uint8_t ctr[16] = {0}, enc[32];
        if (R_SUCCEEDED(splCryptoLoadAesKey(sealed_kek, WRAPPED_KEY, slot)) && R_SUCCEEDED(splCryptoCryptAesCtr(BLOCK, enc, 32, slot, ctr))) {
            sha256(enc, 32, out);
            ok = true;
        }
        splCryptoUnlockAesEngine(slot);
    }
    splCryptoExit();
    return ok;
}

bool from_ids(uint8_t out[32]) {
    u64 device_id = 0;
    if (R_SUCCEEDED(splInitialize())) {
        splGetConfig(SplConfigItem_DeviceId, &device_id);
        splExit();
    }
    SetSysSerialNumber serial{};
    if (R_SUCCEEDED(setsysInitialize())) {
        setsysGetSerialNumber(&serial);
        setsysExit();
    }
    std::string material = std::string(BLOCK) + std::to_string(device_id) + serial.number;
    sha256((const uint8_t*)material.data(), material.size(), out);
    return device_id != 0 || serial.number[0];
}

}  // namespace

bool device_key(uint8_t out[32], bool& strong) {
    static std::mutex lock;
    static bool made = false, made_strong = false, made_ok = false;
    static uint8_t key[32];
    std::lock_guard<std::mutex> guard(lock);
    if (!made) {
        made = true;
        made_strong = from_spl(key);
        made_ok = made_strong || from_ids(key);
    }
    memcpy(out, key, 32);
    strong = made_strong;
    return made_ok;
}
