// The clouds a Switch reaches itself (protocol 4): WebDAV (Nutstore too),
// S3 and Google Drive, with the settings the PC gives (`GET /nx/v1/cloud`).
// Paths are from the top of Ludonimbus's folder and land exactly where the
// PC's stores put them (crates/core/src/cloud/{webdav,s3,gdrive}.rs in the
// main repository). A Switch only reads the files the PC writes for it and
// writes new files into its inbox, so no listing, deleting or replacing.
#pragma once

#include "http.hpp"

#include <map>
#include <memory>
#include <string>

struct CloudSettings {
    /// webdav | s3 | googleDrive
    std::string kind;
    // WebDAV
    std::string url, username, password;
    // S3
    std::string endpoint, region, bucket, prefix, access_key_id, secret_key;
    bool path_style = false;
    // Google Drive
    std::string client_id, client_secret, refresh_token;
    /// WebDAV and Google Drive: Ludonimbus's folder.
    std::string folder;
    /// This Switch's files, from the top of that folder.
    std::string inbox, outbox, seen;

    bool valid() const;
    /// What the settings page shows: `WebDAV (dav.jianguoyun.com)`.
    std::string describe() const;
};

bool parse_cloud_settings(const std::string& json, CloudSettings& out);
std::string cloud_settings_json(const CloudSettings& s);

class CloudStore {
public:
    virtual ~CloudStore() = default;
    std::string error;
    /// Read a file. False: `missing` when there is none, else see `error`.
    virtual bool get(const std::string& path, Bytes& out, bool& missing) = 0;
    /// Write a new file, its folders made as needed. Nobody reading the
    /// folder sees half of it.
    virtual bool put(const std::string& path, const Bytes& data) = 0;
};

std::unique_ptr<CloudStore> make_store(const CloudSettings& s, Http& http);

/// S3 Signature V4 (the PC's `s3::authorization`): the `Authorization`
/// header for a request. `path` already URI-encoded; `query` not encoded;
/// `headers`: extra ones to sign (lowercase names).
std::string s3_authorization(const std::string& method, const std::string& host, const std::string& path,
                             const std::vector<std::pair<std::string, std::string>>& query,
                             const std::vector<std::pair<std::string, std::string>>& headers, const std::string& payload_hash,
                             const std::string& amz_date, const std::string& region, const std::string& key_id, const std::string& secret);
