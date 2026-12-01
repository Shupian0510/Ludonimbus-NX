#include "net.hpp"

#include <algorithm>
#include <arpa/inet.h>
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <jansson.h>
#include <mbedtls/ctr_drbg.h>
#include <mbedtls/error.h>
#include <mbedtls/net_sockets.h>
#include <mbedtls/ssl.h>
#include <mbedtls/x509_crt.h>
#include <netdb.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

namespace {

const int DISCOVERY_PORT = 47717;
const char* DISCOVER = "LUDONIMBUS_DISCOVER";

int entropy(void*, unsigned char* out, size_t len) {
    random_bytes(out, len);
    return 0;
}

int bio_send(void* ctx, const unsigned char* buf, size_t len) {
    int fd = *(int*)ctx;
    ssize_t n = send(fd, buf, len, 0);
    if (n < 0) return (errno == EAGAIN || errno == EWOULDBLOCK) ? MBEDTLS_ERR_SSL_WANT_WRITE : MBEDTLS_ERR_NET_SEND_FAILED;
    return (int)n;
}

int bio_recv(void* ctx, unsigned char* buf, size_t len) {
    int fd = *(int*)ctx;
    ssize_t n = recv(fd, buf, len, 0);
    if (n < 0) return (errno == EAGAIN || errno == EWOULDBLOCK) ? MBEDTLS_ERR_SSL_TIMEOUT : MBEDTLS_ERR_NET_RECV_FAILED;
    return (int)n;
}

int connect_to(const std::string& host, int port, int connect_ms, std::string& err) {
    addrinfo hints{}, *res = nullptr;
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    char port_s[8];
    snprintf(port_s, sizeof port_s, "%d", port);
    if (getaddrinfo(host.c_str(), port_s, &hints, &res) != 0 || !res) {
        err = "can't find " + host;
        return -1;
    }
    int fd = socket(res->ai_family, res->ai_socktype, res->ai_protocol);
    if (fd < 0) {
        freeaddrinfo(res);
        err = "no socket";
        return -1;
    }
    // Connect without blocking, waiting only `connect_ms` for the PC: one
    // that is off or gone never answers.
    int flags = fcntl(fd, F_GETFL, 0);
    fcntl(fd, F_SETFL, flags | O_NONBLOCK);
    int r = connect(fd, res->ai_addr, res->ai_addrlen);
    if (r != 0 && errno == EINPROGRESS) {
        pollfd p{fd, POLLOUT, 0};
        r = poll(&p, 1, connect_ms);
        if (r > 0) {
            int so_error = 0;
            socklen_t len = sizeof so_error;
            getsockopt(fd, SOL_SOCKET, SO_ERROR, &so_error, &len);
            r = so_error == 0 ? 0 : -1;
            errno = so_error;
        } else {
            if (r == 0) errno = ETIMEDOUT;
            r = -1;
        }
    }
    if (r != 0) {
        err = "can't connect to " + host + ":" + port_s + " (" + strerror(errno) + ")";
        close(fd);
        freeaddrinfo(res);
        return -1;
    }
    fcntl(fd, F_SETFL, flags);
    // The PC answers at once, except for an upload: it checks the cloud's
    // newest version first (a few seconds on a slow cloud).
    timeval tv{60, 0};
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv);
    freeaddrinfo(res);
    return fd;
}

std::string tls_error(int code) {
    char buf[160];
    mbedtls_strerror(code, buf, sizeof buf);
    return buf;
}

/// Split a raw HTTP response into status and body (Content-Length or chunked).
bool parse_response(const Bytes& raw, HttpResponse& out) {
    static const char* sep = "\r\n\r\n";
    auto it = std::search(raw.begin(), raw.end(), sep, sep + 4);
    if (it == raw.end()) return false;
    std::string head(raw.begin(), it);
    Bytes body(it + 4, raw.end());
    if (sscanf(head.c_str(), "HTTP/1.%*d %d", &out.status) != 1) return false;
    std::string lower = head;
    for (auto& c : lower) c = (char)tolower((unsigned char)c);
    if (lower.find("transfer-encoding: chunked") != std::string::npos) {
        Bytes plain;
        size_t p = 0;
        while (p < body.size()) {
            size_t eol = p;
            while (eol + 1 < body.size() && !(body[eol] == '\r' && body[eol + 1] == '\n')) eol++;
            unsigned long n = strtoul(std::string(body.begin() + p, body.begin() + eol).c_str(), nullptr, 16);
            p = eol + 2;
            if (n == 0 || p + n > body.size()) break;
            plain.insert(plain.end(), body.begin() + p, body.begin() + p + n);
            p += n + 2;
        }
        body.swap(plain);
    } else {
        size_t at = lower.find("content-length:");
        if (at != std::string::npos) {
            size_t n = strtoul(lower.c_str() + at + 15, nullptr, 10);
            if (n < body.size()) body.resize(n);
        }
    }
    out.body.swap(body);
    return true;
}

}  // namespace

HttpResponse https_request(const std::string& host, int port, const std::string& method, const std::string& path,
                           const std::string& pin, const std::string& token, const Bytes& body, const char* content_type, int connect_ms) {
    HttpResponse out;
    int fd = connect_to(host, port, connect_ms, out.error);
    if (fd < 0) return out;

    mbedtls_ssl_context ssl;
    mbedtls_ssl_config conf;
    mbedtls_ctr_drbg_context drbg;
    mbedtls_ssl_init(&ssl);
    mbedtls_ssl_config_init(&conf);
    mbedtls_ctr_drbg_init(&drbg);
    Bytes raw;
    int r = mbedtls_ctr_drbg_seed(&drbg, entropy, nullptr, (const unsigned char*)"ludonimbus-nx", 13);
    if (r == 0) r = mbedtls_ssl_config_defaults(&conf, MBEDTLS_SSL_IS_CLIENT, MBEDTLS_SSL_TRANSPORT_STREAM, MBEDTLS_SSL_PRESET_DEFAULT);
    if (r == 0) {
        // The certificate is self-signed: checked below by its fingerprint.
        mbedtls_ssl_conf_authmode(&conf, MBEDTLS_SSL_VERIFY_OPTIONAL);
        mbedtls_ssl_conf_rng(&conf, mbedtls_ctr_drbg_random, &drbg);
        mbedtls_ssl_conf_min_version(&conf, MBEDTLS_SSL_MAJOR_VERSION_3, MBEDTLS_SSL_MINOR_VERSION_3);
        r = mbedtls_ssl_setup(&ssl, &conf);
    }
    if (r == 0) r = mbedtls_ssl_set_hostname(&ssl, "ludonimbus.local");
    if (r == 0) {
        mbedtls_ssl_set_bio(&ssl, &fd, bio_send, bio_recv, nullptr);
        while ((r = mbedtls_ssl_handshake(&ssl)) == MBEDTLS_ERR_SSL_WANT_READ || r == MBEDTLS_ERR_SSL_WANT_WRITE) {
        }
    }
    if (r != 0) {
        out.error = "secure connection failed: " + tls_error(r);
    } else {
        const mbedtls_x509_crt* cert = mbedtls_ssl_get_peer_cert(&ssl);
        if (!cert) {
            out.error = "the PC sent no certificate";
        } else {
            out.fingerprint = sha256_hex(cert->raw.p, cert->raw.len);
            if (!pin.empty() && out.fingerprint != pin) {
                out.error = "the PC's certificate changed: pair again if you reinstalled Ludonimbus on it";
            }
        }
    }
    if (out.error.empty()) {
        char head[1024];
        int n = snprintf(head, sizeof head,
                         "%s %s HTTP/1.1\r\nHost: %s:%d\r\nConnection: close\r\nContent-Type: %s\r\nContent-Length: %zu\r\n%s%s%s\r\n",
                         method.c_str(), path.c_str(), host.c_str(), port, content_type, body.size(),
                         token.empty() ? "" : "Authorization: Bearer ", token.c_str(), token.empty() ? "" : "\r\n");
        Bytes req(head, head + n);
        req.insert(req.end(), body.begin(), body.end());
        size_t sent = 0;
        while (sent < req.size()) {
            r = mbedtls_ssl_write(&ssl, req.data() + sent, req.size() - sent);
            if (r == MBEDTLS_ERR_SSL_WANT_READ || r == MBEDTLS_ERR_SSL_WANT_WRITE) continue;
            if (r < 0) {
                out.error = "sending failed: " + tls_error(r);
                break;
            }
            sent += (size_t)r;
        }
        unsigned char buf[16384];
        while (out.error.empty()) {
            r = mbedtls_ssl_read(&ssl, buf, sizeof buf);
            if (r == MBEDTLS_ERR_SSL_WANT_READ || r == MBEDTLS_ERR_SSL_WANT_WRITE) continue;
            if (r == 0 || r == MBEDTLS_ERR_SSL_PEER_CLOSE_NOTIFY || r == MBEDTLS_ERR_NET_CONN_RESET) break;
            if (r < 0) {
                // Some servers just close the socket after the response.
                if (!raw.empty()) break;
                out.error = "receiving failed: " + tls_error(r);
                break;
            }
            raw.insert(raw.end(), buf, buf + r);
        }
        mbedtls_ssl_close_notify(&ssl);
    }
    mbedtls_ssl_free(&ssl);
    mbedtls_ssl_config_free(&conf);
    mbedtls_ctr_drbg_free(&drbg);
    close(fd);
    if (out.error.empty() && !parse_response(raw, out)) out.error = "bad answer from the PC";
    if (!out.error.empty()) out.status = 0;
    return out;
}

std::vector<FoundPc> discover(int timeout_ms, const std::string& target) {
    return discover(timeout_ms, std::vector<std::string>{target.empty() ? std::string("255.255.255.255") : target});
}

std::vector<FoundPc> discover(int timeout_ms, const std::vector<std::string>& targets) {
    std::vector<FoundPc> out;
    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (fd < 0) return out;
    int yes = 1;
    setsockopt(fd, SOL_SOCKET, SO_BROADCAST, &yes, sizeof yes);
    std::vector<sockaddr_in> to;
    for (const auto& t : targets) {
        sockaddr_in a{};
        a.sin_family = AF_INET;
        a.sin_port = htons(DISCOVERY_PORT);
        if (t.empty() || inet_pton(AF_INET, t.c_str(), &a.sin_addr) != 1) continue;
        bool twice = false;
        for (const auto& o : to) twice |= o.sin_addr.s_addr == a.sin_addr.s_addr;
        if (!twice) to.push_back(a);
    }
    // Asked again at these times (ms): a broadcast lost on Wi-Fi is never sent again.
    const long ASK_AT[] = {0, 350, 700};
    size_t asked = 0;

    timeval start;
    gettimeofday(&start, nullptr);
    char buf[512];
    for (;;) {
        timeval now;
        gettimeofday(&now, nullptr);
        long gone = (now.tv_sec - start.tv_sec) * 1000 + (now.tv_usec - start.tv_usec) / 1000;
        while (asked < sizeof ASK_AT / sizeof ASK_AT[0] && gone >= ASK_AT[asked]) {
            for (const auto& a : to) sendto(fd, DISCOVER, strlen(DISCOVER), 0, (const sockaddr*)&a, sizeof a);
            asked++;
        }
        long left = timeout_ms - gone;
        if (left <= 0) break;
        long wait = asked < sizeof ASK_AT / sizeof ASK_AT[0] ? std::min(left, ASK_AT[asked] - gone) : left;
        pollfd p{fd, POLLIN, 0};
        int ready = poll(&p, 1, (int)std::max(wait, 1L));
        if (ready < 0) break;
        if (ready == 0) continue;
        sockaddr_in from{};
        socklen_t flen = sizeof from;
        ssize_t n = recvfrom(fd, buf, sizeof buf - 1, 0, (sockaddr*)&from, &flen);
        if (n <= 0) continue;
        buf[n] = 0;
        json_error_t jerr;
        json_t* j = json_loads(buf, 0, &jerr);
        if (!j) continue;
        const char* app = json_string_value(json_object_get(j, "app"));
        if (app && strcmp(app, "ludonimbus") == 0) {
            FoundPc pc;
            pc.host = inet_ntoa(from.sin_addr);
            pc.port = (int)json_integer_value(json_object_get(j, "port"));
            const char* name = json_string_value(json_object_get(j, "name"));
            const char* fp = json_string_value(json_object_get(j, "fingerprint"));
            pc.name = name ? name : pc.host;
            pc.fingerprint = fp ? fp : "";
            // One PC answers each question, and may answer from more than one address.
            bool seen = false;
            for (const auto& o : out) seen |= o.host == pc.host || (!pc.fingerprint.empty() && o.fingerprint == pc.fingerprint);
            if (!seen) out.push_back(pc);
        }
        json_decref(j);
    }
    close(fd);
    return out;
}
