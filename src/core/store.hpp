#pragma once

#include "errors.hpp"
#include "util.hpp"

#include <mutex>
#include <optional>
#include <string>
#include <vector>

namespace hbc {

class Store {
public:
    explicit Store(const fs::path& dataDir);

    void Load();
    void Save();

    const fs::path& Root() const { return dataDir_; }
    fs::path InstancesDir() const { return dataDir_ / L"instances"; }
    fs::path SharedDir() const { return dataDir_ / L"shared"; }
    fs::path LogsDir() const { return dataDir_ / L"logs"; }
    fs::path CacheDir() const { return dataDir_ / L"cache"; }
    fs::path ExportsDir() const { return dataDir_ / L"exports"; }
    fs::path BackgroundsDir() const { return dataDir_ / L"backgrounds"; }
    fs::path MusicDir() const { return dataDir_ / L"music"; }
    fs::path UploadsDir() const { return dataDir_ / L"uploads"; }
    fs::path InstanceDir(const std::string& id) const { return InstancesDir() / Wide(id); }
    // Resolves a custom .minecraft directory when the instance uses gameDirMode=custom.
    fs::path GameDir(const std::string& id) const;
    fs::path InstanceFile(const std::string& id) const { return InstanceDir(id) / L"instance.json"; }
    fs::path AuthlibInjectorPath() const { return dataDir_ / L"authlib-injector.jar"; }

    Json Defaults() const;
    Json Settings();
    Json UpdateSettings(const Json& patch);

    std::vector<Json> ListInstances();
    Json GetInstance(const std::string& id);
    bool HasInstance(const std::string& id);
    Json CreateInstance(const std::string& name, const std::string& versionId, const std::string& versionType,
                        const Json& loader, const std::string& icon, const std::string& category, bool favorite,
                        const std::string& customGameDir = "");
    Json SaveInstance(Json instance);
    void DeleteInstance(const std::string& id, bool deleteFiles);
    std::string ActiveInstanceId();
    void SetActiveInstance(const std::string& id);

    std::vector<Json> Accounts();
    std::string ActiveAccountId();
    void SetActiveAccount(const std::string& id);
    Json AddAccount(Json account, bool activate);
    void ReplaceAccounts(const Json& accounts);
    void RemoveAccount(const std::string& id);
    std::optional<Json> FindAccount(const std::string& id);
    void SaveAccounts();

    std::vector<std::string> Favorites();
    bool ToggleFavorite(const std::string& key);
    bool IsFavorite(const std::string& key);

    Json Friends();
    void SetFriends(const Json& friends);
    Json Histories();
    void AddHistory(const Json& report);

    // Logs (never call from inside a tight high-frequency loop without throttling).
    void Log(const std::string& level, const std::string& scope, const std::string& message);
    void AddLauncherLog(const std::string& line);

    std::mutex& IoMutex() { return ioMutex_; }

    static std::string NewAccountId() { return "acc-" + NewId(6); }
    static std::string NewInstanceId() { return "inst-" + NewId(6); }

private:
    mutable std::recursive_mutex mutex_;
    std::mutex ioMutex_;
    fs::path dataDir_;
    fs::path stateFile_;
    Json state_;
    Json defaults_;

    void NormalizeInstance(Json& instance) const;
    Json LoadInstanceUnlocked(const fs::path& dir);
    Json FindAccountUnlocked(const std::string& id);
    void EnsureFirstRunAccount();
};

} // namespace hbc
