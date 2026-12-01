// The sealing key in the host tests: a fixed one (a Switch makes its own,
// see source/switch/device_key.cpp).
#include "sealed.hpp"

#include <cstring>

bool device_key(uint8_t out[32], bool& strong) {
    static const char* fixed = "ludonimbus host test sealing key";
    memcpy(out, fixed, 32);
    strong = false;
    return true;
}
