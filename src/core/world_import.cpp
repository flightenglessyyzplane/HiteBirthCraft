#include "world_import.hpp"
#include "archive.hpp"
#include "tasks.hpp"

#include <algorithm>
#include <map>
#include <set>

namespace hbc {
namespace {
constexpr uint64_t MiB = 1024 * 1024;
constexpr uint64_t MaxTotal = 4096 * MiB;

[[noreturn]] void Invalid(const char* message) { throw AppError("WORLD_IMPORT_FAILED", message); }

struct IgnoreCase {
    bool operator()(const std::wstring& a, const std::wstring& b) const {
        return CompareStringOrdinal(a.c_str(), -1, b.c_str(), -1, TRUE) == CSTR_LESS_THAN;
    }
};

void ValidatePart(const std::wstring& part) {
    if (part.empty() || part.size() > 255 || part.back() == L' ' || part.back() == L'.' ||
        part.find_first_of(L"<>:\"/\\|?*") != std::wstring::npos ||
        std::any_of(part.begin(), part.end(), [](wchar_t c) { return c < 32; }))
        Invalid("地图名称或压缩包内路径不安全");
    auto base = part.substr(0, part.find(L'.'));
    while (!base.empty() && base.back() == L' ') base.pop_back();
    static const std::set<std::wstring, IgnoreCase> reserved{L"CON", L"AUX", L"NUL", L"PRN", L"CONIN$", L"CONOUT$", L"CLOCK$"};
    if (reserved.contains(base) || (base.size() == 4 && std::wstring_view(L"0123456789¹²³").find(base[3]) != std::wstring_view::npos &&
        (CompareStringOrdinal(base.c_str(), 3, L"COM", 3, TRUE) == CSTR_EQUAL ||
         CompareStringOrdinal(base.c_str(), 3, L"LPT", 3, TRUE) == CSTR_EQUAL)))
        Invalid("地图路径含 Windows 保留设备名");
}

std::wstring DecodePath(const std::string& name) {
    auto wide = Wide(name);
    if (Utf8(wide) == name) return wide;
    // Older Chinese ZIP tools write GBK instead of UTF-8.
    wide.resize(name.size());
    int len = MultiByteToWideChar(936, MB_ERR_INVALID_CHARS, name.data(), (int)name.size(), wide.data(), (int)wide.size());
    if (!len) Invalid("无法识别地图文件名编码");
    wide.resize(len);
    return wide;
}

void CheckDirectory(const fs::path& path) {
    DWORD attr = GetFileAttributesW(path.c_str());
    if (attr == INVALID_FILE_ATTRIBUTES || !(attr & FILE_ATTRIBUTE_DIRECTORY) || (attr & FILE_ATTRIBUTE_REPARSE_POINT))
        Invalid("存档目录不可用或包含重解析点");
}

void EnsureSafePath(const fs::path& path) {
    fs::path current = path.root_path();
    CheckDirectory(current);
    for (const auto& part : path.relative_path()) {
        if (part.empty()) continue;
        current /= part;
        if (GetFileAttributesW(current.c_str()) == INVALID_FILE_ATTRIBUTES && GetLastError() == ERROR_FILE_NOT_FOUND)
            CreateDirectoryW(current.c_str(), nullptr);
        CheckDirectory(current);
    }
}

struct Staging {
    fs::path path;
    explicit Staging(fs::path dir) : path(std::move(dir)) {
        if (!CreateDirectoryW(path.c_str(), nullptr)) Invalid("无法创建地图临时目录");
    }
    ~Staging() {
        if (path.empty()) return;
        std::error_code ec;
        fs::remove_all(path, ec);
    }
};

void ExtractFile(ZipReader& zip, const ZipEntry& entry, const fs::path& target, TaskContext* ctx) {
    HANDLE file = CreateFileW(target.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) Invalid("地图文件名冲突、路径过长或无法写入");
    uint64_t remaining = entry.size;
    auto write = [&](const void* data, size_t bytes) {
        if (bytes > remaining) return false;
        auto p = static_cast<const uint8_t*>(data);
        while (bytes) {
            if (ctx && ctx->Cancelled()) return false;
            DWORD count = (DWORD)std::min<size_t>(bytes, MiB), written = 0;
            if (!WriteFile(file, p, count, &written, nullptr) || written != count) return false;
            bytes -= count;
            remaining -= count;
            p += count;
        }
        return true;
    };
    bool ok;
    try { ok = zip.StreamIndex(entry.index, write); }
    catch (...) { CloseHandle(file); throw; }
    bool closed = CloseHandle(file) != 0;
    if (ctx) ctx->ThrowIfCancelled();
    if (!ok || remaining || !closed) Invalid("地图解压失败，文件损坏或磁盘空间不足");
}
} // namespace

Json ImportWorldZip(const fs::path& archive, const fs::path& gameDir, const std::string& name, TaskContext* ctx) {
    if (ctx) ctx->ThrowIfCancelled();
    if (gameDir.empty() || !fs::is_regular_file(archive) || fs::file_size(archive) > 1024 * MiB)
        Invalid("请选择不超过 1 GiB 的地图 ZIP 文件");
    ZipReader zip;
    if (!zip.OpenFile(archive)) Invalid("无法读取地图 ZIP 文件");
    auto entries = zip.ListStrict(50000);
    if (!entries) Invalid("地图 ZIP 含不支持的条目、链接或超过 50000 个条目");

    struct Node { bool directory; bool declared; };
    std::map<std::wstring, Node, IgnoreCase> nodes;
    std::vector<std::pair<std::wstring, const ZipEntry*>> files;
    std::optional<std::wstring> root;
    uint64_t total = 0;
    for (const auto& entry : *entries) {
        if (ctx) ctx->ThrowIfCancelled();
        if (entry.size > 512 * MiB || entry.size > MaxTotal - total || (entry.isDir && entry.size) ||
            (entry.size && !entry.compressedSize) || (entry.size > MiB && entry.size > 500 * entry.compressedSize))
            Invalid("地图解压体积或压缩比超出安全限制");
        total += entry.size;
        auto path = DecodePath(entry.name);
        std::replace(path.begin(), path.end(), L'\\', L'/');
        while (path.starts_with(L"./")) path.erase(0, 2);
        if (path.empty() && entry.isDir) continue;
        if (entry.isDir && path.ends_with(L'/')) path.pop_back();
        size_t start = 0, depth = 0;
        for (;;) {
            if (++depth > 64) Invalid("地图目录层级过深");
            auto end = path.find(L'/', start);
            auto part = path.substr(start, end - start);
            ValidatePart(part);
            if (part == L"__MACOSX" || part == L".DS_Store" || part.starts_with(L"._")) break;
            bool last = end == std::wstring::npos;
            bool dir = !last || entry.isDir;
            auto key = path.substr(0, end);
            auto [it, added] = nodes.try_emplace(key, Node{dir, last});
            if (!added) {
                if (it->first != key || it->second.directory != dir || (last && it->second.declared))
                    Invalid("地图含重复文件、大小写冲突或文件与目录重名");
                if (last) it->second.declared = true;
            }
            if (nodes.size() > 100000) Invalid("地图目录数量过多");
            if (last) {
                if (!dir && CompareStringOrdinal(part.c_str(), -1, L"level.dat", -1, TRUE) == CSTR_EQUAL) {
                    if (root) Invalid("压缩包中包含多个世界，请分别导入");
                    root = path.substr(0, start);
                }
                files.emplace_back(std::move(path), &entry);
                break;
            }
            start = end + 1;
        }
    }
    if (!root) Invalid("未找到世界文件 level.dat，请选择单个 Java 版地图 ZIP");
    auto base = name.empty() ? (root->empty() ? archive.stem().wstring() : fs::path(root->substr(0, root->size()-1)).filename().wstring()) : Wide(name);
    if (!name.empty() && Utf8(base) != name) Invalid("地图名称编码无效");
    ValidatePart(base);
    auto saves = fs::absolute(gameDir).lexically_normal() / L"saves";
    total = 0;
    for (const auto& [path, entry] : files)
        if (path.starts_with(*root)) total += entry->size;
    EnsureSafePath(saves);
    Staging temp(saves.parent_path() / (L".hbc-import-" + Wide(RandomHex(8))));
    std::set<fs::path> created;
    uint64_t done = 0;
    for (const auto& [path, entry] : files) {
        if (!path.starts_with(*root)) continue;
        if (ctx) ctx->ThrowIfCancelled();
        fs::path relative(path.substr(root->size()));
        fs::path parent = temp.path;
        CheckDirectory(parent);
        for (const auto& part : (entry->isDir ? relative : relative.parent_path())) {
            parent /= part;
            if (created.insert(parent).second && !CreateDirectoryW(parent.c_str(), nullptr))
                Invalid("无法创建地图子目录或目录名冲突");
            CheckDirectory(parent);
        }
        if (!entry->isDir) ExtractFile(zip, *entry, parent / relative.filename(), ctx);
        done += entry->size;
        if (ctx && total) ctx->SetProgress(done, total);
    }
    CheckDirectory(temp.path);
    EnsureSafePath(saves);
    for (int i = 1; i <= 10000; ++i) {
        auto folder = i == 1 ? base : base + L" (" + std::to_wstring(i) + L")";
        auto target = saves / folder;
        Json result = {{"name", Utf8(folder)}, {"path", PathUtf8(target)}};
        if (ctx) ctx->ThrowIfCancelled();
        // No REPLACE_EXISTING or COPY_ALLOWED: only a same-volume, no-clobber rename.
        if (MoveFileW(temp.path.c_str(), target.c_str())) {
            temp.path.clear();
            return result;
        }
        DWORD error = GetLastError();
        if (error != ERROR_ALREADY_EXISTS && error != ERROR_FILE_EXISTS && GetFileAttributesW(target.c_str()) == INVALID_FILE_ATTRIBUTES)
            Invalid("无法将地图移入存档目录");
    }
    Invalid("同名存档过多，请更换地图名称");
}
} // namespace hbc
