#include "server_engines.hpp"

#include "archive.hpp"
#include "crypto.hpp"
#include "http.hpp"

namespace hbc {
namespace {

struct Artifact {
    std::string url, build;
    std::string sha256 = {}, md5 = {}, fabricLoader = {};
    uint64_t size = 0;
};

[[noreturn]] void InvalidMetadata() {
    throw AppError("SERVER_METADATA_INVALID", "服务端官方元数据不完整或格式异常");
}

Json Metadata(const std::string& url, TaskContext& ctx) {
    ctx.ThrowIfCancelled();
    auto response = HttpGet(url, {{"Accept", "application/json"},
        {"User-Agent", "HiteBirthCraft/1.6.0 (https://github.com/flightenglessyyzplane/HiteBirthCraft)"}},
        15000, 16 * 1024 * 1024);
    ctx.ThrowIfCancelled();
    if (response.status == 404) throw AppError("SERVER_VERSION_UNAVAILABLE", "官方渠道没有该游戏版本的服务端");
    if (!response.ok()) {
        auto reason = response.error.empty() ? "HTTP " + std::to_string(response.status) : response.error;
        throw AppError("SERVER_METADATA_FAILED", "无法获取服务端官方元数据：" + reason, {{"url", url}});
    }
    return Json::parse(response.body);
}

bool VersionToken(const std::string& s) {
    return !s.empty() && s.size() <= 100 && s != "." && s != ".." &&
           s.find_first_not_of("0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz._+-") == std::string::npos;
}

std::string Digest(const std::string& s, size_t length) {
    if (s.size() != length || s.find_first_not_of("0123456789abcdefABCDEF") != std::string::npos) InvalidMetadata();
    return ToLower(s);
}

Artifact Paper(const std::string& version, TaskContext& ctx) {
    const auto builds = Metadata("https://fill.papermc.io/v3/projects/paper/versions/" + version + "/builds", ctx);
    if (!builds.is_array()) InvalidMetadata();
    for (const auto& build : builds) {
        if (build.at("channel") != "STABLE") continue;
        const auto& file = build.at("downloads").at("server:default");
        auto id = build.at("id").get<int>();
        Artifact result{file.at("url").get<std::string>(), std::to_string(id)};
        result.sha256 = Digest(file.at("checksums").at("sha256").get<std::string>(), 64);
        result.size = file.at("size").get<uint64_t>();
        if (id <= 0 || !result.size || !StartsWith(result.url, "https://fill-data.papermc.io/v1/objects/" + result.sha256 + "/"))
            InvalidMetadata();
        return result;
    }
    throw AppError("SERVER_VERSION_UNAVAILABLE", "Paper 没有适用于 " + version + " 的稳定构建");
}

Artifact Purpur(const std::string& version, TaskContext& ctx) {
    const auto base = "https://api.purpurmc.org/v2/purpur/" + version + "/";
    const auto info = Metadata(base + "latest", ctx);
    auto build = info.at("build").get<std::string>();
    if (info.at("project") != "purpur" || info.at("version") != version || build.empty() ||
        build.find_first_not_of("0123456789") != std::string::npos) InvalidMetadata();
    if (info.at("result") != "SUCCESS") throw AppError("SERVER_VERSION_UNAVAILABLE", "Purpur 最新构建未成功，请稍后重试");
    // Pin the build: /latest/download may change after we obtain its checksum.
    Artifact result{base + build + "/download", build};
    result.md5 = Digest(info.at("md5").get<std::string>(), 32);
    return result;
}

std::string StableFabricVersion(const Json& list, bool loader) {
    if (!list.is_array()) InvalidMetadata();
    for (const auto& item : list) {
        const auto& entry = loader ? item.at("loader") : item;
        if (entry.at("stable") != true) continue;
        auto version = entry.at("version").get<std::string>();
        if (!VersionToken(version)) InvalidMetadata();
        return version;
    }
    throw AppError("SERVER_VERSION_UNAVAILABLE", "Fabric 没有适用于该版本的稳定加载器或安装器");
}

Artifact Fabric(const std::string& version, TaskContext& ctx) {
    const std::string base = "https://meta.fabricmc.net/v2/versions/";
    auto loaderUrl = base + "loader/" + version;
    auto loader = StableFabricVersion(Metadata(loaderUrl, ctx), true);
    auto installer = StableFabricVersion(Metadata(base + "installer", ctx), false);
    Artifact result{loaderUrl + "/" + loader + "/" + installer + "/server/jar",
                    "Loader " + loader + " / Installer " + installer};
    result.fabricLoader = loader;
    return result;
}

Artifact Arclight(const std::string& version, TaskContext& ctx) {
    const auto releases = Metadata("https://api.github.com/repos/IzzelAliz/Arclight/releases?per_page=100", ctx);
    if (!releases.is_array()) InvalidMetadata();
    const auto prefix = "arclight-forge-" + version + "-";
    for (const auto& release : releases) {
        if (release.at("draft") != false || release.at("prerelease") != false) continue;
        for (const auto& asset : release.at("assets")) {
            auto name = asset.at("name").get<std::string>();
            if (!StartsWith(name, prefix) || !EndsWith(name, ".jar") || asset.at("state") != "uploaded") continue;
            Artifact result{asset.at("browser_download_url").get<std::string>(),
                            "Forge " + release.at("tag_name").get<std::string>()};
            result.size = asset.at("size").get<uint64_t>();
            if (!result.size || !StartsWith(result.url, "https://github.com/IzzelAliz/Arclight/releases/download/") ||
                !EndsWith(result.url, "/" + name)) InvalidMetadata();
            // GitHub does not publish digests for older release assets.
            if (asset.contains("digest") && !asset.at("digest").is_null()) {
                auto digest = asset.at("digest").get<std::string>();
                if (!StartsWith(digest, "sha256:")) InvalidMetadata();
                result.sha256 = Digest(digest.substr(7), 64);
            }
            return result;
        }
    }
    throw AppError("SERVER_VERSION_UNAVAILABLE", "Arclight 官方发布中没有适用于 " + version + " 的 Forge 稳定版");
}

Artifact Resolve(const std::string& engine, const std::string& version, TaskContext& ctx) {
    if (!VersionToken(version)) throw AppError("INVALID_VERSION", "游戏版本号无效");
    try {
        if (engine == "paper") return Paper(version, ctx);
        if (engine == "purpur") return Purpur(version, ctx);
        if (engine == "fabric") return Fabric(version, ctx);
        if (engine == "arclight") return Arclight(version, ctx);
    } catch (const Json::exception&) {
        InvalidMetadata();
    }
    throw AppError("INVALID_SERVER_ENGINE", "不支持的服务端类型");
}

void CheckJar(const fs::path& file, const Artifact& artifact, const std::string& version) {
    if ((artifact.size && FileSize(file) != artifact.size) ||
        (!artifact.sha256.empty() && Sha256File(file) != artifact.sha256) ||
        (!artifact.md5.empty() && Md5File(file) != artifact.md5))
        throw AppError("SERVER_VERIFY_FAILED", "服务端文件大小或官方摘要校验失败");

    ZipReader jar;
    if (!jar.OpenFile(file)) throw AppError("SERVER_VERIFY_FAILED", "下载的服务端不是有效的 JAR 文件");
    const auto manifest = jar.ReadText("META-INF/MANIFEST.MF", 1024 * 1024);
    if (!manifest || manifest->find("Main-Class: ") == std::string::npos)
        throw AppError("SERVER_VERIFY_FAILED", "服务端 JAR 缺少启动入口");
    if (!artifact.fabricLoader.empty()) {
        // Fabric Meta generates this bootstrap dynamically and publishes no JAR digest.
        auto props = jar.ReadText("install.properties", 4096);
        if (manifest->find("Main-Class: net.fabricmc.installer.ServerLauncher") == std::string::npos ||
            !props || Trim(ReplaceAll(*props, "\r\n", "\n")) !=
            "fabric-loader-version=" + artifact.fabricLoader + "\ngame-version=" + version ||
            !jar.HasEntry("net/fabricmc/installer/ServerLauncher.class"))
            throw AppError("SERVER_VERIFY_FAILED", "Fabric 服务端引导器或版本信息不匹配");
    }
}

// A unique sibling avoids accepting stale JARs or resuming a different build's partial download.
struct StagedJar {
    fs::path file, part;
    explicit StagedJar(const fs::path& destination)
        : file(destination.native() + L".install-" + Wide(NewId())), part(file.native() + L".part") {}

    ~StagedJar() {
        std::error_code ec;
        fs::remove(file, ec);
        fs::remove(part, ec);
    }
};

} // namespace

ServerEngineFile InstallServerEngine(const std::string& engine, const std::string& version,
                                     const fs::path& destination, TaskContext& ctx) {
    ctx.ThrowIfCancelled();
    ctx.SetIndeterminate();
    ctx.SetDetail("查询官方构建：" + engine + " " + version);
    const auto artifact = Resolve(engine, version, ctx);
    ctx.ThrowIfCancelled();
    ctx.SetDetail("下载服务端：" + engine + " " + artifact.build);
    ctx.Log("官方下载地址：" + artifact.url);
    if (artifact.sha256.empty() && artifact.md5.empty())
        ctx.Log("官方未提供文件摘要，将检查 JAR 结构与版本或大小，并记录本地 SHA-1。");
    StagedJar staged{destination};
    const auto outcome = DownloadFile({artifact.url}, staged.file, {},
        [&](uint64_t done, uint64_t total) { ctx.SetProgress(done, total ? total : artifact.size); },
        [&] { return ctx.Cancelled(); });
    ctx.ThrowIfCancelled();
    if (!outcome.ok) throw AppError("SERVER_DOWNLOAD_FAILED", "服务端下载失败：" + outcome.error);
    ctx.SetDetail("校验服务端文件");
    CheckJar(staged.file, artifact, version);
    ctx.ThrowIfCancelled();
    ServerEngineFile result{Sha1File(staged.file), artifact.build};
    if (result.sha1.size() != 40) throw AppError("SERVER_VERIFY_FAILED", "无法读取服务端文件的 SHA-1");
    ctx.ThrowIfCancelled();
    if (!MoveFileExW(staged.file.c_str(), destination.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
        throw AppError("SERVER_SAVE_FAILED", "保存服务端失败：" + Utf8(Win32ErrorText(GetLastError())));
    return result;
}

} // namespace hbc
