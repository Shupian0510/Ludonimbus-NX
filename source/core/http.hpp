// HTTP(S) to the clouds a Switch reaches itself (protocol 4): certificates
// checked against the CA bundle the app carries, connections kept open
// between requests to the same server. The PC on the network has its own
// pinned-certificate client (net.hpp).
#pragma once

#include "util.hpp"

#include <functional>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

struct HttpRequest {
    std::string method = "GET";
    std::string url;
    std::vector<std::pair<std::string, std::string>> headers;
    Bytes body;
    /// Follow redirects (only for reading).
    bool follow = false;
};

struct HttpResult {
    /// 0 when there was no answer (see `error`).
    int status = 0;
    std::string error;
    Bytes body;
    /// By lowercase name.
    std::map<std::string, std::string> headers;

    std::string text() const { return std::string(body.begin(), body.end()); }
    std::string header(const std::string& lowercase_name) const {
        auto it = headers.find(lowercase_name);
        return it == headers.end() ? "" : it->second;
    }
};

class Http {
public:
    virtual ~Http() = default;
    virtual HttpResult send(const HttpRequest& r) = 0;
    /// Called while bytes go up or come down (done, total; total 0 when not
    /// known). Return false to stop.
    std::function<bool(size_t, size_t)> progress;
};

/// libcurl. `ca_file`: the CA bundle (empty: the system's).
std::unique_ptr<Http> make_http(const std::string& ca_file, const std::string& user_agent);
