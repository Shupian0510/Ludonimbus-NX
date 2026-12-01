#include "sealed.hpp"

#include <cstdio>
#include <cstring>
#include <mbedtls/gcm.h>

namespace {

const char MAGIC[4] = {'L', 'N', 'S', '1'};
const size_t NONCE = 12, TAG = 16;

}  // namespace

bool seal(const std::string& plain, Bytes& out) {
    uint8_t key[32];
    bool strong = false;
    if (!device_key(key, strong)) return false;
    uint8_t nonce[NONCE];
    random_bytes(nonce, NONCE);
    out.assign(MAGIC, MAGIC + 4);
    out.insert(out.end(), nonce, nonce + NONCE);
    size_t at = out.size();
    out.resize(at + plain.size() + TAG);
    mbedtls_gcm_context gcm;
    mbedtls_gcm_init(&gcm);
    int r = mbedtls_gcm_setkey(&gcm, MBEDTLS_CIPHER_ID_AES, key, 256);
    if (r == 0) {
        r = mbedtls_gcm_crypt_and_tag(&gcm, MBEDTLS_GCM_ENCRYPT, plain.size(), nonce, NONCE, (const uint8_t*)MAGIC, 4, (const uint8_t*)plain.data(),
                                      out.data() + at, TAG, out.data() + at + plain.size());
    }
    mbedtls_gcm_free(&gcm);
    memset(key, 0, sizeof key);
    return r == 0;
}

bool unseal(const Bytes& sealed, std::string& plain) {
    if (sealed.size() < 4 + NONCE + TAG || memcmp(sealed.data(), MAGIC, 4) != 0) return false;
    uint8_t key[32];
    bool strong = false;
    if (!device_key(key, strong)) return false;
    size_t len = sealed.size() - 4 - NONCE - TAG;
    const uint8_t* nonce = sealed.data() + 4;
    const uint8_t* cipher = nonce + NONCE;
    std::string out(len, '\0');
    mbedtls_gcm_context gcm;
    mbedtls_gcm_init(&gcm);
    int r = mbedtls_gcm_setkey(&gcm, MBEDTLS_CIPHER_ID_AES, key, 256);
    if (r == 0) r = mbedtls_gcm_auth_decrypt(&gcm, len, nonce, NONCE, (const uint8_t*)MAGIC, 4, cipher + len, TAG, cipher, (uint8_t*)&out[0]);
    mbedtls_gcm_free(&gcm);
    memset(key, 0, sizeof key);
    if (r != 0) return false;
    plain.swap(out);
    return true;
}

bool seal_to_file(const std::string& plain, const std::string& path) {
    Bytes data;
    if (!seal(plain, data)) return false;
    std::string tmp = path + ".tmp";
    FILE* f = fopen(tmp.c_str(), "wb");
    if (!f) return false;
    bool ok = fwrite(data.data(), 1, data.size(), f) == data.size();
    ok &= fclose(f) == 0;
    if (!ok) {
        remove(tmp.c_str());
        return false;
    }
    remove(path.c_str());
    return rename(tmp.c_str(), path.c_str()) == 0;
}

bool unseal_file(const std::string& path, std::string& plain) {
    FILE* f = fopen(path.c_str(), "rb");
    if (!f) return false;
    Bytes data;
    uint8_t buf[4096];
    size_t n;
    while ((n = fread(buf, 1, sizeof buf, f)) > 0) data.insert(data.end(), buf, buf + n);
    fclose(f);
    return unseal(data, plain);
}
