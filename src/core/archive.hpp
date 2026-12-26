#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace hbc {

struct ZipEntry {
    std::string name;
    uint64_t size = 0;
    uint64_t compressedSize = 0;
    bool isDir = false;
    uint32_t index = 0;
};

bool IsSafeArchivePath(const std::string& name);
std::string NormalizeArchivePath(std::string name);

class ZipReader {
public:
    ZipReader();
    ~ZipReader();
    ZipReader(const ZipReader&) = delete;
    ZipReader& operator=(const ZipReader&) = delete;

    bool OpenFile(const std::filesystem::path& path, std::string* error = nullptr);
    bool OpenBytes(std::vector<uint8_t> bytes, std::string* error = nullptr);
    bool OpenBytes(const void* data, size_t size, std::string* error = nullptr);
    void Close();
    bool IsOpen() const { return open_; }

    std::vector<ZipEntry> List() const;
    // Preserve raw names for caller-side path validation; reject links and special entries.
    std::optional<std::vector<ZipEntry>> ListStrict(size_t maxEntries) const;
    bool StreamIndex(uint32_t index, const std::function<bool(const void*, size_t)>& sink) const;
    bool HasEntry(const std::string& name) const;
    std::optional<std::vector<uint8_t>> Read(const std::string& name, size_t maxBytes = 256ull * 1024 * 1024) const;
    std::optional<std::vector<uint8_t>> ReadIndex(uint32_t index, size_t maxBytes = 256ull * 1024 * 1024) const;
    std::optional<std::string> ReadText(const std::string& name, size_t maxBytes = 16ull * 1024 * 1024) const;
    std::vector<uint8_t> Buffer() const { return bytes_; }

private:
    struct Impl;
    Impl* impl_ = nullptr;
    std::vector<uint8_t> bytes_;
    bool open_ = false;
};

bool ZipExtractTo(const std::filesystem::path& zipPath, const std::filesystem::path& destDir,
                  const std::function<bool(const std::string&)>& filter = {},
                  uint64_t maxTotalBytes = 8ull * 1024 * 1024 * 1024, std::string* error = nullptr);

class ZipWriter {
public:
    ZipWriter();
    ~ZipWriter();
    ZipWriter(const ZipWriter&) = delete;
    ZipWriter& operator=(const ZipWriter&) = delete;

    bool Open(const std::filesystem::path& path, std::string* error = nullptr);
    void Close();
    bool AddData(const std::string& archiveName, const void* data, size_t size);
    bool AddText(const std::string& archiveName, const std::string& text);
    bool AddFile(const std::string& archiveName, const std::filesystem::path& filePath);
    bool AddDirectory(const std::string& archiveName);
    bool IsOpen() const { return open_; }

private:
    struct Impl;
    Impl* impl_ = nullptr;
    std::filesystem::path target_;
    bool open_ = false;
};

} // namespace hbc
