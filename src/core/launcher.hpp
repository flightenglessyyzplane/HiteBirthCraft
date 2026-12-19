#pragma once

#include "errors.hpp"
#include "store.hpp"
#include "tasks.hpp"
#include "util.hpp"
#include "versions.hpp"

#include <atomic>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

namespace hbc {

struct RunningGame {
    std::string instanceId;
    DWORD pid = 0;
    HANDLE process = nullptr;
    HANDLE readPipe = nullptr;
    fs::path logPath;
    std::atomic<bool> exited{false};
};

class Launcher {
public:
    using AccountPreparer = std::function<Json(const std::string&)>;
    using ExitAnalyzer = std::function<Json(const std::string&, int)>;

    Launcher(std::shared_ptr<Store> store, std::shared_ptr<Versions> versions, EventEmitter emitter,
             AccountPreparer prepareAccount, ExitAnalyzer analyzeOnExit);
    ~Launcher();

    void SetEmitter(EventEmitter emitter);
    void SetCallbacks(AccountPreparer prepareAccount, ExitAnalyzer analyzeOnExit);

    // Starts Minecraft. Throws AppError with a stable code on any precondition failure.
    Json Launch(const std::string& instanceId);
    bool Kill(const std::string& instanceId);
    bool IsRunning(const std::string& instanceId);
    std::vector<std::string> RunningInstances();
    Json LastLaunchInfo(const std::string& instanceId);
    void Shutdown();

    // Pure helper used by tests and diagnostics.
    Json BuildLaunchSpec(const std::string& instanceId);

private:
    std::shared_ptr<Store> store_;
    std::shared_ptr<Versions> versions_;
    EventEmitter emitter_;
    AccountPreparer prepareAccount_;
    ExitAnalyzer analyzeOnExit_;
    std::mutex mutex_;
    std::unordered_map<std::string, std::shared_ptr<RunningGame>> running_;
    std::unordered_map<std::string, Json> lastInfo_;
    std::atomic<bool> shuttingDown_{false};
    std::mutex emitMutex_;

    void Emit(const std::string& event, const Json& data);
};

} // namespace hbc
