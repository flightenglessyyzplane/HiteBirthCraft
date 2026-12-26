#include "modpacks.hpp"
#include "archive.hpp"
#include "crypto.hpp"
#include "http.hpp"

#include <algorithm>
#include <set>
#include <unordered_set>

namespace hbc {

namespace {

const char* kPackUa = "HiteBirthCraft/1.4.0 (Windows launcher; modpack export)";

Json ParseJsonOrThrow(const std::string& text, const std::string& what) {
    try {
        return Json::parse(text);
    } catch (...) {
        throw AppError("INVALID_PACK", what + " 不是有效的 JSON");
    }
}

std::string ReadEntryOrThrow(const ZipReader& reader, const std::string& name, const std::string& what) {
    auto text = reader.ReadText(name, 16 * 1024 * 1024);
    if (!text) throw AppError("INVALID_PACK", "整合包缺少 " + what + "（" + name + "）");
    return *text;
}

bool IsExcludedExportTop(const std::string& first) {
    static const std::set<std::string> excluded = {"logs", "crash-reports", "saves", "screenshots", "replay_recordings",
                                                    "local", ".cache", "debug", "patched"};
    return excluded.count(ToLower(first)) > 0;
}

Json FetchModrinthPrimaryFile(const std::string& versionId) {
    auto res = HttpGet("https://api.modrinth.com/v2/version/" + UrlEncode(versionId),
                       {{"User-Agent", kPackUa}, {"Accept", "application/json"}}, 20000);
    if (!res.ok()) return Json();
    try {
        Json v = Json::parse(res.body);
        if (!v.contains("files") || !v["files"].is_array() || v["files"].empty()) return Json();
        const Json* chosen = nullptr;
        for (const auto& f : v["files"])
            if (f.value("primary", false)) {
                chosen = &f;
                break;
            }
        if (!chosen) chosen = &v["files"][0];
        return Json{{"url", chosen->value("url", "")}, {"size", chosen->value("size", (int64_t)0)},
                    {"hashes", chosen->value("hashes", Json::object())}};
    } catch (...) {
        return Json();
    }
}

} // namespace

Modpacks::Modpacks(std::shared_ptr<Store> store, std::shared_ptr<Versions> versions, std::shared_ptr<Mods> mods,
                   std::shared_ptr<Resources> resources, EventEmitter emitter)
    : store_(std::move(store)), versions_(std::move(versions)), mods_(std::move(mods)),
      resources_(std::move(resources)), emitter_(std::move(emitter)) {}

void Modpacks::SetEmitter(EventEmitter emitter) {
    std::lock_guard<std::mutex> lock(emitMutex_);
    emitter_ = std::move(emitter);
}

void Modpacks::Emit(const std::string& event, const Json& data) {
    EventEmitter emitter;
    {
        std::lock_guard<std::mutex> lock(emitMutex_);
        emitter = emitter_;
    }
    if (emitter) emitter(event, data);
}

std::string Modpacks::LoaderKeyForMrpack(const std::string& loaderType) {
    if (loaderType == "fabric") return "fabric-loader";
    if (loaderType == "forge") return "forge";
    if (loaderType == "neoforge") return "neoforge";
    if (loaderType == "quilt") return "quilt-loader";
    return "";
}

std::string Modpacks::LoaderUidForMultiMc(const std::string& loaderType) {
    if (loaderType == "fabric") return "net.fabricmc.fabric-loader";
    if (loaderType == "forge") return "net.minecraftforge";
    if (loaderType == "neoforge") return "net.neoforged";
    if (loaderType == "quilt") return "org.quiltmc.quilt-loader";
    if (loaderType == "cleanroom") return "com.cleanroommc";
    return "";
}

std::string Modpacks::DetectFormat(const fs::path& archive) const {
    ZipReader reader;
    if (!reader.OpenFile(archive)) return "unknown";
    if (reader.HasEntry("modrinth.index.json")) return "mrpack";
    if (reader.HasEntry("manifest.json")) {
        auto text = reader.ReadText("manifest.json");
        if (text) {
            try {
                auto m = Json::parse(*text);
                if (m.value("manifestType", "") == "minecraftModpack" || m.contains("minecraft")) return "curseforge";
            } catch (...) {}
        }
    }
    for (const auto& entry : reader.List()) {
        if (entry.isDir) continue;
        auto lower = ToLower(entry.name);
        if (lower == "mmc-pack.json" || EndsWith(lower, "/mmc-pack.json")) return "multimc";
    }
    return "generic";
}

std::string Modpacks::UniqueName(const std::string& base) {
    std::set<std::string> names;
    for (const auto& inst : store_->ListInstances()) names.insert(ToLower(inst.value("name", "")));
    std::string raw = Trim(base);
    if (raw.empty()) raw = "导入的实例";
    std::string candidate = raw;
    int n = 2;
    while (names.count(ToLower(candidate))) candidate = raw + " (" + std::to_string(n++) + ")";
    return candidate;
}

std::vector<std::string> Modpacks::PayloadFiles(const fs::path& gameDir, bool excludeMods) const {
    std::vector<std::string> files;
    std::error_code ec;
    for (auto it = fs::recursive_directory_iterator(gameDir, fs::directory_options::skip_permission_denied, ec);
         !ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
        if (!it->is_regular_file(ec)) continue;
        auto relPath = fs::relative(it->path(), gameDir, ec);
        if (ec || relPath.empty()) continue;
        auto rel = PathUtf8(relPath);
        std::replace(rel.begin(), rel.end(), '\\', '/');
        auto parts = Split(rel, '/', true);
        if (parts.empty()) continue;
        if (IsExcludedExportTop(parts[0])) continue;
        if (excludeMods && parts[0] == "mods") continue;
        auto fileName = ToLower(PathUtf8(it->path().filename()));
        if (StartsWith(fileName, ".hbc-") || EndsWith(fileName, ".part") || fileName == "hbc-java-args.txt") continue;
        files.push_back(rel);
    }
    std::sort(files.begin(), files.end());
    return files;
}

int Modpacks::ExtractPrefixFromZip(ZipReader& reader, const std::string& prefix, const fs::path& destDir) {
    int count = 0;
    std::string cleanPrefix = prefix;
    while (!cleanPrefix.empty() && cleanPrefix.back() == '/') cleanPrefix.pop_back();
    cleanPrefix += "/";
    for (const auto& entry : reader.List()) {
        if (entry.isDir) continue;
        if (!StartsWith(entry.name, cleanPrefix)) continue;
        std::string rel = entry.name.substr(cleanPrefix.size());
        if (rel.empty() || !IsSafeArchivePath(rel)) continue;
        auto data = reader.ReadIndex(entry.index, 512ull * 1024 * 1024);
        if (!data) continue;
        if (WriteBytesAtomic(destDir / U8Path(rel), data->data(), data->size())) ++count;
    }
    return count;
}

fs::path Modpacks::WriteTempJar(const std::string& name, const std::vector<uint8_t>& bytes) {
    auto dir = store_->UploadsDir();
    EnsureDir(dir);
    auto path = dir / (L"import-" + Wide(NewId(5)) + L"-" + Wide(SanitizeFilename(Mods::StripOrderPrefix(name))));
    WriteBytesAtomic(path, bytes.data(), bytes.size());
    return path;
}

void Modpacks::ImportTask(TaskContext& ctx, const fs::path& archive, const std::string& originalName,
                          const std::string& instanceIdHint) {
    if (!FileExists(archive)) throw AppError("FILE_NOT_FOUND", "找不到上传的整合包文件");
    ZipReader reader;
    std::string zipError;
    if (!reader.OpenFile(archive, &zipError)) throw AppError("INVALID_PACK", "无法读取压缩包：" + zipError);
    std::string format = DetectFormat(archive);
    ctx.Log("识别到导入格式：" + format + " · " + originalName);
    if (format == "mrpack") ImportMrpack(ctx, reader, originalName);
    else if (format == "curseforge") ImportCurseForge(ctx, reader, originalName);
    else if (format == "multimc") ImportMultiMc(ctx, reader, originalName);
    else ImportGeneric(ctx, reader, originalName, instanceIdHint);
}

void Modpacks::ImportMrpack(TaskContext& ctx, ZipReader& reader, const std::string& originalName) {
    auto index = ParseJsonOrThrow(ReadEntryOrThrow(reader, "modrinth.index.json", "Modrinth 索引"), "modrinth.index.json");
    auto deps = index.value("dependencies", Json::object());
    std::string mcVersion = deps.value("minecraft", "");
    if (mcVersion.empty()) throw AppError("INVALID_PACK", "mrpack 缺少 dependencies.minecraft");
    std::string loaderType = "vanilla", loaderVersion;
    for (const auto& [key, type] : std::vector<std::pair<std::string, std::string>>{
             {"fabric-loader", "fabric"}, {"neoforge", "neoforge"}, {"forge", "forge"}, {"quilt-loader", "quilt"}}) {
        if (deps.contains(key) && deps[key].is_string()) {
            loaderType = type;
            loaderVersion = deps[key].get<std::string>();
            break;
        }
    }
    std::string name = UniqueName(index.value("name", "Modrinth 整合包"));
    Json inst = store_->CreateInstance(name, mcVersion, "release", Json{{"type", loaderType}, {"version", loaderVersion}},
                                       "📦", "整合包", false);
    const std::string id = inst.value("id", "");
    try {
        ctx.SetDetail("创建实例并解压配置：" + name);
        int overrideCount = ExtractPrefixFromZip(reader, "overrides", store_->GameDir(id));
        int clientCount = ExtractPrefixFromZip(reader, "client-overrides", store_->GameDir(id));
        ctx.Log("已解压 overrides（" + std::to_string(overrideCount) + " 个文件）和 client-overrides（" + std::to_string(clientCount) + " 个文件）");
        std::vector<DownloadItem> downloads;
        for (const auto& f : index.value("files", Json::array())) {
            if (!f.is_object()) continue;
            Json env = f.value("env", Json::object());
            if (env.value("client", "required") == "unsupported") continue;
            std::string path = ReplaceAll(f.value("path", ""), "\\", "/");
            if (!IsSafeArchivePath(path) || path.find("..") != std::string::npos) {
                ctx.Log("跳过不安全的文件路径：" + path);
                continue;
            }
            std::vector<std::string> urls;
            for (const auto& u : f.value("downloads", Json::array()))
                if (u.is_string()) urls.push_back(u.get<std::string>());
            if (urls.empty()) continue;
            DownloadItem item;
            item.urls = urls;
            item.dest = store_->GameDir(id) / U8Path(path);
            item.sha1 = f.value("hashes", Json::object()).value("sha1", "");
            item.size = (uint64_t)f.value("fileSize", (int64_t)0);
            item.label = path;
            downloads.push_back(std::move(item));
        }
        versions_->DownloadPool(ctx, std::move(downloads), "下载整合包模组与资源");
        ctx.SetDetail("安装 Minecraft " + mcVersion + (loaderType == "vanilla" ? "" : " + " + loaderType + " " + loaderVersion));
        versions_->InstallInstanceTask(ctx, id);
        Emit("instances.changed", Json{{"instances", store_->ListInstances()}});
        ctx.SetResult({{"instanceId", id}, {"name", name}, {"format", "mrpack"}, {"imported", true}});
    } catch (...) {
        try {
            store_->DeleteInstance(id, true);
        } catch (...) {}
        throw;
    }
}

void Modpacks::ImportCurseForge(TaskContext& ctx, ZipReader& reader, const std::string& originalName) {
    auto manifest = ParseJsonOrThrow(ReadEntryOrThrow(reader, "manifest.json", "CurseForge 清单"), "manifest.json");
    if (!manifest.contains("minecraft") || !manifest["minecraft"].is_object())
        throw AppError("INVALID_PACK", "CurseForge 清单缺少 minecraft 配置");
    const auto& mcInfo = manifest["minecraft"];
    std::string mcVersion = mcInfo.value("version", "");
    if (mcVersion.empty()) throw AppError("INVALID_PACK", "CurseForge 清单缺少游戏版本");
    std::string loaderType = "vanilla", loaderVersion;
    Json loaders = mcInfo.value("modLoaders", Json::array());
    const Json* chosenLoader = nullptr;
    for (const auto& l : loaders)
        if (l.is_object() && l.value("primary", false)) {
            chosenLoader = &l;
            break;
        }
    if (!chosenLoader && !loaders.empty() && loaders[0].is_object()) chosenLoader = &loaders[0];
    if (chosenLoader) {
        std::string lid = chosenLoader->value("id", "");
        auto dash = lid.find('-');
        if (dash == std::string::npos) throw AppError("INVALID_PACK", "无法识别的 CurseForge 加载器 ID：" + lid);
        std::string prefix = ToLower(lid.substr(0, dash));
        loaderVersion = lid.substr(dash + 1);
        if (prefix == "forge") loaderType = "forge";
        else if (prefix == "neoforge") loaderType = "neoforge";
        else if (prefix == "fabric") loaderType = "fabric";
        else if (prefix == "quilt") loaderType = "quilt";
        else throw AppError("UNSUPPORTED_LOADER", "CurseForge 整合包使用了暂不支持的加载器：" + prefix);
    }
    std::string name = UniqueName(manifest.value("name", "CurseForge 整合包"));
    Json inst = store_->CreateInstance(name, mcVersion, "release", Json{{"type", loaderType}, {"version", loaderVersion}},
                                       "📦", "整合包", false);
    const std::string id = inst.value("id", "");
    try {
        ctx.SetDetail("创建实例并解压 overrides：" + name);
        std::string overrides = manifest.value("overrides", "overrides");
        int overrideCount = 0;
        if (!overrides.empty()) overrideCount += ExtractPrefixFromZip(reader, overrides, store_->GameDir(id));
        int clientCount = ExtractPrefixFromZip(reader, "client-overrides", store_->GameDir(id));
        ctx.Log("已解压 overrides（" + std::to_string(overrideCount + clientCount) + " 个文件）");
        std::vector<DownloadItem> downloads;
        Json sources = Json::object();
        for (const auto& f : manifest.value("files", Json::array())) {
            if (!f.is_object()) continue;
            if (f.contains("required") && f["required"].is_boolean() && !f["required"].get<bool>()) continue;
            std::string projectId = f.contains("projectID") ? std::to_string(f["projectID"].get<int64_t>()) : "";
            std::string fileId = f.contains("fileID") ? std::to_string(f["fileID"].get<int64_t>()) : "";
            if (projectId.empty() || fileId.empty()) continue;
            ctx.SetDetail("解析 CurseForge 文件 " + projectId + "/" + fileId);
            Json item = resources_->ResolveFile("curseforge", projectId, fileId, "mod", id);
            std::string rel = ReplaceAll(item.value("relativePath", ""), "\\", "/");
            if (!StartsWith(rel, "mods/") || !IsSafeArchivePath(rel)) continue;
            DownloadItem di;
            di.urls = {item.value("downloadUrl", "")};
            if (item.contains("fallbackUrl") && item["fallbackUrl"].is_string()) {
                auto fallback = item["fallbackUrl"].get<std::string>();
                if (std::find(di.urls.begin(), di.urls.end(), fallback) == di.urls.end()) di.urls.push_back(fallback);
            }
            di.dest = store_->GameDir(id) / U8Path(rel);
            di.sha1 = item.value("hashes", Json::object()).value("sha1", "");
            di.size = (uint64_t)item.value("fileSize", (int64_t)0);
            di.label = item.value("title", rel);
            downloads.push_back(std::move(di));
            sources[rel] = Json{{"source", "curseforge"}, {"projectId", projectId}, {"versionId", fileId},
                                {"title", item.value("title", "")}};
        }
        versions_->DownloadPool(ctx, std::move(downloads), "下载 CurseForge 整合包模组");
        auto current = store_->GetInstance(id);
        if (!current.is_null() && !sources.empty()) {
            if (!current.contains("modSources") || !current["modSources"].is_object()) current["modSources"] = Json::object();
            for (auto it = sources.begin(); it != sources.end(); ++it) current["modSources"][it.key()] = it.value();
            store_->SaveInstance(current);
        }
        ctx.SetDetail("安装 Minecraft " + mcVersion + (loaderType == "vanilla" ? "" : " + " + loaderType + " " + loaderVersion));
        versions_->InstallInstanceTask(ctx, id);
        Emit("instances.changed", Json{{"instances", store_->ListInstances()}});
        ctx.SetResult({{"instanceId", id}, {"name", name}, {"format", "curseforge"}, {"imported", true}});
    } catch (...) {
        try {
            store_->DeleteInstance(id, true);
        } catch (...) {}
        throw;
    }
}

void Modpacks::ImportMultiMc(TaskContext& ctx, ZipReader& reader, const std::string& originalName) {
    std::string mmcPath;
    for (const auto& entry : reader.List()) {
        auto lower = ToLower(entry.name);
        if (lower == "mmc-pack.json" || EndsWith(lower, "/mmc-pack.json")) {
            mmcPath = entry.name;
            break;
        }
    }
    if (mmcPath.empty()) throw AppError("INVALID_PACK", "MultiMC 整合包缺少 mmc-pack.json");
    std::string prefix = mmcPath.substr(0, mmcPath.size() - std::string("mmc-pack.json").size());
    while (!prefix.empty() && prefix.back() == '/') prefix.pop_back();
    std::string prefixSlash = prefix.empty() ? "" : prefix + "/";
    auto pack = ParseJsonOrThrow(ReadEntryOrThrow(reader, mmcPath, "MultiMC 组件清单"), "mmc-pack.json");
    std::string mcVersion;
    std::string loaderType = "vanilla", loaderVersion;
    for (const auto& c : pack.value("components", Json::array())) {
        if (!c.is_object()) continue;
        std::string uid = ToLower(c.value("uid", ""));
        std::string version = c.value("version", "");
        if (uid == "net.minecraft") mcVersion = version;
        else if (uid == "net.fabricmc.fabric-loader") loaderType = "fabric", loaderVersion = version;
        else if (uid == "net.minecraftforge") loaderType = "forge", loaderVersion = version;
        else if (uid == "net.neoforged" || uid == "net.neoforged.neoforge") loaderType = "neoforge", loaderVersion = version;
        else if (uid == "org.quiltmc.quilt-loader") loaderType = "quilt", loaderVersion = version;
        else if (uid.find("cleanroom") != std::string::npos) loaderType = "cleanroom", loaderVersion = version;
    }
    if (mcVersion.empty()) throw AppError("INVALID_PACK", "MultiMC 整合包中没有 net.minecraft 组件");
    if (loaderVersion.rfind(mcVersion + "-", 0) == 0) loaderVersion = loaderVersion.substr(mcVersion.size() + 1);
    std::string name;
    auto cfgText = reader.ReadText(prefixSlash + "instance.cfg", 2 * 1024 * 1024);
    if (cfgText) {
        for (const auto& line : Split(*cfgText, '\n', false)) {
            auto t = Trim(line);
            if (StartsWith(ToLower(t), "name=")) {
                name = Trim(t.substr(5));
                break;
            }
        }
    }
    if (name.empty()) {
        name = PathUtf8(U8Path(originalName).stem());
        if (EndsWith(ToLower(name), ".tar")) name = name.substr(0, name.size() - 4);
    }
    name = UniqueName(name);
    Json inst = store_->CreateInstance(name, mcVersion, "release", Json{{"type", loaderType}, {"version", loaderVersion}},
                                       "🧩", "整合包", false);
    const std::string id = inst.value("id", "");
    try {
        ctx.SetDetail("解压 MultiMC 实例：" + name);
        int count = ExtractPrefixFromZip(reader, prefixSlash + ".minecraft", store_->GameDir(id));
        if (count == 0) count = ExtractPrefixFromZip(reader, prefixSlash + "minecraft", store_->GameDir(id));
        if (count == 0) {
            // Some exports place the game directory directly in the archive.
            for (const auto& entry : reader.List()) {
                if (entry.isDir || !StartsWith(entry.name, prefixSlash)) continue;
                std::string rel = entry.name.substr(prefixSlash.size());
                if (rel.empty() || rel == "instance.cfg" || rel == "mmc-pack.json" || !IsSafeArchivePath(rel)) continue;
                auto data = reader.ReadIndex(entry.index, 512ull * 1024 * 1024);
                if (data && WriteBytesAtomic(store_->GameDir(id) / U8Path(rel), data->data(), data->size())) ++count;
            }
        }
        ctx.Log("已解压实例文件：" + std::to_string(count) + " 个");
        ctx.SetDetail("安装 Minecraft " + mcVersion + (loaderType == "vanilla" ? "" : " + " + loaderType + " " + loaderVersion));
        versions_->InstallInstanceTask(ctx, id);
        Emit("instances.changed", Json{{"instances", store_->ListInstances()}});
        ctx.SetResult({{"instanceId", id}, {"name", name}, {"format", "multimc"}, {"imported", true}});
    } catch (...) {
        try {
            store_->DeleteInstance(id, true);
        } catch (...) {}
        throw;
    }
}

void Modpacks::ImportGeneric(TaskContext& ctx, ZipReader& reader, const std::string& originalName,
                             const std::string& instanceIdHint) {
    std::string instanceId = instanceIdHint;
    if (instanceId.empty()) instanceId = store_->ActiveInstanceId();
    if (instanceId.empty()) {
        auto instances = store_->ListInstances();
        if (!instances.empty()) instanceId = instances.front().value("id", "");
    }
    if (instanceId.empty() || store_->GetInstance(instanceId).is_null())
        throw AppError("INSTANCE_REQUIRED", "这个压缩包不包含整合包清单。请先创建一个实例并选择它，再导入其中的 .jar 模组；或导入 .mrpack / CurseForge / MultiMC 整合包。");
    int imported = 0, total = 0;
    for (const auto& entry : reader.List())
        if (!entry.isDir && EndsWith(ToLower(entry.name), ".jar")) ++total;
    if (total == 0) throw AppError("INVALID_PACK", "压缩包中没有找到整合包清单，也没有找到可导入的模组 JAR");
    for (const auto& entry : reader.List()) {
        ctx.ThrowIfCancelled();
        if (entry.isDir || !EndsWith(ToLower(entry.name), ".jar")) continue;
        auto lower = ToLower(entry.name);
        if (StartsWith(lower, "meta-inf/")) continue;
        auto bytes = reader.ReadIndex(entry.index, 512ull * 1024 * 1024);
        if (!bytes) continue;
        auto temp = WriteTempJar(PathUtf8(U8Path(entry.name).filename()), *bytes);
        try {
            mods_->ImportJarFile(instanceId, temp, true);
            ++imported;
        } catch (...) {
            std::error_code ec;
            fs::remove(temp, ec);
            throw;
        }
        std::error_code ec;
        fs::remove(temp, ec);
        ctx.SetProgress((double)imported / std::max(1, total));
    }
    ctx.Log("已从压缩包导入 " + std::to_string(imported) + " 个模组 JAR");
    Emit("instances.changed", Json{{"instances", store_->ListInstances()}});
    ctx.SetResult({{"instanceId", instanceId}, {"format", "generic"}, {"imported", imported}});
}

Json Modpacks::Export(const std::string& instanceId, const std::string& rawFormat, const std::string& rawPath) {
    Json inst = store_->GetInstance(instanceId);
    if (inst.is_null()) throw AppError("INSTANCE_NOT_FOUND", "实例不存在或已被删除");
    auto format = ToLower(rawFormat);
    if (format != "mmc" && format != "mrpack" && format != "hbcpack")
        throw AppError("INVALID_PARAMS", "不支持的整合包导出格式：" + rawFormat);
    if (rawPath.empty()) throw AppError("INVALID_PARAMS", "请指定导出文件路径");
    fs::path target = U8Path(rawPath);
    EnsureDir(target.parent_path());
    const auto gameDir = store_->GameDir(instanceId);
    const std::string loaderType = inst["loader"].value("type", "vanilla");
    const std::string loaderVersion = inst["loader"].value("version", "");
    ZipWriter writer;
    std::string openError;
    if (!writer.Open(target, &openError)) throw AppError("EXPORT_FAILED", "无法创建整合包文件：" + openError);
    int fileCount = 0;
    uint64_t totalBytes = 0;
    auto addFile = [&](const std::string& archiveName, const fs::path& path) -> bool {
        if (!writer.AddFile(archiveName, path)) return false;
        ++fileCount;
        totalBytes += FileSize(path);
        return true;
    };
    if (format == "mmc") {
        std::string cfg = "[General]\nInstanceType=OneSix\nname=" + inst.value("name", "Instance") + "\n";
        writer.AddText("instance.cfg", cfg);
        Json components = Json::array({Json{{"uid", "net.minecraft"}, {"version", inst.value("versionId", "")}, {"important", true}}});
        std::string uid = LoaderUidForMultiMc(loaderType);
        if (!uid.empty() && !loaderVersion.empty())
            components.push_back(Json{{"uid", uid}, {"version", loaderVersion}, {"important", true}});
        writer.AddText("mmc-pack.json", Json{{"formatVersion", 1}, {"components", components}}.dump(2));
        for (const auto& rel : PayloadFiles(gameDir, false)) {
            if (!addFile(".minecraft/" + rel, gameDir / U8Path(rel))) {
                writer.Close();
                std::error_code ec;
                fs::remove(target, ec);
                throw AppError("EXPORT_FAILED", "无法把文件加入 MultiMC 整合包：" + rel);
            }
        }
        writer.AddText("modlist.html", "<ul><li>导出自 Hite Birth Craft Launcher · " + HtmlEscape(inst.value("name", "")) + "</li></ul>");
    } else if (format == "hbcpack") {
        std::set<std::string> overrideSet;
        for (const auto& rel : PayloadFiles(gameDir, false)) {
            overrideSet.insert(rel);
            if (!addFile(".minecraft/" + rel, gameDir / U8Path(rel))) {
                writer.Close();
                std::error_code ec;
                fs::remove(target, ec);
                throw AppError("EXPORT_FAILED", "无法把文件加入 HBC 整合包：" + rel);
            }
        }
        Json payload{{"format", "hbcpack"}, {"formatVersion", 1}, {"name", inst.value("name", "")},
                     {"versionId", inst.value("versionId", "")}, {"loader", inst["loader"]},
                     {"createdAt", NowIso()}, {"modSources", inst.value("modSources", Json::object())},
                     {"files", overrideSet.size()}};
        writer.AddText("hbcpack.json", payload.dump(2));
    } else {
        std::string depKey = LoaderKeyForMrpack(loaderType);
        if (loaderType != "vanilla" && depKey.empty()) {
            writer.Close();
            std::error_code cleanupEc;
            fs::remove(target, cleanupEc);
            throw AppError("MRPACK_UNSUPPORTED", "Modrinth .mrpack 格式不支持 " + loaderType + " 加载器，请改用 MultiMC 或 HBC 原生格式导出。");
        }
        Json indexFiles = Json::array();
        std::set<std::string> overrideFiles;
        // Mod files that come from Modrinth are referenced by URL and hash.
        auto modsDir = gameDir / L"mods";
        std::error_code ec;
        if (fs::exists(modsDir, ec)) {
            for (auto& entry : fs::directory_iterator(modsDir, ec)) {
                if (!entry.is_regular_file(ec)) continue;
                auto actualName = PathUtf8(entry.path().filename());
                auto lower = ToLower(actualName);
                if (lower.find(".jar") == std::string::npos) continue;
                std::string canonical = Mods::CanonicalName(actualName);
                bool enabled = !Mods::IsDisabledName(actualName);
                std::string rel = "mods/" + actualName;
                bool written = false;
                if (enabled && inst.contains("modSources") && inst["modSources"].is_object()) {
                    auto key = "mods/" + canonical;
                    if (inst["modSources"].contains(key)) {
                        const auto& source = inst["modSources"][key];
                        if (source.value("source", "") == "modrinth" && !source.value("versionId", "").empty()) {
                            Json info = FetchModrinthPrimaryFile(source.value("versionId", ""));
                            if (!info.is_null()) {
                                Json hashes{{"sha1", info.value("hashes", Json::object()).value("sha1", "")},
                                            {"sha512", info.value("hashes", Json::object()).value("sha512", "")}};
                                if (hashes["sha1"].get<std::string>().empty())
                                    hashes["sha1"] = Sha1File(entry.path());
                                indexFiles.push_back(Json{{"path", "mods/" + canonical}, {"hashes", hashes},
                                                          {"env", {{"client", "required"}, {"server", "required"}}},
                                                          {"downloads", Json::array({info.value("url", "")})},
                                                          {"fileSize", info.value("size", (int64_t)FileSize(entry.path()))}});
                                written = true;
                            }
                        }
                    }
                }
                if (!written) overrideFiles.insert(rel);
            }
        }
        for (const auto& rel : PayloadFiles(gameDir, true)) overrideFiles.insert(rel);
        for (const auto& rel : overrideFiles) {
            if (!addFile("overrides/" + rel, gameDir / U8Path(rel))) {
                writer.Close();
                fs::remove(target, ec);
                throw AppError("EXPORT_FAILED", "无法把文件加入 mrpack：" + rel);
            }
        }
        Json deps{{"minecraft", inst.value("versionId", "")}};
        if (!depKey.empty() && !loaderVersion.empty()) deps[depKey] = loaderVersion;
        Json index{{"formatVersion", 1}, {"game", "minecraft"}, {"versionId", "hbc-" + NewId(5)},
                   {"name", inst.value("name", "HBC Modpack")}, {"summary", "由 Hite Birth Craft Launcher 导出的 Modrinth 整合包"},
                   {"files", indexFiles}, {"dependencies", deps}};
        writer.AddText("modrinth.index.json", index.dump(2));
    }
    writer.Close();
    if (!FileExists(target)) throw AppError("EXPORT_FAILED", "整合包导出失败，未能写入目标文件");
    Json out{{"path", PathUtf8(target)}, {"cancelled", false}, {"format", format}, {"fileCount", fileCount},
             {"bytes", FileSize(target)}};
    return out;
}

} // namespace hbc
