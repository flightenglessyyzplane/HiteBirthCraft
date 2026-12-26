#include "archive.hpp"
#include "util.hpp"

#include <algorithm>
#include <cstring>
#include <fstream>

#include "miniz.h"

namespace hbc {

std::string NormalizeArchivePath(std::string name) {
    std::replace(name.begin(), name.end(), '\\', '/');
    while (StartsWith(name, "./")) name.erase(0, 2);
    while (!name.empty() && name.front() == '/') name.erase(name.begin());
    return name;
}

bool IsSafeArchivePath(const std::string& rawName) {
    auto name = NormalizeArchivePath(rawName);
    if (name.empty()) return false;
    if (name.find('\0') != std::string::npos) return false;
    if (name.size() >= 2 && name[1] == ':') return false;
    for (const auto& part : Split(name, '/', false)) {
        if (part == ".." || part == ".") return false;
    }
    return true;
}

struct ZipReader::Impl {
    mz_zip_archive zip{};
    bool initialized = false;
};

ZipReader::ZipReader() : impl_(new Impl()) {}
ZipReader::~ZipReader() {
    Close();
    delete impl_;
}

void ZipReader::Close() {
    if (impl_ && impl_->initialized) {
        mz_zip_reader_end(&impl_->zip);
        impl_->initialized = false;
    }
    open_ = false;
    bytes_.clear();
}

bool ZipReader::OpenFile(const fs::path& path, std::string* error) {
    auto data = ReadBytes(path);
    if (!data) {
        if (error) *error = "无法读取压缩包文件";
        return false;
    }
    return OpenBytes(std::move(*data), error);
}

bool ZipReader::OpenBytes(std::vector<uint8_t> bytes, std::string* error) {
    Close();
    bytes_ = std::move(bytes);
    if (bytes_.empty()) {
        if (error) *error = "压缩包为空";
        return false;
    }
    std::memset(&impl_->zip, 0, sizeof(impl_->zip));
    if (!mz_zip_reader_init_mem(&impl_->zip, bytes_.data(), bytes_.size(), 0)) {
        if (error) *error = "不是有效的 ZIP 压缩包";
        return false;
    }
    impl_->initialized = true;
    open_ = true;
    return true;
}

bool ZipReader::OpenBytes(const void* data, size_t size, std::string* error) {
    std::vector<uint8_t> copy(reinterpret_cast<const uint8_t*>(data), reinterpret_cast<const uint8_t*>(data) + size);
    return OpenBytes(std::move(copy), error);
}

std::vector<ZipEntry> ZipReader::List() const {
    std::vector<ZipEntry> entries;
    if (!open_) return entries;
    mz_uint count = mz_zip_reader_get_num_files(&impl_->zip);
    entries.reserve(count);
    for (mz_uint i = 0; i < count; ++i) {
        mz_zip_archive_file_stat stat{};
        if (!mz_zip_reader_file_stat(&impl_->zip, i, &stat)) continue;
        ZipEntry entry;
        entry.index = i;
        entry.name = NormalizeArchivePath(stat.m_filename);
        entry.size = stat.m_uncomp_size;
        entry.compressedSize = stat.m_comp_size;
        entry.isDir = mz_zip_reader_is_file_a_directory(&impl_->zip, i) != 0;
        if (entry.isDir && entry.name.empty()) continue;
        entries.push_back(std::move(entry));
    }
    return entries;
}

std::optional<std::vector<ZipEntry>> ZipReader::ListStrict(size_t maxEntries) const {
    if (!open_) return std::nullopt;
    auto count = mz_zip_reader_get_num_files(&impl_->zip);
    if (count > maxEntries) return std::nullopt;
    std::vector<ZipEntry> entries;
    entries.reserve(count);
    for (mz_uint i = 0; i < count; ++i) {
        mz_zip_archive_file_stat s{};
        if (!mz_zip_reader_file_stat(&impl_->zip, i, &s) || !s.m_is_supported || s.m_is_encrypted ||
            (s.m_external_attr & FILE_ATTRIBUTE_REPARSE_POINT) || s.m_comp_size > bytes_.size()) return std::nullopt;
        const auto type = (s.m_external_attr >> 16) & 0170000;
        if (type && type != 0100000 && type != 0040000) return std::nullopt;
        const auto length = mz_zip_reader_get_filename(&impl_->zip, i, nullptr, 0);
        if (length <= 1 || length != std::strlen(s.m_filename) + 1) return std::nullopt;
        entries.push_back({s.m_filename, s.m_uncomp_size, s.m_comp_size, s.m_is_directory != 0 || type == 0040000, i});
    }
    return entries;
}

bool ZipReader::StreamIndex(uint32_t index, const std::function<bool(const void*, size_t)>& sink) const {
    if (!open_ || !sink) return false;
    struct State { const std::function<bool(const void*, size_t)>& sink; } state{sink};
    auto write = [](void* opaque, mz_uint64, const void* data, size_t size) -> size_t {
        try { return static_cast<State*>(opaque)->sink(data, size) ? size : 0; }
        catch (...) { return 0; } // Never unwind across the C decompressor.
    };
    return mz_zip_reader_extract_to_callback(&impl_->zip, index, write, &state, 0) != 0;
}

bool ZipReader::HasEntry(const std::string& name) const {
    if (!open_) return false;
    return mz_zip_reader_locate_file(&impl_->zip, name.c_str(), nullptr, 0) >= 0;
}

std::optional<std::vector<uint8_t>> ZipReader::ReadIndex(uint32_t index, size_t maxBytes) const {
    if (!open_ || index >= mz_zip_reader_get_num_files(&impl_->zip)) return std::nullopt;
    mz_zip_archive_file_stat stat{};
    if (!mz_zip_reader_file_stat(&impl_->zip, index, &stat)) return std::nullopt;
    if (stat.m_uncomp_size > maxBytes) return std::nullopt;
    size_t size = 0;
    void* data = mz_zip_reader_extract_to_heap(&impl_->zip, index, &size, 0);
    if (!data) return std::nullopt;
    std::vector<uint8_t> out(reinterpret_cast<uint8_t*>(data), reinterpret_cast<uint8_t*>(data) + size);
    mz_free(data);
    return out;
}

std::optional<std::vector<uint8_t>> ZipReader::Read(const std::string& name, size_t maxBytes) const {
    if (!open_) return std::nullopt;
    int index = mz_zip_reader_locate_file(&impl_->zip, name.c_str(), nullptr, 0);
    if (index < 0) return std::nullopt;
    return ReadIndex((uint32_t)index, maxBytes);
}

std::optional<std::string> ZipReader::ReadText(const std::string& name, size_t maxBytes) const {
    auto bytes = Read(name, maxBytes);
    if (!bytes) return std::nullopt;
    return std::string(bytes->begin(), bytes->end());
}

bool ZipExtractTo(const fs::path& zipPath, const fs::path& destDir, const std::function<bool(const std::string&)>& filter,
                  uint64_t maxTotalBytes, std::string* error) {
    ZipReader reader;
    if (!reader.OpenFile(zipPath, error)) return false;
    uint64_t total = 0;
    bool first = true;
    for (const auto& entry : reader.List()) {
        if (entry.isDir) {
            if (IsSafeArchivePath(entry.name)) fs::create_directories(destDir / U8Path(entry.name));
            continue;
        }
        if (!IsSafeArchivePath(entry.name)) continue;
        if (filter && !filter(entry.name)) continue;
        total += entry.size;
        if (total > maxTotalBytes) {
            if (error) *error = "压缩包解压体积过大";
            return false;
        }
        auto data = reader.ReadIndex(entry.index, (size_t)std::min<uint64_t>(entry.size + 16, maxTotalBytes));
        if (!data) {
            if (error) *error = "解压条目失败: " + entry.name;
            return false;
        }
        auto target = destDir / U8Path(entry.name);
        if (!WriteBytesAtomic(target, data->data(), data->size())) {
            if (error) *error = "写入解压文件失败: " + PathUtf8(target);
            return false;
        }
        first = false;
    }
    (void)first;
    return true;
}

struct ZipWriter::Impl {
    mz_zip_archive zip{};
    bool initialized = false;
};

ZipWriter::ZipWriter() : impl_(new Impl()) {}
ZipWriter::~ZipWriter() {
    Close();
    delete impl_;
}

bool ZipWriter::Open(const fs::path& path, std::string* error) {
    Close();
    target_ = path;
    std::memset(&impl_->zip, 0, sizeof(impl_->zip));
    if (!mz_zip_writer_init_heap(&impl_->zip, 0, 64 * 1024)) {
        if (error) *error = "无法初始化 ZIP 写入器";
        return false;
    }
    impl_->initialized = true;
    open_ = true;
    return true;
}

void ZipWriter::Close() {
    if (!impl_ || !impl_->initialized) return;
    void* data = nullptr;
    size_t size = 0;
    if (!target_.empty() && mz_zip_writer_finalize_heap_archive(&impl_->zip, &data, &size)) {
        std::ofstream out(target_, std::ios::binary | std::ios::trunc);
        if (out && data && size) out.write(reinterpret_cast<const char*>(data), (std::streamsize)size);
        if (data) mz_free(data);
    }
    mz_zip_writer_end(&impl_->zip);
    impl_->initialized = false;
    open_ = false;
}

bool ZipWriter::AddData(const std::string& archiveName, const void* data, size_t size) {
    if (!open_) return false;
    auto safe = NormalizeArchivePath(archiveName);
    if (safe.empty()) return false;
    return mz_zip_writer_add_mem(&impl_->zip, safe.c_str(), data, size, MZ_DEFAULT_COMPRESSION) != MZ_FALSE;
}

bool ZipWriter::AddText(const std::string& archiveName, const std::string& text) {
    return AddData(archiveName, text.data(), text.size());
}

bool ZipWriter::AddFile(const std::string& archiveName, const fs::path& filePath) {
    auto bytes = ReadBytes(filePath);
    if (!bytes) return false;
    return AddData(archiveName, bytes->data(), bytes->size());
}

bool ZipWriter::AddDirectory(const std::string& archiveName) {
    if (!open_) return false;
    auto safe = NormalizeArchivePath(archiveName);
    if (safe.empty()) return false;
    if (safe.back() != '/') safe.push_back('/');
    return mz_zip_writer_add_mem(&impl_->zip, safe.c_str(), nullptr, 0, 0) != MZ_FALSE;
}

} // namespace hbc
