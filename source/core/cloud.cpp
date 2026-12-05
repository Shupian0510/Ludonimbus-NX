#include "cloud.hpp"

#include "strings.hpp"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <jansson.h>
#include <set>
#include <thread>
#include <tuple>
#include <vector>

namespace {

const char* EMPTY_SHA256 = "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855";
const char* FOLDER_MIME = "application/vnd.google-apps.folder";

std::string str(json_t* o, const char* key) {
    const char* v = json_string_value(json_object_get(o, key));
    return v ? v : "";
}

std::vector<std::string> segments(const std::string& path) {
    std::vector<std::string> out;
    size_t start = 0;
    while (start <= path.size()) {
        size_t end = path.find('/', start);
        if (end == std::string::npos) end = path.size();
        if (end > start) out.push_back(path.substr(start, end - start));
        start = end + 1;
    }
    return out;
}

/// The PC's `store::join`: the non-empty segments of all parts, joined by `/`.
std::string join(const std::vector<std::string>& parts) {
    std::string out;
    for (const auto& p : parts)
        for (const auto& s : segments(p)) out += (out.empty() ? "" : "/") + s;
    return out;
}

/// `scheme://host[:port]` and the rest of a URL.
struct UrlParts {
    std::string scheme, host, path;
};

bool split_url(const std::string& raw, UrlParts& out) {
    std::string u = raw;
    size_t a = u.find_first_not_of(" \t"), b = u.find_last_not_of(" \t");
    if (a == std::string::npos) return false;
    u = u.substr(a, b - a + 1);
    if (u.find("://") == std::string::npos) u = "https://" + u;
    size_t s = u.find("://");
    out.scheme = u.substr(0, s);
    for (auto& c : out.scheme) c = (char)tolower((unsigned char)c);
    if (out.scheme != "http" && out.scheme != "https") return false;
    size_t host_start = s + 3;
    size_t path_start = u.find('/', host_start);
    out.host = u.substr(host_start, path_start == std::string::npos ? std::string::npos : path_start - host_start);
    out.path = path_start == std::string::npos ? "/" : u.substr(path_start);
    size_t cut = out.path.find_first_of("?#");
    if (cut != std::string::npos) out.path = out.path.substr(0, cut);
    return !out.host.empty();
}

/// The text of the first `<name>` element of an XML answer (S3 errors).
std::string xml_text(const std::string& xml, const std::string& name) {
    size_t a = xml.find("<" + name + ">");
    if (a == std::string::npos) return "";
    a += name.size() + 2;
    size_t b = xml.find("</" + name + ">", a);
    return b == std::string::npos ? "" : xml.substr(a, b - a);
}

/// What a failed answer means for the user.
std::string failure(const HttpResult& r) {
    if (r.status == 0) return text::NO_ANSWER() + r.error;
    switch (r.status) {
        case 401:
            return text::CLOUD_LOGIN();
        case 403:
            return text::CLOUD_DENIED();
        case 423:
        case 429:
        case 503:
            return text::CLOUD_BUSY();
        case 507:
            return text::CLOUD_FULL();
        default:
            return text::cloud_status(r.status);
    }
}

bool ok(int status) { return status >= 200 && status < 300; }

// ---------------------------------------------------------------------------
// WebDAV: the server's URL, the folder below it, then the path; Basic auth.
//
// Files go up under a temporary name and are moved into place, except on
// servers whose `MOVE` doesn't work (the PC's `cloud/webdav.rs` does the
// same): Nutstore never replaces a file with it, so it gets direct uploads
// from the start (its `PUT` shows a file only once all of it arrived), and
// OpenList answers 500 or 423 whenever anything else writes to its database.
// The others get direct uploads from the first `MOVE` that fails on.
//
// InfiniCloud (TeraCLOUD) refuses a file in a folder that isn't there with
// 403, where others answer 404 or 409: a look at the folder tells that from
// an account that may not write in it.

class WebDavStore : public CloudStore {
public:
    WebDavStore(const CloudSettings& s, Http& http) : http_(http) {
        UrlParts u;
        if (split_url(s.url, u)) {
            base_ = u.scheme + "://" + u.host + u.path;
            if (base_.back() != '/') base_ += '/';
            for (const auto& seg : segments(s.folder)) base_ += uri_encode(seg, false) + "/";
            for (const char* name : {"jianguoyun", "nutstore"})
                if (u.host.find(name) != std::string::npos) atomic_ = false;
        }
        std::string creds = s.username + ":" + s.password;
        auth_ = "Basic " + base64((const uint8_t*)creds.data(), creds.size());
    }

    bool get(const std::string& path, Bytes& out, bool& missing) override {
        missing = false;
        HttpResult r = patient("GET", url(path, false), {}, true);
        if (says_missing(r)) {
            missing = true;
            return false;
        }
        if (r.status != 200) {
            error = failure(r);
            return false;
        }
        out.swap(r.body);
        return true;
    }

    bool put(const std::string& path, const Bytes& data) override {
        auto segs = segments(path);
        if (segs.empty()) return false;
        std::string parent = join(std::vector<std::string>(segs.begin(), segs.end() - 1));
        if (!atomic_) return put_to(path, parent, data);
        // Up under a name nobody reads (not `.zip`), then moved into place.
        std::string tmp = join({parent, segs.back() + ".part"});
        if (!put_to(tmp, parent, data)) return false;
        // Once: after a lost answer the file is already in its place.
        HttpResult m = send("MOVE", url(tmp, false), {}, {{"Destination", url(path, false)}, {"Overwrite", "T"}});
        if (ok(m.status)) return true;
        if (!move_failed(m.status)) {
            error = failure(m);
            send("DELETE", url(tmp, false), {}, {});
            return false;
        }
        // Straight to the real name, also over what the failed move left there.
        bool done = put_to(path, parent, data);
        if (done) atomic_ = false;
        send("DELETE", url(tmp, false), {}, {});
        return done;
    }

private:
    Http& http_;
    std::string base_, auth_;
    std::set<std::string> known_;
    /// Up under a temporary name and moved; off once a move didn't work.
    bool atomic_ = true;

    /// The server can't put the file in its place with `MOVE`, and a direct
    /// `PUT` should. Not when it is busy, full or refuses the sign-in: a
    /// `PUT` fares no better.
    static bool move_failed(int status) {
        for (int s : {403, 405, 409, 412, 423, 500, 501, 502})
            if (s == status) return true;
        return false;
    }

    /// The answer says there is nothing at the path: 404, or Nutstore's 409
    /// when the folder above it is missing too.
    static bool says_missing(const HttpResult& r) {
        return r.status == 404 || (r.status == 409 && r.text().find("AncestorsNotFound") != std::string::npos);
    }

    enum class Look { There, Missing, Neither };

    /// What a `PROPFIND` of the folder `dir` says. One that is there is known
    /// from then on, with the folders above it.
    Look look(const std::string& dir) {
        HttpResult r = patient("PROPFIND", url(dir, true), {}, false, {{"Depth", "0"}});
        if (says_missing(r)) return Look::Missing;
        if (!ok(r.status)) return Look::Neither;
        std::string at;
        for (const auto& seg : segments(dir)) known_.insert(at = join({at, seg}));
        return Look::There;
    }

    /// One whole file, its folders made when the server says they're missing:
    /// 404 or 409, or a 403 for a folder a look finds missing (InfiniCloud).
    bool put_to(const std::string& path, const std::string& parent, const Bytes& data) {
        HttpResult r = patient("PUT", url(path, false), data);
        bool missing = r.status == 404 || r.status == 409 || (r.status == 403 && !known_.count(parent) && look(parent) == Look::Missing);
        if (missing) {
            if (!make_dirs(parent)) return false;
            r = patient("PUT", url(path, false), data);
        }
        if (ok(r.status)) return true;
        error = failure(r);
        return false;
    }

    /// `send`, again when the server turns the request away for the moment:
    /// at most twice more, after the wait it asks for (up to 10 s), else 1 s
    /// and 2 s. Only for requests that do the same when they arrive twice.
    HttpResult patient(const std::string& method, const std::string& u, const Bytes& body, bool follow = false,
                       const std::vector<std::pair<std::string, std::string>>& headers = {}) {
        for (int attempt = 0;; attempt++) {
            HttpResult r = send(method, u, body, headers, follow);
            bool busy = r.status == 423 || r.status == 429 || r.status == 500 || (r.status >= 502 && r.status <= 504);
            if (!busy || attempt == 2) return r;
            std::string asked = r.header("retry-after");
            long wait = 1L << attempt;
            if (!asked.empty() && asked.find_first_not_of("0123456789") == std::string::npos) wait = strtol(asked.c_str(), nullptr, 10);
            if (wait > 10) return r;
            std::this_thread::sleep_for(std::chrono::seconds(wait));
        }
    }

    std::string url(const std::string& path, bool dir) const {
        std::string u = base_;
        for (const auto& seg : segments(path)) u += uri_encode(seg, false) + "/";
        if (!dir && !segments(path).empty()) u.pop_back();
        return u;
    }

    HttpResult send(const std::string& method, const std::string& u, const Bytes& body,
                    std::vector<std::pair<std::string, std::string>> headers, bool follow = false) {
        HttpRequest r;
        r.method = method;
        r.url = u;
        r.body = body;
        r.follow = follow;
        headers.emplace_back("Authorization", auth_);
        r.headers = headers;
        return http_.send(r);
    }

    /// Make every folder of `dir`, from the top. One that exists answers 405
    /// (or 301), and on some servers 403 or 409, which otherwise say that the
    /// account may not make it or that the folder above it is missing: a look
    /// at it tells.
    bool make_dirs(const std::string& dir) {
        std::string at;
        for (const auto& seg : segments(dir)) {
            at = join({at, seg});
            if (known_.count(at)) continue;
            HttpResult r = send("MKCOL", url(at, true), {}, {});
            bool there = ok(r.status) || r.status == 405 || r.status == 301;
            if (!there && (r.status == 403 || r.status == 409)) there = look(at) == Look::There;
            if (!there) {
                error = failure(r);
                return false;
            }
            known_.insert(at);
        }
        return true;
    }
};

// ---------------------------------------------------------------------------
// S3: keys below the prefix, virtual-host or path style, Signature V4.

class S3Store : public CloudStore {
public:
    S3Store(const CloudSettings& s, Http& http) : http_(http) {
        UrlParts u;
        if (split_url(s.endpoint, u)) {
            scheme_ = u.scheme;
            host_ = u.host;
        }
        auto trim = [](const std::string& v) {
            size_t a = v.find_first_not_of(" \t"), b = v.find_last_not_of(" \t");
            return a == std::string::npos ? std::string() : v.substr(a, b - a + 1);
        };
        region_ = trim(s.region).empty() ? "us-east-1" : trim(s.region);
        bucket_ = trim(s.bucket);
        prefix_ = join({trim(s.prefix)});
        key_id_ = trim(s.access_key_id);
        secret_ = s.secret_key;
        path_style_ = s.path_style;
    }

    bool get(const std::string& path, Bytes& out, bool& missing) override {
        missing = false;
        HttpResult r = call("GET", path, {});
        if (r.status == 404) {
            missing = true;
            return false;
        }
        if (r.status != 200) {
            error = s3_failure(r);
            return false;
        }
        out.swap(r.body);
        return true;
    }

    bool put(const std::string& path, const Bytes& data) override {
        HttpResult r = call("PUT", path, data);
        if (!ok(r.status)) {
            error = s3_failure(r);
            return false;
        }
        return true;
    }

private:
    Http& http_;
    std::string scheme_ = "https", host_, region_, bucket_, prefix_, key_id_, secret_;
    bool path_style_ = false;

    HttpResult call(const std::string& method, const std::string& path, const Bytes& body) {
        std::string key = join({prefix_, path});
        std::string host, target;
        if (path_style_) {
            host = host_;
            target = "/" + uri_encode(bucket_, false) + "/" + uri_encode(key, true);
        } else {
            host = bucket_ + "." + host_;
            target = "/" + uri_encode(key, true);
        }
        std::string payload = body.empty() ? EMPTY_SHA256 : sha256_hex(body.data(), body.size());
        std::string date = amz_date(now_ms());
        HttpRequest r;
        r.method = method;
        r.url = scheme_ + "://" + host + target;
        r.body = body;
        r.headers = {{"x-amz-date", date},
                     {"x-amz-content-sha256", payload},
                     {"Authorization", s3_authorization(method, host, target, {}, {}, payload, date, region_, key_id_, secret_)}};
        return http_.send(r);
    }

    static std::string s3_failure(const HttpResult& r) {
        std::string body = r.text();
        std::string code = xml_text(body, "Code"), message = xml_text(body, "Message");
        if (code == "RequestTimeTooSkewed") return text::CLOUD_CLOCK();
        if (code == "InvalidAccessKeyId" || code == "SignatureDoesNotMatch") return text::CLOUD_LOGIN();
        if (code == "AccessDenied") return text::CLOUD_DENIED();
        if (code == "SlowDown" || code == "ServiceUnavailable" || code == "InternalError") return text::CLOUD_BUSY();
        if (!code.empty()) return text::cloud_status(r.status) + " (" + code + (message.empty() ? "" : ": " + message) + ")";
        return failure(r);
    }
};

// ---------------------------------------------------------------------------
// Google Drive (REST v3, drive.file): paths resolved folder by folder below
// the app folder in My Drive. Of several files with one name the newest
// counts, of several folders the oldest, as on the PC (`DriveFile::beats`).

struct DriveFile {
    std::string id, name, mime, created, modified;
    bool folder() const { return mime == FOLDER_MIME; }
};

std::string esc(const std::string& s) {
    std::string out;
    for (char c : s) {
        if (c == '\\' || c == '\'') out += '\\';
        out += c;
    }
    return out;
}

/// The one of several entries of one name and kind that counts.
const DriveFile* pick(const std::vector<DriveFile>& same) {
    const DriveFile* best = nullptr;
    for (const auto& f : same) {
        if (!best) {
            best = &f;
        } else if (f.folder() ? std::tie(f.created, f.id) < std::tie(best->created, best->id)
                              : std::tie(f.modified, f.id) > std::tie(best->modified, best->id)) {
            best = &f;
        }
    }
    return best;
}

class DriveStore : public CloudStore {
public:
    DriveStore(const CloudSettings& s, Http& http) : http_(http), s_(s) {}

    bool get(const std::string& path, Bytes& out, bool& missing) override {
        missing = false;
        auto segs = segments(path);
        if (segs.empty()) return false;
        std::string folder;
        if (!folder_id(std::vector<std::string>(segs.begin(), segs.end() - 1), false, folder)) return false;
        if (folder.empty()) {
            missing = true;
            return false;
        }
        std::vector<DriveFile> files;
        if (!query("name='" + esc(segs.back()) + "' and '" + esc(folder) + "' in parents and trashed=false", files)) return false;
        files.erase(std::remove_if(files.begin(), files.end(), [](const DriveFile& f) { return f.folder(); }), files.end());
        const DriveFile* f = pick(files);
        if (!f) {
            missing = true;
            return false;
        }
        HttpRequest r;
        r.url = "https://www.googleapis.com/drive/v3/files/" + f->id + "?alt=media";
        r.follow = true;
        HttpResult got = api(r);
        if (got.status == 404) {
            missing = true;
            return false;
        }
        if (got.status != 200) {
            error = drive_failure(got);
            return false;
        }
        out.swap(got.body);
        return true;
    }

    bool put(const std::string& path, const Bytes& data) override {
        auto segs = segments(path);
        if (segs.empty()) return false;
        std::string folder;
        if (!folder_id(std::vector<std::string>(segs.begin(), segs.end() - 1), true, folder)) return false;
        // An upload session: the file appears once all of it has arrived.
        json_t* meta = json_object();
        json_object_set_new(meta, "name", json_string(segs.back().c_str()));
        json_t* parents = json_array();
        json_array_append_new(parents, json_string(folder.c_str()));
        json_object_set_new(meta, "parents", parents);
        char* m = json_dumps(meta, JSON_COMPACT);
        json_decref(meta);
        HttpRequest start;
        start.method = "POST";
        start.url = "https://www.googleapis.com/upload/drive/v3/files?uploadType=resumable&fields=id";
        start.body.assign(m, m + strlen(m));
        free(m);
        start.headers = {{"Content-Type", "application/json; charset=UTF-8"},
                         {"X-Upload-Content-Type", "application/octet-stream"},
                         {"X-Upload-Content-Length", std::to_string(data.size())}};
        HttpResult s = api(start);
        std::string location = s.header("location");
        if (!ok(s.status) || location.empty()) {
            error = drive_failure(s);
            return false;
        }
        HttpRequest up;
        up.method = "PUT";
        up.url = location;
        up.body = data;
        up.headers = {{"Content-Type", "application/octet-stream"}};
        HttpResult u = http_.send(up);
        if (!ok(u.status)) {
            error = drive_failure(u);
            return false;
        }
        return true;
    }

private:
    Http& http_;
    CloudSettings s_;
    std::string token_;
    int64_t token_until_ = 0;
    std::string root_;
    std::map<std::string, std::string> folders_;

    bool access() {
        if (!token_.empty() && now_ms() < token_until_) return true;
        HttpRequest r;
        r.method = "POST";
        r.url = "https://oauth2.googleapis.com/token";
        std::string form = "client_id=" + uri_encode(s_.client_id, false) + "&client_secret=" + uri_encode(s_.client_secret, false) +
                           "&refresh_token=" + uri_encode(s_.refresh_token, false) + "&grant_type=refresh_token";
        r.body.assign(form.begin(), form.end());
        r.headers = {{"Content-Type", "application/x-www-form-urlencoded"}};
        HttpResult got = http_.send(r);
        json_error_t err;
        json_t* j = json_loadb((const char*)got.body.data(), got.body.size(), 0, &err);
        std::string token = j ? str(j, "access_token") : "";
        long long secs = j ? json_integer_value(json_object_get(j, "expires_in")) : 0;
        std::string reason = j ? str(j, "error") : "";
        if (j) json_decref(j);
        if (got.status != 200 || token.empty()) {
            error = reason == "invalid_grant" ? text::GOOGLE_REVOKED() : failure(got);
            return false;
        }
        token_ = token;
        token_until_ = now_ms() + (secs > 120 ? secs - 60 : 60) * 1000;
        return true;
    }

    /// A Drive request with the access token, again with a new one once
    /// when it was refused.
    HttpResult api(HttpRequest r) {
        HttpResult out;
        for (int attempt = 0; attempt < 2; attempt++) {
            if (!access()) {
                out.error = error;
                return out;
            }
            HttpRequest with = r;
            with.headers.emplace_back("Authorization", "Bearer " + token_);
            out = http_.send(with);
            if (out.status != 401) break;
            token_.clear();
        }
        return out;
    }

    bool query(const std::string& q, std::vector<DriveFile>& out) {
        out.clear();
        std::string page;
        do {
            HttpRequest r;
            r.url = "https://www.googleapis.com/drive/v3/files?q=" + uri_encode(q, false) +
                    "&fields=" + uri_encode("nextPageToken,files(id,name,mimeType,createdTime,modifiedTime)", false) +
                    "&pageSize=1000&spaces=drive" + (page.empty() ? "" : "&pageToken=" + uri_encode(page, false));
            HttpResult got = api(r);
            if (got.status != 200) {
                error = got.status ? drive_failure(got) : error;
                return false;
            }
            json_error_t err;
            json_t* j = json_loadb((const char*)got.body.data(), got.body.size(), 0, &err);
            if (!j) {
                error = text::cloud_status(got.status);
                return false;
            }
            size_t i;
            json_t* f;
            json_array_foreach(json_object_get(j, "files"), i, f) {
                out.push_back(DriveFile{str(f, "id"), str(f, "name"), str(f, "mimeType"), str(f, "createdTime"), str(f, "modifiedTime")});
            }
            page = str(j, "nextPageToken");
            json_decref(j);
        } while (!page.empty());
        return true;
    }

    bool create_folder(const std::string& name, const std::string& parent, std::string& id) {
        json_t* meta = json_object();
        json_object_set_new(meta, "name", json_string(name.c_str()));
        json_object_set_new(meta, "mimeType", json_string(FOLDER_MIME));
        json_t* parents = json_array();
        json_array_append_new(parents, json_string(parent.c_str()));
        json_object_set_new(meta, "parents", parents);
        char* m = json_dumps(meta, JSON_COMPACT);
        json_decref(meta);
        HttpRequest r;
        r.method = "POST";
        r.url = "https://www.googleapis.com/drive/v3/files?fields=id";
        r.body.assign(m, m + strlen(m));
        free(m);
        r.headers = {{"Content-Type", "application/json; charset=UTF-8"}};
        HttpResult got = api(r);
        json_error_t err;
        json_t* j = json_loadb((const char*)got.body.data(), got.body.size(), 0, &err);
        id = j ? str(j, "id") : "";
        if (j) json_decref(j);
        if (!ok(got.status) || id.empty()) {
            error = drive_failure(got);
            return false;
        }
        return true;
    }

    /// The folder of `parts` below the app folder; `id` empty when it
    /// doesn't exist (and isn't to be made).
    bool folder_id(const std::vector<std::string>& parts, bool create, std::string& id) {
        id.clear();
        if (root_.empty()) {
            std::vector<DriveFile> found;
            if (!query("name='" + esc(s_.folder) + "' and 'root' in parents and mimeType='" + FOLDER_MIME + "' and trashed=false", found)) return false;
            if (const DriveFile* f = pick(found)) {
                root_ = f->id;
            } else if (!create) {
                return true;
            } else if (!create_folder(s_.folder, "root", root_)) {
                return false;
            }
        }
        std::string parent = root_, path;
        for (const auto& name : parts) {
            path = join({path, name});
            auto known = folders_.find(path);
            if (known != folders_.end()) {
                parent = known->second;
                continue;
            }
            std::vector<DriveFile> found;
            if (!query("name='" + esc(name) + "' and '" + esc(parent) + "' in parents and mimeType='" + FOLDER_MIME + "' and trashed=false", found))
                return false;
            std::string next;
            if (const DriveFile* f = pick(found)) {
                next = f->id;
            } else if (!create) {
                return true;
            } else if (!create_folder(name, parent, next)) {
                return false;
            }
            folders_[path] = next;
            parent = next;
        }
        id = parent;
        return true;
    }

    static std::string drive_failure(const HttpResult& r) {
        if (r.status == 403) {
            std::string body = r.text();
            if (body.find("ateLimitExceeded") != std::string::npos) return text::CLOUD_BUSY();
        }
        return failure(r);
    }
};

}  // namespace

std::string s3_authorization(const std::string& method, const std::string& host, const std::string& path,
                             const std::vector<std::pair<std::string, std::string>>& query,
                             const std::vector<std::pair<std::string, std::string>>& extra, const std::string& payload_hash,
                             const std::string& date_time, const std::string& region, const std::string& key_id, const std::string& secret) {
    std::vector<std::pair<std::string, std::string>> headers = {{"host", host}, {"x-amz-content-sha256", payload_hash}, {"x-amz-date", date_time}};
    for (const auto& h : extra) {
        std::string name = h.first, value = h.second;
        for (auto& c : name) c = (char)tolower((unsigned char)c);
        size_t a = value.find_first_not_of(" \t"), b = value.find_last_not_of(" \t");
        headers.emplace_back(name, a == std::string::npos ? "" : value.substr(a, b - a + 1));
    }
    std::sort(headers.begin(), headers.end());
    std::string signed_headers, canonical_headers;
    for (const auto& h : headers) {
        signed_headers += (signed_headers.empty() ? "" : ";") + h.first;
        canonical_headers += h.first + ":" + h.second + "\n";
    }
    std::vector<std::pair<std::string, std::string>> q;
    for (const auto& p : query) q.emplace_back(uri_encode(p.first, false), uri_encode(p.second, false));
    std::sort(q.begin(), q.end());
    std::string canonical_query;
    for (const auto& p : q) canonical_query += (canonical_query.empty() ? "" : "&") + p.first + "=" + p.second;
    std::string canonical = method + "\n" + path + "\n" + canonical_query + "\n" + canonical_headers + "\n" + signed_headers + "\n" + payload_hash;
    std::string date = date_time.substr(0, 8);
    std::string scope = date + "/" + region + "/s3/aws4_request";
    std::string to_sign = "AWS4-HMAC-SHA256\n" + date_time + "\n" + scope + "\n" + sha256_hex((const uint8_t*)canonical.data(), canonical.size());
    auto hmac = [](const uint8_t* key, size_t key_len, const std::string& data, uint8_t out[32]) {
        hmac_sha256(key, key_len, (const uint8_t*)data.data(), data.size(), out);
    };
    std::string first = "AWS4" + secret;
    uint8_t k_date[32], k_region[32], k_service[32], k_signing[32], sig[32];
    hmac((const uint8_t*)first.data(), first.size(), date, k_date);
    hmac(k_date, 32, region, k_region);
    hmac(k_region, 32, "s3", k_service);
    hmac(k_service, 32, "aws4_request", k_signing);
    hmac(k_signing, 32, to_sign, sig);
    return "AWS4-HMAC-SHA256 Credential=" + key_id + "/" + scope + ",SignedHeaders=" + signed_headers + ",Signature=" + hex(sig, 32);
}

bool CloudSettings::valid() const {
    if (inbox.empty() || outbox.empty() || seen.empty()) return false;
    if (kind == "webdav") return !url.empty();
    if (kind == "s3") return !endpoint.empty() && !bucket.empty() && !access_key_id.empty();
    if (kind == "googleDrive") return !client_id.empty() && !refresh_token.empty() && !folder.empty();
    return false;
}

std::string CloudSettings::describe() const {
    UrlParts u;
    if (kind == "webdav") return "WebDAV" + (split_url(url, u) ? " (" + u.host + ")" : std::string());
    if (kind == "s3") return "S3 (" + bucket + ")";
    if (kind == "googleDrive") return "Google Drive";
    return kind;
}

bool parse_cloud_settings(const std::string& text, CloudSettings& out) {
    json_error_t err;
    json_t* j = json_loads(text.c_str(), 0, &err);
    if (!j) return false;
    out = CloudSettings();
    out.kind = str(j, "kind");
    out.url = str(j, "url");
    out.username = str(j, "username");
    out.password = str(j, "password");
    out.folder = str(j, "folder");
    out.endpoint = str(j, "endpoint");
    out.region = str(j, "region");
    out.bucket = str(j, "bucket");
    out.prefix = str(j, "prefix");
    out.access_key_id = str(j, "accessKeyId");
    out.secret_key = str(j, "secretKey");
    out.path_style = json_is_true(json_object_get(j, "pathStyle"));
    out.client_id = str(j, "clientId");
    out.client_secret = str(j, "clientSecret");
    out.refresh_token = str(j, "refreshToken");
    out.inbox = str(j, "inbox");
    out.outbox = str(j, "outbox");
    out.seen = str(j, "seen");
    json_decref(j);
    return out.valid();
}

std::string cloud_settings_json(const CloudSettings& s) {
    json_t* j = json_object();
    auto set = [&](const char* k, const std::string& v) {
        if (!v.empty()) json_object_set_new(j, k, json_string(v.c_str()));
    };
    set("kind", s.kind);
    set("url", s.url);
    set("username", s.username);
    set("password", s.password);
    set("folder", s.folder);
    set("endpoint", s.endpoint);
    set("region", s.region);
    set("bucket", s.bucket);
    set("prefix", s.prefix);
    set("accessKeyId", s.access_key_id);
    set("secretKey", s.secret_key);
    if (s.path_style) json_object_set_new(j, "pathStyle", json_true());
    set("clientId", s.client_id);
    set("clientSecret", s.client_secret);
    set("refreshToken", s.refresh_token);
    set("inbox", s.inbox);
    set("outbox", s.outbox);
    set("seen", s.seen);
    char* d = json_dumps(j, JSON_COMPACT);
    std::string out = d ? d : "";
    free(d);
    json_decref(j);
    return out;
}

std::unique_ptr<CloudStore> make_store(const CloudSettings& s, Http& http) {
    if (s.kind == "webdav") return std::make_unique<WebDavStore>(s, http);
    if (s.kind == "s3") return std::make_unique<S3Store>(s, http);
    if (s.kind == "googleDrive") return std::make_unique<DriveStore>(s, http);
    return nullptr;
}
