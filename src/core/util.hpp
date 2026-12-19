#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

namespace hbc {

namespace fs = std::filesystem;

std::string Utf8(const std::wstring& value);
std::wstring Wide(const std::string& value);
std::string PathUtf8(const fs::path& path);
fs::path U8Path(const std::string& value);

int64_t NowMs();
int64_t UnixSeconds();
std::string NowIso();
std::string IsoFromMs(int64_t ms);
std::string RandomHex(size_t bytes);
std::string NewId(size_t bytes = 8);
std::string GuidString(bool upper = false);

std::string Trim(std::string value);
std::string ToLower(std::string value);
std::string ToUpper(std::string value);
bool StartsWith(std::string_view value, std::string_view prefix);
bool EndsWith(std::string_view value, std::string_view suffix);
bool IEquals(std::string_view a, std::string_view b);
std::string ReplaceAll(std::string value, std::string_view from, std::string_view to);
std::vector<std::string> Split(std::string_view value, char delim, bool skipEmpty = true);
std::string Join(const std::vector<std::string>& values, std::string_view delim);
std::string SanitizeFilename(const std::string& value);
std::string FormatBytes(uint64_t bytes);

std::optional<std::vector<uint8_t>> ReadBytes(const fs::path& path);
std::optional<std::string> ReadText(const fs::path& path);
bool WriteBytesAtomic(const fs::path& path, const void* data, size_t size);
bool WriteTextAtomic(const fs::path& path, const std::string& text);
bool EnsureDir(const fs::path& path);
bool FileExists(const fs::path& path);
uint64_t FileSize(const fs::path& path);
bool CopyFileTo(const fs::path& from, const fs::path& to);
void CopyDirectoryRecursive(const fs::path& from, const fs::path& to,
                            const std::vector<std::string>& excludeTop = {});
void RemoveTreeQuiet(const fs::path& path);
std::string DetectMime(const fs::path& path);

std::string Base64Encode(const uint8_t* data, size_t size);
std::string Base64Encode(const std::vector<uint8_t>& data);
std::string Base64Encode(std::string_view data);
std::optional<std::vector<uint8_t>> Base64Decode(std::string_view text);
std::string Base64UrlEncode(std::string_view data);
std::optional<std::string> Base64UrlDecode(std::string_view text);
std::string UrlEncode(std::string_view value);
std::string UrlDecode(std::string_view value);
std::string HtmlEscape(std::string_view value);

std::string HexEncode(const uint8_t* data, size_t size);
std::string HexEncode(const std::vector<uint8_t>& data);

// Command line helpers.
std::vector<std::string> SplitCommandLine(const std::string& commandLine);
std::string QuoteWindowsArg(const std::string& arg);
std::string JoinWindowsArgs(const std::vector<std::string>& args);

// UTF-16 <-> UTF-8 and small Win32 helpers.
std::wstring Win32ErrorText(DWORD code);
bool IsProcessAlive(DWORD pid);
bool TerminateProcessTree(DWORD pid);
std::filesystem::path ExecutableDir();
std::filesystem::path ResourceDir();

} // namespace hbc
