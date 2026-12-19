#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <string>
#include <vector>

namespace hbc {

struct HttpResult {
    long status = 0;
    std::string body;
    std::map<std::string, std::string> headers;
    std::string error;
    bool transportOk() const { return error.empty() && status != 0; }
    bool ok() const { return error.empty() && status >= 200 && status < 300; }
};

HttpResult HttpRequest(const std::string& method, const std::string& url, const std::string& body = {},
                       const std::map<std::string, std::string>& headers = {}, int timeoutMs = 25000,
                       size_t maxBytes = 40 * 1024 * 1024);
HttpResult HttpGet(const std::string& url, const std::map<std::string, std::string>& headers = {},
                   int timeoutMs = 25000, size_t maxBytes = 40 * 1024 * 1024);
HttpResult HttpPostJson(const std::string& url, const std::string& jsonBody,
                        const std::map<std::string, std::string>& headers = {}, int timeoutMs = 25000);
HttpResult HttpPostForm(const std::string& url, const std::string& formBody,
                        const std::map<std::string, std::string>& headers = {}, int timeoutMs = 25000);

struct DownloadOutcome {
    bool ok = false;
    bool cancelled = false;
    uint64_t bytes = 0;
    std::string url;
    std::string error;
};

using ProgressFn = std::function<void(uint64_t bytesDone, uint64_t bytesTotal)>;
using CancelFn = std::function<bool()>;

// Downloads to dest with .part resume. urls are tried in order. Expected hashes are
// lowercase hex strings; empty hashes mean "do not check that algorithm".
DownloadOutcome DownloadFile(const std::vector<std::string>& urls, const std::filesystem::path& dest,
                             const std::string& sha1, const ProgressFn& progress, const CancelFn& cancelled,
                             const std::string& sha512 = {}, const std::string& md5 = "");

} // namespace hbc
