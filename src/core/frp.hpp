#pragma once

#include "errors.hpp"
#include "util.hpp"

#include <memory>
#include <mutex>
#include <unordered_map>

namespace hbc {

class FrpManager {
public:
    explicit FrpManager(fs::path dataDir);
    ~FrpManager();
    Json Call(const std::string& id, int port, const Json& params, DWORD serverPid = 0);
    void Stop(const std::string& id);

private:
    struct Tunnel;
    fs::path root_;
    std::mutex mutex_;
    std::unordered_map<std::string, std::unique_ptr<Tunnel>> tunnels_;
};

} // namespace hbc
