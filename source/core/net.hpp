// HTTPS to the PC's Ludonimbus (docs/nx-protocol.md in the main repo): TLS
// 1.2 with the PC's self-signed certificate, trusted only by its SHA-256
// fingerprint (pinned at pairing), and a minimal HTTP/1.1 client on top.
// UDP discovery finds PCs on the local network.
#pragma once

#include "util.hpp"

#include <string>
#include <vector>

struct HttpResponse {
    /// HTTP status; 0 when the request didn't get an answer (see `error`).
    int status = 0;
    std::string error;
    Bytes body;
    /// SHA-256 of the PC's certificate, as seen in this connection.
    std::string fingerprint;

    std::string text() const { return std::string(body.begin(), body.end()); }
};

/// One HTTPS request. `pin`: the expected certificate fingerprint; empty
/// accepts any certificate (pairing: the caller shows `fingerprint` to the
/// user and keeps it). `token`: sent as `Authorization: Bearer`.
/// `connect_ms`: how long to wait for the PC to take the connection (a PC
/// that is off never answers).
HttpResponse https_request(const std::string& host, int port, const std::string& method, const std::string& path,
                           const std::string& pin, const std::string& token, const Bytes& body,
                           const char* content_type = "application/json", int connect_ms = 10000);

struct FoundPc {
    std::string host;
    int port = 0;
    std::string name;
    std::string fingerprint;
};

/// Ask the local network for PCs running Ludonimbus (UDP on 47717): the
/// question goes to every address in `targets` (broadcast addresses, a PC
/// known before) three times over the first second, since Wi-Fi drops
/// broadcasts without sending them again; answers are collected for
/// `timeout_ms`, one per PC.
std::vector<FoundPc> discover(int timeout_ms, const std::vector<std::string>& targets);
/// The same, to the whole network (255.255.255.255) or to `target` only.
std::vector<FoundPc> discover(int timeout_ms, const std::string& target = "");
