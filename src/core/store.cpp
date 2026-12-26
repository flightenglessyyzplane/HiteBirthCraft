#include "store.hpp"
#include "crypto.hpp"

#include <algorithm>
#include <fstream>
#include <iostream>

namespace hbc {

namespace {

Json DeepMergeTop(Json base, const Json& patch) {
    if (!base.is_object()) base = Json::object();
    if (!patch.is_object()) return base;
    for (auto it = patch.begin(); it != patch.end(); ++it) {
        if (it.value().is_object() && base.contains(it.key()) && base[it.key()].is_object() &&
            it.key() != "replacements") {
            base[it.key()] = DeepMergeTop(base[it.key()], it.value());
        } else {
            base[it.key()] = it.value();
        }
    }
    return base;
}

void ClampNumber(Json& obj, const char* key, double lo, double hi) {
    if (!obj.contains(key)) return;
    if (!obj[key].is_number()) {
        obj[key] = lo;
        return;
    }
    double v = obj[key].get<double>();
    if (v < lo) v = lo;
    if (v > hi) v = hi;
    obj[key] = v;
}

} // namespace

Store::Store(const fs::path& dataDir) : dataDir_(dataDir), stateFile_(dataDir / L"launcher.json") {
    defaults_ = Json{
        {"theme", "dark"},
        {"language", "zh-CN"},
        {"accent", "#78e0d0"},
        {"backgroundType", "preset"},
        {"backgroundPreset", "aurora"},
        {"backgroundFile", ""},
        {"backgroundBlur", 3},
        {"backgroundDim", 36},
        {"glassOpacity", 46},
        {"glassBlur", 22},
        {"layout", "sidebar"},
        {"density", "comfortable"},
        {"animations", true},
        {"musicEnabled", false},
        {"musicVolume", 0.42},
        {"musicTrack", "builtin:daybreak"},
        {"memoryMinMb", 512},
        {"memoryMaxMb", 4096},
        {"autoMemory", true},
        {"memoryOptimize", true},
        {"lockMemory", false},
        {"javaPath", ""},
        {"javaWindow", "javaw"},
        {"jvmArgs", ""},
        {"gameArgs", ""},
        {"downloadMirror", "bmclapi"},
        {"downloadThreads", 16},
        {"curseforgeApiKey", ""},
        {"curseforgeApiBase", "https://api.curseforge.com"},
        {"microsoftClientId", ""},
        {"smtcEnabled", true},
        {"checkUpdatesOnStart", false},
        {"showSnapshots", true},
        {"closeToTray", false},
    };
}

void Store::Load() {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    EnsureDir(dataDir_);
    EnsureDir(InstancesDir());
    EnsureDir(SharedDir());
    EnsureDir(LogsDir());
    EnsureDir(CacheDir() / L"meta");
    EnsureDir(ExportsDir());
    EnsureDir(BackgroundsDir());
    EnsureDir(MusicDir());
    EnsureDir(UploadsDir());
    EnsureDir(SharedDir() / L"versions");
    EnsureDir(SharedDir() / L"libraries");
    EnsureDir(SharedDir() / L"assets");
    EnsureDir(SharedDir() / L"natives");

    state_ = Json::object();
    auto text = ReadText(stateFile_);
    if (text) {
        try {
            auto parsed = Json::parse(*text);
            if (parsed.is_object()) state_ = std::move(parsed);
        } catch (...) {
            // Preserve the unreadable file for manual recovery.
            std::error_code ec;
            fs::copy_file(stateFile_, stateFile_.string() + ".corrupt-" + RandomHex(3),
                          fs::copy_options::overwrite_existing, ec);
        }
    }
    if (!state_.contains("settings") || !state_["settings"].is_object()) state_["settings"] = Json::object();
    Json merged = defaults_;
    for (auto it = merged.begin(); it != merged.end(); ++it) {
        if (!state_["settings"].contains(it.key())) state_["settings"][it.key()] = it.value();
    }
    // Drop obsolete keys while preserving only known settings.
    Json clean = Json::object();
    for (auto it = defaults_.begin(); it != defaults_.end(); ++it) clean[it.key()] = state_["settings"][it.key()];
    state_["settings"] = clean;
    if (!state_.contains("accounts") || !state_["accounts"].is_array()) state_["accounts"] = Json::array();
    if (!state_.contains("favorites") || !state_["favorites"].is_array()) state_["favorites"] = Json::array();
    if (!state_.contains("friends") || !state_["friends"].is_array()) state_["friends"] = Json::array();
    if (!state_.contains("histories") || !state_["histories"].is_array()) state_["histories"] = Json::array();
    if (!state_.contains("activeAccountId")) state_["activeAccountId"] = "";
    if (!state_.contains("activeInstanceId")) state_["activeInstanceId"] = "";
    state_["format"] = 1;
    EnsureFirstRunAccount();
    Save();
}

void Store::EnsureFirstRunAccount() {
    if (!state_["accounts"].empty()) {
        bool found = false;
        for (const auto& account : state_["accounts"]) {
            if (account.value("id", "") == state_.value("activeAccountId", "")) found = true;
        }
        if (!found) state_["activeAccountId"] = state_["accounts"][0].value("id", "");
        return;
    }
    Json account{
        {"id", NewAccountId()},
        {"type", "offline"},
        {"name", "Voyager"},
        {"uuid", OfflineUuid("Voyager")},
        {"hasToken", false},
        {"createdAt", NowIso()},
        {"lastUsed", ""},
        {"status", "ok"},
    };
    state_["accounts"].push_back(account);
    state_["activeAccountId"] = account["id"];
}

void Store::Save() {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    auto text = state_.dump(2);
    WriteTextAtomic(stateFile_, text);
}

Json Store::Defaults() const { return defaults_; }

Json Store::Settings() {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    return state_["settings"];
}

Json Store::UpdateSettings(const Json& patch) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    if (!patch.is_object()) throw AppError("INVALID_PARAMS", "设置更新参数无效");
    Json updated = state_["settings"];
    for (auto it = patch.begin(); it != patch.end(); ++it) {
        if (!defaults_.contains(it.key())) continue;
        if (it.key() == "memoryMinMb" || it.key() == "memoryMaxMb") {
            if (it.value().is_number()) updated[it.key()] = (int)it.value().get<double>();
        } else if (it.key() == "glassOpacity" || it.key() == "glassBlur" || it.key() == "backgroundDim" ||
                   it.key() == "backgroundBlur" || it.key() == "downloadThreads") {
            if (it.value().is_number()) updated[it.key()] = it.value().get<double>();
        } else if (it.key() == "musicVolume") {
            if (it.value().is_number()) updated[it.key()] = it.value().get<double>();
        } else {
            updated[it.key()] = it.value();
        }
    }
    ClampNumber(updated, "backgroundBlur", 0, 24);
    ClampNumber(updated, "backgroundDim", 0, 85);
    ClampNumber(updated, "glassOpacity", 15, 92);
    ClampNumber(updated, "glassBlur", 0, 44);
    ClampNumber(updated, "musicVolume", 0, 1);
    ClampNumber(updated, "downloadThreads", 1, 32);
    ClampNumber(updated, "memoryMinMb", 256, 131072);
    ClampNumber(updated, "memoryMaxMb", 512, 262144);
    int mn = updated.value("memoryMinMb", 512);
    int mx = updated.value("memoryMaxMb", 4096);
    if (mx < mn) mx = mn;
    updated["memoryMinMb"] = mn;
    updated["memoryMaxMb"] = mx;
    static const std::vector<std::string> allowedThemes = {"dark", "light", "system", "fresh", "cyberpunk", "blossom"};
    static const std::vector<std::string> allowedLayouts = {"sidebar", "rail", "top"};
    static const std::vector<std::string> allowedLanguages = {"zh-CN", "en-US", "zh-TW", "ja-JP"};
    if (std::find(allowedThemes.begin(), allowedThemes.end(), updated.value("theme", "")) == allowedThemes.end())
        updated["theme"] = "dark";
    if (std::find(allowedLayouts.begin(), allowedLayouts.end(), updated.value("layout", "")) == allowedLayouts.end())
        updated["layout"] = "sidebar";
    if (std::find(allowedLanguages.begin(), allowedLanguages.end(), updated.value("language", "")) ==
        allowedLanguages.end())
        updated["language"] = "zh-CN";
    if (updated.value("javaWindow", "") != "java") updated["javaWindow"] = "javaw";
    if (updated.value("downloadMirror", "") != "official") updated["downloadMirror"] = "bmclapi";
    if (updated.value("accent", "").size() != 7 || updated.value("accent", "")[0] != '#') updated["accent"] = "#78e0d0";
    state_["settings"] = updated;
    Save();
    return updated;
}

void Store::NormalizeInstance(Json& instance) const {
    if (!instance.is_object()) instance = Json::object();
    auto ensure = [&](const char* key, Json value) {
        if (!instance.contains(key) || instance[key].is_null()) instance[key] = std::move(value);
    };
    ensure("name", "未命名实例");
    ensure("versionId", "");
    ensure("versionType", "release");
    if (!instance.contains("loader") || !instance["loader"].is_object()) instance["loader"] = Json::object();
    ensure("loaderVersionId", "");
    if (instance["loader"].value("type", "") == "") instance["loader"]["type"] = "vanilla";
    if (!instance["loader"].contains("version")) instance["loader"]["version"] = "";
    ensure("favorite", false);
    ensure("category", "未分类");
    ensure("tags", Json::array());
    ensure("icon", "🌿");
    ensure("locked", false);
    ensure("gameDirMode", "default");
    ensure("savesIsolated", true);
    if (!instance.contains("memoryMinMb")) instance["memoryMinMb"] = nullptr;
    if (!instance.contains("memoryMaxMb")) instance["memoryMaxMb"] = nullptr;
    ensure("javaPath", "");
    ensure("javaWindow", "");
    ensure("jvmArgs", "");
    ensure("gameArgs", "");
    if (!instance.contains("replacements") || !instance["replacements"].is_object())
        instance["replacements"] = Json::object();
    ensure("authProfileId", "");
    ensure("authLocked", false);
    ensure("quickJoin", "");
    ensure("installing", false);
    ensure("playing", false);
    ensure("lastPlayed", "");
    ensure("createdAt", NowIso());
    ensure("updatedAt", NowIso());
    ensure("loaderInstalledAt", "");
    if (!instance.contains("modSources") || !instance["modSources"].is_object()) instance["modSources"] = Json::object();
    if (!instance.contains("modOrder") || !instance["modOrder"].is_array()) instance["modOrder"] = Json::array();
    if (!instance.contains("packFormat")) instance["packFormat"] = "hbc-1";
    // Custom-game-dir instances keep their user-selected .minecraft path; legacy/default
    // instances always resolve inside the launcher's own instances directory.
    if (instance.value("gameDirMode", "default") == "custom") {
        std::string custom = instance.value("gameDir", "");
        if (!custom.empty()) {
            std::error_code ec;
            fs::path path = U8Path(custom);
            if (path.is_relative()) path = fs::absolute(path, ec);
            instance["gameDir"] = PathUtf8(path.lexically_normal());
        } else {
            instance["gameDirMode"] = "default";
            instance["gameDir"] = PathUtf8(InstanceDir(instance.value("id", "")) / L".minecraft");
        }
    } else {
        instance["gameDirMode"] = "default";
        instance["gameDir"] = PathUtf8(InstanceDir(instance.value("id", "")) / L".minecraft");
    }
}

Json Store::LoadInstanceUnlocked(const fs::path& dir) {
    auto text = ReadText(dir / L"instance.json");
    if (!text) return Json();
    try {
        Json instance = Json::parse(*text);
        auto id = dir.filename().u8string();
        if (instance.value("id", "") != std::string(id.begin(), id.end())) {
            instance["id"] = std::string(id.begin(), id.end());
        }
        NormalizeInstance(instance);
        return instance;
    } catch (...) {
        return Json();
    }
}

fs::path Store::GameDir(const std::string& id) const {
    if (!id.empty() && id.find_first_of("/\\..") == std::string::npos) {
        if (auto text = ReadText(InstanceFile(id))) {
            try {
                Json instance = Json::parse(*text);
                if (instance.value("gameDirMode", "default") == "custom") {
                    auto custom = instance.value("gameDir", "");
                    if (!custom.empty()) return U8Path(custom);
                }
            } catch (...) {
                // A corrupt instance.json falls back to the safe default directory.
            }
        }
    }
    return InstanceDir(id) / L".minecraft";
}

std::vector<Json> Store::ListInstances() {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    std::vector<Json> instances;
    std::error_code ec;
    if (!fs::exists(InstancesDir(), ec)) return instances;
    for (auto& entry : fs::directory_iterator(InstancesDir(), ec)) {
        if (ec) break;
        if (!entry.is_directory(ec)) continue;
        auto instance = LoadInstanceUnlocked(entry.path());
        if (!instance.is_null()) instances.push_back(std::move(instance));
    }
    std::sort(instances.begin(), instances.end(), [](const Json& a, const Json& b) {
        return a.value("createdAt", "") > b.value("createdAt", "");
    });
    return instances;
}

bool Store::HasInstance(const std::string& id) { return !GetInstance(id).is_null(); }

Json Store::GetInstance(const std::string& id) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    if (id.empty() || id.find_first_of("/\\..") != std::string::npos) return Json();
    auto dir = InstanceDir(id);
    auto instance = LoadInstanceUnlocked(dir);
    return instance;
}

Json Store::CreateInstance(const std::string& rawName, const std::string& versionId, const std::string& versionType,
                           const Json& loader, const std::string& icon, const std::string& category, bool favorite,
                           const std::string& customGameDir) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    auto name = Trim(rawName);
    if (name.empty()) name = versionId.empty() ? "新的世界" : versionId;
    if (versionId.empty()) throw AppError("INVALID_PARAMS", "请选择 Minecraft 版本");
    std::string id = NewInstanceId();
    while (fs::exists(InstanceDir(id))) id = NewInstanceId();
    auto normalizedLoader = loader.is_object() ? loader : Json::object();
    if (normalizedLoader.value("type", "") == "") normalizedLoader["type"] = "vanilla";
    if (!normalizedLoader.contains("version") || normalizedLoader["version"].is_null())
        normalizedLoader["version"] = "";
    const bool custom = !customGameDir.empty();
    fs::path gameDir;
    if (custom) {
        gameDir = U8Path(customGameDir);
        if (gameDir.filename() != L".minecraft") throw AppError("INVALID_PARAMS", "自定义游戏目录必须命名为 .minecraft");
        if (gameDir.is_relative()) gameDir = fs::absolute(gameDir);
        gameDir = gameDir.lexically_normal();
    } else {
        gameDir = InstanceDir(id) / L".minecraft";
    }
    Json instance{
        {"id", id},
        {"name", name},
        {"versionId", versionId},
        {"versionType", versionType.empty() ? "release" : versionType},
        {"loader", normalizedLoader},
        {"loaderVersionId", ""},
        {"favorite", favorite},
        {"category", category},
        {"tags", Json::array()},
        {"icon", icon.empty() ? "🌿" : icon},
        {"locked", false},
        {"memoryMinMb", nullptr},
        {"memoryMaxMb", nullptr},
        {"javaPath", ""},
        {"javaWindow", ""},
        {"jvmArgs", ""},
        {"gameArgs", ""},
        {"replacements", Json::object()},
        {"authProfileId", ""},
        {"authLocked", false},
        {"quickJoin", ""},
        {"installing", true},
        {"playing", false},
        {"lastPlayed", ""},
        {"createdAt", NowIso()},
        {"updatedAt", NowIso()},
        {"loaderInstalledAt", ""},
        {"modSources", Json::object()},
        {"modOrder", Json::array()},
        {"packFormat", "hbc-1"},
        {"gameDirMode", custom ? "custom" : "default"},
        {"gameDir", PathUtf8(gameDir)},
        {"savesIsolated", true},
    };
    EnsureDir(InstanceDir(id));
    EnsureDir(gameDir);
    for (const auto& sub : {"mods", "resourcepacks", "shaderpacks", "saves", "config", "logs"})
        EnsureDir(gameDir / Wide(sub));
    SaveInstance(instance);
    Save();
    return GetInstance(id);
}

Json Store::SaveInstance(Json instance) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    auto id = instance.value("id", "");
    if (id.empty() || id.find_first_of("/\\..") != std::string::npos)
        throw AppError("INVALID_PARAMS", "实例 ID 无效");
    NormalizeInstance(instance);
    instance["updatedAt"] = NowIso();
    EnsureDir(InstanceDir(id));
    fs::path gameDir = instance.value("gameDirMode", "default") == "custom"
                           ? U8Path(instance.value("gameDir", ""))
                           : InstanceDir(id) / L".minecraft";
    EnsureDir(gameDir);
    if (!WriteTextAtomic(InstanceFile(id), instance.dump(2)))
        throw AppError("IO_ERROR", "无法保存实例配置");
    return instance;
}

void Store::DeleteInstance(const std::string& id, bool deleteFiles) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    auto instance = GetInstance(id);
    if (!instance.is_null() && instance.value("playing", false))
        throw AppError("INSTANCE_RUNNING", "实例正在运行，请先关闭游戏");
    fs::path customGameDir;
    if (!instance.is_null() && instance.value("gameDirMode", "") == "custom") {
        customGameDir = U8Path(instance.value("gameDir", ""));
    }
    std::error_code ec;
    fs::remove(InstanceFile(id), ec);
    if (deleteFiles) {
        RemoveTreeQuiet(InstanceDir(id));
        // Only remove the dedicated .minecraft folder we created for this instance.
        // The user's chosen parent folder and unrelated files are never deleted.
        if (!customGameDir.empty() && customGameDir.filename() == L".minecraft" && customGameDir.parent_path() != customGameDir) {
            std::error_code sec;
            auto canon = fs::weakly_canonical(customGameDir, sec);
            auto rootCanon = fs::weakly_canonical(dataDir_, sec);
            if (!sec && !canon.empty() && canon != rootCanon) RemoveTreeQuiet(canon);
        }
    }
    if (state_.value("activeInstanceId", "") == id) {
        auto instances = ListInstances();
        state_["activeInstanceId"] = instances.empty() ? "" : instances[0].value("id", "");
    }
    Save();
}

std::string Store::ActiveInstanceId() {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    auto id = state_.value("activeInstanceId", "");
    if (!id.empty() && HasInstance(id)) return id;
    auto instances = ListInstances();
    if (instances.empty()) {
        if (!id.empty()) {
            state_["activeInstanceId"] = "";
            Save();
        }
        return "";
    }
    state_["activeInstanceId"] = instances[0].value("id", "");
    Save();
    return state_["activeInstanceId"].get<std::string>();
}

void Store::SetActiveInstance(const std::string& id) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    if (!id.empty() && !HasInstance(id)) throw AppError("NOT_FOUND", "实例不存在");
    state_["activeInstanceId"] = id;
    Save();
}

std::vector<Json> Store::Accounts() {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    std::vector<Json> out;
    for (const auto& a : state_["accounts"]) out.push_back(a);
    return out;
}

std::string Store::ActiveAccountId() {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    return state_.value("activeAccountId", "");
}

void Store::SetActiveAccount(const std::string& id) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    if (id.empty() || FindAccountUnlocked(id).empty()) throw AppError("NOT_FOUND", "账户不存在");
    state_["activeAccountId"] = id;
    Save();
}

Json Store::AddAccount(Json account, bool activate) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    if (!account.contains("id") || account["id"].get<std::string>().empty()) account["id"] = NewAccountId();
    if (!account.contains("createdAt")) account["createdAt"] = NowIso();
    // Replace an account with the same id (token refresh).
    bool replaced = false;
    for (auto& existing : state_["accounts"]) {
        if (existing.value("id", "") == account.value("id", "")) {
            existing = account;
            replaced = true;
            break;
        }
    }
    if (!replaced) state_["accounts"].push_back(account);
    if (activate || state_.value("activeAccountId", "").empty()) state_["activeAccountId"] = account["id"];
    Save();
    return account;
}

void Store::ReplaceAccounts(const Json& accounts) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    state_["accounts"] = accounts;
    Save();
}

void Store::RemoveAccount(const std::string& id) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    Json kept = Json::array();
    for (const auto& a : state_["accounts"])
        if (a.value("id", "") != id) kept.push_back(a);
    state_["accounts"] = kept;
    if (state_.value("activeAccountId", "") == id) {
        state_["activeAccountId"] = kept.empty() ? "" : kept[0].value("id", "");
    }
    // Clear instance auth references to the removed account.
    for (const auto& summary : ListInstances()) {
        if (summary.value("authProfileId", "") == id) {
            Json inst = GetInstance(summary.value("id", ""));
            if (!inst.is_null()) {
                inst["authProfileId"] = "";
                inst["authLocked"] = false;
                SaveInstance(inst);
            }
        }
    }
    Save();
}

Json Store::FindAccountUnlocked(const std::string& id) {
    for (const auto& a : state_["accounts"])
        if (a.value("id", "") == id) return a;
    return Json();
}

std::optional<Json> Store::FindAccount(const std::string& id) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    auto a = FindAccountUnlocked(id);
    if (a.is_null()) return std::nullopt;
    return a;
}

void Store::SaveAccounts() { Save(); }

std::vector<std::string> Store::Favorites() {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    std::vector<std::string> out;
    for (const auto& f : state_["favorites"])
        if (f.is_string()) out.push_back(f.get<std::string>());
    return out;
}

bool Store::ToggleFavorite(const std::string& key) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    auto it = std::find(state_["favorites"].begin(), state_["favorites"].end(), key);
    bool now = false;
    if (it == state_["favorites"].end()) {
        state_["favorites"].push_back(key);
        now = true;
    } else {
        state_["favorites"].erase(it);
    }
    Save();
    return now;
}

bool Store::IsFavorite(const std::string& key) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    return std::find(state_["favorites"].begin(), state_["favorites"].end(), key) != state_["favorites"].end();
}

Json Store::Friends() {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    return state_["friends"];
}

void Store::SetFriends(const Json& friends) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    state_["friends"] = friends;
    Save();
}

Json Store::Histories() {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    return state_["histories"];
}

void Store::AddHistory(const Json& report) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    auto histories = state_["histories"];
    histories.insert(histories.begin(), report);
    while (histories.size() > 80) histories.erase(histories.end() - 1);
    state_["histories"] = histories;
    Save();
}

void Store::Log(const std::string& level, const std::string& scope, const std::string& message) {
    AddLauncherLog("[" + NowIso() + "] [" + level + "] [" + scope + "] " + message);
}

void Store::AddLauncherLog(const std::string& line) {
    std::lock_guard<std::mutex> lock(ioMutex_);
    EnsureDir(LogsDir());
    std::ofstream out(LogsDir() / L"launcher.log", std::ios::app | std::ios::binary);
    if (out) {
        out << line;
        if (line.empty() || line.back() != '\n') out << "\n";
    }
}

} // namespace hbc
