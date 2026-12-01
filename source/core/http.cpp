#include "http.hpp"

#include <cctype>
#include <cstring>
#include <curl/curl.h>
#include <mutex>

namespace {

size_t on_body(char* data, size_t size, size_t n, void* user) {
    auto* out = (Bytes*)user;
    out->insert(out->end(), (uint8_t*)data, (uint8_t*)data + size * n);
    return size * n;
}

size_t on_header(char* data, size_t size, size_t n, void* user) {
    auto* out = (std::map<std::string, std::string>*)user;
    std::string line(data, size * n);
    // A new response (after a redirect or `100 Continue`): its own headers.
    if (line.rfind("HTTP/", 0) == 0) {
        out->clear();
        return size * n;
    }
    size_t colon = line.find(':');
    if (colon == std::string::npos) return size * n;
    std::string name = line.substr(0, colon), value = line.substr(colon + 1);
    for (auto& c : name) c = (char)tolower((unsigned char)c);
    size_t a = value.find_first_not_of(" \t"), b = value.find_last_not_of(" \t\r\n");
    (*out)[name] = a == std::string::npos ? "" : value.substr(a, b - a + 1);
    return size * n;
}

int on_progress(void* user, curl_off_t dltotal, curl_off_t dlnow, curl_off_t ultotal, curl_off_t ulnow) {
    auto* f = (std::function<bool(size_t, size_t)>*)user;
    if (!f || !*f) return 0;
    bool up = ultotal > 0 && ulnow < ultotal;
    size_t done = (size_t)(up ? ulnow : dlnow), total = (size_t)(up ? ultotal : dltotal);
    return (*f)(done, total) ? 0 : 1;
}

class CurlHttp : public Http {
public:
    CurlHttp(std::string ca, std::string agent) : ca_(std::move(ca)), agent_(std::move(agent)) {
        static std::once_flag once;
        std::call_once(once, [] { curl_global_init(CURL_GLOBAL_DEFAULT); });
        easy_ = curl_easy_init();
    }
    ~CurlHttp() override {
        if (easy_) curl_easy_cleanup(easy_);
    }

    HttpResult send(const HttpRequest& r) override {
        HttpResult out;
        if (!easy_) {
            out.error = "no HTTP client";
            return out;
        }
        // Options back to the defaults; open connections stay for reuse.
        curl_easy_reset(easy_);
        char errbuf[CURL_ERROR_SIZE] = {0};
        curl_easy_setopt(easy_, CURLOPT_ERRORBUFFER, errbuf);
        curl_easy_setopt(easy_, CURLOPT_URL, r.url.c_str());
        curl_easy_setopt(easy_, CURLOPT_NOSIGNAL, 1L);
        curl_easy_setopt(easy_, CURLOPT_USERAGENT, agent_.c_str());
        curl_easy_setopt(easy_, CURLOPT_CONNECTTIMEOUT, 15L);
        // Slow is fine, stuck isn't: give up after a minute without a byte.
        curl_easy_setopt(easy_, CURLOPT_LOW_SPEED_LIMIT, 1L);
        curl_easy_setopt(easy_, CURLOPT_LOW_SPEED_TIME, 60L);
        curl_easy_setopt(easy_, CURLOPT_SSL_VERIFYPEER, 1L);
        curl_easy_setopt(easy_, CURLOPT_SSL_VERIFYHOST, 2L);
        if (!ca_.empty()) curl_easy_setopt(easy_, CURLOPT_CAINFO, ca_.c_str());
        curl_easy_setopt(easy_, CURLOPT_ACCEPT_ENCODING, "");
        if (r.follow) {
            curl_easy_setopt(easy_, CURLOPT_FOLLOWLOCATION, 1L);
            curl_easy_setopt(easy_, CURLOPT_MAXREDIRS, 5L);
        }
        if (r.method == "GET") {
            curl_easy_setopt(easy_, CURLOPT_HTTPGET, 1L);
        } else if (r.method == "HEAD") {
            curl_easy_setopt(easy_, CURLOPT_NOBODY, 1L);
        } else {
            if (r.method != "POST") curl_easy_setopt(easy_, CURLOPT_CUSTOMREQUEST, r.method.c_str());
            curl_easy_setopt(easy_, CURLOPT_POST, 1L);
            curl_easy_setopt(easy_, CURLOPT_POSTFIELDS, r.body.empty() ? "" : (const char*)r.body.data());
            curl_easy_setopt(easy_, CURLOPT_POSTFIELDSIZE_LARGE, (curl_off_t)r.body.size());
        }
        curl_slist* headers = nullptr;
        bool has_type = false;
        for (const auto& h : r.headers) {
            std::string lower = h.first;
            for (auto& c : lower) c = (char)tolower((unsigned char)c);
            has_type |= lower == "content-type";
            headers = curl_slist_append(headers, (h.first + ": " + h.second).c_str());
        }
        // No `Expect: 100-continue` round trip, and no form type curl
        // would add to a body of its own.
        headers = curl_slist_append(headers, "Expect:");
        if (!has_type && r.method != "GET" && r.method != "HEAD") headers = curl_slist_append(headers, "Content-Type:");
        curl_easy_setopt(easy_, CURLOPT_HTTPHEADER, headers);
        curl_easy_setopt(easy_, CURLOPT_WRITEFUNCTION, on_body);
        curl_easy_setopt(easy_, CURLOPT_WRITEDATA, &out.body);
        curl_easy_setopt(easy_, CURLOPT_HEADERFUNCTION, on_header);
        curl_easy_setopt(easy_, CURLOPT_HEADERDATA, &out.headers);
        if (progress) {
            curl_easy_setopt(easy_, CURLOPT_NOPROGRESS, 0L);
            curl_easy_setopt(easy_, CURLOPT_XFERINFOFUNCTION, on_progress);
            curl_easy_setopt(easy_, CURLOPT_XFERINFODATA, &progress);
        }
        CURLcode rc = curl_easy_perform(easy_);
        curl_slist_free_all(headers);
        if (rc != CURLE_OK) {
            out.error = errbuf[0] ? errbuf : curl_easy_strerror(rc);
            if (rc == CURLE_PEER_FAILED_VERIFICATION || rc == CURLE_SSL_CACERT || rc == CURLE_SSL_CERTPROBLEM) {
                out.error = "the server's certificate couldn't be verified (is the Switch's clock right?): " + out.error;
            }
            out.status = 0;
            return out;
        }
        long code = 0;
        curl_easy_getinfo(easy_, CURLINFO_RESPONSE_CODE, &code);
        out.status = (int)code;
        return out;
    }

private:
    std::string ca_, agent_;
    CURL* easy_ = nullptr;
};

}  // namespace

std::unique_ptr<Http> make_http(const std::string& ca_file, const std::string& user_agent) {
    return std::make_unique<CurlHttp>(ca_file, user_agent);
}
