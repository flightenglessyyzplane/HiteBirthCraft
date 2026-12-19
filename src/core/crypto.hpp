#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace hbc {

std::string Sha1(const std::string& data);
std::string Sha1Bytes(const std::vector<uint8_t>& data);
std::string Sha1File(const std::filesystem::path& path);
std::string Sha256(const std::string& data);
std::string Sha256File(const std::filesystem::path& path);
std::string Sha512Bytes(const std::vector<uint8_t>& data);
std::string Md5File(const std::filesystem::path& path);
std::string Md5Raw(const std::string& data);
std::string Md5Bytes(const std::vector<uint8_t>& data);
std::string Md5Hex(const std::string& data);
std::string OfflineUuid(const std::string& playerName);
std::string NormalizeUuid(const std::string& uuid);

std::string DpapiProtect(const std::string& plain);
std::string DpapiUnprotect(const std::string& protectedBase64);

} // namespace hbc
