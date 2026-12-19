#include "util.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cctype>
#include <fstream>
#include <iomanip>
#include <random>
#include <sstream>
#include <tlhelp32.h>
#include <objbase.h>

namespace hbc {

std::string Utf8(const std::wstring& value) {
    if (value.empty()) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, value.data(), (int)value.size(), nullptr, 0, nullptr, nullptr);
    std::string out((size_t)std::max(n, 0), '\0');
    if (n > 0) WideCharToMultiByte(CP_UTF8, 0, value.data(), (int)value.size(), out.data(), n, nullptr, nullptr);
    return out;
}

std::wstring Wide(const std::string& value) {
    if (value.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, value.data(), (int)value.size(), nullptr, 0);
    std::wstring out((size_t)std::max(n, 0), L'\0');
    if (n > 0) MultiByteToWideChar(CP_UTF8, 0, value.data(), (int)value.size(), out.data(), n);
    return out;
}

std::string PathUtf8(const fs::path& path) {
    auto value = path.u8string();
    return std::string(reinterpret_cast<const char*>(value.data()), value.size());
}

fs::path U8Path(const std::string& value) {
    auto u8 = reinterpret_cast<const char8_t*>(value.data());
    return fs::path(std::u8string(u8, value.size()));
}

int64_t NowMs() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(
               std::chrono::system_clock::now().time_since_epoch())
        .count();
}

int64_t UnixSeconds() { return NowMs() / 1000; }

std::string IsoFromMs(int64_t ms) {
    auto seconds = ms / 1000;
    std::time_t tt = (std::time_t)seconds;
    std::tm tm{};
    gmtime_s(&tm, &tt);
    char buffer[40];
    std::strftime(buffer, sizeof(buffer), "%Y-%m-%dT%H:%M:%SZ", &tm);
    return buffer;
}

std::string NowIso() { return IsoFromMs(NowMs()); }

std::string RandomHex(size_t bytes) {
    static thread_local std::mt19937_64 rng{std::random_device{}()};
    std::uniform_int_distribution<int> dist(0, 255);
    std::vector<uint8_t> data(bytes);
    for (auto& b : data) b = (uint8_t)dist(rng);
    return HexEncode(data.data(), data.size());
}

std::string NewId(size_t bytes) { return RandomHex(bytes); }

std::string GuidString(bool upper) {
    GUID guid{};
    CoCreateGuid(&guid);
    wchar_t buffer[64];
    StringFromGUID2(guid, buffer, 64);
    std::wstring s(buffer);
    if (s.size() >= 2 && s.front() == L'{' && s.back() == L'}') s = s.substr(1, s.size() - 2);
    auto out = Utf8(s);
    if (upper) out = ToUpper(out);
    return out;
}

std::string Trim(std::string value) {
    auto isSpace = [](unsigned char c) { return std::isspace(c) != 0; };
    while (!value.empty() && isSpace((unsigned char)value.front())) value.erase(value.begin());
    while (!value.empty() && isSpace((unsigned char)value.back())) value.pop_back();
    return value;
}

std::string ToLower(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(),
                   [](unsigned char c) { return (char)std::tolower(c); });
    return value;
}

std::string ToUpper(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(),
                   [](unsigned char c) { return (char)std::toupper(c); });
    return value;
}

bool StartsWith(std::string_view value, std::string_view prefix) {
    return value.size() >= prefix.size() && value.substr(0, prefix.size()) == prefix;
}

bool EndsWith(std::string_view value, std::string_view suffix) {
    return value.size() >= suffix.size() && value.substr(value.size() - suffix.size()) == suffix;
}

bool IEquals(std::string_view a, std::string_view b) { return ToLower(std::string(a)) == ToLower(std::string(b)); }

std::string ReplaceAll(std::string value, std::string_view from, std::string_view to) {
    if (from.empty()) return value;
    size_t pos = 0;
    while ((pos = value.find(from, pos)) != std::string::npos) {
        value.replace(pos, from.size(), to);
        pos += to.size();
    }
    return value;
}

std::vector<std::string> Split(std::string_view value, char delim, bool skipEmpty) {
    std::vector<std::string> parts;
    size_t start = 0;
    while (start <= value.size()) {
        size_t pos = value.find(delim, start);
        if (pos == std::string_view::npos) pos = value.size();
        auto part = std::string(value.substr(start, pos - start));
        if (!skipEmpty || !part.empty()) parts.push_back(part);
        if (pos == value.size()) break;
        start = pos + 1;
    }
    return parts;
}

std::string Join(const std::vector<std::string>& values, std::string_view delim) {
    std::string out;
    for (size_t i = 0; i < values.size(); ++i) {
        if (i) out += delim;
        out += values[i];
    }
    return out;
}

std::string SanitizeFilename(const std::string& value) {
    std::string out;
    for (unsigned char c : value) {
        if (c < 32 || c == '<' || c == '>' || c == ':' || c == '"' || c == '/' || c == '\\' || c == '|' ||
            c == '?' || c == '*') {
            out.push_back('_');
        } else {
            out.push_back((char)c);
        }
    }
    out = Trim(out);
    while (!out.empty() && (out.back() == '.' || out.back() == ' ')) out.pop_back();
    if (out.empty()) out = "file";
    if (out == "." || out == "..") out = "_";
    return out;
}

std::string FormatBytes(uint64_t bytes) {
    static const char* units[] = {"B", "KB", "MB", "GB", "TB"};
    double value = (double)bytes;
    int unit = 0;
    while (value >= 1024.0 && unit < 4) {
        value /= 1024.0;
        ++unit;
    }
    char buffer[64];
    if (unit == 0)
        std::snprintf(buffer, sizeof(buffer), "%.0f %s", value, units[unit]);
    else
        std::snprintf(buffer, sizeof(buffer), "%.1f %s", value, units[unit]);
    return buffer;
}

bool EnsureDir(const fs::path& path) {
    std::error_code ec;
    if (fs::exists(path, ec)) return fs::is_directory(path, ec);
    fs::create_directories(path, ec);
    return !ec;
}

std::optional<std::vector<uint8_t>> ReadBytes(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return std::nullopt;
    in.seekg(0, std::ios::end);
    auto end = in.tellg();
    if (end < 0) return std::nullopt;
    in.seekg(0, std::ios::beg);
    std::vector<uint8_t> data((size_t)end);
    if (!data.empty()) in.read(reinterpret_cast<char*>(data.data()), (std::streamsize)data.size());
    if (!in && !data.empty()) return std::nullopt;
    return data;
}

std::optional<std::string> ReadText(const fs::path& path) {
    auto data = ReadBytes(path);
    if (!data) return std::nullopt;
    std::string s(data->begin(), data->end());
    if (s.size() >= 3 && (unsigned char)s[0] == 0xEF && (unsigned char)s[1] == 0xBB && (unsigned char)s[2] == 0xBF)
        s.erase(0, 3);
    return s;
}

bool WriteBytesAtomic(const fs::path& path, const void* data, size_t size) {
    std::error_code ec;
    if (path.has_parent_path()) fs::create_directories(path.parent_path(), ec);
    fs::path temp = path;
    temp += L".tmp-" + Wide(RandomHex(4));
    {
        std::ofstream out(temp, std::ios::binary | std::ios::trunc);
        if (!out) return false;
        if (size) out.write(reinterpret_cast<const char*>(data), (std::streamsize)size);
        out.flush();
        if (!out) {
            out.close();
            fs::remove(temp, ec);
            return false;
        }
    }
    fs::rename(temp, path, ec);
    if (ec) {
        // Windows rename fails when the destination exists.
        std::error_code ec2;
        fs::remove(path, ec2);
        fs::rename(temp, path, ec);
        if (ec) {
            fs::remove(temp, ec2);
            return false;
        }
    }
    return true;
}

bool WriteTextAtomic(const fs::path& path, const std::string& text) {
    return WriteBytesAtomic(path, text.data(), text.size());
}

bool FileExists(const fs::path& path) {
    std::error_code ec;
    return fs::is_regular_file(path, ec);
}

uint64_t FileSize(const fs::path& path) {
    std::error_code ec;
    auto n = fs::file_size(path, ec);
    return ec ? 0 : (uint64_t)n;
}

bool CopyFileTo(const fs::path& from, const fs::path& to) {
    std::error_code ec;
    if (to.has_parent_path()) fs::create_directories(to.parent_path(), ec);
    fs::copy_file(from, to, fs::copy_options::overwrite_existing, ec);
    return !ec;
}

void CopyDirectoryRecursive(const fs::path& from, const fs::path& to, const std::vector<std::string>& excludeTop) {
    std::error_code ec;
    if (!fs::exists(from, ec)) return;
    fs::create_directories(to, ec);
    for (auto it = fs::recursive_directory_iterator(from, fs::directory_options::skip_permission_denied, ec);
         it != fs::recursive_directory_iterator(); it.increment(ec)) {
        if (ec) break;
        auto rel = fs::relative(it->path(), from, ec);
        if (ec || rel.empty()) continue;
        auto first = rel.begin()->u8string();
        if (!excludeTop.empty() &&
            std::find(excludeTop.begin(), excludeTop.end(), std::string(first.begin(), first.end())) != excludeTop.end())
            continue;
        auto target = to / rel;
        if (it->is_directory(ec)) {
            fs::create_directories(target, ec);
        } else if (it->is_regular_file(ec)) {
            fs::create_directories(target.parent_path(), ec);
            fs::copy_file(it->path(), target, fs::copy_options::overwrite_existing, ec);
        }
    }
}

void RemoveTreeQuiet(const fs::path& path) {
    std::error_code ec;
    fs::remove_all(path, ec);
}

std::string DetectMime(const fs::path& path) {
    auto ext = ToLower(PathUtf8(path.extension()));
    if (ext == ".html" || ext == ".htm") return "text/html; charset=utf-8";
    if (ext == ".css") return "text/css; charset=utf-8";
    if (ext == ".js" || ext == ".mjs") return "text/javascript; charset=utf-8";
    if (ext == ".json") return "application/json; charset=utf-8";
    if (ext == ".svg") return "image/svg+xml";
    if (ext == ".png") return "image/png";
    if (ext == ".jpg" || ext == ".jpeg") return "image/jpeg";
    if (ext == ".webp") return "image/webp";
    if (ext == ".gif") return "image/gif";
    if (ext == ".ico") return "image/x-icon";
    if (ext == ".woff2") return "font/woff2";
    if (ext == ".mp3") return "audio/mpeg";
    if (ext == ".wav") return "audio/wav";
    if (ext == ".ogg") return "audio/ogg";
    if (ext == ".flac") return "audio/flac";
    if (ext == ".m4a") return "audio/mp4";
    if (ext == ".txt" || ext == ".log") return "text/plain; charset=utf-8";
    return "application/octet-stream";
}

static const char kB64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

std::string Base64Encode(const uint8_t* data, size_t size) {
    std::string out;
    out.reserve(((size + 2) / 3) * 4);
    for (size_t i = 0; i < size; i += 3) {
        uint32_t n = (uint32_t)data[i] << 16;
        if (i + 1 < size) n |= (uint32_t)data[i + 1] << 8;
        if (i + 2 < size) n |= data[i + 2];
        out.push_back(kB64[(n >> 18) & 63]);
        out.push_back(kB64[(n >> 12) & 63]);
        out.push_back(i + 1 < size ? kB64[(n >> 6) & 63] : '=');
        out.push_back(i + 2 < size ? kB64[n & 63] : '=');
    }
    return out;
}

std::string Base64Encode(const std::vector<uint8_t>& data) { return Base64Encode(data.data(), data.size()); }
std::string Base64Encode(std::string_view data) { return Base64Encode(reinterpret_cast<const uint8_t*>(data.data()), data.size()); }

std::optional<std::vector<uint8_t>> Base64Decode(std::string_view text) {
    static std::array<int, 256> table = [] {
        std::array<int, 256> t{};
        t.fill(-1);
        for (int i = 0; i < 64; ++i) t[(unsigned char)kB64[i]] = i;
        return t;
    }();
    std::vector<uint8_t> out;
    out.reserve(text.size() * 3 / 4);
    uint32_t buffer = 0;
    int bits = 0;
    for (unsigned char c : text) {
        if (c == '=') break;
        if (c == '\r' || c == '\n' || c == ' ' || c == '\t') continue;
        int v = table[c];
        if (v < 0) return std::nullopt;
        buffer = (buffer << 6) | (uint32_t)v;
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            out.push_back((uint8_t)((buffer >> bits) & 0xFF));
        }
    }
    return out;
}

std::string Base64UrlEncode(std::string_view data) {
    auto out = Base64Encode(data);
    std::replace(out.begin(), out.end(), '+', '-');
    std::replace(out.begin(), out.end(), '/', '_');
    while (!out.empty() && out.back() == '=') out.pop_back();
    return out;
}

std::optional<std::string> Base64UrlDecode(std::string_view text) {
    std::string s(text);
    std::replace(s.begin(), s.end(), '-', '+');
    std::replace(s.begin(), s.end(), '_', '/');
    while (s.size() % 4) s.push_back('=');
    auto bytes = Base64Decode(s);
    if (!bytes) return std::nullopt;
    return std::string(bytes->begin(), bytes->end());
}

std::string UrlEncode(std::string_view value) {
    static const char* hex = "0123456789ABCDEF";
    std::string out;
    for (unsigned char c : value) {
        if (std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') {
            out.push_back((char)c);
        } else {
            out.push_back('%');
            out.push_back(hex[c >> 4]);
            out.push_back(hex[c & 15]);
        }
    }
    return out;
}

std::string UrlDecode(std::string_view value) {
    std::string out;
    auto hexval = [](char c) -> int {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        return -1;
    };
    for (size_t i = 0; i < value.size(); ++i) {
        if (value[i] == '%' && i + 2 < value.size()) {
            int a = hexval(value[i + 1]), b = hexval(value[i + 2]);
            if (a >= 0 && b >= 0) {
                out.push_back((char)((a << 4) | b));
                i += 2;
                continue;
            }
        }
        out.push_back(value[i] == '+' ? ' ' : value[i]);
    }
    return out;
}

std::string HtmlEscape(std::string_view value) {
    std::string out;
    for (char c : value) {
        switch (c) {
            case '&': out += "&amp;"; break;
            case '<': out += "&lt;"; break;
            case '>': out += "&gt;"; break;
            case '"': out += "&quot;"; break;
            default: out.push_back(c);
        }
    }
    return out;
}

std::string HexEncode(const uint8_t* data, size_t size) {
    static const char* digits = "0123456789abcdef";
    std::string out;
    out.resize(size * 2);
    for (size_t i = 0; i < size; ++i) {
        out[i * 2] = digits[data[i] >> 4];
        out[i * 2 + 1] = digits[data[i] & 15];
    }
    return out;
}

std::string HexEncode(const std::vector<uint8_t>& data) { return HexEncode(data.data(), data.size()); }

std::vector<std::string> SplitCommandLine(const std::string& commandLine) {
    std::vector<std::string> args;
    std::string current;
    bool inQuote = false;
    bool hasToken = false;
    for (size_t i = 0; i < commandLine.size(); ++i) {
        char c = commandLine[i];
        if (c == '\\') {
            size_t count = 0;
            while (i < commandLine.size() && commandLine[i] == '\\') {
                ++count;
                ++i;
            }
            if (i < commandLine.size() && commandLine[i] == '"') {
                current.append(count / 2, '\\');
                hasToken = true;
                if (count % 2 == 1) {
                    current.push_back('"');
                } else {
                    inQuote = !inQuote;
                }
                continue;
            }
            current.append(count, '\\');
            hasToken = true;
            if (i >= commandLine.size()) break;
            --i; // reprocess the non-backslash character
            continue;
        }
        if (c == '"') {
            inQuote = !inQuote;
            hasToken = true;
        } else if (!inQuote && std::isspace((unsigned char)c)) {
            if (hasToken) {
                args.push_back(current);
                current.clear();
                hasToken = false;
            }
        } else {
            current.push_back(c);
            hasToken = true;
        }
    }
    if (hasToken) args.push_back(current);
    return args;
}

std::string QuoteWindowsArg(const std::string& arg) {
    if (!arg.empty() && arg.find_first_of(" \t\n\v\"") == std::string::npos) return arg;
    std::string out = "\"";
    size_t backslashes = 0;
    for (char c : arg) {
        if (c == '\\') {
            ++backslashes;
        } else if (c == '"') {
            out.append(backslashes * 2 + 1, '\\');
            out.push_back('"');
            backslashes = 0;
        } else {
            out.append(backslashes, '\\');
            backslashes = 0;
            out.push_back(c);
        }
    }
    out.append(backslashes * 2, '\\');
    out.push_back('"');
    return out;
}

std::string JoinWindowsArgs(const std::vector<std::string>& args) {
    std::string out;
    for (const auto& a : args) {
        if (!out.empty()) out.push_back(' ');
        out += QuoteWindowsArg(a);
    }
    return out;
}

std::wstring Win32ErrorText(DWORD code) {
    wchar_t* buffer = nullptr;
    FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
                   nullptr, code, MAKELANGID(LANG_NEUTRAL, SUBLANG_DEFAULT), (LPWSTR)&buffer, 0, nullptr);
    std::wstring msg = buffer ? buffer : L"Unknown error";
    if (buffer) LocalFree(buffer);
    while (!msg.empty() && (msg.back() == L'\r' || msg.back() == L'\n' || msg.back() == L' ')) msg.pop_back();
    return msg;
}

bool IsProcessAlive(DWORD pid) {
    if (!pid) return false;
    HANDLE h = OpenProcess(SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!h) return false;
    DWORD code = 0;
    bool alive = GetExitCodeProcess(h, &code) && code == STILL_ACTIVE;
    CloseHandle(h);
    return alive;
}

bool TerminateProcessTree(DWORD pid) {
    if (!pid) return false;
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    std::vector<DWORD> children;
    if (snap != INVALID_HANDLE_VALUE) {
        PROCESSENTRY32W entry{};
        entry.dwSize = sizeof(entry);
        for (BOOL ok = Process32FirstW(snap, &entry); ok; ok = Process32NextW(snap, &entry)) {
            if (entry.th32ParentProcessID == pid) children.push_back(entry.th32ProcessID);
        }
        CloseHandle(snap);
    }
    for (DWORD child : children) TerminateProcessTree(child);
    HANDLE h = OpenProcess(PROCESS_TERMINATE, FALSE, pid);
    bool ok = false;
    if (h) {
        ok = TerminateProcess(h, 1) != 0;
        CloseHandle(h);
    }
    return ok;
}

fs::path ExecutableDir() {
    wchar_t buffer[32768];
    DWORD n = GetModuleFileNameW(nullptr, buffer, 32768);
    if (n == 0) return fs::current_path();
    return fs::path(std::wstring(buffer, n)).parent_path();
}

fs::path ResourceDir() {
    {
        wchar_t envValue[32768];
        DWORD len = GetEnvironmentVariableW(L"HBC_RUNTIME_RESOURCE_DIR", envValue, 32768);
        if (len > 0 && len < 32768) {
            std::error_code ec;
            fs::path runtime(std::wstring(envValue, len));
            if (fs::exists(runtime / L"seed", ec)) return runtime;
        }
    }
    std::vector<fs::path> candidates;
    auto exe = ExecutableDir();
    candidates.push_back(exe / L"resources");
    candidates.push_back(exe.parent_path() / L"resources");
    candidates.push_back(exe.parent_path().parent_path() / L"resources");
    candidates.push_back(exe.parent_path().parent_path().parent_path() / L"resources");
#ifdef HBC_SOURCE_RESOURCE_DIR
    candidates.push_back(U8Path(HBC_SOURCE_RESOURCE_DIR));
#endif
    std::error_code ec;
    for (const auto& c : candidates) {
        if (fs::exists(c / L"seed", ec)) return c;
    }
    return exe / L"resources";
}

} // namespace hbc
