#pragma once

#include "errors.hpp"
#include "store.hpp"
#include "tasks.hpp"
#include "util.hpp"

#include <functional>
#include <mutex>
#include <string>
#include <vector>

namespace hbc {

struct LibraryFile {
    std::string name;
    std::string relPath;              // relative to shared dir, e.g. libraries/...
    std::vector<std::string> urls;
    std::string sha1;
    uint64_t size = 0;
    bool native = false;
    std::string classifier;
    std::vector<std::string> extractExclude;
};

struct DownloadItem {
    std::vector<std::string> urls;
    fs::path dest;
    std::string sha1;
    uint64_t size = 0;
    std::string label;
};

class Versions {
public:
    Versions(Store& store, EventEmitter emitter = {});

    void SetEmitter(EventEmitter emitter);

    // Manifest and metadata (safe to call from request threads).
    Json GetManifest(bool force = false);
    Json List(const Json& params);
    Json GetLoaders(const std::string& mcVersion, const std::string& loader);
    Json MetaSummary(const std::string& versionId);
    Json RawVersion(const std::string& versionId, bool refresh = false);
    Json ResolveChain(const std::string& versionId);

    std::vector<std::string> MirrorUrls(const std::string& officialUrl) const;
    std::vector<LibraryFile> ResolveLibraries(const Json& meta, std::vector<std::string>* warnings = nullptr) const;

    // Heavy operations run inside TaskManager workers.
    void InstallInstanceTask(TaskContext& ctx, const std::string& instanceId);
    void InstallComponentTask(TaskContext& ctx, const std::string& instanceId, const std::string& loaderType,
                              const std::string& loaderVersion);
    void RepairTask(TaskContext& ctx, const std::string& instanceId, const std::vector<std::string>& itemIds);

    // Inspect an instance; returns a list of component/health items used by diagnostics and repair.
    Json CheckFiles(const std::string& instanceId);
    void DownloadVersionFiles(TaskContext& ctx, const std::string& versionId, bool includeAssets);
    void DownloadPool(TaskContext& ctx, std::vector<DownloadItem> items, const std::string& phaseLabel);
    void ExtractNativesFromMeta(const Json& meta, const fs::path& nativesDir);

    static bool RulesAllow(const Json& rules, const Json& features = Json::object());
    static std::string MavenToPath(const std::string& mavenName);

private:
    Store& store_;
    EventEmitter emit_;
    mutable std::mutex mutex_;
    std::mutex manifestFetchMutex_;
    std::mutex loaderMutex_;

    Json FetchJson(const std::vector<std::string>& urls, int timeoutMs = 25000, bool* anyTransportOk = nullptr,
                   std::string* errorOut = nullptr);
    std::optional<std::string> FetchText(const std::vector<std::string>& urls, int timeoutMs = 20000);
    fs::path ManifestCachePath() const { return store_.CacheDir() / L"version_manifest_v2.json"; }
    fs::path VersionJsonPath(const std::string& id) const { return store_.SharedDir() / L"versions" / Wide(id) / (Wide(id) + L".json"); }
    std::string EnsureLoaderInstaller(const std::string& instanceId, const std::string& loaderType,
                                      const std::string& mcVersion, const std::string& loaderVersion,
                                      const Json& loaderInfo = Json());
    std::vector<DownloadItem> BuildVersionItems(const std::string& versionId, const Json& meta, bool includeAssets,
                                               std::vector<std::string>* warnings = nullptr);
    std::string InstallStagedLoader(TaskContext& ctx, const std::string& instanceId, const std::string& loaderType,
                                    const std::string& mcVersion, const std::string& loaderVersion,
                                    const fs::path& installer, const std::string& title);
    std::string InstallLoader(TaskContext& ctx, const std::string& instanceId, const std::string& loaderType,
                              const std::string& loaderVersion, const std::string& mcVersion);
    void EnsureDirectory(const fs::path& p) { std::error_code ec; fs::create_directories(p, ec); }
};

} // namespace hbc
