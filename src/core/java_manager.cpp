#include "java_manager.hpp"

#include "archive.hpp"
#include "crypto.hpp"
#include "http.hpp"

#include <algorithm>
#include <optional>

namespace hbc {

namespace {

const char* kJavaApiUserAgent = "HiteBirthCraft/1.5.0 (Windows launcher; Java download)";
const char* kAdoptiumApi = "https://api.adoptium.net/v3/assets/latest/";

std::optional<Json> TryParseJson(const std::string& text) {
    try {
        return Json::parse(text);
    } catch (...) {
        return std::nullopt;
    }
}

std::string JsonStringSafe(const Json& object, const char* key, const std::string& fallback = "") {
    if (!object.is_object()) return fallback;
    auto it = object.find(key);
    if (it == object.end() || !it->is_string()) return fallback;
    return it->get<std::string>();
}

std::optional<Json> FetchLatestAsset(int major, const std::string& imageType) {
    std::string url = std::string(kAdoptiumApi) + std::to_string(major) +
                      "/hotspot?architecture=x64&image_type=" + imageType +
                      "&os=windows&vendor=eclipse";
    HttpResult res;
    for (int attempt = 0; attempt < 2; ++attempt) {
        res = HttpGet(url, {{"User-Agent", kJavaApiUserAgent}, {"Accept", "application/json"}}, 30000);
        if (res.transportOk() && res.status < 500) break;
    }
    if (!res.transportOk()) throw AppError("JAVA_CATALOG_FAILED", "无法连接 Adoptium Java 目录：" + res.error);
    if (!res.ok()) throw AppError("JAVA_CATALOG_FAILED", "Adoptium 返回 HTTP " + std::to_string(res.status));
    auto parsed = TryParseJson(res.body);
    if (!parsed || !parsed->is_array() || parsed->empty()) {
        throw AppError("JAVA_CATALOG_FAILED", "Adoptium 未返回 Java " + std::to_string(major) + " 的结果");
    }
    for (const auto& release : *parsed) {
        if (!release.is_object()) continue;
        auto binaryIt = release.find("binary");
        if (binaryIt == release.end() || !binaryIt->is_object()) continue;
        const Json& binary = *binaryIt;
        if (binary.contains("os") && binary["os"].is_string() && JsonStringSafe(binary, "os") != "windows") continue;
        auto pkgIt = binary.find("package");
        if (pkgIt == binary.end() || !pkgIt->is_object()) continue;
        const Json& pkg = *pkgIt;
        std::string link = JsonStringSafe(pkg, "link");
        std::string filename = JsonStringSafe(pkg, "name");
        if (link.empty() || filename.empty()) continue;
        std::string lowerName = ToLower(filename);
        if (!EndsWith(lowerName, ".zip")) continue;
        auto versionIt = release.find("version");
        const Json& version = versionIt != release.end() && versionIt->is_object() ? *versionIt : Json::object();
        std::string versionLabel = JsonStringSafe(version, "openjdk_version");
        if (versionLabel.empty()) versionLabel = JsonStringSafe(version, "semver");
        std::string releaseName = JsonStringSafe(release, "release_name");
        std::string updatedAt = JsonStringSafe(binary, "updated_at");
        std::string mirrorUrl = "https://mirrors.tuna.tsinghua.edu.cn/Adoptium/" + std::to_string(major) + "/" +
                                imageType + "/x64/windows/" + filename;
        return Json{{"major", major}, {"imageType", imageType}, {"version", versionLabel},
                    {"releaseName", releaseName}, {"filename", filename}, {"size", pkg.value("size", (int64_t)0)},
                    {"checksum", JsonStringSafe(pkg, "checksum")}, {"officialUrl", link},
                    {"mirrorUrl", mirrorUrl}, {"updatedAt", updatedAt}, {"available", true}};
    }
    throw AppError("JAVA_CATALOG_FAILED", "Adoptium 返回的 Java " + std::to_string(major) + " 资产不完整");
}

std::string NormalizeImageTypeChecked(const std::string& raw) {
    std::string type = ToLower(Trim(raw));
    if (type != "jre" && type != "jdk") throw AppError("INVALID_PARAMS", "Java 类型只能是 jre 或 jdk");
    return type;
}

} // namespace

std::string NormalizeJavaImageType(const std::string& imageType) {
    try {
        return NormalizeImageTypeChecked(imageType);
    } catch (...) {
        return "jre";
    }
}

Json FetchJavaCatalog(const std::vector<int>& majors, const std::string& rawImageType) {
    std::string imageType = NormalizeJavaImageType(rawImageType);
    std::vector<int> unique;
    for (int major : majors) {
        if (major < 8 || major > 64) continue;
        if (std::find(unique.begin(), unique.end(), major) == unique.end()) unique.push_back(major);
    }
    if (unique.empty()) unique = {8, 11, 17, 21, 25};
    Json items = Json::array();
    for (int major : unique) {
        try {
            auto asset = FetchLatestAsset(major, imageType);
            items.push_back(*asset);
        } catch (const std::exception& e) {
            items.push_back(Json{{"major", major}, {"imageType", imageType}, {"available", false}, {"error", e.what()}});
        }
    }
    return Json{{"imageType", imageType}, {"items", items}};
}

Json InstallJavaRuntime(int major, const std::string& rawImageType, const fs::path& dataDir, TaskContext& ctx) {
    std::string imageType = NormalizeImageTypeChecked(rawImageType);
    if (major < 8 || major > 64) throw AppError("INVALID_PARAMS", "不支持的 Java 主版本");
    ctx.SetIndeterminate(true);
    ctx.SetDetail("读取 Adoptium Java " + std::to_string(major) + (imageType == "jdk" ? " (JDK)" : " (JRE)") + " 下载信息…");
    auto asset = *FetchLatestAsset(major, imageType);
    std::string filename = asset.value("filename", "");
    std::string checksum = ToLower(asset.value("checksum", ""));
    std::string versionLabel = asset.value("version", "");
    std::string officialUrl = asset.value("officialUrl", "");
    std::string mirrorUrl = asset.value("mirrorUrl", "");
    if (filename.empty() || checksum.empty() || officialUrl.empty()) {
        throw AppError("JAVA_CATALOG_FAILED", "Adoptium 返回的 Java 资产缺少必要信息");
    }

    const fs::path javaRoot = dataDir / L"java";
    const fs::path finalRoot = javaRoot / (L"temurin-" + Wide(std::to_string(major)) + L"-" + Wide(imageType));
    const fs::path finalJava = finalRoot / L"bin" / L"java.exe";
    // Reuse a previously installed runtime of the same major/type.
    if (FileExists(finalJava)) {
        auto existing = JavaDetector::Probe(finalJava);
        if (existing && existing->major == major) {
            Json infoJson{{"path", PathUtf8(finalJava)}, {"version", existing->version}, {"major", existing->major},
                          {"vendor", existing->vendor}, {"arch", existing->arch}, {"source", "managed"},
                          {"isDefault", false}, {"managed", true}};
            ctx.SetProgress(1.0);
            ctx.SetDetail("Java " + existing->version + " 已安装");
            ctx.SetResult(Json{{"java", infoJson}, {"alreadyInstalled", true}});
            return infoJson;
        }
    }

    const fs::path cacheDir = javaRoot / L"cache";
    EnsureDir(cacheDir);
    const fs::path zipPath = cacheDir / Wide(filename);
    bool needDownload = true;
    std::error_code ec;
    if (fs::exists(zipPath, ec) && fs::file_size(zipPath, ec) > 0 && ToLower(Sha256File(zipPath)) == checksum) {
        needDownload = false;
    }
    if (needDownload) {
        std::error_code re; fs::remove(zipPath, re);
        std::vector<std::string> urls;
        if (!mirrorUrl.empty()) urls.push_back(mirrorUrl);
        urls.push_back(officialUrl);
        ctx.SetIndeterminate(false);
        ctx.SetDetail("正在下载 Java " + versionLabel + "（" + imageType + "，x64）…");
        ctx.Log("Java 下载源：" + urls.front());
        auto out = DownloadFile(urls, zipPath, "",
                                [&ctx](uint64_t done, uint64_t total) { ctx.SetProgress(done, total); },
                                [&ctx] { return ctx.Cancelled(); });
        if (out.cancelled) throw AppError("CANCELLED", "已取消 Java 下载");
        if (!out.ok) throw AppError("JAVA_DOWNLOAD_FAILED", "下载 Java 失败：" + out.error);
        ctx.SetIndeterminate(true);
        ctx.SetDetail("校验 Java 压缩包 SHA-256…");
        if (ToLower(Sha256File(zipPath)) != checksum) {
            std::error_code rm; fs::remove(zipPath, rm);
            throw AppError("JAVA_CHECKSUM_MISMATCH", "Java 压缩包 SHA-256 校验失败，请重试");
        }
    } else {
        ctx.Log("复用已校验的 Java 安装包缓存");
    }

    ctx.SetIndeterminate(true);
    ctx.SetDetail("正在解压 Java " + versionLabel + "…");
    const fs::path temp = cacheDir / (L"extract-" + Wide(NewId(6)));
    RemoveTreeQuiet(temp);
    EnsureDir(temp);
    std::string extractError;
    if (!ZipExtractTo(zipPath, temp, {}, 16ull * 1024 * 1024 * 1024, &extractError)) {
        RemoveTreeQuiet(temp);
        throw AppError("JAVA_EXTRACT_FAILED", "解压 Java 运行时失败：" + (extractError.empty() ? "压缩包损坏" : extractError));
    }
    fs::path foundJava;
    std::error_code walkEc;
    for (fs::recursive_directory_iterator it(temp, fs::directory_options::skip_permission_denied, walkEc), end;
         !walkEc && it != end; it.increment(walkEc)) {
        if (it.depth() > 4) { it.disable_recursion_pending(); continue; }
        if (it->is_regular_file(walkEc) && ToLower(PathUtf8(it->path().filename())) == "java.exe") {
            foundJava = it->path();
            break;
        }
    }
    if (foundJava.empty()) {
        RemoveTreeQuiet(temp);
        throw AppError("JAVA_EXTRACT_FAILED", "解压后的 Java 目录中未找到 java.exe");
    }
    fs::path packageRoot = foundJava.parent_path().parent_path();
    EnsureDir(finalRoot.parent_path());
    std::error_code rec;
    if (fs::exists(finalRoot, rec)) RemoveTreeQuiet(finalRoot);
    fs::rename(packageRoot, finalRoot, rec);
    if (rec) {
        // Fallback when a rename is refused (for example a scanner briefly holding a file).
        std::error_code copyEc;
        RemoveTreeQuiet(finalRoot);
        CopyDirectoryRecursive(packageRoot, finalRoot, {});
        if (!fs::exists(finalRoot / L"bin" / L"java.exe", copyEc)) {
            RemoveTreeQuiet(temp);
            throw AppError("JAVA_EXTRACT_FAILED", "无法将 Java 安装到数据目录：" + rec.message());
        }
    }
    RemoveTreeQuiet(temp);
    auto info = JavaDetector::Probe(finalRoot / L"bin" / L"java.exe");
    if (!info || info->major != major) {
        throw AppError("JAVA_INSTALL_FAILED", "Java 已解压但探测失败，无法确认版本");
    }
    std::error_code rmZip; fs::remove(zipPath, rmZip);
    ctx.SetProgress(1.0);
    ctx.SetDetail("Java " + info->version + " 安装完成");
    ctx.Log("Java 已安装到 " + PathUtf8(finalRoot));
    Json infoJson{{"path", PathUtf8(finalRoot / L"bin" / L"java.exe")}, {"version", info->version}, {"major", info->major},
                  {"vendor", info->vendor}, {"arch", info->arch}, {"source", "managed"}, {"isDefault", false},
                  {"managed", true}};
    ctx.SetResult(Json{{"java", infoJson}, {"alreadyInstalled", false}});
    return infoJson;
}

} // namespace hbc
