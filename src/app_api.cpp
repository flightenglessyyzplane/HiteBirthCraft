#include "app.hpp"
#include "core/archive.hpp"
#include "core/crypto.hpp"
#include "core/http.hpp"
#include "core/java.hpp"
#include "core/java_manager.hpp"
#include "core/music_bridge.hpp"
#include "core/summary_translate.hpp"

#include <windows.h>
#include <commdlg.h>
#include <shellapi.h>
#include <shlobj.h>

#include <algorithm>
#include <fstream>

namespace hbc {

struct Upload {
    std::string id;
    std::string name;
    uint64_t size = 0;
    uint64_t received = 0;
    fs::path path;
    std::shared_ptr<std::ofstream> stream;
};

namespace {

const char* kAppVersion = "1.6.0";

std::string JsonString(const Json& obj, const char* key, const std::string& fallback = "") {
    if (!obj.is_object() || !obj.contains(key) || !obj[key].is_string()) return fallback;
    return obj[key].get<std::string>();
}

std::string NormalizeExt(const fs::path& path) { return ToLower(PathUtf8(path.extension())); }

bool IsAllowedImageExt(const std::string& ext) {
    return ext == ".png" || ext == ".jpg" || ext == ".jpeg" || ext == ".webp" || ext == ".gif" || ext == ".bmp" ||
           ext == ".svg";
}

bool IsAllowedAudioExt(const std::string& ext) {
    return ext == ".mp3" || ext == ".wav" || ext == ".ogg" || ext == ".flac" || ext == ".m4a" || ext == ".aac";
}

uint64_t DirectorySize(const fs::path& dir) {
    uint64_t total = 0;
    std::error_code ec;
    for (auto it = fs::recursive_directory_iterator(dir, fs::directory_options::skip_permission_denied, ec);
         !ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
        if (it->is_regular_file(ec)) total += it->file_size(ec);
    }
    return total;
}

std::string RegString(HKEY root, const wchar_t* subkey, const wchar_t* name) {
    wchar_t buffer[512]{};
    DWORD size = sizeof(buffer);
    if (RegGetValueW(root, subkey, name, RRF_RT_REG_SZ, nullptr, buffer, &size) == ERROR_SUCCESS) return Utf8(buffer);
    return "";
}

std::string ReadClipboardText(HWND hwnd) {
    for (int attempt = 0; attempt < 8; ++attempt) {
        if (OpenClipboard(hwnd)) {
            std::string result;
            HANDLE data = GetClipboardData(CF_UNICODETEXT);
            if (data) {
                auto* text = static_cast<const wchar_t*>(GlobalLock(data));
                if (text) {
                    result = Utf8(text);
                    GlobalUnlock(data);
                }
            }
            CloseClipboard();
            return result;
        }
        Sleep(25);
    }
    return "";
}

bool WriteClipboardText(HWND hwnd, const std::string& text) {
    std::wstring wide = Wide(text);
    for (int attempt = 0; attempt < 8; ++attempt) {
        if (OpenClipboard(hwnd)) {
            EmptyClipboard();
            size_t bytes = (wide.size() + 1) * sizeof(wchar_t);
            HGLOBAL mem = GlobalAlloc(GMEM_MOVEABLE, bytes);
            if (!mem) {
                CloseClipboard();
                return false;
            }
            void* dst = GlobalLock(mem);
            if (dst) {
                memcpy(dst, wide.c_str(), bytes);
                GlobalUnlock(mem);
                if (!SetClipboardData(CF_UNICODETEXT, mem)) {
                    GlobalFree(mem);
                    CloseClipboard();
                    return false;
                }
            } else {
                GlobalFree(mem);
                CloseClipboard();
                return false;
            }
            CloseClipboard();
            return true;
        }
        Sleep(25);
    }
    return false;
}

std::wstring BuildDialogFilter(const std::string& kind) {
    std::wstring f;
    auto add = [&](const wchar_t* label, const wchar_t* pattern) {
        f += label;
        f.push_back(L'\0');
        f += pattern;
        f.push_back(L'\0');
    };
    if (kind == "image") {
        add(L"图片文件 (*.png;*.jpg;*.jpeg;*.webp;*.gif;*.bmp;*.svg)", L"*.png;*.jpg;*.jpeg;*.webp;*.gif;*.bmp;*.svg");
    } else if (kind == "audio") {
        add(L"音频文件 (*.mp3;*.wav;*.ogg;*.flac;*.m4a;*.aac)", L"*.mp3;*.wav;*.ogg;*.flac;*.m4a;*.aac");
    } else if (kind == "java") {
        add(L"Java 可执行文件 (java.exe; javaw.exe)", L"java.exe;javaw.exe");
    } else if (kind == "frpc") {
        add(L"FRP 客户端 (frpc.exe)", L"frpc.exe");
    } else if (kind == "serverJar") {
        add(L"可执行服务端核心 (*.jar)", L"*.jar");
    } else if (kind == "archive") {
        add(L"整合包与压缩包 (*.zip;*.mrpack;*.hbcpack;*.jar)", L"*.zip;*.mrpack;*.hbcpack;*.jar");
    } else if (kind == "report") {
        add(L"Markdown 报告 (*.md)", L"*.md");
        add(L"JSON 文件 (*.json)", L"*.json");
    } else if (kind == "json") {
        add(L"JSON 文件 (*.json)", L"*.json");
    }
    add(L"所有文件 (*.*)", L"*.*");
    f.push_back(L'\0');
    return f;
}

} // namespace

Json App::OpenDialog(const std::string& kind, bool save, const std::string& defaultName) {
    std::vector<wchar_t> buffer(32768, L'\0');
    std::wstring defaultWide = Wide(defaultName);
    if (save && !defaultWide.empty()) {
        wcsncpy(buffer.data(), defaultWide.c_str(), buffer.size() - 1);
    }
    std::wstring filter = BuildDialogFilter(kind);
    std::wstring title = save ? L"选择保存位置" : L"选择文件";
    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = hwnd_;
    ofn.lpstrFilter = filter.data();
    ofn.nFilterIndex = 1;
    ofn.lpstrFile = buffer.data();
    ofn.nMaxFile = (DWORD)buffer.size();
    ofn.lpstrTitle = title.c_str();
    ofn.Flags = OFN_EXPLORER | OFN_NOCHANGEDIR | OFN_PATHMUSTEXIST | (save ? OFN_OVERWRITEPROMPT : OFN_FILEMUSTEXIST);
    const wchar_t* defExt = L"";
    if (kind == "image") defExt = L"png";
    else if (kind == "audio") defExt = L"mp3";
    else if (kind == "java" || kind == "frpc") defExt = L"exe";
    else if (kind == "serverJar") defExt = L"jar";
    else if (kind == "report") defExt = L"md";
    else if (kind == "json") defExt = L"json";
    ofn.lpstrDefExt = defExt;
    BOOL ok = save ? GetSaveFileNameW(&ofn) : GetOpenFileNameW(&ofn);
    if (!ok) return Json{{"cancelled", true}, {"path", nullptr}};
    return Json{{"cancelled", false}, {"path", PathUtf8(U8Path(Utf8(std::wstring(buffer.data()))))}};
}

Json App::BackgroundsList() {
    static const std::pair<const char*, const char*> presets[] = {
        {"aurora", "极光 · Aurora"}, {"sakura", "樱吹雪 · Sakura"}, {"ocean", "潮汐 · Ocean"},
        {"dusk", "暮色 · Dusk"}, {"forest", "森语 · Forest"}, {"galaxy", "星海 · Galaxy"}, {"dawn", "晨曦 · Dawn"},
        {"voxel-dawn", "方块晨光"}, {"voxel-falls", "飞瀑峡谷"}, {"voxel-pines", "松林远山"}, {"voxel-night", "方块星夜"},
    };
    Json list = Json::array();
    for (const auto& [id, name] : presets) {
        std::string url = std::string("assets/backgrounds/") + id + ".svg";
        list.push_back(Json{{"id", id}, {"name", name}, {"kind", "preset"}, {"url", url}, {"preview", url}});
    }
    std::error_code ec;
    if (fs::exists(store_->BackgroundsDir(), ec)) {
        for (auto& entry : fs::directory_iterator(store_->BackgroundsDir(), ec)) {
            if (!entry.is_regular_file(ec)) continue;
            auto filename = PathUtf8(entry.path().filename());
            if (!IsAllowedImageExt(NormalizeExt(entry.path()))) continue;
            list.push_back(Json{{"id", filename}, {"name", PathUtf8(entry.path().stem())}, {"kind", "custom"},
                                {"url", "https://data.hbc.local/backgrounds/" + UrlEncode(filename)}});
        }
    }
    return list;
}

Json App::MusicTracksList() {
    Json list = Json::array();
    list.push_back(Json{{"id", "builtin:daybreak"}, {"name", "Daybreak · 晨曦"}, {"url", "assets/audio/daybreak.wav"},
                        {"builtin", true}});
    std::error_code ec;
    if (fs::exists(store_->MusicDir(), ec)) {
        for (auto& entry : fs::directory_iterator(store_->MusicDir(), ec)) {
            if (!entry.is_regular_file(ec) || !IsAllowedAudioExt(NormalizeExt(entry.path()))) continue;
            auto filename = PathUtf8(entry.path().filename());
            list.push_back(Json{{"id", "custom:" + filename}, {"name", PathUtf8(entry.path().stem())}, {"builtin", false},
                                {"url", "https://data.hbc.local/music/" + UrlEncode(filename)}});
        }
    }
    return list;
}

Json App::ComponentsFor(const Json& instance) const {
    Json components = Json::array();
    const std::string base = instance.value("versionId", "");
    const std::string loaderType = instance["loader"].value("type", "vanilla");
    const std::string loaderVersion = instance["loader"].value("version", "");
    std::string loaderVid = instance.value("loaderVersionId", "");
    bool installing = instance.value("installing", false);
    bool baseExists = FileExists(store_->SharedDir() / L"versions" / Wide(base) / (Wide(base) + L".json"));
    components.push_back(Json{{"type", "vanilla"}, {"name", "Minecraft Java Edition"}, {"version", base},
                              {"versionId", base}, {"installedAt", instance.value("createdAt", "")},
                              {"canRemove", false}, {"removable", false},
                              {"status", baseExists ? "ready" : (installing ? "installing" : "broken")},
                              {"updateAvailable", nullptr}});
    if (loaderType != "vanilla" && loaderType != "") {
        std::string display = loaderType == "fabric" ? "Fabric" : loaderType == "forge" ? "Forge" :
                              loaderType == "neoforge" ? "NeoForge" : loaderType == "quilt" ? "Quilt" :
                              loaderType == "cleanroom" ? "Cleanroom" : loaderType == "labymod" ? "LabyMod 4" : loaderType;
        bool loaderExists = !loaderVid.empty() &&
                            FileExists(store_->SharedDir() / L"versions" / Wide(loaderVid) / (Wide(loaderVid) + L".json"));
        components.push_back(Json{{"type", loaderType}, {"name", display}, {"version", loaderVersion},
                                  {"versionId", loaderVid}, {"installedAt", instance.value("loaderInstalledAt", "")},
                                  {"canRemove", true}, {"removable", true},
                                  {"status", loaderExists ? "ready" : (installing ? "installing" : "broken")},
                                  {"updateAvailable", nullptr}});
    }
    return components;
}

Json App::EnrichInstance(Json instance) const {
    const std::string id = instance.value("id", "");
    instance["components"] = ComponentsFor(instance);
    int total = 0, enabled = 0;
    std::error_code ec;
    auto modsDir = store_->GameDir(id) / L"mods";
    if (fs::exists(modsDir, ec)) {
        for (auto& entry : fs::directory_iterator(modsDir, ec)) {
            if (!entry.is_regular_file(ec)) continue;
            auto lower = ToLower(PathUtf8(entry.path().filename()));
            if (EndsWith(lower, ".jar")) {
                ++total;
                ++enabled;
            } else if (EndsWith(lower, ".jar.disabled")) {
                ++total;
            }
        }
    }
    instance["modCount"] = total;
    instance["enabledModCount"] = enabled;
    instance["playing"] = launcher_ ? launcher_->IsRunning(id) : instance.value("playing", false);
    return instance;
}

Json App::EnrichInstances(std::vector<Json> instances) const {
    Json out = Json::array();
    for (auto& i : instances) out.push_back(EnrichInstance(i));
    return out;
}

Json App::BuildBootstrap() {
    Json settings = store_->Settings();
    Json instances = EnrichInstances(store_->ListInstances());
    Json accounts = Accounts::PublicAccounts(store_);
    std::string activeInstance = store_->ActiveInstanceId();
    std::string activeAccount = store_->ActiveAccountId();
    std::vector<std::string> javaHints;
    std::error_code javaEc;
    const fs::path managedJavaRoot = store_->Root() / L"java";
    if (fs::exists(managedJavaRoot, javaEc)) {
        for (auto it = fs::directory_iterator(managedJavaRoot, fs::directory_options::skip_permission_denied, javaEc);
             !javaEc && it != fs::directory_iterator(); it.increment(javaEc)) {
            if (!it->is_directory(javaEc)) continue;
            if (ToLower(PathUtf8(it->path().filename())) == "cache") continue;
            javaHints.push_back(PathUtf8(it->path()));
        }
    }
    std::vector<JavaInfo> detected = JavaDetector::Detect(javaHints);
    const std::string managedPrefix = ToLower(PathUtf8(managedJavaRoot));
    Json javas = Json::array();
    for (const auto& j : detected) {
        javas.push_back(Json{{"path", j.path}, {"version", j.version}, {"major", j.major}, {"vendor", j.vendor},
                             {"arch", j.arch}, {"source", j.source}, {"isDefault", j.isDefault},
                             {"managed", ToLower(j.path).rfind(managedPrefix, 0) == 0}});
    }
    auto manifest = versions_->GetManifest(false);
    auto latest = manifest.value("latest", Json::object());
    Json manifestSummary{{"latestRelease", latest.value("release", "")}, {"latestSnapshot", latest.value("snapshot", "")},
                         {"count", manifest.value("versions", Json::array()).size()},
                         {"fetchedAt", manifest.value("fetchedAt", (int64_t)0)}, {"cached", manifest.value("cached", true)}};
    if (manifest.contains("notice")) manifestSummary["notice"] = manifest["notice"];
    MEMORYSTATUSEX mem{};
    mem.dwLength = sizeof(mem);
    GlobalMemoryStatusEx(&mem);
    std::string cpu = RegString(HKEY_LOCAL_MACHINE, L"HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0", L"ProcessorNameString");
    std::string osName = RegString(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion", L"ProductName");
    std::string build = RegString(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion", L"CurrentBuildNumber");
    if (!osName.empty()) osName += " · Build " + build + " · x64";
    else osName = "Windows (x64)";
    Json system{{"appVersion", kAppVersion}, {"dataDir", PathUtf8(store_->Root())}, {"os", osName}, {"cpu", Trim(cpu)},
                {"totalMemMb", (int64_t)(mem.ullTotalPhys / (1024 * 1024))},
                {"recommendedMaxMb", std::clamp<int>((static_cast<int>(mem.ullTotalPhys / (1024 * 1024)) / 2 / 512) * 512, 1024, 16384)},
                {"webviewVersion", Utf8(webviewVersion_)}, {"webUrl", "https://app.hbc.local/index.html"},
                {"dataUrlBase", "https://data.hbc.local"},
                {"paths", Json{{"instances", PathUtf8(store_->InstancesDir())}, {"shared", PathUtf8(store_->SharedDir())},
                               {"logs", PathUtf8(store_->LogsDir())}, {"cache", PathUtf8(store_->CacheDir())},
                               {"exports", PathUtf8(store_->ExportsDir())}, {"backgrounds", PathUtf8(store_->BackgroundsDir())},
                               {"music", PathUtf8(store_->MusicDir())}}},
                {"totalStorageUsedMb", (int64_t)(DirectorySize(store_->Root()) / (1024 * 1024))},
                {"runningInstances", launcher_->RunningInstances()},
                {"authlibInstalled", FileExists(store_->AuthlibInjectorPath())}};
    return Json{{"settings", settings}, {"instances", instances}, {"accounts", accounts},
                {"activeInstanceId", activeInstance}, {"activeAccountId", activeAccount},
                {"favorites", store_->Favorites()}, {"friends", store_->Friends()}, {"tasks", tasks_->List()},
                {"javas", javas}, {"system", system}, {"manifest", manifestSummary},
                {"backgrounds", BackgroundsList()}, {"musicTracks", MusicTracksList()},
                {"availableLoaders", Json::array({"vanilla", "fabric", "forge", "neoforge", "quilt", "cleanroom", "labymod"})}};
}

Json App::ChooseBackground() {
    auto dialog = OpenDialog("image", false, "");
    if (dialog.value("cancelled", true)) return Json{{"cancelled", true}, {"settings", store_->Settings()},
                                                       {"backgrounds", BackgroundsList()}};
    fs::path source = U8Path(dialog.value("path", ""));
    if (!FileExists(source) || !IsAllowedImageExt(NormalizeExt(source)))
        throw AppError("INVALID_FILE", "请选择 PNG、JPG、WebP、GIF、BMP 或 SVG 图片");
    if (FileSize(source) > 80ull * 1024 * 1024) throw AppError("FILE_TOO_LARGE", "背景图片过大（上限 80 MB）");
    EnsureDir(store_->BackgroundsDir());
    std::string filename = "bg-" + RandomHex(4) + "-" + SanitizeFilename(PathUtf8(source.filename()));
    if (!CopyFileTo(source, store_->BackgroundsDir() / Wide(filename)))
        throw AppError("IO_ERROR", "无法复制背景图片到数据目录");
    Json settings = store_->UpdateSettings(Json{{"backgroundType", "custom"}, {"backgroundFile", filename}});
    return Json{{"cancelled", false}, {"settings", settings}, {"backgrounds", BackgroundsList()}};
}

Json App::ChooseMusic() {
    auto dialog = OpenDialog("audio", false, "");
    if (dialog.value("cancelled", true)) return Json{{"cancelled", true}, {"settings", store_->Settings()},
                                                       {"musicTracks", MusicTracksList()}};
    fs::path source = U8Path(dialog.value("path", ""));
    if (!FileExists(source) || !IsAllowedAudioExt(NormalizeExt(source)))
        throw AppError("INVALID_FILE", "请选择 MP3、WAV、OGG、FLAC、M4A 或 AAC 音频文件");
    if (FileSize(source) > 200ull * 1024 * 1024) throw AppError("FILE_TOO_LARGE", "音频文件过大（上限 200 MB）");
    EnsureDir(store_->MusicDir());
    std::string baseName = SanitizeFilename(PathUtf8(source.filename()));
    fs::path dest = store_->MusicDir() / Wide(baseName);
    if (fs::exists(dest)) {
        std::string stem = PathUtf8(source.stem());
        std::string ext = PathUtf8(source.extension());
        baseName = SanitizeFilename(stem + "-" + RandomHex(3) + ext);
        dest = store_->MusicDir() / Wide(baseName);
    }
    if (!CopyFileTo(source, dest)) throw AppError("IO_ERROR", "无法复制音乐文件到数据目录");
    std::string id = "custom:" + baseName;
    Json settings = store_->UpdateSettings(Json{{"musicTrack", id}});
    return Json{{"cancelled", false}, {"settings", settings}, {"musicTracks", MusicTracksList()}};
}

Json App::RemoveMusic(const std::string& id) {
    if (!StartsWith(id, "custom:")) throw AppError("INVALID_PARAMS", "内置背景音乐不能删除");
    std::string filename = id.substr(7);
    if (filename.empty() || filename.find_first_of("/\\") != std::string::npos || filename.find("..") != std::string::npos)
        throw AppError("INVALID_PARAMS", "音乐标识无效");
    std::error_code ec;
    fs::remove(store_->MusicDir() / Wide(filename), ec);
    Json settings = store_->Settings();
    if (settings.value("musicTrack", "") == id) settings = store_->UpdateSettings(Json{{"musicTrack", "builtin:daybreak"}});
    return Json{{"settings", settings}, {"musicTracks", MusicTracksList()}};
}

Json App::StartUpload(const Json& params) {
    std::string name = SanitizeFilename(params.value("name", "upload.bin"));
    int64_t size = params.value("size", (int64_t)0);
    if (size < 0 || size > (int64_t)2ll * 1024 * 1024 * 1024) throw AppError("INVALID_PARAMS", "文件大小超出限制（最大 2 GB）");
    auto upload = std::make_shared<Upload>();
    upload->id = "up-" + NewId(8);
    upload->name = name;
    upload->size = (uint64_t)size;
    EnsureDir(store_->UploadsDir());
    upload->path = store_->UploadsDir() / (Wide(upload->id) + L".upload");
    upload->stream = std::make_shared<std::ofstream>(upload->path, std::ios::binary | std::ios::trunc);
    if (!*upload->stream) throw AppError("IO_ERROR", "无法创建上传临时文件");
    {
        std::lock_guard<std::mutex> lock(uploadsMutex_);
        uploads_[upload->id] = upload;
    }
    return Json{{"uploadId", upload->id}};
}

Json App::UploadChunk(const Json& params) {
    std::string uploadId = JsonString(params, "uploadId");
    auto bytes = Base64Decode(params.value("data", ""));
    if (!bytes) throw AppError("INVALID_PARAMS", "上传数据块不是有效的 Base64");
    std::shared_ptr<Upload> upload;
    {
        std::lock_guard<std::mutex> lock(uploadsMutex_);
        auto it = uploads_.find(uploadId);
        if (it == uploads_.end()) throw AppError("UPLOAD_NOT_FOUND", "上传会话不存在或已结束");
        upload = it->second;
    }
    if (upload->received + bytes->size() > upload->size + 16 || upload->received + bytes->size() > (uint64_t)2ll * 1024 * 1024 * 1024)
        throw AppError("UPLOAD_TOO_LARGE", "上传内容超出声明的文件大小");
    upload->stream->write(reinterpret_cast<const char*>(bytes->data()), (std::streamsize)bytes->size());
    if (!*upload->stream) throw AppError("IO_ERROR", "写入上传临时文件失败");
    upload->received += bytes->size();
    return Json{{"received", upload->received}};
}

Json App::CancelUpload(const Json& params) {
    std::string uploadId = JsonString(params, "uploadId");
    std::shared_ptr<Upload> upload;
    {
        std::lock_guard<std::mutex> lock(uploadsMutex_);
        auto it = uploads_.find(uploadId);
        if (it != uploads_.end()) {
            upload = it->second;
            uploads_.erase(it);
        }
    }
    if (upload) {
        if (upload->stream) upload->stream->close();
        std::error_code ec;
        fs::remove(upload->path, ec);
    }
    return Json{{"ok", true}};
}

Json App::FinishUpload(const Json& params) {
    std::string uploadId = JsonString(params, "uploadId");
    std::string target = ToLower(params.value("target", ""));
    std::string instanceId = params.value("instanceId", "");
    std::shared_ptr<Upload> upload;
    {
        std::lock_guard<std::mutex> lock(uploadsMutex_);
        auto it = uploads_.find(uploadId);
        if (it == uploads_.end()) throw AppError("UPLOAD_NOT_FOUND", "上传会话不存在或已结束");
        upload = it->second;
        uploads_.erase(it);
    }
    if (upload->stream) upload->stream->close();
    if (upload->received == 0) {
        std::error_code ec;
        fs::remove(upload->path, ec);
        throw AppError("EMPTY_FILE", "上传的文件为空");
    }
    if (target == "modpack") {
        std::string format = modpacks_->DetectFormat(upload->path);
        auto self = shared_from_this();
        auto taskId = tasks_->Start("modpack_import", "导入整合包 · " + upload->name,
                                    [self, upload, instanceId](TaskContext& ctx) {
                                        try {
                                            self->modpacks_->ImportTask(ctx, upload->path, upload->name, instanceId);
                                        } catch (...) {
                                            std::error_code ec;
                                            fs::remove(upload->path, ec);
                                            throw;
                                        }
                                        std::error_code ec;
                                        fs::remove(upload->path, ec);
                                    });
        return Json{{"taskId", taskId}, {"tempName", upload->name}, {"format", format}};
    }
    if (target == "mods") {
        if (instanceId.empty()) instanceId = store_->ActiveInstanceId();
        if (instanceId.empty() || store_->GetInstance(instanceId).is_null()) {
            std::error_code ec;
            fs::remove(upload->path, ec);
            throw AppError("INSTANCE_REQUIRED", "请先创建一个实例并选择它，再导入模组");
        }
        int added = 0;
        std::string lowerName = ToLower(upload->name);
        try {
            if (EndsWith(lowerName, ".jar")) {
                mods_->ImportJarFile(instanceId, upload->path, true);
                added = 1;
            } else if (EndsWith(lowerName, ".zip")) {
                ZipReader reader;
                std::string zipError;
                if (!reader.OpenFile(upload->path, &zipError))
                    throw AppError("INVALID_FILE", "无法读取压缩包：" + zipError);
                for (const auto& entry : reader.List()) {
                    if (entry.isDir || !EndsWith(ToLower(entry.name), ".jar")) continue;
                    if (StartsWith(ToLower(entry.name), "meta-inf/")) continue;
                    auto bytes = reader.ReadIndex(entry.index, 512ull * 1024 * 1024);
                    if (!bytes) continue;
                    std::string fileName = SanitizeFilename(PathUtf8(U8Path(entry.name).filename()));
                    auto tempJar = store_->UploadsDir() / (L"jar-" + Wide(NewId(6)) + L"-" + Wide(fileName));
                    if (!WriteBytesAtomic(tempJar, bytes->data(), bytes->size())) continue;
                    try {
                        mods_->ImportJarFile(instanceId, tempJar, true);
                        ++added;
                    } catch (...) {
                        std::error_code ec;
                        fs::remove(tempJar, ec);
                    }
                    std::error_code ec;
                    fs::remove(tempJar, ec);
                }
                if (added == 0) throw AppError("INVALID_FILE", "压缩包中没有找到可导入的模组 JAR");
            } else {
                throw AppError("INVALID_FILE", "请选择 .jar 模组文件或包含模组的 .zip 压缩包");
            }
        } catch (...) {
            std::error_code ec;
            fs::remove(upload->path, ec);
            throw;
        }
        std::error_code ec;
        fs::remove(upload->path, ec);
        Json listing = mods_->List(instanceId);
        EmitToWeb("instances.changed", Json{{"instances", EnrichInstances(store_->ListInstances())}});
        listing["added"] = added;
        return listing;
    }
    std::error_code ec;
    fs::remove(upload->path, ec);
    throw AppError("INVALID_PARAMS", "未知的上传目标：" + target);
}

std::string App::DefaultSaveDirName(const std::string& kind, const Json& params) {
    if (kind == "report") {
        std::string id = params.value("instanceId", "");
        Json inst = id.empty() ? Json() : store_->GetInstance(id);
        return "HBC-diagnostic-" + SanitizeFilename(inst.is_null() ? "all" : inst.value("name", id)) + ".md";
    }
    return "HBC-export.zip";
}

Json App::ExportModpack(const Json& params) {
    std::string instanceId = JsonString(params, "instanceId");
    Json inst = store_->GetInstance(instanceId);
    if (inst.is_null()) throw AppError("INSTANCE_NOT_FOUND", "实例不存在或已被删除");
    std::string format = ToLower(params.value("format", "mmc"));
    if (format != "mmc" && format != "mrpack" && format != "hbcpack")
        throw AppError("INVALID_PARAMS", "不支持的导出格式");
    std::string path = JsonString(params, "path");
    if (path.empty()) {
        std::string ext = format == "mrpack" ? ".mrpack" : ".zip";
        std::string defaultName = SanitizeFilename(inst.value("name", "instance")) + "-" + format + ext;
        auto dialog = OpenDialog("archive", true, defaultName);
        if (dialog.value("cancelled", true)) return Json{{"path", ""}, {"cancelled", true}, {"format", format},
                                                           {"fileCount", 0}, {"bytes", 0}};
        path = dialog.value("path", "");
    }
    return modpacks_->Export(instanceId, format, path);
}

Json App::ExportDiagnostics(const Json& params) {
    std::string instanceId = JsonString(params, "instanceId");
    std::string path = JsonString(params, "path");
    if (path.empty()) {
        Json inst = instanceId.empty() ? Json() : store_->GetInstance(instanceId);
        std::string defaultName = "HBC-diagnostic-" + SanitizeFilename(inst.is_null() ? "all" : inst.value("name", instanceId)) + ".md";
        auto dialog = OpenDialog("report", true, defaultName);
        if (dialog.value("cancelled", true))
            return Json{{"path", ""}, {"cancelled", true}, {"reportCount", 0}, {"embeddedModCount", 0}};
        path = dialog.value("path", "");
    } else if (!EndsWith(ToLower(path), ".md") && !EndsWith(ToLower(path), ".json")) {
        path += ".md";
    }
    return diagnostics_->ExportReport(instanceId, path);
}

Json App::InstallModpackResource(const Json& params) {
    std::string source = ToLower(params.value("source", "modrinth"));
    std::string projectId = params.value("projectId", "");
    std::string versionId = params.value("versionId", "");
    if (projectId.empty() || versionId.empty()) throw AppError("INVALID_PARAMS", "缺少整合包项目或版本 ID");
    Json item = resources_->ResolveFile(source, projectId, versionId, "modpack", "");
    std::string url = item.value("downloadUrl", "");
    std::string fileName = SanitizeFilename(item.value("fileName", "modpack.mrpack"));
    std::string title = item.value("title", "整合包");
    std::string sha1 = item.value("hashes", Json::object()).value("sha1", "");
    EnsureDir(store_->UploadsDir());
    fs::path temp = store_->UploadsDir() / (L"remote-pack-" + Wide(NewId(6)) + L"-" + Wide(fileName));
    auto self = shared_from_this();
    auto taskId = tasks_->Start("modpack", "下载并安装整合包 · " + title,
                                [self, temp, url, sha1, fileName, title](TaskContext& ctx) {
                                    auto cleanup = [&] {
                                        std::error_code ec;
                                        fs::remove(temp, ec);
                                    };
                                    try {
                                        ctx.SetIndeterminate(false);
                                        auto out = DownloadFile({url}, temp, sha1,
                                                                [&](uint64_t done, uint64_t total) { ctx.SetProgress(done, total); },
                                                                [&] { return ctx.Cancelled(); });
                                        if (out.cancelled) throw AppError("CANCELLED", "任务已取消");
                                        if (!out.ok) throw AppError("DOWNLOAD_FAILED", "下载整合包失败：" + out.error);
                                        self->modpacks_->ImportTask(ctx, temp, fileName, "");
                                    } catch (...) {
                                        cleanup();
                                        throw;
                                    }
                                    cleanup();
                                });
    return Json{{"taskId", taskId}, {"message", "整合包下载任务已开始"}};
}

Json App::AccountPayload(const Json& account) {
    return Json{{"account", Accounts::PublicAccount(account)}, {"accounts", Accounts::PublicAccounts(store_)},
                {"activeAccountId", store_->ActiveAccountId()}};
}

Json App::HandleCall(const std::string& method, const Json& params) {
    if (method == "app.bootstrap") return BuildBootstrap();
    if (method == "music.bridge") return MusicBridge(params);
    auto selectedDigest = [&](const std::string& kind, const std::string& path) {
        std::lock_guard lock(selectionMutex_);
        auto it = selectedPrograms_.find(kind);
        if (it == selectedPrograms_.end() || it->second.first != path || path.empty())
            throw AppError("SELECTION_REQUIRED", "请使用文件选择器重新选择受信任的程序");
        return it->second.second;
    };
    if (method == "servers.properties") return servers_->Properties(params);
    if (method == "servers.frp") {
        if (params.value("action", "") == "start") {
            auto path = params.value("frpcPath", "");
            if (selectedDigest("frpc", path) != Sha256File(U8Path(path)))
                throw AppError("SELECTION_REQUIRED", "FRP 程序已变更，请重新确认文件");
        }
        return servers_->Tunnel(params);
    }
    if (method == "servers.list") return servers_->List();
    if (method == "servers.start") return servers_->Start(params.value("id", ""));
    if (method == "servers.stop") return servers_->Stop(params.value("id", ""));
    if (method == "servers.logs") return servers_->Logs(params.value("id", ""), params.value("after", size_t{0}));
    if (method == "servers.openFolder") return servers_->OpenFolder(params.value("id", ""));
    if (method == "servers.create") {
        if (!params.value("eulaAccepted", false) || !params.value("privacyAccepted", false))
            throw AppError("CONSENT_REQUIRED", "请先阅读 EULA 和隐私声明并确认");
        Json request = params;
        const auto local = params.value("jarPath", "");
        if (!local.empty()) request["selectedSha256"] = selectedDigest("serverJar", local);
        auto id = tasks_->Start("server", "创建服务器 · " + params.value("name", ""),
            [servers = servers_, request](TaskContext& ctx) { ctx.SetResult(servers->Create(request, ctx)); });
        return Json{{"taskId", id}};
    }
    if (method == "app.openExternal") {
        std::string target = params.value("target", "");
        auto lower = ToLower(target);
        bool allowedUrl = StartsWith(lower, "https://") || StartsWith(lower, "http://");
        if (!allowedUrl && !FileExists(U8Path(target)) && !fs::is_directory(U8Path(target)))
            throw AppError("INVALID_PARAMS", "只能打开 http/https 链接或已存在的本机路径");
        HINSTANCE result = ShellExecuteW(hwnd_, L"open", Wide(target).c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        if ((INT_PTR)result <= 32) throw AppError("OPEN_FAILED", "无法打开目标：" + target);
        return Json{{"ok", true}};
    }
    if (method == "app.openFolder") {
        std::string kind = params.value("kind", "");
        std::string id = params.value("instanceId", "");
        fs::path target;
        if (params.contains("path") && params["path"].is_string() && !params.value("path", "").empty()) {
            target = U8Path(params.value("path", ""));
        } else if (kind == "instances") target = store_->InstancesDir();
        else if (kind == "logs") target = store_->LogsDir();
        else if (kind == "exports") target = store_->ExportsDir();
        else if (kind == "data") target = store_->Root();
        else if (kind == "instance" || kind == "saves" || kind == "mods") {
            target = store_->GameDir(id);
            if (kind == "saves") target /= L"saves";
            else if (kind == "mods") target /= L"mods";
        }
        else target = store_->Root();
        EnsureDir(target);
        std::error_code ec;
        auto absoluteData = fs::weakly_canonical(store_->Root(), ec);
        auto absoluteTarget = fs::weakly_canonical(target, ec);
        auto dataStr = ToLower(PathUtf8(absoluteData));
        auto targetStr = ToLower(PathUtf8(absoluteTarget));
        bool allowed = targetStr.rfind(dataStr, 0) == 0;
        if (!allowed && !id.empty()) {
            auto inst = store_->GetInstance(id);
            if (!inst.is_null() && inst.value("gameDirMode", "") == "custom") {
                std::error_code gec;
                auto gameDirCanon = fs::weakly_canonical(store_->GameDir(id), gec);
                if (!gec) {
                    auto gameStr = ToLower(PathUtf8(gameDirCanon));
                    if (targetStr.rfind(gameStr, 0) == 0) allowed = true;
                }
            }
        }
        if (!allowed) throw AppError("ACCESS_DENIED", "出于安全考虑，只能打开启动器数据目录或该实例自己的游戏目录内的文件夹");
        HINSTANCE result = ShellExecuteW(hwnd_, L"open", target.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        if ((INT_PTR)result <= 32) throw AppError("OPEN_FAILED", "无法打开文件夹：" + PathUtf8(target));
        return Json{{"ok", true}};
    }
    if (method == "app.chooseFolder") {
        BROWSEINFOW bi{};
        bi.hwndOwner = hwnd_;
        std::wstring title = Wide(params.value("title", "选择文件夹"));
        bi.lpszTitle = title.c_str();
        bi.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
        PIDLIST_ABSOLUTE pidl = SHBrowseForFolderW(&bi);
        if (!pidl) return Json{{"cancelled", true}, {"path", ""}};
        wchar_t path[MAX_PATH * 4]{};
        std::string result;
        if (SHGetPathFromIDListW(pidl, path)) result = PathUtf8(fs::path(path));
        CoTaskMemFree(pidl);
        return Json{{"cancelled", result.empty()}, {"path", result}};
    }
    if (method == "dialog.openFile") {
        std::string kind = params.value("kind", "all");
        auto choice = OpenDialog(kind, false, "");
        if ((kind == "frpc" || kind == "serverJar") && !choice.value("cancelled", true)) {
            auto path = U8Path(choice.value("path", ""));
            if (!path.is_absolute() || path.root_name().native().size() != 2 ||
                (kind == "frpc" ? !IEquals(PathUtf8(path.filename()), "frpc.exe") : !IEquals(PathUtf8(path.extension()), ".jar")) ||
                !FileExists(path) || FileSize(path) > 512ull * 1024 * 1024)
                throw AppError("INVALID_FILE", "请选择本地有效文件（最大 512 MiB）");
            auto digest = Sha256File(path);
            if (digest.size() != 64) throw AppError("INVALID_FILE", "文件读取失败");
            std::lock_guard lock(selectionMutex_);
            selectedPrograms_[kind] = {choice.value("path", ""), digest};
        }
        return choice;
    }
    if (method == "dialog.saveFile") {
        std::string kind = params.value("kind", "all");
        return OpenDialog(kind, true, params.value("defaultName", ""));
    }
    if (method == "system.clipboardRead") return Json{{"text", ReadClipboardText(hwnd_)}};
    if (method == "system.clipboardWrite") {
        if (!WriteClipboardText(hwnd_, params.value("text", ""))) throw AppError("CLIPBOARD_FAILED", "无法写入剪贴板，请稍后重试");
        return Json{{"ok", true}};
    }
    if (method == "settings.update") {
        Json settings = store_->UpdateSettings(params.value("patch", Json::object()));
        if (!settings.value("smtcEnabled", true)) {
            if (smtc_) smtc_->Clear();
        } else if (smtc_ && hwnd_ && !smtc_->Available()) {
            smtc_->Initialize(hwnd_, [this](const std::string& button) { EmitToWeb("smtc.button", Json{{"button", button}}); },
                              [this](bool ok, bool enabled) {
                                  EmitToWeb("smtc.state", Json{{"ok", ok}, {"enabled", enabled}, {"error", smtc_->LastError()}});
                              });
        }
        return Json{{"settings", settings}, {"backgrounds", BackgroundsList()}, {"musicTracks", MusicTracksList()}};
    }
    if (method == "settings.chooseBackground") return ChooseBackground();
    if (method == "settings.chooseMusic") return ChooseMusic();
    if (method == "settings.removeMusic") return RemoveMusic(params.value("id", ""));
    if (method == "tasks.list") return tasks_->List();
    if (method == "tasks.cancel") {
        bool ok = tasks_->Cancel(params.value("id", ""));
        return Json{{"ok", true}, {"cancelled", ok}};
    }
    if (method == "versions.list") return versions_->List(params);
    if (method == "versions.loaders") return versions_->GetLoaders(params.value("mcVersion", ""), params.value("loader", "fabric"));
    if (method == "versions.meta") return versions_->MetaSummary(params.value("versionId", ""));
    if (method == "versions.refresh") return versions_->List(Json{{"force", true}, {"limit", params.value("limit", 0)}});

    if (method == "java.catalog") {
        std::vector<int> majors;
        if (params.contains("majors") && params["majors"].is_array()) {
            for (const auto& m : params["majors"])
                if (m.is_number_integer()) majors.push_back(m.get<int>());
                else if (m.is_string()) { try { majors.push_back(std::stoi(m.get<std::string>())); } catch (...) {} }
        }
        if (majors.empty()) majors = {8, 11, 17, 21, 25};
        return FetchJavaCatalog(majors, params.value("imageType", "jre"));
    }
    if (method == "java.install") {
        int major = params.value("major", 0);
        if (major < 8 || major > 64) throw AppError("INVALID_PARAMS", "不支持的 Java 主版本");
        std::string imageType = NormalizeJavaImageType(params.value("imageType", "jre"));
        std::string instanceId = params.value("instanceId", "");
        if (!instanceId.empty() && !store_->HasInstance(instanceId)) throw AppError("INSTANCE_NOT_FOUND", "实例不存在或已被删除");
        bool setDefault = params.value("setDefault", true);
        auto self = shared_from_this();
        std::string title = "下载并安装 Java " + std::to_string(major) + (imageType == "jdk" ? " (JDK)" : " (JRE)");
        auto taskId = tasks_->Start("java", title, [self, major, imageType, instanceId, setDefault](TaskContext& ctx) {
            auto info = InstallJavaRuntime(major, imageType, self->store_->Root(), ctx);
            std::string path = info.value("path", "");
            if (!path.empty()) {
                if (setDefault) self->store_->UpdateSettings(Json{{"javaPath", path}});
                if (!instanceId.empty() && self->store_->HasInstance(instanceId)) {
                    auto inst = self->store_->GetInstance(instanceId);
                    inst["javaPath"] = path;
                    self->store_->SaveInstance(inst);
                }
                ctx.SetResult(Json{{"java", info}, {"instanceId", instanceId}, {"setDefault", setDefault}});
                self->EmitToWeb("java.installed", Json{{"java", info}, {"instanceId", instanceId}, {"setDefault", setDefault}});
                if (!instanceId.empty())
                    self->EmitToWeb("instances.changed", Json{{"instances", self->EnrichInstances(self->store_->ListInstances())}});
            }
        }, instanceId);
        return Json{{"taskId", taskId}, {"major", major}, {"imageType", imageType}};
    }

    if (method == "instances.list") return EnrichInstances(store_->ListInstances());
    if (method == "instances.create") {
        std::string versionId = params.value("versionId", "");
        if (versionId.empty()) throw AppError("INVALID_PARAMS", "请选择 Minecraft 版本");
        auto manifest = versions_->List(Json{{"query", versionId}, {"limit", 20}});
        bool found = false;
        for (const auto& v : manifest["versions"])
            if (v.value("id", "") == versionId) found = true;
        if (!found) throw AppError("VERSION_NOT_FOUND", "版本库中找不到 " + versionId + "，请刷新版本列表");
        Json loader = params.value("loader", Json{{"type", "vanilla"}, {"version", ""}});
        std::string loaderType = ToLower(loader.value("type", "vanilla"));
        std::string loaderVersion = loader.value("version", "");
        static const std::vector<std::string> supported = {"vanilla", "fabric", "forge", "neoforge", "quilt", "cleanroom", "labymod"};
        if (std::find(supported.begin(), supported.end(), loaderType) == supported.end())
            throw AppError("UNSUPPORTED_LOADER", "不支持的加载器：" + loaderType);
        if (loaderType != "vanilla" && loaderVersion.empty())
            throw AppError("LOADER_VERSION_REQUIRED", "请选择 " + loaderType + " 的版本");
        loader["type"] = loaderType;
        loader["version"] = loaderType == "vanilla" ? "" : loaderVersion;
        std::string versionType = params.value("versionType", "release");
        auto inst = store_->CreateInstance(params.value("name", ""), versionId, versionType, loader, params.value("icon", "🌿"),
                                           params.value("category", "未分类"), params.value("favorite", false));
        std::string id = inst.value("id", "");
        store_->SetActiveInstance(id);
        auto self = shared_from_this();
        auto taskId = tasks_->Start("install", "安装 " + inst.value("name", versionId) + " · " + versionId,
                                    [self, id](TaskContext& ctx) { self->versions_->InstallInstanceTask(ctx, id); }, id);
        EmitToWeb("instances.changed", Json{{"instances", EnrichInstances(store_->ListInstances())}});
        return Json{{"instance", EnrichInstance(inst)}, {"taskId", taskId}};
    }
    if (method == "instances.createCustom") {
        std::string versionId = params.value("versionId", "");
        if (versionId.empty()) throw AppError("INVALID_PARAMS", "请选择 Minecraft 版本");
        auto manifest = versions_->List(Json{{"query", versionId}, {"limit", 20}});
        bool found = false;
        for (const auto& v : manifest["versions"])
            if (v.value("id", "") == versionId) found = true;
        if (!found) throw AppError("VERSION_NOT_FOUND", "版本库中找不到 " + versionId + "，请刷新版本列表");
        Json loader = params.value("loader", Json{{"type", "vanilla"}, {"version", ""}});
        std::string loaderType = ToLower(loader.value("type", "vanilla"));
        std::string loaderVersion = loader.value("version", "");
        static const std::vector<std::string> supported = {"vanilla", "fabric", "forge", "neoforge", "quilt", "cleanroom", "labymod"};
        if (std::find(supported.begin(), supported.end(), loaderType) == supported.end())
            throw AppError("UNSUPPORTED_LOADER", "不支持的加载器：" + loaderType);
        if (loaderType != "vanilla" && loaderVersion.empty())
            throw AppError("LOADER_VERSION_REQUIRED", "请选择 " + loaderType + " 的版本");
        loader["type"] = loaderType;
        loader["version"] = loaderType == "vanilla" ? "" : loaderVersion;

        if (params.contains("gameDir") && !params.at("gameDir").is_string())
            throw AppError("INVALID_PARAMS", "游戏目录必须是文件夹路径文本");
        const std::string gameDirRaw = Trim(params.value("gameDir", ""));
        const std::string parentRaw = Trim(params.value("parentDir", ""));
        if (gameDirRaw.empty() && parentRaw.empty())
            throw AppError("PARENT_DIR_REQUIRED", "请选择 .minecraft 文件夹或其父文件夹");
        std::error_code ec;
        fs::path gameDir;
        if (!gameDirRaw.empty()) {
            auto native = U8Path(gameDirRaw).native();
            while (native.size() > 3 && (native.back() == L'\\' || native.back() == L'/')) native.pop_back();
            gameDir = fs::path(native).lexically_normal();
            if (gameDir.is_relative()) gameDir = fs::absolute(gameDir, ec);
            if (ec || gameDir.root_name().native().size() != 2 || !IEquals(PathUtf8(gameDir.filename()), ".minecraft"))
                throw AppError("INVALID_PARAMS", "请选择命名为 .minecraft 的游戏目录，例如 D:\\Games\\.minecraft");
            auto parent = gameDir.parent_path();
            if (!fs::exists(parent, ec)) {
                fs::create_directories(parent, ec);
                if (ec) throw AppError("GAME_DIR_CREATE_FAILED", "无法访问或创建游戏目录：" + gameDirRaw);
            }
            if (!fs::is_directory(parent, ec)) throw AppError("INVALID_PARAMS", "游戏目录的上一级不是文件夹");
            auto canonicalParent = fs::weakly_canonical(parent, ec);
            if (!ec) gameDir = canonicalParent / L".minecraft";
        } else {
            fs::path parent = U8Path(parentRaw);
            if (parent.is_relative()) parent = fs::absolute(parent, ec);
            parent = parent.lexically_normal();
            if (!fs::exists(parent, ec)) {
                fs::create_directories(parent, ec);
                if (ec) throw AppError("GAME_DIR_CREATE_FAILED", "无法访问或创建所选文件夹：" + parentRaw);
            }
            if (!fs::is_directory(parent, ec)) throw AppError("INVALID_PARAMS", "所选路径不是文件夹");
            auto canonicalParent = fs::weakly_canonical(parent, ec);
            if (!ec) parent = canonicalParent;
            gameDir = parent / L".minecraft";
            if (fs::exists(gameDir, ec))
                throw AppError("GAME_DIR_EXISTS", "所选文件夹下已存在 .minecraft 文件夹。为避免覆盖现有存档，请选择其他文件夹。");
        }
        const std::string gameDirLower = ToLower(PathUtf8(gameDir));
        for (const auto& existing : store_->ListInstances()) {
            if (ToLower(existing.value("gameDir", "")) == gameDirLower) {
                throw AppError("GAME_DIR_IN_USE", "该 .minecraft 文件夹已绑定到实例：" + existing.value("name", ""));
            }
        }
        if (!gameDirRaw.empty() && fs::exists(gameDir, ec)) {
            const DWORD attrs = GetFileAttributesW(gameDir.c_str());
            if (attrs == INVALID_FILE_ATTRIBUTES || !(attrs & FILE_ATTRIBUTE_DIRECTORY) || (attrs & FILE_ATTRIBUTE_REPARSE_POINT))
                throw AppError("GAME_DIR_EXISTS", "所选 .minecraft 路径不是普通文件夹，请改选其他位置。");
            if (!fs::is_empty(gameDir, ec) || ec)
                throw AppError("GAME_DIR_EXISTS", "所选 .minecraft 文件夹已有内容。为避免覆盖存档，请选择空的 .minecraft 文件夹或其他父文件夹。");
        }
        std::string versionType = params.value("versionType", "release");
        auto inst = store_->CreateInstance(params.value("name", ""), versionId, versionType, loader, params.value("icon", "🌿"),
                                           params.value("category", "未分类"), params.value("favorite", false), PathUtf8(gameDir));
        std::string id = inst.value("id", "");
        store_->SetActiveInstance(id);
        auto self = shared_from_this();
        auto taskId = tasks_->Start("install", "安装 " + inst.value("name", versionId) + " · " + versionId + " · 独立 .minecraft",
                                    [self, id](TaskContext& ctx) { self->versions_->InstallInstanceTask(ctx, id); }, id);
        EmitToWeb("instances.changed", Json{{"instances", EnrichInstances(store_->ListInstances())}});
        return Json{{"instance", EnrichInstance(inst)}, {"taskId", taskId}, {"gameDir", PathUtf8(gameDir)}};
    }
    if (method == "instances.update") {
        std::string id = params.value("id", "");
        Json inst = store_->GetInstance(id);
        if (inst.is_null()) throw AppError("INSTANCE_NOT_FOUND", "实例不存在或已被删除");
        Json patch = params.value("patch", Json::object());
        if (!patch.is_object()) throw AppError("INVALID_PARAMS", "实例更新参数无效");
        if (patch.contains("name")) {
            auto name = Trim(patch["name"].is_string() ? patch["name"].get<std::string>() : "");
            if (name.empty() || name.size() > 80) throw AppError("INVALID_PARAMS", "实例名称长度需为 1–80 个字符");
            inst["name"] = name;
        }
        for (const auto* key : {"favorite", "locked", "authLocked"})
            if (patch.contains(key) && patch[key].is_boolean()) inst[key] = patch[key];
        for (const auto* key : {"category", "icon", "jvmArgs", "gameArgs", "javaPath", "quickJoin", "authProfileId"})
            if (patch.contains(key) && patch[key].is_string()) inst[key] = patch[key];
        if (patch.contains("tags") && patch["tags"].is_array()) {
            Json tags = Json::array();
            for (const auto& t : patch["tags"])
                if (t.is_string()) tags.push_back(t);
            inst["tags"] = tags;
        }
        if (patch.contains("javaWindow")) {
            auto wm = patch["javaWindow"].is_string() ? patch["javaWindow"].get<std::string>() : "";
            if (wm != "" && wm != "java" && wm != "javaw") throw AppError("INVALID_PARAMS", "Java 启动方式只能是 java 或 javaw");
            inst["javaWindow"] = wm;
        }
        for (const auto* key : {"memoryMinMb", "memoryMaxMb"}) {
            if (!patch.contains(key)) continue;
            if (patch[key].is_null()) inst[key] = nullptr;
            else if (patch[key].is_number()) {
                int v = patch[key].get<int>();
                if (v < 256 || v > 262144) throw AppError("INVALID_PARAMS", "内存值必须在 256–262144 MB 之间");
                inst[key] = v;
            } else throw AppError("INVALID_PARAMS", "内存值无效");
        }
        if (inst["memoryMinMb"].is_number() && inst["memoryMaxMb"].is_number() &&
            inst["memoryMaxMb"].get<int>() < inst["memoryMinMb"].get<int>())
            throw AppError("INVALID_PARAMS", "最大内存不能小于初始内存");
        if (patch.contains("replacements")) {
            if (!patch["replacements"].is_object()) throw AppError("INVALID_PARAMS", "替换标记必须是键值对象");
            Json replacements = Json::object();
            for (auto it = patch["replacements"].begin(); it != patch["replacements"].end(); ++it) {
                if (!it.value().is_string()) throw AppError("INVALID_PARAMS", "替换标记的值必须是字符串");
                if (it.key().empty() || it.key().size() > 64) throw AppError("INVALID_PARAMS", "替换标记键名长度无效");
                replacements[it.key()] = it.value();
            }
            inst["replacements"] = replacements;
        }
        std::string authId = inst.value("authProfileId", "");
        if (!authId.empty() && !store_->FindAccount(authId)) {
            inst["authProfileId"] = "";
            inst["authLocked"] = false;
        }
        auto saved = store_->SaveInstance(inst);
        EmitToWeb("instances.changed", Json{{"instances", EnrichInstances(store_->ListInstances())}});
        return Json{{"instance", EnrichInstance(saved)}, {"instances", EnrichInstances(store_->ListInstances())}};
    }
    if (method == "instances.delete") {
        std::string id = params.value("id", "");
        if (launcher_->IsRunning(id)) throw AppError("INSTANCE_RUNNING", "实例正在运行，请先关闭游戏后再删除");
        bool deleteFiles = params.value("deleteFiles", true);
        store_->DeleteInstance(id, deleteFiles);
        EmitToWeb("instances.changed", Json{{"instances", EnrichInstances(store_->ListInstances())}});
        return Json{{"ok", true}, {"instances", EnrichInstances(store_->ListInstances())}};
    }
    if (method == "instances.duplicate") {
        std::string id = params.value("id", "");
        Json source = store_->GetInstance(id);
        if (source.is_null()) throw AppError("INSTANCE_NOT_FOUND", "实例不存在或已被删除");
        std::string newName = Trim(params.value("name", source.value("name", "实例") + " 副本"));
        if (newName.empty()) newName = source.value("name", "实例") + " 副本";
        Json copy = store_->CreateInstance(newName, source.value("versionId", ""), source.value("versionType", "release"),
                                           source["loader"], source.value("icon", "🌿"), source.value("category", "未分类"),
                                           source.value("favorite", false));
        std::string newId = copy.value("id", "");
        CopyDirectoryRecursive(store_->GameDir(id), store_->GameDir(newId), {"logs", "crash-reports"});
        copy = store_->GetInstance(newId);
        copy["loaderVersionId"] = source.value("loaderVersionId", "");
        copy["loaderInstalledAt"] = source.value("loaderInstalledAt", "");
        copy["installing"] = false;
        copy["jvmArgs"] = source.value("jvmArgs", "");
        copy["gameArgs"] = source.value("gameArgs", "");
        copy["javaPath"] = source.value("javaPath", "");
        copy["javaWindow"] = source.value("javaWindow", "");
        copy["replacements"] = source.value("replacements", Json::object());
        copy["modSources"] = source.value("modSources", Json::object());
        copy["modOrder"] = source.value("modOrder", Json::array());
        copy["modLocks"] = source.value("modLocks", Json::object());
        copy["tags"] = source.value("tags", Json::array());
        copy["icon"] = source.value("icon", "🌿");
        copy = store_->SaveInstance(copy);
        EmitToWeb("instances.changed", Json{{"instances", EnrichInstances(store_->ListInstances())}});
        return Json{{"instance", EnrichInstance(copy)}, {"instances", EnrichInstances(store_->ListInstances())}};
    }
    if (method == "instances.launch") {
        std::string id = params.value("id", "");
        Json inst = store_->GetInstance(id);
        if (inst.is_null()) throw AppError("INSTANCE_NOT_FOUND", "实例不存在或已被删除");
        if (launcher_->IsRunning(id)) throw AppError("INSTANCE_RUNNING", "该实例已经在运行中");
        if (inst.value("installing", false)) throw AppError("INSTANCE_INSTALLING", "实例仍在安装中，请等待安装任务完成");
        Json health = versions_->CheckFiles(id);
        if (!health.value("brokenFiles", Json::array()).empty()) {
            auto self = shared_from_this();
            std::string title = "修复并启动 · " + inst.value("name", id);
            auto taskId = tasks_->Start("repair_launch", title, [self, id](TaskContext& ctx) {
                self->versions_->RepairTask(ctx, id, {});
                ctx.SetDetail("启动 Minecraft");
                ctx.SetIndeterminate(true);
                self->launcher_->Launch(id);
            }, id);
            return Json{{"started", true}, {"queued", true}, {"instanceId", id}, {"taskId", taskId},
                        {"message", "检测到缺失文件，正在自动修复，完成后将启动游戏"}};
        }
        Json result = launcher_->Launch(id);
        EmitToWeb("instances.changed", Json{{"instances", EnrichInstances(store_->ListInstances())}});
        return result;
    }
    if (method == "instances.kill") {
        std::string id = params.value("id", "");
        bool ok = launcher_->Kill(id);
        return Json{{"ok", ok}};
    }
    if (method == "instances.components") {
        std::string id = params.value("id", "");
        Json inst = store_->GetInstance(id);
        if (inst.is_null()) throw AppError("INSTANCE_NOT_FOUND", "实例不存在或已被删除");
        return Json{{"instanceId", id}, {"components", ComponentsFor(inst)},
                    {"loaders", Json::array({"vanilla", "fabric", "forge", "neoforge", "quilt", "cleanroom", "labymod"})}};
    }
    if (method == "instances.installComponent") {
        std::string id = params.value("id", "");
        std::string loaderType = ToLower(params.value("loaderType", ""));
        std::string loaderVersion = params.value("loaderVersion", "");
        if (loaderType.empty() || loaderType == "vanilla")
            throw AppError("INVALID_PARAMS", "请选择要安装的加载器类型（非 vanilla）");
        if (loaderVersion.empty()) throw AppError("LOADER_VERSION_REQUIRED", "请选择加载器版本");
        if (launcher_->IsRunning(id)) throw AppError("INSTANCE_RUNNING", "实例运行时不能修改组件，请先关闭游戏");
        Json inst = store_->GetInstance(id);
        if (inst.is_null()) throw AppError("INSTANCE_NOT_FOUND", "实例不存在或已被删除");
        auto self = shared_from_this();
        std::string title = std::string("安装组件 · ") + loaderType + " " + loaderVersion + " · " + inst.value("name", id);
        auto taskId = tasks_->Start("component", title, [self, id, loaderType, loaderVersion](TaskContext& ctx) {
            self->versions_->InstallComponentTask(ctx, id, loaderType, loaderVersion);
        }, id);
        return Json{{"taskId", taskId}, {"instance", EnrichInstance(inst)}};
    }
    if (method == "instances.removeComponent") {
        std::string id = params.value("id", "");
        std::string type = ToLower(params.value("type", ""));
        if (type == "vanilla") throw AppError("INVALID_PARAMS", "原版组件是实例的基础，不能移除");
        if (launcher_->IsRunning(id)) throw AppError("INSTANCE_RUNNING", "实例运行时不能修改组件，请先关闭游戏");
        Json inst = store_->GetInstance(id);
        if (inst.is_null()) throw AppError("INSTANCE_NOT_FOUND", "实例不存在或已被删除");
        if (inst["loader"].value("type", "vanilla") != type)
            throw AppError("INVALID_PARAMS", "实例未安装该组件");
        inst["loader"] = Json{{"type", "vanilla"}, {"version", ""}};
        inst["loaderVersionId"] = "";
        inst["loaderInstalledAt"] = "";
        auto saved = store_->SaveInstance(inst);
        EmitToWeb("instances.changed", Json{{"instances", EnrichInstances(store_->ListInstances())}});
        return Json{{"ok", true}, {"instance", EnrichInstance(saved)}, {"instances", EnrichInstances(store_->ListInstances())}};
    }
    if (method == "instances.repair") {
        std::string id = params.value("id", "");
        Json inst = store_->GetInstance(id);
        if (inst.is_null()) throw AppError("INSTANCE_NOT_FOUND", "实例不存在或已被删除");
        auto self = shared_from_this();
        auto taskId = tasks_->Start("repair", "修复实例 · " + inst.value("name", id),
                                    [self, id](TaskContext& ctx) { self->versions_->RepairTask(ctx, id, {}); }, id);
        return Json{{"taskId", taskId}};
    }

    if (method == "resources.search") return resources_->Search(params);
    if (method == "resources.translate") return TranslateSummary(params);
    if (method == "resources.details") return resources_->Details(params);
    if (method == "resources.plan") return resources_->Plan(params);
    if (method == "resources.install") {
        std::string id = params.value("instanceId", "");
        Json items = params.value("items", Json::array());
        if (id.empty() || items.empty()) throw AppError("INVALID_PARAMS", "缺少实例或待安装资源");
        Json inst = store_->GetInstance(id);
        if (inst.is_null()) throw AppError("INSTANCE_NOT_FOUND", "实例不存在或已被删除");
        std::string title = "安装资源 · " + params.value("title", std::to_string(items.size()) + " 个文件");
        auto self = shared_from_this();
        auto taskId = tasks_->Start("resource_install", title, [self, id, items](TaskContext& ctx) {
            self->resources_->InstallTask(ctx, id, items);
        }, id);
        return Json{{"taskId", taskId}, {"count", items.size()}};
    }
    if (method == "resources.resolveUrl") return resources_->ResolveUrl(params.value("url", ""));
    if (method == "resources.toggleFavorite") return resources_->ToggleFavorite(params.value("key", ""));
    if (method == "modpacks.installResource") return InstallModpackResource(params);
    if (method == "modpacks.export") return ExportModpack(params);
    if (method == "modpack.export") return ExportModpack(params);
    if (method == "modpack.import") return FinishUpload(params);

    if (method == "mods.list") return mods_->List(params.value("instanceId", ""));
    if (method == "mods.bulk") {
        std::vector<std::string> files;
        for (const auto& f : params.value("filenames", Json::array()))
            if (f.is_string()) files.push_back(f);
        return mods_->Bulk(params.value("instanceId", ""), params.value("action", ""), files);
    }
    if (method == "mods.reorder") {
        std::vector<std::string> files;
        for (const auto& f : params.value("filenames", Json::array()))
            if (f.is_string()) files.push_back(f);
        return mods_->Reorder(params.value("instanceId", ""), files, params.value("apply", false));
    }
    if (method == "mods.relations") return mods_->Relations(params.value("instanceId", ""));
    if (method == "mods.checkUpdates") return mods_->CheckUpdates(params.value("instanceId", ""));
    if (method == "mods.applyUpdates") {
        std::string id = params.value("instanceId", "");
        std::vector<std::string> files;
        for (const auto& f : params.value("filenames", Json::array()))
            if (f.is_string()) files.push_back(f);
        Json inst = store_->GetInstance(id);
        if (inst.is_null()) throw AppError("INSTANCE_NOT_FOUND", "实例不存在或已被删除");
        auto self = shared_from_this();
        auto taskId = tasks_->Start("mods_update", "更新模组 · " + inst.value("name", id),
                                    [self, id, files](TaskContext& ctx) { self->mods_->ApplyUpdatesTask(ctx, id, files); }, id);
        return Json{{"taskId", taskId}, {"count", files.empty() ? 0 : (int)files.size()}, {"skippedLocked", 0}};
    }
    if (method == "uploads.begin") return StartUpload(params);
    if (method == "uploads.chunk") return UploadChunk(params);
    if (method == "uploads.finish") return FinishUpload(params);
    if (method == "uploads.cancel") return CancelUpload(params);

    if (method == "accounts.addOffline") return accounts_->AddOffline(params.value("name", ""));
    if (method == "accounts.setActive") {
        store_->SetActiveAccount(params.value("id", ""));
        Json account = store_->FindAccount(params.value("id", "")).value_or(Json());
        return Json{{"activeAccountId", store_->ActiveAccountId()}, {"account", Accounts::PublicAccount(account)}};
    }
    if (method == "accounts.remove") {
        std::string id = params.value("id", "");
        store_->RemoveAccount(id);
        EmitToWeb("instances.changed", Json{{"instances", EnrichInstances(store_->ListInstances())}});
        return Json{{"accounts", Accounts::PublicAccounts(store_)}, {"activeAccountId", store_->ActiveAccountId()}};
    }
    if (method == "accounts.msStart") return accounts_->MsStart(params);
    if (method == "accounts.msStatus") return accounts_->MsStatus(params.value("flowId", ""));
    if (method == "accounts.yggConnectStart") return accounts_->YggConnectStart(params.value("server", ""), params.value("clientId", ""));
    if (method == "accounts.yggStatus") return accounts_->YggStatus(params.value("flowId", ""));
    if (method == "accounts.yggLogin") return accounts_->YggLogin(params);
    if (method == "accounts.yggSelect") return accounts_->YggSelect(params.value("flowId", ""), params.value("profileId", ""));
    if (method == "accounts.cancelFlow") {
        accounts_->CancelFlow(params.value("flowId", ""));
        return Json{{"ok", true}};
    }

    if (method == "friends.scan") return friends_->Scan(params.value("timeoutMs", 2600));
    if (method == "friends.createRoom") return friends_->CreateRoom(params.value("port", 25565), params.value("host", ""));
    if (method == "friends.joinRoom") {
        Json result = friends_->JoinRoom(params.value("code", ""), params.value("instanceId", ""));
        EmitToWeb("instances.changed", Json{{"instances", EnrichInstances(store_->ListInstances())}});
        return result;
    }
    if (method == "friends.add") return friends_->Add(params.value("name", ""), params.value("address", ""), params.value("note", ""));
    if (method == "friends.remove") return friends_->Remove(params.value("id", ""));
    if (method == "friends.ping") return friends_->Ping(params.value("address", ""));

    if (method == "diagnostics.analyze") {
        Json result = diagnostics_->Analyze(params.value("instanceId", ""));
        if (!params.value("instanceId", "").empty())
            EmitToWeb("instances.changed", Json{{"instances", EnrichInstances(store_->ListInstances())}});
        return result;
    }
    if (method == "diagnostics.history") return diagnostics_->History(params.value("instanceId", ""));
    if (method == "diagnostics.health") return diagnostics_->Health(params.value("instanceId", ""));
    if (method == "diagnostics.repair") {
        std::string id = params.value("instanceId", "");
        Json inst = store_->GetInstance(id);
        if (inst.is_null()) throw AppError("INSTANCE_NOT_FOUND", "实例不存在或已被删除");
        auto self = shared_from_this();
        auto taskId = tasks_->Start("repair", "一键修复 · " + inst.value("name", id),
                                    [self, id](TaskContext& ctx) { self->versions_->RepairTask(ctx, id, {}); }, id);
        return Json{{"taskId", taskId}};
    }
    if (method == "diagnostics.logs") return diagnostics_->Logs(params.value("instanceId", ""), params.value("file", ""), params.value("lines", 400));
    if (method == "diagnostics.exportReport") return ExportDiagnostics(params);

    throw AppError("UNKNOWN_METHOD", "未知的接口方法：" + method);
}

} // namespace hbc
