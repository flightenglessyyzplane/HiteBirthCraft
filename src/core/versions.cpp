#include "versions.hpp"
#include "archive.hpp"
#include "crypto.hpp"
#include "http.hpp"
#include "java.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdlib>
#include <fstream>
#include <regex>
#include <set>
#include <thread>
#include <unordered_map>
#include <unordered_set>

namespace hbc {

namespace {

int64_t FileMtimeMs(const fs::path& path) {
    WIN32_FILE_ATTRIBUTE_DATA data{};
    if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &data)) return 0;
    ULARGE_INTEGER value{};
    value.LowPart = data.ftLastWriteTime.dwLowDateTime;
    value.HighPart = data.ftLastWriteTime.dwHighDateTime;
    return (int64_t)(value.QuadPart / 10000ULL) - 11644473600000LL;
}

std::string NormalizeMcType(const std::string& type) {
    if (type == "release") return "release";
    if (type == "snapshot") return "snapshot";
    if (type == "old_beta" || type == "old_alpha") return "old";
    return "other";
}

Json FallbackManifest() {
    static const char* releases[] = {"1.21.1", "1.21",  "1.20.6", "1.20.4", "1.20.1", "1.19.4",
                                     "1.19.2", "1.18.2", "1.16.5", "1.12.2", "1.8.9",  "1.7.10"};
    Json versions = Json::array();
    for (auto* id : releases)
        versions.push_back({{"id", id}, {"type", "release"}, {"url", ""}, {"time", ""}, {"releaseTime", ""}});
    versions.push_back({{"id", "1.21.2-pre1"}, {"type", "snapshot"}, {"url", ""}, {"time", ""}, {"releaseTime", ""}});
    return Json{{"latest", {{"release", "1.21.1"}, {"snapshot", "1.21.2-pre1"}}}, {"versions", versions}};
}

void EnsureSeedManifest(const fs::path& cachePath) {
    if (FileExists(cachePath)) return;
    auto seed = ResourceDir() / L"seed" / L"version_manifest_v2.json";
    auto text = ReadText(seed);
    if (text) {
        try {
            auto parsed = Json::parse(*text);
            if (parsed.contains("versions") && parsed["versions"].is_array()) {
                WriteTextAtomic(cachePath, *text);
                return;
            }
        } catch (...) {}
    }
    WriteTextAtomic(cachePath, FallbackManifest().dump());
}

void SortVersionStringsDesc(std::vector<std::string>& values) {
    auto parse = [](const std::string& s) {
        std::vector<long long> parts;
        long long cur = 0;
        bool has = false;
        for (char c : s) {
            if (c >= '0' && c <= '9') {
                cur = cur * 10 + (c - '0');
                has = true;
            } else {
                if (has) parts.push_back(cur);
                cur = 0;
                has = false;
            }
        }
        if (has) parts.push_back(cur);
        return parts;
    };
    std::sort(values.begin(), values.end(), [&](const std::string& a, const std::string& b) {
        auto pa = parse(a), pb = parse(b);
        if (pa != pb) return std::lexicographical_compare(pb.begin(), pb.end(), pa.begin(), pa.end());
        return a > b;
    });
    values.erase(std::unique(values.begin(), values.end()), values.end());
}

std::vector<std::string> XmlVersions(const std::string& xml) {
    std::vector<std::string> result;
    std::regex re("<version>([^<]+)</version>");
    for (std::sregex_iterator it(xml.begin(), xml.end(), re), end; it != end; ++it) {
        result.push_back(Trim((*it)[1].str()));
    }
    return result;
}

std::string BasenameUtf8(const fs::path& path) { return PathUtf8(path.filename()); }

Json CachedLoaderResult(const std::string& loader, const std::string& mc, bool& hit) {
    hit = false;
    auto path = ResourceDir(); // placeholder to avoid unused warnings if optimized
    (void)path;
    return Json();
}

} // namespace

Versions::Versions(Store& store, EventEmitter emitter) : store_(store), emit_(std::move(emitter)) {
    EnsureSeedManifest(ManifestCachePath());
}

void Versions::SetEmitter(EventEmitter emitter) {
    std::lock_guard<std::mutex> lock(mutex_);
    emit_ = std::move(emitter);
}

std::vector<std::string> Versions::MirrorUrls(const std::string& officialUrl) const {
    auto settings = store_.Settings();
    auto mode = settings.value("downloadMirror", "bmclapi");
    if (officialUrl.find("bmclapi2.bangbang93.com") != std::string::npos) return {officialUrl};
    std::vector<std::pair<std::string, std::string>> maps = {
        {"https://piston-meta.mojang.com", "https://bmclapi2.bangbang93.com"},
        {"https://launchermeta.mojang.com", "https://bmclapi2.bangbang93.com"},
        {"https://launcher.mojang.com", "https://bmclapi2.bangbang93.com"},
        {"https://piston-data.mojang.com", "https://bmclapi2.bangbang93.com"},
        {"https://resources.download.minecraft.net", "https://bmclapi2.bangbang93.com/assets"},
        {"https://libraries.minecraft.net", "https://bmclapi2.bangbang93.com/maven"},
        {"https://maven.minecraftforge.net", "https://bmclapi2.bangbang93.com/maven"},
        {"https://files.minecraftforge.net/maven", "https://bmclapi2.bangbang93.com/maven"},
        {"https://maven.neoforged.net/releases", "https://bmclapi2.bangbang93.com/maven"},
        {"https://maven.fabricmc.net", "https://bmclapi2.bangbang93.com/maven"},
        {"https://meta.fabricmc.net", "https://bmclapi2.bangbang93.com/fabric-meta"},
        {"https://meta.quiltmc.org", "https://bmclapi2.bangbang93.com/quilt-meta"},
    };
    std::string mirrored = officialUrl;
    for (const auto& [from, to] : maps) {
        if (StartsWith(mirrored, from)) {
            mirrored = to + mirrored.substr(from.size());
            break;
        }
    }
    std::vector<std::string> urls;
    auto add = [&](const std::string& u) {
        if (!u.empty() && std::find(urls.begin(), urls.end(), u) == urls.end()) urls.push_back(u);
    };
    if (mode == "bmclapi") {
        add(mirrored);
        add(officialUrl);
    } else {
        add(officialUrl);
        add(mirrored);
    }
    return urls;
}

Json Versions::FetchJson(const std::vector<std::string>& urls, int timeoutMs, bool* anyTransportOk, std::string* errorOut) {
    std::string lastError = "没有可用地址";
    bool transport = false;
    for (const auto& url : urls) {
        if (url.empty()) continue;
        HttpResult res;
        for (int attempt = 0; attempt < 2; ++attempt) {
            res = HttpGet(url, {{"Accept", "application/json"}}, timeoutMs);
            if (res.error.empty() && res.status < 500) break;
            std::this_thread::sleep_for(std::chrono::milliseconds(250));
        }
        if (res.error.empty()) transport = true;
        if (res.ok()) {
            try {
                auto parsed = Json::parse(res.body);
                if (anyTransportOk) *anyTransportOk = true;
                return parsed;
            } catch (const std::exception& e) {
                lastError = std::string("响应不是有效 JSON: ") + e.what();
            }
        } else if (!res.error.empty()) {
            lastError = res.error;
        } else {
            lastError = "HTTP " + std::to_string(res.status) + " (" + url + ")";
        }
    }
    if (anyTransportOk) *anyTransportOk = transport;
    if (errorOut) *errorOut = lastError;
    return Json();
}

std::optional<std::string> Versions::FetchText(const std::vector<std::string>& urls, int timeoutMs) {
    for (const auto& url : urls) {
        if (url.empty()) continue;
        for (int attempt = 0; attempt < 2; ++attempt) {
            auto res = HttpGet(url, {}, timeoutMs);
            if (res.ok() && !res.body.empty()) return res.body;
            if (!res.error.empty() || res.status >= 500)
                std::this_thread::sleep_for(std::chrono::milliseconds(250));
            else
                break;
        }
    }
    return std::nullopt;
}

Json Versions::GetManifest(bool force) {
    std::lock_guard<std::mutex> fetchLock(manifestFetchMutex_);
    auto path = ManifestCachePath();
    EnsureSeedManifest(path);
    auto readCached = [&]() -> Json {
        auto text = ReadText(path);
        if (!text) return Json();
        try {
            auto parsed = Json::parse(*text);
            if (!parsed.contains("versions") || !parsed["versions"].is_array()) return Json();
            parsed["cached"] = true;
            parsed["fetchedAt"] = FileMtimeMs(path);
            return parsed;
        } catch (...) {
            return Json();
        }
    };
    Json cached = readCached();
    auto age = cached.is_null() ? (int64_t)1 << 60 : NowMs() - cached.value("fetchedAt", (int64_t)0);
    if (!force && !cached.is_null() && age < 6LL * 3600 * 1000) return cached;

    std::vector<std::string> urls;
    auto official = "https://piston-meta.mojang.com/mc/game/version_manifest_v2.json";
    auto mirrored = "https://bmclapi2.bangbang93.com/mc/game/version_manifest_v2.json";
    if (store_.Settings().value("downloadMirror", "bmclapi") == "bmclapi") {
        urls = {mirrored, official};
    } else {
        urls = {official, mirrored};
    }
    std::string error;
    Json fresh = FetchJson(urls, 30000, nullptr, &error);
    if (!fresh.is_null() && fresh.contains("versions") && fresh["versions"].is_array() && fresh["versions"].size() > 5) {
        WriteTextAtomic(path, fresh.dump());
        fresh["cached"] = false;
        fresh["fetchedAt"] = NowMs();
        fresh["source"] = "network";
        EventEmitter emitter;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            emitter = emit_;
        }
        if (emitter) {
            emitter("versions.updated", Json{{"latest", fresh.value("latest", Json::object())},
                                             {"count", fresh["versions"].size()},
                                             {"fetchedAt", fresh["fetchedAt"]}});
        }
        return fresh;
    }
    if (!cached.is_null()) {
        cached["notice"] = "在线刷新版本列表失败，已展示本地缓存：" + error;
        cached["source"] = "cache";
        return cached;
    }
    Json fallback = FallbackManifest();
    fallback["cached"] = true;
    fallback["fetchedAt"] = NowMs();
    fallback["source"] = "fallback";
    fallback["notice"] = "无法连接版本服务器，暂用内置版本列表：" + error;
    return fallback;
}

Json Versions::List(const Json& params) {
    bool force = params.value("force", false);
    Json manifest = GetManifest(force);
    auto type = params.value("type", "all");
    auto query = ToLower(Trim(params.value("query", "")));
    int offset = std::max(0, params.value("offset", 0));
    int limit = params.value("limit", 0);
    Json filtered = Json::array();
    if (manifest.contains("versions") && manifest["versions"].is_array()) {
        for (const auto& v : manifest["versions"]) {
            auto id = v.value("id", "");
            auto vt = v.value("type", "");
            if (type == "release" && vt != "release") continue;
            if (type == "snapshot" && vt != "snapshot") continue;
            if (type == "old" && vt != "old_beta" && vt != "old_alpha") continue;
            if (!query.empty() && ToLower(id).find(query) == std::string::npos) continue;
            filtered.push_back(v);
        }
    }
    int total = (int)filtered.size();
    Json slice = Json::array();
    int end = limit > 0 ? std::min(total, offset + limit) : total;
    for (int i = offset; i < end; ++i) slice.push_back(filtered[i]);
    Json out{{"latest", manifest.value("latest", Json::object())},
             {"versions", slice},
             {"total", total},
             {"cached", manifest.value("cached", true)},
             {"fetchedAt", manifest.value("fetchedAt", (int64_t)0)},
             {"source", manifest.value("source", "cache")}};
    if (manifest.contains("notice")) out["notice"] = manifest["notice"];
    return out;
}

Json Versions::RawVersion(const std::string& versionId, bool refresh) {
    if (versionId.empty() || versionId.find_first_of("/\\") != std::string::npos ||
        versionId == "." || versionId == ".." || versionId.find("..") != std::string::npos)
        throw AppError("INVALID_PARAMS", "版本 ID 无效");
    auto path = VersionJsonPath(versionId);
    if (!refresh && FileExists(path)) {
        auto text = ReadText(path);
        if (text) {
            try {
                return Json::parse(*text);
            } catch (...) {}
        }
    }
    Json manifest = GetManifest(false);
    std::string url;
    if (manifest.contains("versions")) {
        for (const auto& v : manifest["versions"]) {
            if (v.value("id", "") == versionId) {
                url = v.value("url", "");
                break;
            }
        }
    }
    if (url.empty()) {
        // Maybe the manifest cache is stale; try an online refresh once.
        manifest = GetManifest(true);
        if (manifest.contains("versions")) {
            for (const auto& v : manifest["versions"]) {
                if (v.value("id", "") == versionId) {
                    url = v.value("url", "");
                    break;
                }
            }
        }
    }
    if (url.empty()) throw AppError("VERSION_NOT_FOUND", "版本库中找不到 " + versionId + "，请刷新版本列表后重试。");
    std::string lastError = "下载版本清单失败";
    for (const auto& candidate : MirrorUrls(url)) {
        auto res = HttpGet(candidate, {{"Accept", "application/json"}}, 30000);
        if (!res.ok()) {
            lastError = res.error.empty() ? ("HTTP " + std::to_string(res.status)) : res.error;
            continue;
        }
        try {
            auto parsed = Json::parse(res.body);
            EnsureDir(path.parent_path());
            WriteTextAtomic(path, res.body);
            return parsed;
        } catch (const std::exception& e) {
            lastError = std::string("版本 JSON 无效: ") + e.what();
        }
    }
    throw AppError("VERSION_META_FAILED", "无法下载 " + versionId + " 的版本信息：" + lastError, {{"versionId", versionId}});
}

Json Versions::MetaSummary(const std::string& versionId) {
    auto raw = RawVersion(versionId, false);
    Json libraries = Json::array();
    uint64_t libBytes = 0;
    if (raw.contains("libraries") && raw["libraries"].is_array()) {
        libraries = raw["libraries"];
        for (const auto& lib : libraries) {
            if (lib.contains("downloads") && lib["downloads"].contains("artifact"))
                libBytes += lib["downloads"]["artifact"].value("size", (int64_t)0);
        }
    }
    return Json{{"id", raw.value("id", versionId)},
                {"type", raw.value("type", "release")},
                {"mainClass", raw.value("mainClass", "")},
                {"javaMajor", raw.contains("javaVersion") ? raw["javaVersion"].value("majorVersion", 8) : 8},
                {"assets", raw.value("assets", "legacy")},
                {"librariesCount", libraries.size()},
                {"librariesBytes", libBytes},
                {"releaseTime", raw.value("releaseTime", "")},
                {"sizeHint", libBytes + (raw.contains("downloads") && raw["downloads"].contains("client")
                                             ? raw["downloads"]["client"].value("size", (int64_t)0)
                                             : (int64_t)0)}};
}

bool Versions::RulesAllow(const Json& rules, const Json& features) {
    if (!rules.is_array() || rules.empty()) return true;
    bool allowed = false;
    for (const auto& rule : rules) {
        if (!rule.is_object()) continue;
        std::string action = rule.value("action", "allow");
        bool matches = true;
        if (rule.contains("os") && rule["os"].is_object()) {
            const auto& os = rule["os"];
            std::string name = os.value("name", "");
            if (!name.empty() && name != "windows") matches = false;
            std::string arch = os.value("arch", "");
            if (!arch.empty() && arch != "x86_64" && arch != "amd64" && arch != "x64") matches = false;
            std::string version = os.value("version", "");
            if (!version.empty()) {
                // Current Windows 10/11 kernel version strings start with 10.0.
                if (version.find("^10\\.") != std::string::npos || version.find("10\\.") != std::string::npos) {
                    // Matches Windows 10/11.
                } else {
                    try {
                        std::regex regex(version);
                        if (!std::regex_search("10.0.19045", regex)) matches = false;
                    } catch (...) {}
                }
            }
        }
        if (matches && rule.contains("features") && rule["features"].is_object()) {
            for (auto it = rule["features"].begin(); it != rule["features"].end(); ++it) {
                bool required = it.value().is_boolean() ? it.value().get<bool>() : false;
                bool actual = features.is_object() && features.contains(it.key()) && features[it.key()].is_boolean()
                                  ? features[it.key()].get<bool>()
                                  : false;
                if (actual != required) {
                    matches = false;
                    break;
                }
            }
        }
        if (matches) allowed = action == "allow";
    }
    return allowed;
}

std::string Versions::MavenToPath(const std::string& mavenName) {
    std::string name = mavenName;
    std::string ext = "jar";
    auto at = name.find('@');
    if (at != std::string::npos) {
        ext = name.substr(at + 1);
        name = name.substr(0, at);
    }
    auto parts = Split(name, ':');
    if (parts.size() < 3) return {};
    std::string group = ReplaceAll(parts[0], ".", "/");
    std::string artifact = parts[1];
    std::string version = parts[2];
    std::string classifier = parts.size() >= 4 ? parts[3] : "";
    std::string file = artifact + "-" + version + (classifier.empty() ? "" : "-" + classifier) + "." + ext;
    return group + "/" + artifact + "/" + version + "/" + file;
}

std::vector<LibraryFile> Versions::ResolveLibraries(const Json& meta, std::vector<std::string>* warnings) const {
    std::vector<LibraryFile> files;
    std::unordered_set<std::string> seen;
    if (!meta.contains("libraries") || !meta["libraries"].is_array()) return files;
    for (const auto& lib : meta["libraries"]) {
        if (!lib.is_object()) continue;
        if (lib.contains("rules") && !RulesAllow(lib["rules"])) continue;
        std::string name = lib.value("name", "");
        std::string baseUrl = lib.value("url", "");
        auto addFile = [&](const LibraryFile& f) {
            if (f.relPath.empty()) return;
            if (seen.insert(f.relPath).second) files.push_back(f);
        };
        // Main artifact.
        if (lib.contains("downloads") && lib["downloads"].is_object() && lib["downloads"].contains("artifact") &&
            lib["downloads"]["artifact"].is_object()) {
            const auto& artifact = lib["downloads"]["artifact"];
            LibraryFile f;
            f.name = name;
            f.relPath = "libraries/" + artifact.value("path", MavenToPath(name));
            f.sha1 = artifact.value("sha1", "");
            f.size = artifact.value("size", (int64_t)0);
            std::string url = artifact.value("url", "");
            if (url.empty() && !baseUrl.empty()) url = baseUrl + MavenToPath(name);
            if (url.empty()) url = "https://libraries.minecraft.net/" + MavenToPath(name);
            f.urls = MirrorUrls(url);
            addFile(f);
        } else if (!name.empty() && !lib.contains("downloads") && !lib.contains("natives") &&
                   baseUrl.find("${") == std::string::npos) {
            LibraryFile f;
            f.name = name;
            auto rel = MavenToPath(name);
            if (rel.empty()) continue;
            f.relPath = "libraries/" + rel;
            std::string url = baseUrl.empty() ? ("https://libraries.minecraft.net/" + rel) : (baseUrl + rel);
            f.urls = MirrorUrls(url);
            addFile(f);
        }
        // Native classifier.
        if (lib.contains("natives") && lib["natives"].is_object() && lib["natives"].contains("windows")) {
            std::string classifier = lib["natives"]["windows"].is_string() ? lib["natives"]["windows"].get<std::string>() : "";
            classifier = ReplaceAll(classifier, "${arch}", "64");
            if (!classifier.empty()) {
                LibraryFile f;
                f.name = name;
                f.native = true;
                f.classifier = classifier;
                if (lib.contains("extract") && lib["extract"].is_object() && lib["extract"].contains("exclude")) {
                    for (const auto& ex : lib["extract"]["exclude"])
                        if (ex.is_string()) f.extractExclude.push_back(ex.get<std::string>());
                }
                bool found = false;
                if (lib.contains("downloads") && lib["downloads"].is_object() && lib["downloads"].contains("classifiers") &&
                    lib["downloads"]["classifiers"].is_object() && lib["downloads"]["classifiers"].contains(classifier)) {
                    const auto& art = lib["downloads"]["classifiers"][classifier];
                    f.relPath = "libraries/" + art.value("path", MavenToPath(name + ":" + classifier));
                    f.sha1 = art.value("sha1", "");
                    f.size = art.value("size", (int64_t)0);
                    std::string url = art.value("url", "");
                    if (url.empty()) url = "https://libraries.minecraft.net/" + MavenToPath(name + ":" + classifier);
                    f.urls = MirrorUrls(url);
                    found = true;
                } else {
                    // Legacy libraries may only declare a `name` and `natives` block.
                    std::string full = name + ":" + classifier;
                    auto rel = MavenToPath(full);
                    if (!rel.empty()) {
                        f.relPath = "libraries/" + rel;
                        std::string url = baseUrl.empty() ? ("https://libraries.minecraft.net/" + rel) : (baseUrl + rel);
                        f.urls = MirrorUrls(url);
                        found = true;
                    }
                }
                if (found) addFile(f);
            }
        }
    }
    if (warnings) {
        for (const auto& f : files)
            if (f.urls.empty()) warnings->push_back("缺少下载地址: " + f.relPath);
    }
    return files;
}

void Versions::ExtractNativesFromMeta(const Json& meta, const fs::path& nativesDir) {
    std::vector<std::string> warnings;
    auto files = ResolveLibraries(meta, &warnings);
    EnsureDir(nativesDir);
    for (const auto& f : files) {
        if (!f.native) continue;
        auto jarPath = store_.SharedDir() / U8Path(f.relPath);
        if (!FileExists(jarPath)) continue;
        ZipReader reader;
        if (!reader.OpenFile(jarPath)) continue;
        for (const auto& entry : reader.List()) {
            if (entry.isDir || !IsSafeArchivePath(entry.name)) continue;
            std::string lower = ToLower(entry.name);
            if (StartsWith(lower, "meta-inf/")) continue;
            bool excluded = false;
            for (const auto& ex : f.extractExclude) {
                if (StartsWith(entry.name, ex) || StartsWith(lower, ToLower(ex))) {
                    excluded = true;
                    break;
                }
            }
            if (excluded) continue;
            // Avoid dragging JAR metadata or signature files into the natives directory.
            if (EndsWith(lower, ".class") || EndsWith(lower, ".mf") || EndsWith(lower, ".sha1")) continue;
            auto data = reader.ReadIndex(entry.index, 128ull * 1024 * 1024);
            if (!data) continue;
            WriteBytesAtomic(nativesDir / U8Path(entry.name), data->data(), data->size());
        }
    }
}

namespace {

std::string LoaderCachePath(Store& store, const std::string& loader, const std::string& mc) {
    return PathUtf8(store.CacheDir() / L"loaders" / Wide(SanitizeFilename(loader + "_" + mc) + ".json"));
}

std::string StripJsonExt(const std::string& s) { return s; }

} // namespace

Json Versions::GetLoaders(const std::string& mcVersion, const std::string& rawLoader) {
    auto loader = ToLower(Trim(rawLoader));
    Json result{{"loader", loader}, {"mcVersion", mcVersion}, {"versions", Json::array()}};
    if (loader == "vanilla" || mcVersion.empty()) return result;
    const std::string cachePath = PathUtf8(store_.CacheDir() / L"loaders" / Wide(SanitizeFilename(loader + "_" + mcVersion) + ".json"));
    {
        std::lock_guard<std::mutex> lock(loaderMutex_);
        auto text = ReadText(U8Path(cachePath));
        if (text) {
            try {
                auto cached = Json::parse(*text);
                if (cached.value("savedAt", (int64_t)0) > 0 &&
                    NowMs() - cached.value("savedAt", (int64_t)0) < 6LL * 3600 * 1000 &&
                    cached.contains("data") && cached["data"].contains("versions")) {
                    return cached["data"];
                }
            } catch (...) {}
        }
    }

    Json versions = Json::array();
    std::string lastError = "网络请求失败";
    const std::string encodedMc = UrlEncode(mcVersion);
    auto pushUnique = [&](const std::string& version, bool stable, const std::string& label) {
        if (version.empty()) return;
        for (const auto& v : versions)
            if (v.value("version", "") == version) return;
        Json item{{"version", version}, {"stable", stable}};
        if (!label.empty()) item["label"] = label;
        versions.push_back(item);
    };

    if (loader == "fabric") {
        std::string official = "https://meta.fabricmc.net/v2/versions/loader/" + encodedMc;
        std::string mirrored = "https://bmclapi2.bangbang93.com/fabric-meta/v2/versions/loader/" + encodedMc;
        std::vector<std::string> urls = store_.Settings().value("downloadMirror", "bmclapi") == "bmclapi"
                                            ? std::vector<std::string>{mirrored, official}
                                            : std::vector<std::string>{official, mirrored};
        auto data = FetchJson(urls, 25000, nullptr, &lastError);
        if (data.is_array()) {
            for (const auto& item : data) {
                if (!item.is_object() || !item.contains("loader")) continue;
                auto& l = item["loader"];
                pushUnique(l.value("version", ""), l.value("stable", true), "");
                if (versions.size() >= 100) break;
            }
        } else if (data.is_object() && data.contains("versions") && data["versions"].is_array()) {
            for (const auto& item : data["versions"]) {
                auto& l = item.contains("loader") ? item["loader"] : item;
                pushUnique(l.value("version", ""), l.value("stable", true), "");
                if (versions.size() >= 100) break;
            }
        }
    } else if (loader == "quilt") {
        std::string official = "https://meta.quiltmc.org/v3/versions/loader/" + encodedMc;
        auto data = FetchJson({official}, 25000, nullptr, &lastError);
        if (data.is_array()) {
            for (const auto& item : data) {
                if (!item.is_object() || !item.contains("loader")) continue;
                auto& l = item["loader"];
                std::string ver = l.value("version", "");
                std::string lower = ToLower(ver);
                bool stable = lower.find("beta") == std::string::npos && lower.find("alpha") == std::string::npos &&
                              lower.find("rc") == std::string::npos;
                pushUnique(ver, stable, "");
                if (versions.size() >= 100) break;
            }
        }
    } else if (loader == "forge") {
        Json promos = FetchJson({"https://files.minecraftforge.net/net/minecraftforge/forge/promotions_slim.json",
                                 "https://bmclapi2.bangbang93.com/forge/promotions_slim.json"},
                                20000, nullptr, &lastError);
        std::string latest = "", recommended = "";
        if (promos.is_object() && promos.contains("promos") && promos["promos"].is_object()) {
            auto& p = promos["promos"];
            latest = p.value(mcVersion + "-latest", "");
            recommended = p.value(mcVersion + "-recommended", "");
        }
        auto xml = FetchText(MirrorUrls("https://maven.minecraftforge.net/net/minecraftforge/forge/maven-metadata.xml"), 25000);
        std::set<std::string> forgeVersions;
        if (xml) {
            auto all = XmlVersions(*xml);
            const std::string prefix = mcVersion + "-";
            for (const auto& full : all) {
                if (!StartsWith(full, prefix)) continue;
                std::string rest = full.substr(prefix.size());
                if (EndsWith(rest, "-" + mcVersion)) rest = rest.substr(0, rest.size() - mcVersion.size() - 1);
                auto dash = rest.find('-');
                std::string v = dash == std::string::npos ? rest : rest.substr(0, dash);
                if (!v.empty() && v.find_first_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ") == std::string::npos)
                    forgeVersions.insert(v);
            }
        }
        if (!latest.empty()) forgeVersions.insert(latest);
        if (!recommended.empty()) forgeVersions.insert(recommended);
        std::vector<std::string> sorted(forgeVersions.begin(), forgeVersions.end());
        SortVersionStringsDesc(sorted);
        for (const auto& v : sorted) {
            std::string label = v == recommended && !recommended.empty() ? "recommended"
                                : v == latest && !latest.empty()  ? "latest"
                                                                  : "";
            pushUnique(v, true, label);
            if (versions.size() >= 80) break;
        }
    } else if (loader == "neoforge") {
        if (mcVersion != "1.20.1") {
            std::string prefix;
            if (StartsWith(mcVersion, "1.")) {
                prefix = mcVersion.substr(2);
                if (prefix.find('.') == std::string::npos) prefix += ".0";
            } else {
                prefix = mcVersion;
            }
            auto xml = FetchText(MirrorUrls("https://maven.neoforged.net/releases/net/neoforged/neoforge/maven-metadata.xml"), 25000);
            std::set<std::string> found;
            if (xml) {
                for (const auto& v : XmlVersions(*xml)) {
                    if (StartsWith(v, prefix + ".") || StartsWith(v, prefix + "-")) found.insert(v);
                }
            }
            std::vector<std::string> sorted(found.begin(), found.end());
            SortVersionStringsDesc(sorted);
            for (const auto& v : sorted) {
                std::string lower = ToLower(v);
                bool stable = lower.find("beta") == std::string::npos && lower.find("alpha") == std::string::npos;
                pushUnique(v, stable, "");
                if (versions.size() >= 80) break;
            }
        }
    } else if (loader == "cleanroom") {
        if (StartsWith(mcVersion, "1.12.2")) {
            auto releases = FetchJson({"https://api.github.com/repos/CleanroomMC/Cleanroom/releases?per_page=30"},
                                      25000, nullptr, &lastError);
            if (releases.is_array()) {
                for (const auto& rel : releases) {
                    if (!rel.is_object() || rel.value("draft", false)) continue;
                    std::string tag = rel.value("tag_name", "");
                    bool hasInstaller = false;
                    if (rel.contains("assets") && rel["assets"].is_array()) {
                        for (const auto& a : rel["assets"]) {
                            std::string name = a.value("name", "");
                            if (EndsWith(ToLower(name), ".jar") &&
                                ToLower(name).find("installer") != std::string::npos) {
                                hasInstaller = true;
                                break;
                            }
                        }
                    }
                    if (hasInstaller) pushUnique(tag, !rel.value("prerelease", false), rel.value("name", tag));
                    if (versions.size() >= 30) break;
                }
            }
        }
    } else if (loader == "labymod") {
        Json manifest = FetchJson({"https://laby-releases.s3.de.io.cloud.ovh.net/api/v1/manifest/production/latest.json",
                                   "https://releases.r2.labymod.net/api/v1/manifest/production/latest.json"},
                                  25000, nullptr, &lastError);
        if (manifest.is_object() && manifest.contains("minecraftVersions") && manifest["minecraftVersions"].is_array()) {
            std::string lmVersion = manifest.value("labyModVersion", "");
            for (const auto& entry : manifest["minecraftVersions"]) {
                std::string tag = entry.value("tag", "");
                std::string realVersion = entry.value("version", tag);
                if (tag == mcVersion || realVersion == mcVersion) {
                    pushUnique(tag, true, "LabyMod " + lmVersion);
                }
            }
        }
    } else {
        throw AppError("UNSUPPORTED_LOADER", "不支持的加载器：" + rawLoader);
    }

    if (versions.empty()) {
        throw AppError("LOADER_VERSIONS_FAILED",
                       "未找到适用于 Minecraft " + mcVersion + " 的 " + rawLoader + " 版本。可能是该版本暂未支持，或网络请求失败：" +
                           lastError,
                       {{"loader", loader}, {"mcVersion", mcVersion}});
    }
    result["versions"] = versions;
    {
        std::lock_guard<std::mutex> lock(loaderMutex_);
        EnsureDir(store_.CacheDir() / L"loaders");
        WriteTextAtomic(U8Path(cachePath), Json{{"savedAt", NowMs()}, {"data", result}}.dump());
    }
    return result;
}

Json Versions::ResolveChain(const std::string& versionId) {
    auto child = RawVersion(versionId, false);
    Json merged = child;
    auto parentId = child.value("inheritsFrom", "");
    if (parentId.empty() || parentId == versionId) return merged;
    Json parent = ResolveChain(parentId);
    // Inherit missing scalar fields from the parent.
    for (auto it = parent.begin(); it != parent.end(); ++it) {
        if (it.key() == "libraries" || it.key() == "arguments" || it.key() == "minecraftArguments" || it.key() == "id")
            continue;
        if (!merged.contains(it.key())) merged[it.key()] = it.value();
    }
    Json libs = Json::array();
    if (child.contains("libraries") && child["libraries"].is_array())
        for (const auto& l : child["libraries"]) libs.push_back(l);
    if (parent.contains("libraries") && parent["libraries"].is_array())
        for (const auto& l : parent["libraries"]) libs.push_back(l);
    merged["libraries"] = libs;
    Json arguments = Json::object();
    auto mergeArgList = [&](const char* key) {
        Json list = Json::array();
        if (parent.contains("arguments") && parent["arguments"].is_object() && parent["arguments"].contains(key) &&
            parent["arguments"][key].is_array())
            for (const auto& a : parent["arguments"][key]) list.push_back(a);
        if (child.contains("arguments") && child["arguments"].is_object() && child["arguments"].contains(key) &&
            child["arguments"][key].is_array())
            for (const auto& a : child["arguments"][key]) list.push_back(a);
        arguments[key] = list;
    };
    mergeArgList("jvm");
    mergeArgList("game");
    merged["arguments"] = arguments;
    if (!child.contains("minecraftArguments") && parent.contains("minecraftArguments"))
        merged["minecraftArguments"] = parent["minecraftArguments"];
    if (merged.value("mainClass", "").empty()) merged["mainClass"] = parent.value("mainClass", "");
    merged["id"] = versionId;
    return merged;
}

std::vector<DownloadItem> Versions::BuildVersionItems(const std::string& versionId, const Json& meta, bool includeAssets,
                                                       std::vector<std::string>* warnings) {
    std::vector<DownloadItem> items;
    auto add = [&](DownloadItem item) {
        if (item.urls.empty() || item.dest.empty()) return;
        items.push_back(std::move(item));
    };
    const auto shared = store_.SharedDir();
    if (meta.contains("downloads") && meta["downloads"].is_object() && meta["downloads"].contains("client") &&
        meta["downloads"]["client"].is_object()) {
        const auto& client = meta["downloads"]["client"];
        std::string url = client.value("url", "");
        if (!url.empty()) {
            DownloadItem it;
            it.urls = MirrorUrls(url);
            it.dest = shared / L"versions" / Wide(versionId) / (Wide(versionId) + L".jar");
            it.sha1 = client.value("sha1", "");
            it.size = (uint64_t)client.value("size", (int64_t)0);
            it.label = versionId + " client.jar";
            add(std::move(it));
        }
    }
    for (const auto& lib : ResolveLibraries(meta, warnings)) {
        if (lib.urls.empty()) continue;
        DownloadItem it;
        it.urls = lib.urls;
        it.dest = shared / U8Path(lib.relPath);
        it.sha1 = lib.sha1;
        it.size = lib.size;
        it.label = BasenameUtf8(U8Path(lib.relPath));
        add(std::move(it));
    }
    if (includeAssets && meta.contains("assetIndex") && meta["assetIndex"].is_object()) {
        const auto& idx = meta["assetIndex"];
        std::string idxId = idx.value("id", meta.value("assets", "legacy"));
        std::string idxUrl = idx.value("url", "");
        if (!idxUrl.empty()) {
            auto indexDest = shared / L"assets" / L"indexes" / (Wide(SanitizeFilename(idxId)) + L".json");
            std::string idxSha1 = idx.value("sha1", "");
            bool needFetch = true;
            if (FileExists(indexDest)) {
                if (idxSha1.empty() || IEquals(Sha1File(indexDest), idxSha1)) needFetch = false;
            }
            if (needFetch) {
                auto out = DownloadFile(MirrorUrls(idxUrl), indexDest, idxSha1, nullptr, nullptr);
                if (!out.ok && !FileExists(indexDest)) {
                    if (warnings) warnings->push_back("无法下载资源索引 " + idxId + ": " + out.error);
                }
            }
            auto text = ReadText(indexDest);
            if (text) {
                try {
                    auto indexJson = Json::parse(*text);
                    if (indexJson.contains("objects") && indexJson["objects"].is_object()) {
                        for (auto it = indexJson["objects"].begin(); it != indexJson["objects"].end(); ++it) {
                            const auto& obj = it.value();
                            std::string hash = obj.value("hash", "");
                            if (hash.size() < 2) continue;
                            DownloadItem asset;
                            asset.sha1 = hash;
                            asset.size = (uint64_t)obj.value("size", (int64_t)0);
                            asset.dest = shared / L"assets" / L"objects" / Wide(hash.substr(0, 2)) / Wide(hash);
                            asset.urls = MirrorUrls("https://resources.download.minecraft.net/" + hash.substr(0, 2) + "/" + hash);
                            asset.label = "asset " + it.key();
                            add(std::move(asset));
                        }
                    }
                } catch (...) {
                    if (warnings) warnings->push_back("资源索引不是有效 JSON: " + idxId);
                }
            }
        }
    }
    if (includeAssets && meta.contains("logging") && meta["logging"].is_object() &&
        meta["logging"].contains("client") && meta["logging"]["client"].is_object()) {
        const auto& file = meta["logging"]["client"].contains("file") ? meta["logging"]["client"]["file"] : Json::object();
        std::string url = file.value("url", "");
        if (!url.empty()) {
            DownloadItem it;
            it.urls = MirrorUrls(url);
            it.dest = shared / L"assets" / L"log_configs" / Wide(file.value("id", versionId));
            it.sha1 = file.value("sha1", "");
            it.size = (uint64_t)file.value("size", (int64_t)0);
            it.label = "log4j config";
            add(std::move(it));
        }
    }
    // Deduplicate by destination.
    std::vector<DownloadItem> unique;
    std::unordered_set<std::string> seen;
    for (auto& item : items) {
        auto key = ToLower(PathUtf8(item.dest));
        if (seen.insert(key).second) unique.push_back(std::move(item));
    }
    return unique;
}

void Versions::DownloadPool(TaskContext& ctx, std::vector<DownloadItem> items, const std::string& phaseLabel) {
    if (items.empty()) {
        ctx.SetDetail(phaseLabel + " · 已是最新");
        return;
    }
    std::atomic<size_t> next{0};
    std::atomic<uint64_t> doneBytes{0};
    std::atomic<bool> failed{false};
    std::mutex errorMutex;
    std::string firstError;
    uint64_t totalBytes = 0;
    for (const auto& item : items) totalBytes += item.size;
    ctx.SetDetail(phaseLabel);
    int threads = std::clamp(store_.Settings().value("downloadThreads", 8), 1, 32);
    int workerCount = std::min<int>(threads, (int)items.size());
    std::vector<std::thread> workers;
    auto worker = [&]() {
        for (;;) {
            if (failed.load() || ctx.Cancelled()) break;
            size_t idx = next.fetch_add(1);
            if (idx >= items.size()) break;
            const auto& item = items[idx];
            ctx.SetDetail(phaseLabel + " · " + item.label);
            std::atomic<uint64_t> fileDone{0};
            auto progress = [&](uint64_t done, uint64_t) {
                uint64_t prev = fileDone.exchange(done);
                if (done > prev) {
                    uint64_t nowDone = doneBytes.fetch_add(done - prev) + (done - prev);
                    if (!ctx.Cancelled()) ctx.SetProgress(nowDone, totalBytes);
                }
            };
            auto cancelled = [&]() { return ctx.Cancelled(); };
            DownloadOutcome out = DownloadFile(item.urls, item.dest, item.sha1, progress, cancelled);
            if (out.cancelled) break;
            if (!out.ok) {
                std::lock_guard<std::mutex> lock(errorMutex);
                if (!failed.exchange(true)) firstError = item.label + ": " + out.error;
                break;
            }
        }
    };
    for (int i = 0; i < workerCount; ++i) workers.emplace_back(worker);
    for (auto& t : workers)
        if (t.joinable()) t.join();
    ctx.ThrowIfCancelled();
    if (failed.load()) throw AppError("DOWNLOAD_FAILED", "下载失败：" + firstError, {{"phase", phaseLabel}});
    if (totalBytes > 0) ctx.SetProgress(totalBytes, totalBytes);
    ctx.Log(phaseLabel + "：完成 " + std::to_string(items.size()) + " 个文件");
}

void Versions::DownloadVersionFiles(TaskContext& ctx, const std::string& versionId, bool includeAssets) {
    auto meta = RawVersion(versionId, false);
    std::vector<std::string> warnings;
    auto items = BuildVersionItems(versionId, meta, includeAssets, &warnings);
    DownloadPool(ctx, std::move(items), "下载 " + versionId);
    try {
        ExtractNativesFromMeta(meta, store_.SharedDir() / L"natives" / Wide(versionId));
    } catch (const std::exception& e) {
        ctx.Log("提取 natives 时出现问题：" + std::string(e.what()));
    }
    for (const auto& w : warnings) ctx.Log("提示：" + w);
}

namespace {

fs::path ResolveInstallerJava(Store& store, int preferredMajor) {
    auto settings = store.Settings();
    std::string configured = settings.value("javaPath", "");
    if (!configured.empty()) {
        auto probe = JavaDetector::Probe(U8Path(configured));
        if (!probe) throw AppError("JAVA_NOT_FOUND", "无法执行设置中的 Java：" + configured);
        return U8Path(JavaDetector::WindowModeExecutable(probe->path, false));
    }
    auto detected = JavaDetector::Detect();
    if (detected.empty()) throw AppError("JAVA_NOT_FOUND", "未检测到 Java，无法运行加载器安装器。请先安装并配置 Java。");
    for (const auto& info : detected)
        if (info.major == preferredMajor)
            return U8Path(JavaDetector::WindowModeExecutable(info.path, false));
    return U8Path(JavaDetector::WindowModeExecutable(detected.front().path, false));
}

bool FileNeedsRepair(const DownloadItem& item) {
    if (!FileExists(item.dest)) return true;
    if (item.size > 0 && FileSize(item.dest) != item.size) return true;
    if (!item.sha1.empty() && !IEquals(Sha1File(item.dest), item.sha1)) return true;
    return false;
}

std::string TailText(std::string text, size_t maxChars) {
    if (text.size() <= maxChars) return text;
    return "…" + text.substr(text.size() - maxChars);
}

bool EndsWithAny(const std::string& value, const std::vector<std::string>& suffixes) {
    for (const auto& s : suffixes)
        if (EndsWith(value, s)) return true;
    return false;
}

} // namespace

void Versions::InstallInstanceTask(TaskContext& ctx, const std::string& instanceId) {
    Json inst = store_.GetInstance(instanceId);
    if (inst.is_null()) throw AppError("INSTANCE_NOT_FOUND", "实例不存在或已被删除");
    const std::string base = inst.value("versionId", "");
    const std::string loaderType = inst["loader"].value("type", "vanilla");
    const std::string loaderVersion = inst["loader"].value("version", "");
    try {
        ctx.SetDetail("下载 Minecraft " + base + " 核心文件");
        DownloadVersionFiles(ctx, base, true);
        std::string loaderVid;
        if (loaderType != "vanilla" && loaderType != "") {
            if (loaderVersion.empty())
                throw AppError("LOADER_VERSION_REQUIRED", "所选加载器缺少版本号，请重新创建实例");
            ctx.SetDetail("安装 " + loaderType + " " + loaderVersion);
            loaderVid = InstallLoader(ctx, instanceId, loaderType, loaderVersion, base);
        }
        inst = store_.GetInstance(instanceId);
        inst["installing"] = false;
        inst["loaderVersionId"] = loaderVid;
        inst["loaderInstalledAt"] = loaderVid.empty() ? "" : NowIso();
        auto saved = store_.SaveInstance(inst);
        ctx.Log("实例安装完成：" + saved.value("name", instanceId));
        ctx.SetResult({{"instanceId", instanceId}, {"loaderVersionId", loaderVid}});
        EventEmitter emitter;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            emitter = emit_;
        }
        if (emitter) emitter("instances.changed", Json{{"instances", store_.ListInstances()}});
    } catch (...) {
        try {
            auto current = store_.GetInstance(instanceId);
            if (!current.is_null()) {
                current["installing"] = false;
                store_.SaveInstance(current);
                EventEmitter emitter;
                {
                    std::lock_guard<std::mutex> lock(mutex_);
                    emitter = emit_;
                }
                if (emitter) emitter("instances.changed", Json{{"instances", store_.ListInstances()}});
            }
        } catch (...) {}
        throw;
    }
}

void Versions::InstallComponentTask(TaskContext& ctx, const std::string& instanceId, const std::string& rawLoaderType,
                                    const std::string& loaderVersion) {
    Json inst = store_.GetInstance(instanceId);
    if (inst.is_null()) throw AppError("INSTANCE_NOT_FOUND", "实例不存在或已被删除");
    auto loaderType = ToLower(Trim(rawLoaderType));
    const std::string base = inst.value("versionId", "");
    std::string newVersionId;
    if (loaderType == "vanilla") {
        inst["loader"] = Json{{"type", "vanilla"}, {"version", ""}};
        inst["loaderVersionId"] = "";
        inst["loaderInstalledAt"] = "";
        inst["installing"] = false;
        store_.SaveInstance(inst);
        EventEmitter emitter;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            emitter = emit_;
        }
        if (emitter) emitter("instances.changed", Json{{"instances", store_.ListInstances()}});
        ctx.SetResult({{"instanceId", instanceId}, {"loaderVersionId", ""}});
        return;
    }
    if (loaderVersion.empty()) throw AppError("LOADER_VERSION_REQUIRED", "请选择加载器版本");
    ctx.SetDetail("检查原版核心文件");
    DownloadVersionFiles(ctx, base, true);
    ctx.SetDetail("安装 " + loaderType + " " + loaderVersion);
    newVersionId = InstallLoader(ctx, instanceId, loaderType, loaderVersion, base);
    inst = store_.GetInstance(instanceId);
    inst["loader"] = Json{{"type", loaderType}, {"version", loaderVersion}};
    inst["loaderVersionId"] = newVersionId;
    inst["loaderInstalledAt"] = NowIso();
    inst["installing"] = false;
    auto saved = store_.SaveInstance(inst);
    ctx.Log("组件安装成功：" + loaderType + " " + loaderVersion + " → " + newVersionId);
    ctx.SetResult({{"instanceId", instanceId}, {"loaderVersionId", newVersionId}, {"loaderType", loaderType}});
    EventEmitter emitter;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        emitter = emit_;
    }
    if (emitter) emitter("instances.changed", Json{{"instances", store_.ListInstances()}});
}

std::string Versions::InstallLoader(TaskContext& ctx, const std::string& instanceId, const std::string& rawLoaderType,
                                    const std::string& loaderVersion, const std::string& mcVersion) {
    auto loaderType = ToLower(Trim(rawLoaderType));
    const std::string encMc = UrlEncode(mcVersion);
    const std::string encVer = UrlEncode(loaderVersion);
    if (loaderType == "fabric" || loaderType == "quilt") {
        std::vector<std::string> urls;
        bool bmcl = store_.Settings().value("downloadMirror", "bmclapi") == "bmclapi";
        if (loaderType == "fabric") {
            std::string official = "https://meta.fabricmc.net/v2/versions/loader/" + encMc + "/" + encVer + "/profile/json";
            std::string mirror = "https://bmclapi2.bangbang93.com/fabric-meta/v2/versions/loader/" + encMc + "/" + encVer + "/profile/json";
            urls = bmcl ? std::vector<std::string>{mirror, official} : std::vector<std::string>{official, mirror};
        } else {
            std::string official = "https://meta.quiltmc.org/v3/versions/loader/" + encMc + "/" + encVer + "/profile/json";
            std::string mirror = "https://bmclapi2.bangbang93.com/quilt-meta/v3/versions/loader/" + encMc + "/" + encVer + "/profile/json";
            urls = bmcl ? std::vector<std::string>{mirror, official} : std::vector<std::string>{official, mirror};
        }
        std::string error;
        Json profile = FetchJson(urls, 30000, nullptr, &error);
        if (!profile.is_object() || !profile.contains("libraries") || !profile.contains("mainClass")) {
            throw AppError("LOADER_PROFILE_FAILED", "无法获取 " + loaderType + " " + loaderVersion + " 的安装配置：" + error);
        }
        std::string profileId = profile.value("id", loaderType + "-" + mcVersion + "-" + loaderVersion);
        profileId = SanitizeFilename(ReplaceAll(profileId, "/", "_"));
        profile["id"] = profileId;
        if (!profile.contains("inheritsFrom") || profile["inheritsFrom"].get<std::string>().empty())
            profile["inheritsFrom"] = mcVersion;
        auto metaPath = VersionJsonPath(profileId);
        EnsureDir(metaPath.parent_path());
        WriteTextAtomic(metaPath, profile.dump(2));
        ctx.Log("已生成版本配置 " + profileId);
        DownloadVersionFiles(ctx, profileId, false);
        try {
            ExtractNativesFromMeta(profile, store_.SharedDir() / L"natives" / Wide(mcVersion));
        } catch (...) {}
        return profileId;
    }
    if (loaderType == "forge" || loaderType == "neoforge" || loaderType == "cleanroom") {
        auto baseMeta = RawVersion(mcVersion, false);
        int requiredJava = baseMeta.contains("javaVersion") ? baseMeta["javaVersion"].value("majorVersion", 8) : 8;
        (void)requiredJava;
        std::string installerPath = EnsureLoaderInstaller(instanceId, loaderType, mcVersion, loaderVersion, Json());
        return InstallStagedLoader(ctx, instanceId, loaderType, mcVersion, loaderVersion, U8Path(installerPath),
                                   loaderType == "forge" ? "Forge" : loaderType == "neoforge" ? "NeoForge" : "Cleanroom");
    }
    if (loaderType == "labymod") {
        std::string lastError;
        Json manifest = FetchJson({"https://laby-releases.s3.de.io.cloud.ovh.net/api/v1/manifest/production/latest.json",
                                   "https://releases.r2.labymod.net/api/v1/manifest/production/latest.json"},
                                  30000, nullptr, &lastError);
        if (!manifest.is_object() || !manifest.contains("minecraftVersions"))
            throw AppError("LOADER_PROFILE_FAILED", "无法获取 LabyMod 安装清单：" + lastError);
        Json chosen;
        for (const auto& entry : manifest["minecraftVersions"]) {
            if (entry.value("tag", "") == mcVersion || entry.value("version", "") == mcVersion) {
                chosen = entry;
                break;
            }
        }
        if (chosen.is_null()) throw AppError("LOADER_VERSIONS_FAILED", "LabyMod 当前未提供 Minecraft " + mcVersion + " 的支持");
        std::string tag = chosen.value("tag", mcVersion);
        std::string commit = manifest.value("commitReference", "");
        std::string lmVersion = manifest.value("labyModVersion", "");
        std::string manifestUrl = chosen.value("customManifestUrl", "");
        std::vector<std::string> manifestUrls = {manifestUrl};
        if (StartsWith(manifestUrl, "https://releases.r2.labymod.net"))
            manifestUrls.push_back("https://laby-releases.s3.de.io.cloud.ovh.net" + manifestUrl.substr(27));
        Json versionJson = FetchJson(manifestUrls, 30000, nullptr, &lastError);
        if (!versionJson.is_object() || !versionJson.contains("libraries"))
            throw AppError("LOADER_PROFILE_FAILED", "无法获取 LabyMod 版本清单：" + lastError);
        std::string newId = "labymod4-" + tag + "-" + commit;
        newId = SanitizeFilename(newId);
        versionJson["id"] = newId;
        versionJson.erase("inheritsFrom"); // the LabyMod manifest is already a complete version
        // Fetch the shared LabyMod libraries metadata.
        Json librariesMeta = FetchJson({"https://laby-releases.s3.de.io.cloud.ovh.net/api/v1/libraries/production.json",
                                        "https://releases.r2.labymod.net/api/v1/libraries/production.json"},
                                       30000, nullptr, &lastError);
        Json libraries = versionJson["libraries"].is_array() ? versionJson["libraries"] : Json::array();
        if (librariesMeta.is_object() && librariesMeta.contains("libraries") && librariesMeta["libraries"].is_array()) {
            for (const auto& lib : librariesMeta["libraries"]) {
                std::string forMc = lib.value("minecraftVersion", "all");
                if (forMc != "all" && forMc != tag) continue;
                std::string name = lib.value("name", "");
                if (name.empty()) continue;
                Json entry{{"name", name},
                           {"downloads", {{"artifact", {{"path", MavenToPath(name)},
                                                         {"sha1", lib.value("sha1", "")},
                                                         {"size", lib.value("size", (int64_t)0)},
                                                         {"url", lib.value("url", "")}}}}}};
                libraries.push_back(entry);
            }
        }
        std::string libHost = "https://laby-releases.s3.de.io.cloud.ovh.net/api/v1/download/labymod4/production/" + commit + ".jar";
        std::string r2Host = "https://releases.r2.labymod.net/api/v1/download/labymod4/production/" + commit + ".jar";
        libraries.push_back(Json{
            {"name", "net.labymod:LabyMod:" + lmVersion},
            {"downloads",
             {{"artifact",
               {{"path", "net/labymod/LabyMod/" + lmVersion + "/LabyMod-" + lmVersion + ".jar"},
                {"sha1", manifest.value("sha1", "")},
                {"size", manifest.value("size", (int64_t)0)},
                {"url", libHost}}}}}});
        versionJson["libraries"] = libraries;
        auto metaPath = VersionJsonPath(newId);
        EnsureDir(metaPath.parent_path());
        WriteTextAtomic(metaPath, versionJson.dump(2));
        ctx.Log("已生成版本配置 " + newId);
        DownloadVersionFiles(ctx, newId, true);
        // LabyMod expects its runtime asset JARs in <gameDir>/labymod-neo/assets.
        std::vector<DownloadItem> labyAssets;
        if (manifest.contains("assets") && manifest["assets"].is_object()) {
            for (auto it = manifest["assets"].begin(); it != manifest["assets"].end(); ++it) {
                std::string name = it.key();
                std::string hash = it.value().is_string() ? it.value().get<std::string>() : "";
                if (hash.empty()) continue;
                DownloadItem asset;
                asset.urls = {
                    "https://laby-releases.s3.de.io.cloud.ovh.net/api/v1/download/assets/labymod4/production/" + commit + "/" + name + "/" + hash + ".jar",
                    "https://releases.r2.labymod.net/api/v1/download/assets/labymod4/production/" + commit + "/" + name + "/" + hash + ".jar"};
                asset.dest = store_.GameDir(instanceId) / L"labymod-neo" / L"assets" / (Wide(SanitizeFilename(name)) + L".jar");
                asset.label = "LabyMod asset " + name;
                labyAssets.push_back(std::move(asset));
            }
        }
        DownloadPool(ctx, std::move(labyAssets), "下载 LabyMod 运行资源");
        return newId;
    }
    throw AppError("UNSUPPORTED_LOADER", "不支持的加载器类型：" + rawLoaderType);
}

std::string Versions::EnsureLoaderInstaller(const std::string& instanceId, const std::string& loaderType,
                                            const std::string& mcVersion, const std::string& loaderVersion,
                                            const Json& /*loaderInfo*/) {
    (void)instanceId;
    std::vector<std::string> urls;
    std::string filename;
    if (loaderType == "forge") {
        filename = "forge-" + mcVersion + "-" + loaderVersion + "-installer.jar";
        std::string official = "https://maven.minecraftforge.net/net/minecraftforge/forge/" + mcVersion + "-" + loaderVersion + "/" + filename;
        urls = MirrorUrls(official);
        // Some very old Forge artifacts append the Minecraft version a second time.
        std::string altName = "forge-" + mcVersion + "-" + loaderVersion + "-" + mcVersion + "-installer.jar";
        std::string alt = "https://maven.minecraftforge.net/net/minecraftforge/forge/" + mcVersion + "-" + loaderVersion + "-" + mcVersion + "/" + altName;
        for (const auto& u : MirrorUrls(alt)) urls.push_back(u);
    } else if (loaderType == "neoforge") {
        filename = "neoforge-" + loaderVersion + "-installer.jar";
        std::string official = "https://maven.neoforged.net/releases/net/neoforged/neoforge/" + loaderVersion + "/" + filename;
        urls = MirrorUrls(official);
    } else if (loaderType == "cleanroom") {
        auto releases = FetchJson({"https://api.github.com/repos/CleanroomMC/Cleanroom/releases?per_page=50"}, 30000);
        if (!releases.is_array()) throw AppError("LOADER_DOWNLOAD_FAILED", "无法读取 Cleanroom 发布列表");
        for (const auto& rel : releases) {
            if (rel.value("tag_name", "") != loaderVersion) continue;
            std::string fallbackUrl, fallbackName;
            for (const auto& asset : rel.value("assets", Json::array())) {
                std::string name = asset.value("name", "");
                std::string lower = ToLower(name);
                if (!EndsWith(lower, ".jar") || lower.find("sources") != std::string::npos || lower.find("javadoc") != std::string::npos)
                    continue;
                if (lower.find("installer") != std::string::npos) {
                    filename = name;
                    urls = {asset.value("browser_download_url", "")};
                    break;
                }
                if (fallbackUrl.empty()) {
                    fallbackUrl = asset.value("browser_download_url", "");
                    fallbackName = name;
                }
            }
            if (urls.empty() && !fallbackUrl.empty()) {
                urls = {fallbackUrl};
                filename = fallbackName;
            }
            break;
        }
    }
    if (urls.empty() || filename.empty())
        throw AppError("LOADER_DOWNLOAD_FAILED", "找不到 " + loaderType + " " + loaderVersion + " 的安装器下载地址");
    auto dest = store_.SharedDir() / L"installers" / Wide(loaderType) / Wide(filename);
    // Try each URL once with a normal file download; the error from the last attempt is reported.
    DownloadOutcome outcome = DownloadFile(urls, dest, "", [](uint64_t, uint64_t) {}, nullptr);
    if (!outcome.ok) {
        // Try each mirror individually so a 404 from the first mirror doesn't poison the fallback chain.
        std::string last = outcome.error;
        bool ok = false;
        for (const auto& url : urls) {
            auto single = DownloadFile({url}, dest, "", [](uint64_t, uint64_t) {}, nullptr);
            if (single.ok) {
                ok = true;
                break;
            }
            last = single.error;
        }
        if (!ok) throw AppError("LOADER_DOWNLOAD_FAILED", "无法下载安装器：" + last);
    }
    return PathUtf8(dest);
}

std::string Versions::InstallStagedLoader(TaskContext& ctx, const std::string& instanceId, const std::string& loaderType,
                                          const std::string& mcVersion, const std::string& loaderVersion,
                                          const fs::path& installer, const std::string& title) {
    const auto shared = store_.SharedDir();
    auto staging = shared / L"installer-tmp" / Wide(instanceId + "-" + NewId(4));
    EnsureDir(staging / L"versions");
    EnsureDir(staging / L"libraries");
    WriteTextAtomic(staging / L"launcher_profiles.json",
                    Json{{"profiles", Json::object()}, {"selectedProfile", "hbc"}, {"version", 3}}.dump(2));
    int preferredJava = 8;
    try {
        auto baseMeta = RawVersion(mcVersion, false);
        if (baseMeta.contains("javaVersion")) preferredJava = baseMeta["javaVersion"].value("majorVersion", 8);
    } catch (...) {}
    fs::path javaPath = ResolveInstallerJava(store_, preferredJava);
    std::wstring cmd = L"\"" + javaPath.wstring() + L"\" -Djava.awt.headless=true -jar \"" + installer.wstring() +
                       L"\" --installClient \"" + staging.wstring() + L"\"";
    ctx.SetIndeterminate(true);
    ctx.SetDetail("运行 " + title + " 安装器（需要联网下载组件，可能需要几分钟）");
    ctx.Log(std::string("运行 ") + title + " 安装器：" + PathUtf8(installer));
    CapturedProcess cap = RunAndCapture(javaPath.wstring(), cmd, staging, 15 * 60 * 1000, [&] { return ctx.Cancelled(); });
    // Print the last lines to the task log for transparency.
    {
        auto lines = Split(cap.output, '\n', false);
        int start = std::max<int>(0, (int)lines.size() - 12);
        for (int i = start; i < (int)lines.size(); ++i) {
            auto line = Trim(lines[i]);
            if (!line.empty()) ctx.Log(line.substr(0, 500));
        }
    }
    if (cap.cancelled) {
        RemoveTreeQuiet(staging);
        throw AppError("CANCELLED", "任务已取消");
    }
    if (cap.timedOut) {
        RemoveTreeQuiet(staging);
        throw AppError("LOADER_INSTALL_TIMEOUT", title + " 安装器运行超时（15 分钟）");
    }
    if (!cap.started) {
        RemoveTreeQuiet(staging);
        throw AppError("LOADER_INSTALL_FAILED", "无法启动 " + title + " 安装器：" + cap.error);
    }
    if (cap.exitCode != 0) {
        RemoveTreeQuiet(staging);
        throw AppError("LOADER_INSTALL_FAILED",
                       title + " 安装器执行失败（退出码 " + std::to_string(cap.exitCode) + "）：" + TailText(cap.output, 1400));
    }
    // Find the generated loader version.
    std::string generatedId;
    int64_t newest = 0;
    std::error_code ec;
    auto versionsRoot = staging / L"versions";
    if (fs::exists(versionsRoot, ec)) {
        for (auto& entry : fs::directory_iterator(versionsRoot, ec)) {
            if (!entry.is_directory(ec)) continue;
            auto name = PathUtf8(entry.path().filename());
            if (name == mcVersion) continue;
            auto jsonPath = entry.path() / (entry.path().filename().wstring() + L".json");
            if (!FileExists(jsonPath)) continue;
            auto mt = FileMtimeMs(jsonPath);
            if (mt >= newest) {
                newest = mt;
                generatedId = name;
            }
        }
    }
    if (generatedId.empty()) {
        RemoveTreeQuiet(staging);
        throw AppError("LOADER_INSTALL_FAILED",
                       title + " 安装器已退出，但没有生成可用的版本配置。请确认安装器能在命令行模式正常运行。");
    }
    // Copy generated versions and libraries into the shared root.
    for (auto& entry : fs::directory_iterator(versionsRoot, ec)) {
        if (!entry.is_directory(ec)) continue;
        auto name = PathUtf8(entry.path().filename());
        if (name == mcVersion) continue;
        auto target = shared / L"versions" / entry.path().filename();
        CopyDirectoryRecursive(entry.path(), target);
    }
    if (fs::exists(staging / L"libraries", ec))
        CopyDirectoryRecursive(staging / L"libraries", shared / L"libraries");
    RemoveTreeQuiet(staging);
    auto metaPath = VersionJsonPath(generatedId);
    auto text = ReadText(metaPath);
    if (!text) throw AppError("LOADER_INSTALL_FAILED", title + " 安装器输出缺少版本配置");
    Json meta;
    try {
        meta = Json::parse(*text);
    } catch (...) {
        throw AppError("LOADER_INSTALL_FAILED", title + " 生成的版本配置不是有效 JSON");
    }
    bool changed = false;
    if (!meta.contains("inheritsFrom") || meta.value("inheritsFrom", "").empty()) {
        meta["inheritsFrom"] = mcVersion;
        changed = true;
    }
    if (meta.value("id", "").empty()) {
        meta["id"] = generatedId;
        changed = true;
    }
    if (changed) WriteTextAtomic(metaPath, meta.dump(2));
    ctx.SetIndeterminate(false);
    ctx.Log(title + " 安装器执行成功，版本：" + generatedId);
    DownloadVersionFiles(ctx, generatedId, false);
    try {
        ExtractNativesFromMeta(meta, shared / L"natives" / Wide(mcVersion));
    } catch (...) {}
    ctx.SetResult({{"instanceId", instanceId}, {"loaderVersionId", generatedId}, {"loaderType", loaderType},
                   {"loaderVersion", loaderVersion}});
    return generatedId;
}

Json Versions::CheckFiles(const std::string& instanceId) {
    Json inst = store_.GetInstance(instanceId);
    if (inst.is_null()) throw AppError("INSTANCE_NOT_FOUND", "实例不存在或已被删除");
    const std::string base = inst.value("versionId", "");
    const std::string loaderType = inst["loader"].value("type", "vanilla");
    std::string loaderVid = inst.value("loaderVersionId", "");
    const std::string finalId = loaderVid.empty() ? base : loaderVid;
    const auto shared = store_.SharedDir();
    Json items = Json::array();
    Json brokenFiles = Json::array();
    auto addItem = [&](const std::string& id, const std::string& label, const std::string& status,
                       const std::string& detail, bool repairable = true) {
        items.push_back(Json{{"id", id}, {"label", label}, {"status", status}, {"detail", detail}, {"repairable", repairable}});
    };
    Json result{{"instanceId", instanceId},
                {"versionId", base},
                {"loaderVersionId", loaderVid},
                {"resolvedVersionId", finalId},
                {"items", items},
                {"brokenFiles", brokenFiles}};

    Json baseMeta;
    try {
        baseMeta = RawVersion(base, false);
    } catch (const std::exception& e) {
        addItem("profile", "版本清单与元数据", "missing", std::string("无法读取原版版本配置：") + e.what(), true);
        result["items"] = items;
        result["javaMajor"] = 0;
        return result;
    }
    int javaMajor = baseMeta.contains("javaVersion") ? baseMeta["javaVersion"].value("majorVersion", 8) : 8;

    // Client JAR.
    if (baseMeta.contains("downloads") && baseMeta["downloads"].is_object() && baseMeta["downloads"].contains("client") &&
        baseMeta["downloads"]["client"].is_object() && !baseMeta["downloads"]["client"].value("url", "").empty()) {
        const auto& client = baseMeta["downloads"]["client"];
        auto dest = shared / L"versions" / Wide(base) / (Wide(base) + L".jar");
        std::string sha1 = client.value("sha1", "");
        bool ok = FileExists(dest) && (sha1.empty() || IEquals(Sha1File(dest), sha1));
        if (!ok) {
            brokenFiles.push_back(Json{{"path", PathUtf8(dest)}, {"label", "Minecraft 客户端 client.jar"},
                                       {"category", "client"}, {"relPath", ""}, {"kind", "client"}, {"versionId", base}});
            addItem("client", "Minecraft 客户端", "missing", "客户端核心 JAR 缺失或已损坏", true);
        } else {
            addItem("client", "Minecraft 客户端", "ok", "client.jar 完整");
        }
    } else {
        addItem("client", "Minecraft 客户端", "ok", "该版本沿用父版本客户端，无需独立 JAR");
    }

    // Resolve the chain and check libraries.
    Json chain;
    bool chainOk = true;
    if (finalId != base) {
        try {
            chain = ResolveChain(finalId);
        } catch (const std::exception& e) {
            chainOk = false;
            chain = baseMeta;
            auto metaPath = VersionJsonPath(finalId);
            brokenFiles.push_back(Json{{"path", PathUtf8(metaPath)}, {"label", "加载器版本配置"},
                                       {"category", "loader-profile"}, {"relPath", ""}, {"kind", "meta"},
                                       {"versionId", finalId}});
            addItem("loader-profile", "加载器版本配置", "missing",
                    std::string("加载器元数据缺失，需要重新安装组件：") + e.what(), true);
        }
    } else {
        chain = baseMeta;
    }
    auto libs = ResolveLibraries(chain);
    int missingLibs = 0, optifineTotal = 0, optifineMissing = 0, forgeTotal = 0, forgeMissing = 0;
    for (const auto& lib : libs) {
        bool isOptifine = ToLower(lib.name).find("optifine") != std::string::npos ||
                          ToLower(lib.relPath).find("optifine") != std::string::npos;
        bool isForge = ToLower(lib.name).find("minecraftforge") != std::string::npos ||
                       ToLower(lib.name).find("neoforged") != std::string::npos ||
                       ToLower(lib.relPath).find("minecraftforge") != std::string::npos ||
                       ToLower(lib.relPath).find("neoforged") != std::string::npos;
        if (isOptifine) ++optifineTotal;
        if (isForge) ++forgeTotal;
        auto dest = shared / U8Path(lib.relPath);
        bool ok = FileExists(dest);
        if (ok && lib.size > 0 && FileSize(dest) != lib.size) ok = false;
        if (ok && !lib.sha1.empty() && FileSize(dest) <= 32ull * 1024 * 1024)
            ok = IEquals(Sha1File(dest), lib.sha1);
        if (!ok) {
            ++missingLibs;
            if (isOptifine) ++optifineMissing;
            if (isForge) ++forgeMissing;
            std::string category = isOptifine ? "optifine" : isForge ? "forge" : "libraries";
            std::string kind = isOptifine ? "optifine" : isForge ? "forge" : "library";
            brokenFiles.push_back(Json{{"path", PathUtf8(dest)}, {"label", BasenameUtf8(dest)}, {"category", category},
                                       {"relPath", lib.relPath}, {"kind", kind}, {"name", lib.name},
                                       {"versionId", finalId}});
        }
    }
    if (missingLibs == 0)
        addItem("libraries", "核心运行库", "ok", "已校验 " + std::to_string(libs.size()) + " 个库文件，全部完整");
    else
        addItem("libraries", "核心运行库", "missing", "缺失或损坏 " + std::to_string(missingLibs) + " 个库文件", true);
    if (optifineTotal > 0) {
        if (optifineMissing > 0)
            addItem("optifine", "OptiFine 关键文件", "missing",
                    "检测到 OptiFine，但缺失 " + std::to_string(optifineMissing) + " 个关键文件，可自动重新下载", true);
        else
            addItem("optifine", "OptiFine 关键文件", "ok", "OptiFine 运行库完整");
    }
    if (forgeTotal > 0) {
        std::string title = loaderType == "neoforge" ? "NeoForge" : "Forge";
        if (forgeMissing > 0)
            addItem("forge", title + " 关键文件", "missing",
                    title + " 有 " + std::to_string(forgeMissing) + " 个关键文件缺失，可自动重新下载", true);
        else
            addItem("forge", title + " 关键文件", "ok", title + " 运行库完整");
    }

    // Assets. BuildVersionItems may fetch the asset index if it is missing.
    std::vector<std::string> warnings;
    auto baseItems = BuildVersionItems(base, baseMeta, true, &warnings);
    int assetTotal = 0, assetMissing = 0;
    for (const auto& item : baseItems) {
        if (!StartsWith(item.label, "asset ")) continue;
        ++assetTotal;
        bool ok = FileExists(item.dest);
        if (ok && item.size > 0 && FileSize(item.dest) != item.size) ok = false;
        if (!ok) {
            ++assetMissing;
            brokenFiles.push_back(Json{{"path", PathUtf8(item.dest)}, {"label", item.label}, {"category", "assets"},
                                       {"relPath", ""}, {"kind", "asset"}});
        }
    }
    if (assetTotal == 0) {
        bool hasIndex = baseMeta.contains("assetIndex") && baseMeta["assetIndex"].is_object();
        if (hasIndex && !warnings.empty())
            addItem("assets", "游戏资源文件", "missing", "资源索引缺失，无法校验资源文件：" + warnings.front(), true);
        else
            addItem("assets", "游戏资源文件", "ok", "该版本没有可校验的资源索引");
    } else if (assetMissing == 0) {
        addItem("assets", "游戏资源文件", "ok", "已校验 " + std::to_string(assetTotal) + " 个资源对象，全部完整");
    } else {
        addItem("assets", "游戏资源文件", "missing",
                "缺失 " + std::to_string(assetMissing) + " / " + std::to_string(assetTotal) + " 个资源对象", true);
    }

    // Native libraries.
    bool hasNativeJars = false;
    for (const auto& lib : libs)
        if (lib.native) hasNativeJars = true;
    std::string nativesKey = (loaderType == "labymod" && !loaderVid.empty()) ? loaderVid : base;
    auto nativesDir = shared / L"natives" / Wide(nativesKey);
    if (hasNativeJars) {
        bool hasFiles = false;
        std::error_code ec;
        if (fs::exists(nativesDir, ec)) {
            for (auto& entry : fs::directory_iterator(nativesDir, ec)) {
                if (entry.is_regular_file(ec)) {
                    hasFiles = true;
                    break;
                }
            }
        }
        if (hasFiles) {
            addItem("natives", "本地运行库 (Natives)", "ok", "Natives 已就绪");
        } else {
            addItem("natives", "本地运行库 (Natives)", "missing", "Natives 目录为空，需要重新解压本地库", true);
            brokenFiles.push_back(Json{{"path", PathUtf8(nativesDir)}, {"label", "Natives 目录"},
                                       {"category", "natives"}, {"relPath", ""}, {"kind", "natives"}});
        }
    } else {
        addItem("natives", "本地运行库 (Natives)", "ok", "该版本不需要额外 Natives");
    }

    // Standard directories.
    std::string missingDirs;
    for (const auto* sub : {"mods", "config", "resourcepacks", "shaderpacks", "saves", "logs"}) {
        if (!fs::exists(store_.GameDir(instanceId) / Wide(sub))) {
            if (!missingDirs.empty()) missingDirs += "、";
            missingDirs += sub;
        }
    }
    if (missingDirs.empty())
        addItem("directories", "实例目录结构", "ok", "标准目录完整");
    else
        addItem("directories", "实例目录结构", "warn", "缺少目录：" + missingDirs + "（修复时会自动重建）", true);

    result["items"] = items;
    result["brokenFiles"] = brokenFiles;
    result["javaMajor"] = javaMajor;
    return result;
}

void Versions::RepairTask(TaskContext& ctx, const std::string& instanceId, const std::vector<std::string>& itemIds) {
    Json inst = store_.GetInstance(instanceId);
    if (inst.is_null()) throw AppError("INSTANCE_NOT_FOUND", "实例不存在或已被删除");
    const std::string base = inst.value("versionId", "");
    std::string loaderVid = inst.value("loaderVersionId", "");
    const std::string finalId = loaderVid.empty() ? base : loaderVid;
    const std::string loaderType = inst["loader"].value("type", "vanilla");
    (void)itemIds; // A repair pass always verifies all critical files; it is idempotent and safe.
    ctx.SetDetail("检查关键文件完整性");

    auto collectBroken = [&](const std::string& vid, bool includeAssets, std::vector<DownloadItem>& broken) -> Json {
        Json meta = RawVersion(vid, false);
        std::vector<std::string> warnings;
        auto items = BuildVersionItems(vid, meta, includeAssets, &warnings);
        for (auto& item : items) {
            if (FileNeedsRepair(item)) broken.push_back(item);
        }
        for (const auto& w : warnings) ctx.Log("修复提示：" + w);
        return meta;
    };

    std::vector<DownloadItem> broken;
    Json baseMeta = collectBroken(base, true, broken);
    Json loaderMeta;
    bool hasLoaderMeta = false;
    if (finalId != base) {
        try {
            loaderMeta = collectBroken(finalId, false, broken);
            hasLoaderMeta = true;
        } catch (const std::exception& e) {
            ctx.Log(std::string("无法读取加载器元数据：") + e.what());
        }
    }
    // Deduplicate by destination.
    std::vector<DownloadItem> uniqueBroken;
    std::unordered_set<std::string> seen;
    for (auto& item : broken) {
        auto key = ToLower(PathUtf8(item.dest));
        if (seen.insert(key).second) uniqueBroken.push_back(std::move(item));
    }
    if (!uniqueBroken.empty()) {
        ctx.SetDetail("下载缺失的关键文件");
        DownloadPool(ctx, std::move(uniqueBroken), "修复关键文件");
    } else {
        ctx.Log("所有可自动修复的下载项均已完整，无需重新下载");
    }
    std::string nativesKey = (loaderType == "labymod" && !loaderVid.empty()) ? loaderVid : base;
    auto nativesDir = store_.SharedDir() / L"natives" / Wide(nativesKey);
    EnsureDir(nativesDir);
    try {
        ExtractNativesFromMeta(baseMeta, nativesDir);
    } catch (const std::exception& e) {
        ctx.Log(std::string("解压基础 Natives 时出错：") + e.what());
    }
    if (hasLoaderMeta) {
        try {
            ExtractNativesFromMeta(loaderMeta, nativesDir);
        } catch (...) {}
    }
    for (const auto* sub : {"mods", "config", "resourcepacks", "shaderpacks", "saves", "logs"})
        EnsureDir(store_.GameDir(instanceId) / Wide(sub));

    ctx.SetDetail("复查修复结果");
    Json check = CheckFiles(instanceId);
    if (!check.value("brokenFiles", Json::array()).empty()) {
        std::string sample;
        int n = 0;
        for (const auto& f : check["brokenFiles"]) {
            if (n++ >= 5) break;
            if (!sample.empty()) sample += "；";
            sample += f.value("label", f.value("path", "?"));
        }
        Json details{{"instanceId", instanceId}, {"remaining", check["brokenFiles"]}};
        throw AppError("REPAIR_INCOMPLETE", "部分关键文件仍然缺失或无法下载：" + sample + "。请检查网络或重新安装对应组件。", details);
    }
    ctx.Log("关键文件复查通过");
    Json summary{{"instanceId", instanceId}, {"repairedFiles", check["items"].size()}};
    ctx.SetResult(summary);
}

} // namespace hbc
