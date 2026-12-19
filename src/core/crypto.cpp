#include "crypto.hpp"
#include "util.hpp"

#include <array>
#include <fstream>
#include <vector>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <bcrypt.h>
#include <wincrypt.h>

namespace hbc {

static std::vector<uint8_t> HashBytes(LPCWSTR algorithm, const uint8_t* data, size_t size) {
    BCRYPT_ALG_HANDLE alg = nullptr;
    BCRYPT_HASH_HANDLE hash = nullptr;
    std::vector<uint8_t> result;
    if (BCryptOpenAlgorithmProvider(&alg, algorithm, nullptr, 0) < 0) return result;
    DWORD objectSize = 0, hashSize = 0, cb = 0;
    BCryptGetProperty(alg, BCRYPT_OBJECT_LENGTH, (PUCHAR)&objectSize, sizeof(objectSize), &cb, 0);
    BCryptGetProperty(alg, BCRYPT_HASH_LENGTH, (PUCHAR)&hashSize, sizeof(hashSize), &cb, 0);
    std::vector<uint8_t> object(objectSize);
    result.resize(hashSize);
    if (BCryptCreateHash(alg, &hash, object.data(), objectSize, nullptr, 0, 0) >= 0) {
        BCryptHashData(hash, (PUCHAR)data, (ULONG)size, 0);
        BCryptFinishHash(hash, result.data(), hashSize, 0);
        BCryptDestroyHash(hash);
    }
    BCryptCloseAlgorithmProvider(alg, 0);
    return result;
}

static std::vector<uint8_t> HashFileBytes(LPCWSTR algorithm, const std::filesystem::path& path) {
    BCRYPT_ALG_HANDLE alg = nullptr;
    BCRYPT_HASH_HANDLE hash = nullptr;
    std::vector<uint8_t> result;
    std::ifstream in(path, std::ios::binary);
    if (!in) return result;
    if (BCryptOpenAlgorithmProvider(&alg, algorithm, nullptr, 0) < 0) return result;
    DWORD objectSize = 0, hashSize = 0, cb = 0;
    BCryptGetProperty(alg, BCRYPT_OBJECT_LENGTH, (PUCHAR)&objectSize, sizeof(objectSize), &cb, 0);
    BCryptGetProperty(alg, BCRYPT_HASH_LENGTH, (PUCHAR)&hashSize, sizeof(hashSize), &cb, 0);
    std::vector<uint8_t> object(objectSize);
    result.resize(hashSize);
    if (BCryptCreateHash(alg, &hash, object.data(), objectSize, nullptr, 0, 0) >= 0) {
        std::vector<char> buffer(1 << 20);
        while (in) {
            in.read(buffer.data(), (std::streamsize)buffer.size());
            auto got = in.gcount();
            if (got > 0) BCryptHashData(hash, (PUCHAR)buffer.data(), (ULONG)got, 0);
        }
        BCryptFinishHash(hash, result.data(), hashSize, 0);
        BCryptDestroyHash(hash);
    }
    BCryptCloseAlgorithmProvider(alg, 0);
    return result;
}

std::string Sha1(const std::string& data) {
    auto b = HashBytes(BCRYPT_SHA1_ALGORITHM, reinterpret_cast<const uint8_t*>(data.data()), data.size());
    return HexEncode(b);
}
std::string Sha1Bytes(const std::vector<uint8_t>& data) {
    auto b = HashBytes(BCRYPT_SHA1_ALGORITHM, data.data(), data.size());
    return HexEncode(b);
}
std::string Sha1File(const std::filesystem::path& path) {
    return HexEncode(HashFileBytes(BCRYPT_SHA1_ALGORITHM, path));
}
std::string Sha256(const std::string& data) {
    auto b = HashBytes(BCRYPT_SHA256_ALGORITHM, reinterpret_cast<const uint8_t*>(data.data()), data.size());
    return HexEncode(b);
}
std::string Sha256File(const std::filesystem::path& path) {
    return HexEncode(HashFileBytes(BCRYPT_SHA256_ALGORITHM, path));
}
std::string Sha512Bytes(const std::vector<uint8_t>& data) {
    auto b = HashBytes(BCRYPT_SHA512_ALGORITHM, data.data(), data.size());
    return HexEncode(b);
}
std::string Md5File(const std::filesystem::path& path) {
    return HexEncode(HashFileBytes(BCRYPT_MD5_ALGORITHM, path));
}
std::string Md5Raw(const std::string& data) {
    auto b = HashBytes(BCRYPT_MD5_ALGORITHM, reinterpret_cast<const uint8_t*>(data.data()), data.size());
    return std::string(b.begin(), b.end());
}
std::string Md5Bytes(const std::vector<uint8_t>& data) {
    auto b = HashBytes(BCRYPT_MD5_ALGORITHM, data.data(), data.size());
    return HexEncode(b);
}
std::string Md5Hex(const std::string& data) {
    auto b = HashBytes(BCRYPT_MD5_ALGORITHM, reinterpret_cast<const uint8_t*>(data.data()), data.size());
    return HexEncode(b);
}

std::string OfflineUuid(const std::string& playerName) {
    auto raw = HashBytes(BCRYPT_MD5_ALGORITHM, reinterpret_cast<const uint8_t*>(("OfflinePlayer:" + playerName).data()),
                         ("OfflinePlayer:" + playerName).size());
    if (raw.size() != 16) return {};
    raw[6] = (raw[6] & 0x0F) | 0x30;
    raw[8] = (raw[8] & 0x3F) | 0x80;
    return HexEncode(raw);
}

std::string NormalizeUuid(const std::string& uuid) {
    std::string out;
    for (char c : uuid) {
        if (std::isxdigit((unsigned char)c)) out.push_back((char)std::tolower((unsigned char)c));
    }
    if (out.size() == 32) {
        return out.substr(0, 8) + "-" + out.substr(8, 4) + "-" + out.substr(12, 4) + "-" + out.substr(16, 4) + "-" +
               out.substr(20, 12);
    }
    return uuid;
}

std::string DpapiProtect(const std::string& plain) {
    if (plain.empty()) return {};
    DATA_BLOB in{(DWORD)plain.size(), (BYTE*)plain.data()};
    DATA_BLOB out{};
    if (!CryptProtectData(&in, L"HiteBirthCraft", nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out)) return {};
    std::string encoded = Base64Encode(out.pbData, out.cbData);
    LocalFree(out.pbData);
    return encoded;
}

std::string DpapiUnprotect(const std::string& protectedBase64) {
    if (protectedBase64.empty()) return {};
    auto bytes = Base64Decode(protectedBase64);
    if (!bytes) return {};
    DATA_BLOB in{(DWORD)bytes->size(), bytes->data()};
    DATA_BLOB out{};
    if (!CryptUnprotectData(&in, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out)) return {};
    std::string plain((const char*)out.pbData, out.cbData);
    LocalFree(out.pbData);
    return plain;
}

} // namespace hbc
