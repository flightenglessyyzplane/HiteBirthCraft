#include "http.hpp"
#include "crypto.hpp"
#include "util.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <fstream>
#include <mutex>
#include <thread>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <winhttp.h>

namespace hbc {

namespace {

struct RawResponse {
    HINTERNET session = nullptr;
    HINTERNET connect = nullptr;
    HINTERNET request = nullptr;
    DWORD status = 0;
    uint64_t contentLength = 0;
    bool hasContentLength = false;
    std::wstring location;
    std::map<std::string, std::string> headers;

    ~RawResponse() { Close(); }
    void Close() {
        if (request) WinHttpCloseHandle(request);
        if (connect) WinHttpCloseHandle(connect);
        if (session) WinHttpCloseHandle(session);
        request = connect = session = nullptr;
    }
    RawResponse() = default;
    RawResponse(const RawResponse&) = delete;
    RawResponse& operator=(const RawResponse&) = delete;
};

std::wstring QueryHeaderString(HINTERNET request, DWORD info) {
    DWORD size = 0;
    WinHttpQueryHeaders(request, info, WINHTTP_HEADER_NAME_BY_INDEX, WINHTTP_NO_OUTPUT_BUFFER, &size,
                        WINHTTP_NO_HEADER_INDEX);
    if (GetLastError() != ERROR_INSUFFICIENT_BUFFER || size == 0) return {};
    std::wstring value(size / sizeof(wchar_t), L'\0');
    if (!WinHttpQueryHeaders(request, info, WINHTTP_HEADER_NAME_BY_INDEX, value.data(), &size,
                             WINHTTP_NO_HEADER_INDEX))
        return {};
    while (!value.empty() && value.back() == L'\0') value.pop_back();
    return value;
}

std::wstring ResolveRedirect(const std::wstring& base, const std::wstring& location) {
    if (StartsWith(Utf8(location), "http://") || StartsWith(Utf8(location), "https://")) return location;
    URL_COMPONENTS comps{};
    comps.dwStructSize = sizeof(comps);
    comps.dwSchemeLength = (DWORD)-1;
    comps.dwHostNameLength = (DWORD)-1;
    comps.dwUrlPathLength = (DWORD)-1;
    comps.dwExtraInfoLength = (DWORD)-1;
    std::wstring mutableBase = base;
    if (!WinHttpCrackUrl(mutableBase.c_str(), (DWORD)mutableBase.size(), 0, &comps)) return location;
    std::wstring scheme(comps.lpszScheme, comps.dwSchemeLength);
    std::wstring host(comps.lpszHostName, comps.dwHostNameLength);
    std::wstring path(comps.lpszUrlPath, comps.dwUrlPathLength);
    if (StartsWith(Utf8(location), "//")) return scheme + L":" + location;
    if (StartsWith(Utf8(location), "/")) {
        return scheme + L"://" + host + (comps.nPort != (comps.nScheme == INTERNET_SCHEME_HTTPS ? 443 : 80)
                                             ? L":" + std::to_wstring(comps.nPort)
                                             : L"") +
               location;
    }
    auto slash = path.find_last_of(L'/');
    auto dir = slash == std::wstring::npos ? L"/" : path.substr(0, slash + 1);
    return scheme + L"://" + host + dir + location;
}

bool OpenOnce(const std::string& method, const std::wstring& url, const std::string& body,
              const std::map<std::string, std::string>& headers, int timeoutMs, RawResponse& raw,
              std::string& err) {
    URL_COMPONENTS comps{};
    comps.dwStructSize = sizeof(comps);
    comps.dwSchemeLength = (DWORD)-1;
    comps.dwHostNameLength = (DWORD)-1;
    comps.dwUrlPathLength = (DWORD)-1;
    comps.dwExtraInfoLength = (DWORD)-1;
    std::wstring mutableUrl = url;
    if (!WinHttpCrackUrl(mutableUrl.c_str(), (DWORD)mutableUrl.size(), 0, &comps)) {
        err = "无效的 URL";
        return false;
    }
    if (comps.nScheme != INTERNET_SCHEME_HTTP && comps.nScheme != INTERNET_SCHEME_HTTPS) {
        err = "仅支持 HTTP/HTTPS";
        return false;
    }
    std::wstring host(comps.lpszHostName, comps.dwHostNameLength);
    std::wstring path(comps.lpszUrlPath, comps.dwUrlPathLength);
    if (comps.dwExtraInfoLength > 0) path += std::wstring(comps.lpszExtraInfo, comps.dwExtraInfoLength);
    if (path.empty()) path = L"/";
    raw.session = WinHttpOpen(L"HiteBirthCraft/1.5.1 (Windows; WebView2 Launcher)", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                              WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!raw.session)
        raw.session = WinHttpOpen(L"HiteBirthCraft/1.5.1", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME,
                                  WINHTTP_NO_PROXY_BYPASS, 0);
    if (!raw.session) {
        err = "无法初始化网络会话: " + Utf8(Win32ErrorText(GetLastError()));
        return false;
    }
    WinHttpSetTimeouts(raw.session, std::min(timeoutMs, 20000), std::min(timeoutMs, 20000), timeoutMs, timeoutMs);
    raw.connect = WinHttpConnect(raw.session, host.c_str(), comps.nPort, 0);
    if (!raw.connect) {
        err = "无法连接服务器: " + Utf8(Win32ErrorText(GetLastError()));
        return false;
    }
    std::wstring methodW = Wide(method);
    DWORD flags = comps.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0;
    raw.request = WinHttpOpenRequest(raw.connect, methodW.c_str(), path.c_str(), nullptr, WINHTTP_NO_REFERER,
                                     WINHTTP_DEFAULT_ACCEPT_TYPES, flags);
    if (!raw.request) {
        err = "无法创建 HTTP 请求: " + Utf8(Win32ErrorText(GetLastError()));
        return false;
    }
    DWORD protocols = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2;
    (void)protocols;
    std::wstring headerText;
    bool hasUA = false, hasAccept = false, hasConnection = false;
    for (const auto& [k, v] : headers) {
        if (IEquals(k, "User-Agent")) hasUA = true;
        if (IEquals(k, "Accept")) hasAccept = true;
        if (IEquals(k, "Connection")) hasConnection = true;
        headerText += Wide(k) + L": " + Wide(v) + L"\r\n";
    }
    if (!hasUA) headerText += L"User-Agent: HiteBirthCraft/1.5.1 (Windows; WebView2 Launcher)\r\n";
    if (!hasAccept) headerText += L"Accept: */*\r\n";
    if (!hasConnection) headerText += L"Connection: close\r\n";
    WinHttpAddRequestHeaders(raw.request, headerText.c_str(), (DWORD)-1,
                             WINHTTP_ADDREQ_FLAG_ADD | WINHTTP_ADDREQ_FLAG_REPLACE);
    LPVOID bodyPtr = body.empty() ? WINHTTP_NO_REQUEST_DATA : (LPVOID)body.data();
    DWORD bodyLen = (DWORD)body.size();
    if (!WinHttpSendRequest(raw.request, WINHTTP_NO_ADDITIONAL_HEADERS, 0, bodyPtr, bodyLen, bodyLen, 0)) {
        err = "网络发送失败: " + Utf8(Win32ErrorText(GetLastError()));
        return false;
    }
    if (!WinHttpReceiveResponse(raw.request, nullptr)) {
        err = "网络接收失败: " + Utf8(Win32ErrorText(GetLastError()));
        return false;
    }
    DWORD status = 0, statusSize = sizeof(status);
    if (!WinHttpQueryHeaders(raw.request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                             WINHTTP_HEADER_NAME_BY_INDEX, &status, &statusSize, WINHTTP_NO_HEADER_INDEX)) {
        err = "无法读取 HTTP 状态码";
        return false;
    }
    raw.status = status;
    raw.location = QueryHeaderString(raw.request, WINHTTP_QUERY_LOCATION);
    std::wstring len = QueryHeaderString(raw.request, WINHTTP_QUERY_CONTENT_LENGTH);
    if (!len.empty()) {
        try {
            raw.contentLength = std::stoull(Utf8(len));
            raw.hasContentLength = true;
        } catch (...) {}
    }
    return true;
}

bool OpenWithRedirects(const std::string& method, const std::string& url, const std::string& body,
                       const std::map<std::string, std::string>& headers, int timeoutMs, RawResponse& raw,
                       std::string& err) {
    std::wstring current = Wide(url);
    std::string currentMethod = method;
    std::string currentBody = body;
    for (int hop = 0; hop < 7; ++hop) {
        raw.Close();
        if (!OpenOnce(currentMethod, current, currentBody, headers, timeoutMs, raw, err)) return false;
        if (raw.status == 301 || raw.status == 302 || raw.status == 303 || raw.status == 307 || raw.status == 308) {
            if (raw.location.empty()) {
                err = "服务器返回了没有目标地址的重定向";
                return false;
            }
            current = ResolveRedirect(current, raw.location);
            if (raw.status == 303) {
                currentMethod = "GET";
                currentBody.clear();
            }
            continue;
        }
        return true;
    }
    err = "重定向次数过多";
    return false;
}

bool ReadAll(RawResponse& raw, std::string& out, size_t maxBytes, std::string& err) {
    out.clear();
    std::array<char, 65536> buffer{};
    for (;;) {
        DWORD available = 0;
        if (!WinHttpQueryDataAvailable(raw.request, &available)) {
            err = "读取响应失败: " + Utf8(Win32ErrorText(GetLastError()));
            return false;
        }
        if (available == 0) break;
        DWORD wanted = std::min<DWORD>(available, (DWORD)buffer.size());
        DWORD got = 0;
        if (!WinHttpReadData(raw.request, buffer.data(), wanted, &got)) {
            err = "读取响应失败: " + Utf8(Win32ErrorText(GetLastError()));
            return false;
        }
        if (got == 0) break;
        if (out.size() + got > maxBytes) {
            err = "服务器响应过大";
            return false;
        }
        out.append(buffer.data(), got);
    }
    return true;
}

bool HashMatches(const fs::path& file, const std::string& sha1, const std::string& sha512, const std::string& md5) {
    if (!sha1.empty() && !IEquals(Sha1File(file), sha1)) return false;
    if (!md5.empty() && !IEquals(Md5File(file), md5)) return false;
    if (!sha512.empty()) {
        auto bytes = ReadBytes(file);
        if (!bytes || !IEquals(Sha512Bytes(*bytes), sha512)) return false;
    }
    return true;
}

} // namespace

HttpResult HttpRequest(const std::string& method, const std::string& url, const std::string& body,
                       const std::map<std::string, std::string>& headers, int timeoutMs, size_t maxBytes) {
    HttpResult result;
    RawResponse raw;
    if (!OpenWithRedirects(method, url, body, headers, timeoutMs, raw, result.error)) return result;
    result.status = (long)raw.status;
    if (!ReadAll(raw, result.body, maxBytes, result.error)) return result;
    return result;
}

HttpResult HttpGet(const std::string& url, const std::map<std::string, std::string>& headers, int timeoutMs,
                   size_t maxBytes) {
    return HttpRequest("GET", url, {}, headers, timeoutMs, maxBytes);
}

HttpResult HttpPostJson(const std::string& url, const std::string& jsonBody,
                        const std::map<std::string, std::string>& headers, int timeoutMs) {
    auto h = headers;
    h["Content-Type"] = "application/json";
    h["Accept"] = "application/json";
    return HttpRequest("POST", url, jsonBody, h, timeoutMs);
}

HttpResult HttpPostForm(const std::string& url, const std::string& formBody,
                        const std::map<std::string, std::string>& headers, int timeoutMs) {
    auto h = headers;
    h["Content-Type"] = "application/x-www-form-urlencoded";
    h["Accept"] = "application/json";
    return HttpRequest("POST", url, formBody, h, timeoutMs);
}

DownloadOutcome DownloadFile(const std::vector<std::string>& urls, const fs::path& dest, const std::string& sha1,
                             const ProgressFn& progress, const CancelFn& cancelled, const std::string& sha512,
                             const std::string& md5) {
    DownloadOutcome outcome;
    std::error_code ec;
    if (dest.has_parent_path()) fs::create_directories(dest.parent_path(), ec);
    fs::path part = dest;
    part += L".part";

    if (FileExists(dest)) {
        bool ok = true;
        if (!sha1.empty() && !IEquals(Sha1File(dest), sha1)) ok = false;
        if (ok && !sha512.empty()) {
            auto bytes = ReadBytes(dest);
            ok = bytes && IEquals(Sha512Bytes(*bytes), sha512);
        }
        if (ok) {
            uint64_t size = FileSize(dest);
            outcome.ok = true;
            outcome.bytes = size;
            if (progress) progress(size, size);
            return outcome;
        }
        fs::remove(dest, ec);
    }

    std::string lastError = "没有可用的下载地址";
    for (const auto& url : urls) {
        if (url.empty()) continue;
        for (int attempt = 0; attempt < 2; ++attempt) {
            if (cancelled && cancelled()) {
                outcome.cancelled = true;
                outcome.error = "已取消";
                return outcome;
            }
            uint64_t existing = FileExists(part) ? FileSize(part) : 0;
            std::map<std::string, std::string> headers;
            headers["Accept-Encoding"] = "identity";
            if (StartsWith(url, "https://fill-data.papermc.io/") || StartsWith(url, "https://fill.papermc.io/"))
                headers["User-Agent"] = "HiteBirthCraft/1.5.1 (https://github.com/flightenglessyyzplane/HiteBirthCraft)";
            if (existing > 0) headers["Range"] = "bytes=" + std::to_string(existing) + "-";
            RawResponse raw;
            std::string err;
            if (!OpenWithRedirects("GET", url, {}, headers, 30000, raw, err)) {
                lastError = err;
                continue;
            }
            if (raw.status != 200 && raw.status != 206) {
                lastError = "HTTP " + std::to_string(raw.status) + " · " + url;
                if (attempt == 0) {
                    std::this_thread::sleep_for(std::chrono::milliseconds(350));
                    continue;
                }
                break;
            }
            bool append = raw.status == 206 && existing > 0;
            std::ofstream out(part, std::ios::binary | (append ? std::ios::app : std::ios::trunc));
            if (!out) {
                outcome.error = "无法写入文件: " + PathUtf8(part);
                return outcome;
            }
            uint64_t done = append ? existing : 0;
            uint64_t total = raw.hasContentLength ? done + raw.contentLength : 0;
            if (progress) progress(done, total);
            bool ioError = false;
            bool transportError = false;
            std::array<char, 131072> buffer{};
            for (;;) {
                if (cancelled && cancelled()) {
                    out.close();
                    outcome.cancelled = true;
                    outcome.error = "已取消";
                    return outcome;
                }
                DWORD available = 0;
                if (!WinHttpQueryDataAvailable(raw.request, &available)) {
                    transportError = true;
                    err = Utf8(Win32ErrorText(GetLastError()));
                    break;
                }
                if (available == 0) break;
                DWORD wanted = std::min<DWORD>(available, (DWORD)buffer.size());
                DWORD got = 0;
                if (!WinHttpReadData(raw.request, buffer.data(), wanted, &got)) {
                    transportError = true;
                    err = Utf8(Win32ErrorText(GetLastError()));
                    break;
                }
                if (got == 0) break;
                out.write(buffer.data(), got);
                if (!out) {
                    ioError = true;
                    break;
                }
                done += got;
                if (progress) progress(done, total);
            }
            out.close();
            if (ioError) {
                outcome.error = "写入下载文件失败: " + PathUtf8(part);
                return outcome;
            }
            if (transportError) {
                lastError = "下载中断: " + err;
                // Keep partial file for range resume on the next attempt.
                std::this_thread::sleep_for(std::chrono::milliseconds(350));
                continue;
            }
            bool hashOk = HashMatches(part, sha1, sha512, md5);
            if (!hashOk) {
                lastError = "文件校验失败（SHA-1 不匹配）";
                fs::remove(part, ec);
                continue;
            }
            fs::rename(part, dest, ec);
            if (ec) {
                fs::remove(dest, ec);
                fs::rename(part, dest, ec);
            }
            if (ec) {
                outcome.error = "无法保存下载文件: " + PathUtf8(dest);
                return outcome;
            }
            outcome.ok = true;
            outcome.bytes = done;
            outcome.url = url;
            return outcome;
        }
    }
    outcome.error = lastError;
    return outcome;
}

} // namespace hbc
