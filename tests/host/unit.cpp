// The shared core's parts that need no PC (run in CI): S3 signatures
// against AWS's own examples, ULIDs, zip comments, sealing, the cloud
// settings, the three cloud stores against a stand-in for HTTP, and a
// Switch reaching the cloud itself: backups into its inbox, the outbox and
// seen.json the PC writes read back, taking the newest version and undoing
// it, a refused backup put back, users the PC doesn't know left out. And
// how the user chose to sync, kept; discovery asking every address three
// times and listing each PC once; the app's own updates: GitHub's answer,
// the download checked, the program replaced.
//
//   unit_test <work dir>
#include "cloud.hpp"
#include "config.hpp"
#include "direct.hpp"
#include "folder_store.hpp"
#include "net.hpp"
#include "sealed.hpp"
#include "strings.hpp"
#include "sync.hpp"
#include "update.hpp"
#include "zipio.hpp"

#include <algorithm>
#include <arpa/inet.h>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <jansson.h>
#include <map>
#include <netinet/in.h>
#include <poll.h>
#include <set>
#include <sys/socket.h>
#include <thread>
#include <unistd.h>

namespace fs = std::filesystem;

static int failures = 0;

static void check(bool ok, const std::string& what) {
    printf("%s %s\n", ok ? "ok  " : "FAIL", what.c_str());
    if (!ok) failures++;
}

static void put(const fs::path& p, const std::string& text) {
    fs::create_directories(p.parent_path());
    std::ofstream(p, std::ios::binary) << text;
}

static std::string get(const fs::path& p) {
    std::ifstream in(p, std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(in)), {});
}

static Bytes bytes(const std::string& s) { return Bytes(s.begin(), s.end()); }

static bool contains(const std::string& s, const std::string& part) { return s.find(part) != std::string::npos; }

static std::string header(const HttpRequest& r, const std::string& name) {
    for (const auto& h : r.headers)
        if (h.first == name) return h.second;
    return "";
}

/// HTTP answered by a function of the request; every request kept.
class FakeHttp : public Http {
public:
    struct Answer {
        int status = 200;
        std::string body;
        std::map<std::string, std::string> headers;
    };
    std::vector<HttpRequest> sent;
    std::function<Answer(const HttpRequest&)> answer;

    HttpResult send(const HttpRequest& r) override {
        sent.push_back(r);
        Answer a = answer(r);
        HttpResult out;
        out.status = a.status;
        out.body = bytes(a.body);
        out.headers = a.headers;
        return out;
    }
};

/// Ludonimbus's folder in a cloud, in memory.
class MemoryCloud : public CloudStore {
public:
    std::map<std::string, Bytes> files;
    bool get(const std::string& path, Bytes& out, bool& missing) override {
        auto it = files.find(path);
        missing = it == files.end();
        if (missing) return false;
        out = it->second;
        return true;
    }
    bool put(const std::string& path, const Bytes& data) override {
        files[path] = data;
        return true;
    }
    std::vector<std::string> in(const std::string& dir) const {
        std::vector<std::string> out;
        for (const auto& f : files)
            if (f.first.rfind(dir + "/", 0) == 0) out.push_back(f.first.substr(dir.size() + 1));
        return out;
    }
};

static const char* EMPTY = "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855";

static void signatures() {
    // AWS's examples ("Signature Calculations for the Authorization Header:
    // Transferring Payload in a Single Chunk"), as the PC's s3.rs tests them.
    std::string a = s3_authorization("GET", "examplebucket.s3.amazonaws.com", "/test.txt", {}, {{"range", "bytes=0-9"}}, EMPTY, "20130524T000000Z",
                                     "us-east-1", "AKIAIOSFODNN7EXAMPLE", "wJalrXUtnFEMI/K7MDENG/bPxRfiCYEXAMPLEKEY");
    check(a == "AWS4-HMAC-SHA256 Credential=AKIAIOSFODNN7EXAMPLE/20130524/us-east-1/s3/aws4_request,"
               "SignedHeaders=host;range;x-amz-content-sha256;x-amz-date,"
               "Signature=f0e8bdb87c964420e857bd35b5d6ed310bd44f0170aba48dd91039c6036bdb41",
          "S3 signature of AWS's GET Object example");
    std::string l = s3_authorization("GET", "examplebucket.s3.amazonaws.com", "/", {{"max-keys", "2"}, {"prefix", "J"}}, {}, EMPTY, "20130524T000000Z",
                                     "us-east-1", "AKIAIOSFODNN7EXAMPLE", "wJalrXUtnFEMI/K7MDENG/bPxRfiCYEXAMPLEKEY");
    check(contains(l, "Signature=34b48302e7b5fa45bde8084f4b7868a86f0a534bc59db6670ed5711ef69dc6f7"), "S3 signature of AWS's list example");
    uint8_t mac[32];
    std::string key = "Jefe", data = "what do ya want for nothing?";
    hmac_sha256((const uint8_t*)key.data(), key.size(), (const uint8_t*)data.data(), data.size(), mac);
    check(hex(mac, 32) == "5bdcc146bf60754e6a042426089575c75a003f089d2739839dec58b964ec3843", "HMAC-SHA256 of RFC 4231 case 2");
    check(amz_date(1369353600000LL) == "20130524T000000Z", "S3 date: " + amz_date(1369353600000LL));
    check(uri_encode("a b/ü~", true) == "a%20b/%C3%BC~" && uri_encode("a/b", false) == "a%2Fb", "URI encoding");
}

static void ulids() {
    std::string prev;
    bool ordered = true, shaped = true;
    for (int i = 0; i < 2000; i++) {
        std::string u = ulid();
        shaped &= u.size() == 26 && u.find_first_not_of("0123456789ABCDEFGHJKMNPQRSTVWXYZ") == std::string::npos && u[0] <= '7';
        ordered &= u > prev;
        prev = u;
    }
    check(shaped, "ULIDs: 26 Crockford base-32 digits: " + prev);
    check(ordered, "each ULID after the one before, also within one millisecond");
    // The first 10 digits are the time in milliseconds.
    static const std::string digits = "0123456789ABCDEFGHJKMNPQRSTVWXYZ";
    long long ms = 0;
    for (int i = 0; i < 10; i++) ms = ms * 32 + (long long)digits.find(prev[i]);
    check(std::llabs(ms - (long long)now_ms()) < 5000, "a ULID starts with the time");
}

static void zips_and_sealing() {
    Files f = {{"nxsave-0100770008dd8000/system", bytes("rank 99")}, {"nxdevice-0100770008dd8000/d", bytes("dev")}};
    std::string comment = "{\"title\":\"0100770008DD8000\",\"query\":\"fork=1&user=u\"}";
    Bytes z = zip_write(f, comment);
    Files back;
    std::string err;
    check(zip_read(z.data(), z.size(), back, err) && back == f, "a zip with a comment reads back " + err);
    check(zip_comment(z.data(), z.size()) == comment, "its comment reads back");
    Bytes plain = zip_write(f);
    check(zip_comment(plain.data(), plain.size()).empty(), "no comment: empty");

    Bytes sealed;
    std::string secret = "{\"kind\":\"webdav\",\"password\":\"hunter2\"}", opened;
    check(seal(secret, sealed) && !contains(std::string(sealed.begin(), sealed.end()), "hunter2"), "sealed: the password isn't in it");
    check(unseal(sealed, opened) && opened == secret, "unsealed again");
    sealed[sealed.size() / 2] ^= 1;
    check(!unseal(sealed, opened), "a changed byte doesn't open");
}

static void settings() {
    CloudSettings w;
    check(parse_cloud_settings(R"({"kind":"webdav","url":"https://dav.jianguoyun.com/dav/","username":"a@b.c","password":"p","folder":"Ludonimbus",
        "inbox":"consoles/nx-1/inbox","outbox":"consoles/nx-1/outbox.json","seen":"consoles/nx-1/seen.json"})",
                                w) &&
              w.describe() == "WebDAV (dav.jianguoyun.com)",
          "WebDAV settings from the PC: " + w.describe());
    CloudSettings s;
    check(parse_cloud_settings(R"({"kind":"s3","endpoint":"https://s3.example.com","region":"","bucket":"b","prefix":"x","accessKeyId":"K",
        "secretKey":"S","pathStyle":true,"inbox":"i","outbox":"o","seen":"s"})",
                                s) &&
              s.path_style && s.secret_key == "S",
          "S3 settings");
    CloudSettings g;
    check(parse_cloud_settings(R"({"kind":"googleDrive","clientId":"c","clientSecret":"cs","refreshToken":"r","folder":"Ludonimbus","inbox":"i","outbox":"o","seen":"s"})",
                                g),
          "Google Drive settings");
    CloudSettings again;
    check(parse_cloud_settings(cloud_settings_json(s), again) && again.endpoint == s.endpoint && again.path_style, "settings kept and read back");
    CloudSettings none;
    check(!parse_cloud_settings(R"({"kind":"quark","inbox":"i","outbox":"o","seen":"s"})", none), "a cloud a Switch can't reach isn't taken");
}

static void webdav() {
    CloudSettings s;
    s.kind = "webdav";
    s.url = "https://dav.example.com/dav";
    s.username = "u";
    s.password = "p";
    s.folder = "/Ludonimbus/";
    FakeHttp http;
    bool first_put = true, move_ok = true;
    http.answer = [&](const HttpRequest& r) -> FakeHttp::Answer {
        if (r.method == "PUT" && first_put) {
            first_put = false;
            return {409, "", {}};
        }
        if (r.method == "MKCOL") return {contains(r.url, "/inbox/") ? 405 : 201, "", {}};
        if (r.method == "MOVE") return {move_ok ? 201 : 405, "", {}};
        if (r.method == "GET") return {contains(r.url, "seen.json") ? 200 : 404, "{\"files\":{}}", {}};
        return {201, "", {}};
    };
    auto store = make_store(s, http);
    bool done = store->put("consoles/nx-abc/inbox/01X.zip", bytes("zip"));
    std::vector<std::string> trail;
    for (const auto& r : http.sent) trail.push_back(r.method + " " + r.url.substr(std::string("https://dav.example.com").size()));
    std::vector<std::string> want = {
        "PUT /dav/Ludonimbus/consoles/nx-abc/inbox/01X.zip.part",
        "MKCOL /dav/Ludonimbus/consoles/",
        "MKCOL /dav/Ludonimbus/consoles/nx-abc/",
        "MKCOL /dav/Ludonimbus/consoles/nx-abc/inbox/",
        "PUT /dav/Ludonimbus/consoles/nx-abc/inbox/01X.zip.part",
        "MOVE /dav/Ludonimbus/consoles/nx-abc/inbox/01X.zip.part",
    };
    check(done && trail == want, "WebDAV: up under a temporary name, folders made from the top, moved into place");
    check(header(http.sent.back(), "Destination") == "https://dav.example.com/dav/Ludonimbus/consoles/nx-abc/inbox/01X.zip" &&
              header(http.sent.back(), "Authorization") == "Basic dTpw",
          "WebDAV: the move's destination and Basic sign-in");
    http.sent.clear();
    move_ok = false;
    done = store->put("consoles/nx-abc/inbox/01Y.zip", bytes("zip"));
    check(done && http.sent.size() == 4 && http.sent[2].method == "PUT" && !contains(http.sent[2].url, ".part") && http.sent[3].method == "DELETE",
          "WebDAV: a server that won't move gets the real name straight away");
    http.sent.clear();
    done = store->put("consoles/nx-abc/inbox/01Z.zip", bytes("zip"));
    check(done && http.sent.size() == 1 && http.sent[0].method == "PUT" && !contains(http.sent[0].url, ".part"),
          "WebDAV: and from then on only the real name");
    Bytes b;
    bool missing = false;
    check(!store->get("consoles/nx-abc/outbox.json", b, missing) && missing, "WebDAV: a missing file is missing");
    check(store->get("consoles/nx-abc/seen.json", b, missing) && std::string(b.begin(), b.end()) == "{\"files\":{}}", "WebDAV: a file reads");
}

/// Servers whose `MOVE` fails, and ones that are busy for a moment.
static void webdav_servers() {
    CloudSettings s;
    s.kind = "webdav";
    s.url = "https://dav.example.com/dav";
    s.folder = "Ludonimbus";
    // A `MOVE` that fails (OpenList: 500 and 423, Nutstore: 409): the file
    // goes up under its real name, and the temporary one is deleted.
    for (int status : {403, 405, 409, 412, 423, 500, 501, 502}) {
        FakeHttp http;
        http.answer = [&](const HttpRequest& r) -> FakeHttp::Answer { return {r.method == "MOVE" ? status : 201, "", {}}; };
        auto store = make_store(s, http);
        bool done = store->put("inbox/01X.zip", bytes("zip"));
        std::string trail;
        for (const auto& r : http.sent) trail += r.method + (contains(r.url, ".part") ? " part, " : " zip, ");
        check(done && trail == "PUT part, MOVE part, PUT zip, DELETE part, ", "WebDAV: a move answered " + std::to_string(status) + ": " + trail);
    }
    // Busy, full or signed out: no better with a direct upload.
    for (int status : {401, 429, 503, 507}) {
        FakeHttp http;
        http.answer = [&](const HttpRequest& r) -> FakeHttp::Answer { return {r.method == "MOVE" ? status : 201, "", {}}; };
        auto store = make_store(s, http);
        bool done = store->put("inbox/01X.zip", bytes("zip"));
        check(!done && !store->error.empty() && http.sent.size() == 3 && http.sent[2].method == "DELETE",
              "WebDAV: a move answered " + std::to_string(status) + " is an error");
    }
    // A direct upload that fails as well says so, and the next file is tried
    // with a move again.
    {
        FakeHttp http;
        http.answer = [&](const HttpRequest& r) -> FakeHttp::Answer {
            if (r.method == "MOVE") return {500, "", {}};
            return {r.method == "PUT" && !contains(r.url, ".part") ? 507 : 201, "", {}};
        };
        auto store = make_store(s, http);
        bool first = store->put("inbox/01X.zip", bytes("zip"));
        size_t sent = http.sent.size();
        bool second = store->put("inbox/01Y.zip", bytes("zip"));
        check(!first && !second && !store->error.empty() && sent == 4 && http.sent.size() == 8, "WebDAV: no way in is an error");
    }
    // Nutstore: straight to the real name from the start; its 409 for a
    // missing folder is a missing file when reading.
    {
        CloudSettings n = s;
        n.url = "https://dav.jianguoyun.com/dav/";
        FakeHttp http;
        http.answer = [&](const HttpRequest& r) -> FakeHttp::Answer {
            if (r.method == "GET") return {409, contains(r.url, "seen") ? "<s:exception>AncestorsNotFound</s:exception>" : "", {}};
            return {201, "", {}};
        };
        auto store = make_store(n, http);
        bool done = store->put("inbox/01X.zip", bytes("zip"));
        check(done && http.sent.size() == 1 && http.sent[0].method == "PUT" && !contains(http.sent[0].url, ".part"), "Nutstore: uploaded directly");
        Bytes b;
        bool missing = false;
        check(!store->get("seen.json", b, missing) && missing, "Nutstore: a file in a missing folder is missing");
        check(!store->get("outbox.json", b, missing) && !missing && !store->error.empty(), "Nutstore: another 409 is an error");
    }
    // Locked or busy for a moment: asked again, at most twice.
    for (int status : {423, 429, 500, 502, 503, 504}) {
        FakeHttp http;
        int left = 2;
        http.answer = [&](const HttpRequest& r) -> FakeHttp::Answer {
            if (r.method == "PUT" && left > 0) {
                left--;
                return {status, "", {{"retry-after", "0"}}};
            }
            return {201, "", {}};
        };
        auto store = make_store(s, http);
        check(store->put("inbox/01X.zip", bytes("zip")) && http.sent.size() == 4, "WebDAV: an upload answered " + std::to_string(status) + " goes again");
    }
    {
        FakeHttp http;
        http.answer = [&](const HttpRequest&) -> FakeHttp::Answer { return {503, "", {{"retry-after", "0"}}}; };
        auto store = make_store(s, http);
        Bytes b;
        bool missing = false;
        check(!store->get("seen.json", b, missing) && !missing && http.sent.size() == 3, "WebDAV: a server that stays busy is an error after three tries");
        http.sent.clear();
        http.answer = [&](const HttpRequest&) -> FakeHttp::Answer { return {429, "", {{"retry-after", "120"}}}; };
        check(!store->get("seen.json", b, missing) && http.sent.size() == 1, "WebDAV: a long wait isn't waited for");
    }
}

/// InfiniCloud (TeraCLOUD, Ludonimbus issue 248) refuses a file in a folder
/// that isn't there with 403, where others answer 404 or 409. The folders are
/// made then and the file goes up; an account that may really not write there
/// is still told so.
static void webdav_missing_folders() {
    CloudSettings s;
    s.kind = "webdav";
    s.url = "https://dav.example.com/dav";
    s.folder = "Ludonimbus";
    const std::string base = "https://dav.example.com/dav/Ludonimbus/";
    // The folders there ("" is Ludonimbus's own), and answers given instead.
    std::set<std::string> dirs = {"", "consoles"};
    std::map<std::string, int> refuse_mkcol;
    int refuse_put = 0;
    auto rel = [&](const HttpRequest& r) {
        std::string p = r.url.substr(base.size());
        if (!p.empty() && p.back() == '/') p.pop_back();
        return p;
    };
    auto parent = [](const std::string& p) {
        size_t cut = p.rfind('/');
        return cut == std::string::npos ? std::string() : p.substr(0, cut);
    };
    FakeHttp http;
    http.answer = [&](const HttpRequest& r) -> FakeHttp::Answer {
        std::string p = rel(r);
        if (r.method == "PUT") return {!dirs.count(parent(p)) ? 403 : refuse_put ? refuse_put : 201, "", {}};
        if (r.method == "PROPFIND") return {dirs.count(p) ? 207 : 404, "", {}};
        if (r.method == "MKCOL") {
            auto refused = refuse_mkcol.find(p);
            if (refused != refuse_mkcol.end()) {
                int status = refused->second;
                refuse_mkcol.erase(refused);
                return {status, "", {}};
            }
            if (dirs.count(p)) return {405, "", {}};
            if (!dirs.count(parent(p))) return {409, "", {}};
            dirs.insert(p);
        }
        return {201, "", {}};
    };
    auto trail = [&]() {
        std::vector<std::string> out;
        for (const auto& r : http.sent) out.push_back(r.method + " " + rel(r));
        http.sent.clear();
        return out;
    };

    auto store = make_store(s, http);
    bool done = store->put("consoles/nx-abc/inbox/01X.zip", bytes("zip"));
    bool depth = http.sent.size() > 1 && header(http.sent[1], "Depth") == "0";
    std::vector<std::string> want = {
        "PUT consoles/nx-abc/inbox/01X.zip.part",
        "PROPFIND consoles/nx-abc/inbox",
        "MKCOL consoles",
        "MKCOL consoles/nx-abc",
        "MKCOL consoles/nx-abc/inbox",
        "PUT consoles/nx-abc/inbox/01X.zip.part",
        "MOVE consoles/nx-abc/inbox/01X.zip.part",
    };
    check(done && trail() == want && depth, "InfiniCloud: refused for a missing folder, the folder looked at and made, the file up");
    done = store->put("consoles/nx-abc/inbox/01Y.zip", bytes("zip"));
    want = {"PUT consoles/nx-abc/inbox/01Y.zip.part", "MOVE consoles/nx-abc/inbox/01Y.zip.part"};
    check(done && trail() == want, "InfiniCloud: a folder made once is written to straight away");

    refuse_put = 403;
    bool first = store->put("consoles/nx-abc/inbox/01Z.zip", bytes("zip"));
    size_t known = trail().size();
    auto fresh = make_store(s, http);
    bool second = fresh->put("consoles/nx-abc/inbox/01Z.zip", bytes("zip"));
    size_t unknown = trail().size();
    check(!first && !second && known == 1 && unknown == 2 && store->error == text::CLOUD_DENIED() && fresh->error == text::CLOUD_DENIED(),
          "WebDAV: an account that may not write there is told so, after one look at a folder not known to be there");
    refuse_put = 0;

    // Refused to make a folder that is there already, where others answer
    // 405: it is there, which is all that was asked.
    for (int status : {403, 409}) {
        refuse_mkcol["consoles"] = status;
        std::string console = "consoles/nx-" + std::to_string(status);
        bool made = make_store(s, http)->put(console + "/inbox/01X.zip", bytes("zip"));
        trail();
        check(made && dirs.count(console + "/inbox") && refuse_mkcol.empty(), "WebDAV: a folder that is there, refused with " + std::to_string(status));
    }
    refuse_mkcol["consoles/nx-def"] = 403;
    auto denied = make_store(s, http);
    bool made = denied->put("consoles/nx-def/inbox/01X.zip", bytes("zip"));
    check(!made && denied->error == text::CLOUD_DENIED() && !dirs.count("consoles/nx-def"), "WebDAV: a folder that can't be made is an error");
}

static void s3() {
    CloudSettings s;
    s.kind = "s3";
    s.endpoint = "http://minio.local:9000";
    s.bucket = "saves";
    s.prefix = "/Ludonimbus/";
    s.access_key_id = "KEY";
    s.secret_key = "SECRET";
    s.path_style = true;
    FakeHttp http;
    int status = 200;
    std::string body;
    http.answer = [&](const HttpRequest&) -> FakeHttp::Answer { return {status, body, {}}; };
    auto store = make_store(s, http);
    check(store->put("consoles/nx-abc/inbox/01X.zip", bytes("zip")), "S3: written");
    const HttpRequest& r = http.sent.back();
    std::string zip = "zip";
    check(r.method == "PUT" && r.url == "http://minio.local:9000/saves/Ludonimbus/consoles/nx-abc/inbox/01X.zip", "S3 path style: " + r.url);
    check(header(r, "x-amz-content-sha256") == sha256_hex((const uint8_t*)zip.data(), 3) &&
              contains(header(r, "Authorization"), "Credential=KEY/") &&
              contains(header(r, "Authorization"), "/us-east-1/s3/aws4_request,SignedHeaders=host;x-amz-content-sha256;x-amz-date,Signature="),
          "S3: signed with the body's hash, region us-east-1 by default");
    s.path_style = false;
    s.endpoint = "s3.us-west-2.amazonaws.com";
    s.region = "us-west-2";
    auto vhost = make_store(s, http);
    Bytes b;
    bool missing = false;
    status = 404;
    check(!vhost->get("consoles/nx-abc/outbox.json", b, missing) && missing, "S3: a missing key is missing");
    check(http.sent.back().url == "https://saves.s3.us-west-2.amazonaws.com/Ludonimbus/consoles/nx-abc/outbox.json", "S3 virtual host: " + http.sent.back().url);
    status = 403;
    body = "<?xml version=\"1.0\"?><Error><Code>RequestTimeTooSkewed</Code><Message>x</Message></Error>";
    check(!vhost->get("x", b, missing) && !missing && vhost->error == text::CLOUD_CLOCK(), "S3: a wrong clock is said so");
}

static void drive() {
    CloudSettings s;
    s.kind = "googleDrive";
    s.client_id = "cid";
    s.client_secret = "csecret";
    s.refresh_token = "refresh";
    s.folder = "Ludonimbus";
    FakeHttp http;
    int tokens = 0;
    bool expire_once = true;
    std::vector<std::string> created;
    http.answer = [&](const HttpRequest& r) -> FakeHttp::Answer {
        if (contains(r.url, "oauth2.googleapis.com/token")) {
            tokens++;
            return {200, "{\"access_token\":\"T" + std::to_string(tokens) + "\",\"expires_in\":3599}", {}};
        }
        if (contains(r.url, "/upload/drive/v3/files?uploadType=resumable")) return {200, "", {{"location", "https://upload.example/session1"}}};
        if (r.url == "https://upload.example/session1") return {200, "{\"id\":\"newfile\"}", {}};
        if (r.method == "POST" && contains(r.url, "/drive/v3/files?fields=id")) {
            std::string body(r.body.begin(), r.body.end());
            created.push_back(body);
            return {200, "{\"id\":\"folder" + std::to_string(created.size()) + "\"}", {}};
        }
        if (contains(r.url, "alt=media")) {
            if (expire_once) {
                expire_once = false;
                return {401, "", {}};
            }
            return {200, contains(r.url, "/files/new2") ? "{\"files\":{\"new\":1}}" : "old", {}};
        }
        // Searches.
        std::string q = r.url;
        if (contains(q, "%27root%27%20in%20parents")) {
            return {200,
                    "{\"files\":[{\"id\":\"root2\",\"name\":\"Ludonimbus\",\"mimeType\":\"application/vnd.google-apps.folder\",\"createdTime\":\"2026-02-01T00:00:00.000Z\"},"
                    "{\"id\":\"root1\",\"name\":\"Ludonimbus\",\"mimeType\":\"application/vnd.google-apps.folder\",\"createdTime\":\"2026-01-01T00:00:00.000Z\"}]}",
                    {}};
        }
        if (contains(q, "name%3D%27seen.json%27")) {
            return {200,
                    "{\"files\":[{\"id\":\"old1\",\"name\":\"seen.json\",\"mimeType\":\"application/json\",\"modifiedTime\":\"2026-11-01T00:00:00.000Z\"},"
                    "{\"id\":\"new2\",\"name\":\"seen.json\",\"mimeType\":\"application/json\",\"modifiedTime\":\"2026-12-01T00:00:00.000Z\"}]}",
                    {}};
        }
        if (contains(q, "name%3D%27consoles%27") && contains(q, "root1")) return {200, "{\"files\":[]}", {}};
        if (contains(q, "name%3D%27nx-abc%27")) return {200, "{\"files\":[]}", {}};
        if (contains(q, "name%3D%27inbox%27")) return {200, "{\"files\":[]}", {}};
        return {200, "{\"files\":[]}", {}};
    };
    auto store = make_store(s, http);
    check(store->put("consoles/nx-abc/inbox/01X.zip", bytes("zip")), "Drive: written " + store->error);
    check(created.size() == 3 && contains(created[0], "\"parents\":[\"root1\"]") && contains(created[0], "\"name\":\"consoles\"") &&
              contains(created[2], "\"name\":\"inbox\""),
          "Drive: the oldest app folder counts, the missing folders made inside it");
    const HttpRequest& start = http.sent[http.sent.size() - 2];
    std::string meta(start.body.begin(), start.body.end());
    check(contains(meta, "\"name\":\"01X.zip\"") && contains(meta, "\"parents\":[\"folder3\"]") && header(start, "X-Upload-Content-Length") == "3" &&
              header(start, "Authorization") == "Bearer T1",
          "Drive: an upload session in the inbox folder");
    check(http.sent.back().method == "PUT" && header(http.sent.back(), "Authorization").empty(), "Drive: the bytes go to the session");
    Bytes b;
    bool missing = false;
    check(store->get("consoles/nx-abc/seen.json", b, missing) && std::string(b.begin(), b.end()) == "{\"files\":{\"new\":1}}",
          "Drive: of two files with one name the newest counts, read again with a new token after a 401");
    check(tokens == 2, "Drive: one token, renewed once when refused (" + std::to_string(tokens) + ")");
    FakeHttp revoked;
    revoked.answer = [](const HttpRequest&) -> FakeHttp::Answer { return {400, "{\"error\":\"invalid_grant\"}", {}}; };
    auto gone = make_store(s, revoked);
    check(!gone->get("consoles/nx-abc/seen.json", b, missing) && gone->error == text::GOOGLE_REVOKED(), "Drive: a revoked sign-in is said so");
}

static const uint64_t T = 0x0100770008dd8000ULL;
static const std::string U = "0123456789abcdef0123456789abcdef", V = "fedcba9876543210fedcba9876543210";

static std::string outbox_json(const std::vector<std::vector<std::string>>& entries) {
    std::string out = "{\"updated\":\"2026-12-01T00:00:00Z\",\"entries\":[";
    for (size_t i = 0; i < entries.size(); i++) {
        const auto& e = entries[i];  // id, device, deviceId, zip
        out += std::string(i ? "," : "") + "{\"title\":\"0100770008DD8000\",\"user\":\"" + U + "\",\"id\":\"" + e[0] +
               "\",\"createdAt\":\"2026-12-01T09:30:00Z\",\"device\":\"" + e[1] + "\",\"deviceId\":\"" + e[2] + "\",\"size\":10,\"zip\":\"" + e[3] + "\"}";
    }
    return out + "]}";
}

static std::string comment_of(const Bytes& zip) { return zip_comment(zip.data(), zip.size()); }

static void direct(const fs::path& work) {
    MemoryCloud cloud;
    CloudSettings s;
    s.kind = "webdav";
    s.inbox = "consoles/nx-0123/inbox";
    s.outbox = "consoles/nx-0123/outbox.json";
    s.seen = "consoles/nx-0123/seen.json";
    std::string cfg_path = (work / "direct.json").string();
    Config cfg = config_load(cfg_path);
    cfg.device_id = "nx-0123";
    cfg.name = "Living room";
    cfg.users[U] = UserPref{"Hunter", true, false, "Switch · Hunter"};
    fs::path saves = work / "direct-saves";
    put(saves / U / "0100770008dd8000/nxsave/system", "rank 1");
    put(saves / V / "0100770008dd8000/nxsave/system", "someone the PC never saw");
    DirectClient dc(cloud, s, cfg);
    std::vector<UserInfo> users = {{U, "Hunter"}, {V, "Guest"}};
    SyncEngine eng(
        dc, cfg, cfg_path, "unit", [&] { return users; },
        [&](const std::string& uid, bool first) -> std::unique_ptr<SaveStore> { return std::make_unique<FolderStore>((saves / uid).string(), first); });
    std::vector<Row> rows;
    std::string err;
    auto row = [&]() -> Row* {
        for (auto& r : rows)
            if (r.user == U) return &r;
        return nullptr;
    };
    check(eng.refresh(rows, err) && rows.size() == 1 && row() && row()->remote.status == "upload",
          "straight to the cloud: only the users the PC knows, nothing in the cloud yet " + err);

    // A: into the inbox.
    check(eng.backup(*row(), err) && row()->remote.in_inbox && row()->note == text::BACKED_UP_INBOX(), "backed up into the inbox " + err);
    auto inbox = cloud.in(s.inbox);
    check(inbox.size() == 1 && inbox[0].size() == 30 && inbox[0].substr(26) == ".zip", "one backup in the inbox, named by a ULID");
    std::string first = inbox.empty() ? "" : inbox[0];
    std::string c = comment_of(cloud.files[s.inbox + "/" + first]);
    check(contains(c, "\"title\":\"0100770008DD8000\"") && contains(c, "fork=1") && contains(c, "user=" + U), "its comment: the title and the upload's query: " + c);
    std::string last = cfg.games[title_hex(T) + "@" + U].last_synced_id;
    check(last == "inbox:" + first.substr(0, 26), "remembered as " + last);
    check(eng.refresh(rows, err) && row()->remote.status == "synced" && row()->remote.in_inbox, "waiting for the PC: backed up");

    // The PC took it in and exported it.
    cloud.files[s.seen] = bytes("{\"files\":{\"" + first + "\":{\"at\":\"2026-12-01T09:31:00Z\",\"ok\":true,\"id\":\"01PCVERSION0000000000000001\"}}}");
    cloud.files[s.outbox] = bytes(outbox_json({{"01PCVERSION0000000000000001", "Living room", "nx-nx-0123", "consoles/outbox/01PCVERSION0000000000000001.zip"}}));
    check(eng.refresh(rows, err) && cfg.games[title_hex(T) + "@" + U].last_synced_id == "01PCVERSION0000000000000001", "the inbox name became its version");
    check(row()->remote.status == "synced" && !row()->remote.in_inbox && row()->remote.from == "this", "synced, made by this Switch");

    // Newer progress on another Switch, exported for this one.
    cloud.files["consoles/outbox/01PCVERSION0000000000000002.zip"] = zip_write({{"nxsave-0100770008dd8000/system", bytes("rank 50")}});
    cloud.files[s.outbox] = bytes(outbox_json({{"01PCVERSION0000000000000002", "Bedroom", "nx-nx-9999", "consoles/outbox/01PCVERSION0000000000000002.zip"}}));
    check(eng.refresh(rows, err) && row()->remote.status == "cloudNewer" && row()->remote.from == "switch" && row()->remote.head.device_name == "Bedroom",
          "another Switch's newer save: " + row()->remote.status);
    Sources list;
    check(eng.sources(*row(), list, err) && list.items.size() == 1 && list.items[0].group == "switch" && list.items[0].head, "the newest one can be taken");
    check(eng.take(*row(), list, list.items[0], err), "taken " + err);
    check(get(saves / U / "0100770008dd8000/nxsave/system") == "rank 50", "its save is here");
    inbox = cloud.in(s.inbox);
    std::string kept;
    for (const auto& n : inbox)
        if (n != first) kept = n;
    check(inbox.size() == 2 && contains(comment_of(cloud.files[s.inbox + "/" + kept]), "backup=1") &&
              contains(comment_of(cloud.files[s.inbox + "/" + kept]), "parent=01PCVERSION0000000000000001"),
          "the save that was here kept in the inbox first, on top of its version");
    check(cfg.games[title_hex(T) + "@" + U].last_synced_id == "01PCVERSION0000000000000002" && eng.can_undo(*row()), "now on the taken version, undoable");

    // Undo: the kept copy comes back from the inbox and becomes the newest again.
    check(eng.undo(*row(), err), "undone " + err);
    check(get(saves / U / "0100770008dd8000/nxsave/system") == "rank 1", "the save from before is back");
    inbox = cloud.in(s.inbox);
    std::string restore;
    for (const auto& n : inbox)
        if (n != first && n != kept) restore = n;
    std::string rc = comment_of(cloud.files[s.inbox + "/" + restore]);
    check(contains(rc, "force=1") && contains(rc, "from=inbox%3A" + kept.substr(0, 26)) && contains(rc, "how=restore"),
          "and goes up on top, naming the kept copy by its inbox name: " + rc);

    // The PC refused that one: back to the version before, changed here.
    cloud.files[s.seen] = bytes("{\"files\":{\"" + kept + "\":{\"ok\":true,\"id\":\"01PCVERSION0000000000000003\"},\"" + restore +
                                "\":{\"ok\":false,\"error\":\"unknown user\"}}}");
    check(eng.refresh(rows, err) && cfg.games[title_hex(T) + "@" + U].last_synced_id == "01PCVERSION0000000000000002", "a refused backup goes back to the version before");
    check(row()->changed && contains(row()->note, "unknown user") && row()->remote.status == "localNewer", "and counts as changed here: " + row()->note);

    // An outbox that wasn't written again since this Switch's last sync.
    OutboxEntry old;
    old.id = "01PCVERSION0000000000000001";
    check(DirectClient::status_of(&old, "01PCVERSION0000000000000002", false) == "synced" && DirectClient::status_of(nullptr, "", true) == "upload" &&
              DirectClient::status_of(&old, "", true) == "conflict",
          "statuses from the outbox");
    // A version only the PC can hand over.
    Files none;
    check(!dc.job_file("01SOMEOLDVERSION", none) && dc.error == text::ONLY_WITH_PC(), "an older version: only with the PC");
}

/// Straight to the cloud, the game's other versions the PC readied for a
/// user (outbox `others`) can be taken: an emulator's as it is, another
/// platform's converted; each said where it came from when it goes up.
static void direct_others(const fs::path& work) {
    MemoryCloud cloud;
    CloudSettings s;
    s.kind = "webdav";
    s.inbox = "consoles/nx-0456/inbox";
    s.outbox = "consoles/nx-0456/outbox.json";
    s.seen = "consoles/nx-0456/seen.json";
    std::string cfg_path = (work / "direct-others.json").string();
    Config cfg = config_load(cfg_path);
    cfg.device_id = "nx-0456";
    cfg.users[U] = UserPref{"Hunter", true, false, ""};
    fs::path saves = work / "direct-others-saves";
    put(saves / U / "0100770008dd8000/nxsave/system", "rank 1");
    cloud.files["consoles/outbox/01RYU0000000000000000000001.zip"] = zip_write({{"nxsave-0100770008dd8000/system", bytes("rank 80 in ryujinx")}});
    cloud.files["consoles/outbox/01STEAM00000000000000000001-on-none.zip"] = zip_write({{"nxsave-0100770008dd8000/system", bytes("rank 90 on pc")}});
    std::string other = [&](const std::string& id, const std::string& line, const std::string& label, bool convert, const std::string& zip) {
        return "{\"title\":\"0100770008DD8000\",\"user\":\"" + U + "\",\"id\":\"" + id + "\",\"createdAt\":\"2026-12-01T10:00:00Z\",\"device\":\"DESKTOP\",\"deviceId\":\"d-pc\",\"size\":10,\"zip\":\"" +
               zip + "\"" + (line.empty() ? "" : ",\"line\":\"" + line + "\"") + ",\"label\":\"" + label + "\"" + (convert ? ",\"convert\":true" : "") + "}";
    }("01RYU0000000000000000000001", "main", "Ryujinx", false, "consoles/outbox/01RYU0000000000000000000001.zip");
    std::string steam = "{\"title\":\"0100770008DD8000\",\"user\":\"" + U +
                        "\",\"id\":\"01STEAM00000000000000000001\",\"createdAt\":\"2026-12-01T11:00:00Z\",\"device\":\"DESKTOP\",\"deviceId\":\"d-pc\",\"size\":10,"
                        "\"zip\":\"consoles/outbox/01STEAM00000000000000000001-on-none.zip\",\"line\":\"steam-7k3f\",\"label\":\"Steam\",\"convert\":true}";
    // One without a line (not another version) is left out.
    std::string stray = "{\"title\":\"0100770008DD8000\",\"user\":\"" + U + "\",\"id\":\"01STRAY\",\"zip\":\"consoles/outbox/x.zip\"}";
    cloud.files[s.outbox] = bytes("{\"updated\":\"2026-12-01T00:00:00Z\",\"entries\":[],\"others\":[" + other + "," + steam + "," + stray + "]}");
    std::vector<OutboxEntry> entries, others;
    check(parse_outbox(std::string(cloud.files[s.outbox].begin(), cloud.files[s.outbox].end()), entries, &others) && entries.empty() && others.size() == 2,
          "the outbox's other versions, those on a line only");

    DirectClient dc(cloud, s, cfg);
    std::vector<UserInfo> users = {{U, "Hunter"}};
    SyncEngine eng(
        dc, cfg, cfg_path, "unit", [&] { return users; },
        [&](const std::string& uid, bool first) -> std::unique_ptr<SaveStore> { return std::make_unique<FolderStore>((saves / uid).string(), first); });
    std::vector<Row> rows;
    std::string err;
    check(eng.refresh(rows, err) && rows.size() == 1, "one game " + err);
    Sources list;
    check(eng.sources(rows[0], list, err) && list.items.size() == 2, "nothing of its own yet, the two other versions: " + std::to_string(list.items.size()));
    const Source* ryu = nullptr;
    const Source* pc = nullptr;
    for (const auto& i : list.items) {
        if (i.label == "Ryujinx") ryu = &i;
        if (i.label == "Steam") pc = &i;
    }
    check(ryu && pc && ryu->group == "platform" && ryu->line == "main" && !ryu->convert && pc->line == "steam-7k3f" && pc->convert && pc->device_name == "DESKTOP",
          "each in the other versions' group, with its line, said converted or not");
    Source take_ryu = *ryu, take_pc = *pc;

    check(eng.take(rows[0], list, take_ryu, err), "Ryujinx's taken " + err);
    check(get(saves / U / "0100770008dd8000/nxsave/system") == "rank 80 in ryujinx", "its save is here");
    auto newest_comment = [&] {
        auto names = cloud.in(s.inbox);
        std::sort(names.begin(), names.end());
        return names.empty() ? std::string() : comment_of(cloud.files[s.inbox + "/" + names.back()]);
    };
    std::string c = newest_comment();
    check(contains(c, "from=01RYU0000000000000000000001") && contains(c, "fromLine=main") && contains(c, "how=copy"), "it goes up saying where it came from: " + c);

    check(eng.take(rows[0], list, take_pc, err), "the PC version's taken " + err);
    check(get(saves / U / "0100770008dd8000/nxsave/system") == "rank 90 on pc", "the converted save is here");
    c = newest_comment();
    check(contains(c, "fromLine=steam-7k3f") && contains(c, "how=convert"), "converted, it says so: " + c);

    // One the PC didn't ready for this user: only with the PC.
    std::string job;
    check(!dc.start_download(T, "01OTHER", U, "main", "", job) && dc.error == text::ONLY_WITH_PC(), "another version not readied: only with the PC");
}

/// How the user chose to sync is kept; anything else reads as automatic.
static void connection_choice(const fs::path& work) {
    std::string path = (work / "choice" / "config.json").string();
    Config c = config_load(path);
    check(c.link == "auto", "a new Switch syncs automatically");
    c.link = "cloud";
    config_save(c, path);
    check(config_load(path).link == "cloud", "only the cloud is kept");
    std::string text = get(path);
    size_t at = text.find("\"cloud\"");
    put(path, text.replace(at, 7, "\"sideways\""));
    check(config_load(path).link == "auto", "an unknown choice reads as automatic");
}

/// A PC answering discovery on 47717 (all addresses), counting questions.
struct FakePc {
    std::atomic<int> asked{0};
    std::atomic<bool> stop{false};
    std::thread t;
    bool ok = false;

    FakePc() {
        int fd = socket(AF_INET, SOCK_DGRAM, 0);
        int yes = 1;
        setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof yes);
        sockaddr_in a{};
        a.sin_family = AF_INET;
        a.sin_port = htons(47717);
        a.sin_addr.s_addr = htonl(INADDR_ANY);
        ok = fd >= 0 && bind(fd, (sockaddr*)&a, sizeof a) == 0;
        if (!ok) {
            if (fd >= 0) close(fd);
            return;
        }
        t = std::thread([this, fd] {
            char buf[64];
            while (!stop) {
                pollfd p{fd, POLLIN, 0};
                if (poll(&p, 1, 50) <= 0) continue;
                sockaddr_in from{};
                socklen_t len = sizeof from;
                ssize_t n = recvfrom(fd, buf, sizeof buf, 0, (sockaddr*)&from, &len);
                if (n != 19 || memcmp(buf, "LUDONIMBUS_DISCOVER", 19) != 0) continue;
                asked++;
                const char* reply = "{\"app\":\"ludonimbus\",\"name\":\"DESKTOP\",\"port\":47716,\"fingerprint\":\"ab12\"}";
                sendto(fd, reply, strlen(reply), 0, (sockaddr*)&from, len);
            }
            close(fd);
        });
    }
    ~FakePc() {
        stop = true;
        if (t.joinable()) t.join();
    }
};

/// Discovery asks every address three times (Wi-Fi drops broadcasts) and
/// lists each PC once, whatever address it answered from.
static void discovery() {
    FakePc pc;
    if (!pc.ok) {
        check(false, "port 47717 is free for a stand-in PC");
        return;
    }
    auto found = discover(1200, std::vector<std::string>{"127.0.0.1", "127.0.0.1", "not an address", ""});
    check(found.size() == 1 && found[0].name == "DESKTOP" && found[0].port == 47716 && found[0].fingerprint == "ab12", "the PC is found once");
    check(pc.asked == 3, "asked three times, the same address once: " + std::to_string(pc.asked.load()));
    pc.asked = 0;
    found = discover(1200, std::vector<std::string>{"127.0.0.1", "127.0.0.2"});
    check(found.size() == 1 && pc.asked == 6, "one PC answering on two addresses is listed once: " + std::to_string(found.size()));
}

/// A Switch program as far as the updater looks: its mark, then `fill`.
static std::string program(char fill) {
    std::string s(0x200, fill);
    s.replace(0x10, 4, "NRO0");
    return s;
}

static std::string sha_of(const std::string& s) { return sha256_hex((const uint8_t*)s.data(), s.size()); }

/// GitHub's answer about a release with one file.
static std::string release_json(const std::string& tag, const std::string& body, const std::string& digest, const std::string& more = "",
                                const std::string& url = "https://github.com/Shupian0510/Ludonimbus-NX/releases/download/v0.5.0/ludonimbus.nro") {
    return "{\"tag_name\":\"" + tag + "\"," + more + "\"assets\":[{\"name\":\"notes.txt\",\"size\":3,\"browser_download_url\":\"https://x/\"}," +
           "{\"name\":\"ludonimbus.nro\",\"size\":" + std::to_string(body.size()) + ",\"digest\":\"" + digest + "\",\"browser_download_url\":\"" + url + "\"}]}";
}

static void updates(const fs::path& work) {
    check(newer_version("0.4.1", "0.4.0") && newer_version("0.10.0", "0.9.9") && newer_version("1.0.0", "0.99.0"), "newer versions are newer");
    check(!newer_version("0.4.0", "0.4.0") && !newer_version("0.3.9", "0.4.0") && !newer_version("0.5", "0.4.0") && !newer_version("0.5.0-rc1", "0.4.0") &&
              !newer_version("", "0.4.0"),
          "the same, an older one and what isn't a version are not");

    std::string body = program('n'), good = release_json("v0.5.0", body, "sha256:" + sha_of(body));
    Release r;
    std::string error;
    check(parse_release(good, r, error) && r.version == "0.5.0" && r.size == body.size() && r.sha256 == sha_of(body), "the release's program is found");
    std::string sha = "sha256:" + sha_of(body);
    check(!parse_release(release_json("v0.5.0", body, sha, "\"draft\":true,"), r, error) && !parse_release(release_json("v0.5.0", body, sha, "\"prerelease\":true,"), r, error) &&
              !parse_release(release_json("nightly", body, sha), r, error),
          "drafts, pre-releases and other tags are not installed");
    check(!parse_release(release_json("v0.5.0", body, ""), r, error) && !parse_release(release_json("v0.5.0", body, "sha256:ab"), r, error), "nothing without a checksum");
    check(!parse_release(release_json("v0.5.0", body, sha, "", "https://github.com/someone/else/releases/download/v0.5.0/ludonimbus.nro"), r, error), "nothing from elsewhere");
    check(!parse_release("<html>", r, error) && !parse_release("[]", r, error) && error == text::UPDATE_BAD_ANSWER(), "an answer that isn't a release");

    FakeHttp http;
    std::string sent_body = body;
    http.answer = [&](const HttpRequest& q) -> FakeHttp::Answer {
        if (contains(q.url, "api.github.com")) return {200, good, {}};
        return {200, sent_body, {}};
    };
    Bytes b;
    check(latest_release(http, r, error) && http.sent[0].url == "https://api.github.com/repos/Shupian0510/Ludonimbus-NX/releases/latest", "GitHub is asked for the latest release");
    check(download_release(http, r, b, error) && b == bytes(body) && http.sent[1].follow, "the program is downloaded and checked");
    sent_body = program('x');
    check(!download_release(http, r, b, error) && error == text::UPDATE_DAMAGED(), "other bytes of the same size are refused");
    sent_body = body.substr(0, 0x180);
    check(!download_release(http, r, b, error), "half a file is refused");
    std::string page(0x200, 'p');
    Release odd{"0.5.0", r.url, page.size(), sha_of(page)};
    check(!is_release_program(bytes(page), odd), "what isn't a Switch program is refused, whatever its checksum");
    FakeHttp away;
    away.answer = [](const HttpRequest&) -> FakeHttp::Answer { return {403, "rate limit", {}}; };
    check(!latest_release(away, r, error) && contains(error, "403"), "GitHub refusing is said so");

    // On the SD card.
    parse_release(good, r, error);
    std::string path = (work / "update" / "ludonimbus.nro").string();
    put(path, program('o'));
    check(stage_update(path, bytes(body), r, error) && get(path) == program('o') && get(path + ".new") == body, "staged: the running program is untouched");
    check(apply_update(path) && get(path) == body && !fs::exists(path + ".new") && !fs::exists(path + ".old"), "replaced, nothing left beside it");
    check(!apply_update(path) && get(path) == body, "nothing staged: nothing replaced");
    check(!stage_update(path, bytes(program('x')), r, error) && !fs::exists(path + ".new") && error == text::UPDATE_CANT_WRITE(), "a file the card didn't keep whole isn't kept");
    put(path + ".new", "half");
    put(path + ".old", "older");
    check(tidy_update(path) && !fs::exists(path + ".new") && !fs::exists(path + ".old") && get(path) == body, "leftovers are removed at start, and said");
    check(!tidy_update(path), "nothing left: nothing said");
    // The old program can't be moved away (a folder that isn't empty is in the way).
    put(path + ".new", body);
    put(path, program('o'));
    put(path + ".old/in/the/way", "x");
    check(!apply_update(path) && get(path) == program('o') && fs::exists(path + ".new"), "when it can't be replaced the old program stays");

    std::string cfg = (work / "update" / "config.json").string();
    Config c = config_load(cfg);
    check(c.updates && c.version.empty(), "a new Switch checks for updates");
    c.updates = false;
    c.version = "0.4.0";
    config_save(c, cfg);
    c = config_load(cfg);
    check(!c.updates && c.version == "0.4.0", "not checking, and the version that ran, are kept");
}

int main(int argc, char** argv) {
    fs::path work = argc > 1 ? fs::path(argv[1]) : fs::temp_directory_path() / "ludonimbus-unit";
    fs::remove_all(work);
    fs::create_directories(work);
    signatures();
    ulids();
    zips_and_sealing();
    settings();
    webdav();
    webdav_servers();
    webdav_missing_folders();
    s3();
    drive();
    direct(work);
    direct_others(work);
    connection_choice(work);
    discovery();
    updates(work);
    printf(failures ? "\n%d FAILED\n" : "\nall passed\n", failures);
    return failures ? 1 : 0;
}
