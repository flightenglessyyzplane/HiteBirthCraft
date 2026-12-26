#pragma once

#include "errors.hpp"
#include "tasks.hpp"
#include "util.hpp"

#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>

namespace hbc {

class FrpManager;

// Vanilla release server lifecycle manager. Call methods from API worker threads;
// List/Logs are safe to poll concurrently with process output.
class ServerManager {
public:
    explicit ServerManager(fs::path dataDir);
    ~ServerManager();
    ServerManager(const ServerManager&) = delete;
    ServerManager& operator=(const ServerManager&) = delete;

    Json List();
    Json Create(const Json& input, TaskContext& ctx);
    Json Start(const std::string& id);
    Json Stop(const std::string& id);
    Json Logs(const std::string& id, size_t after = 0);
    Json OpenFolder(const std::string& id);
    Json Properties(const Json& input);
    Json Tunnel(const Json& input);

private:
    struct Server;
    fs::path dataDir_;
    fs::path root_;
    std::unique_ptr<FrpManager> frp_;
    std::mutex createMutex_;
    mutable std::mutex mutex_;
    std::unordered_map<std::string, std::shared_ptr<Server>> servers_;
    std::unordered_map<std::string, fs::path> customLocations_;

    std::shared_ptr<Server> Find(const std::string& id);
    std::shared_ptr<Server> LoadServerAt(const fs::path& dir, const std::string& expectedId);
    bool SaveLocations();
    Json StartServer(const std::shared_ptr<Server>& server, TaskContext* ctx);
    Json Describe(const std::shared_ptr<Server>& server);
    void Load();
};

} // namespace hbc
