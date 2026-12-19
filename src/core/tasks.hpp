#pragma once

#include "errors.hpp"
#include "util.hpp"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace hbc {

class TaskManager;

class TaskContext {
public:
    bool Cancelled() const;
    void ThrowIfCancelled();
    void SetDetail(const std::string& detail);
    void SetIndeterminate(bool indeterminate = true);
    void SetProgress(uint64_t done, uint64_t total);
    void SetProgress(double fraction);
    void Log(const std::string& line);
    void SetResult(const Json& result);
    const std::string& Id() const { return id_; }
    const std::string& InstanceId() const { return instanceId_; }

private:
    friend class TaskManager;
    TaskManager* manager_ = nullptr;
    std::shared_ptr<struct TaskJob> job_;
    std::string id_;
    std::string instanceId_;
};

using TaskFunction = std::function<void(TaskContext&)>;
using EventEmitter = std::function<void(const std::string&, const Json&)>;

class TaskManager {
public:
    explicit TaskManager(EventEmitter emitter, int workers = 3);
    ~TaskManager();

    void SetEmitter(EventEmitter emitter);
    std::string Start(const std::string& type, const std::string& title, TaskFunction fn,
                      const std::string& instanceId = "");
    Json List();
    Json Get(const std::string& id);
    bool Cancel(const std::string& id);
    void CancelAll();
    bool WaitAll(int timeoutMs = 0);
    void Shutdown();

private:
    friend class TaskContext;
    friend struct TaskJob;
    EventEmitter emitter_;
    std::mutex mutex_;
    std::condition_variable cv_;
    std::deque<std::shared_ptr<TaskJob>> queue_;
    std::vector<std::shared_ptr<TaskJob>> jobs_;
    std::vector<std::thread> workers_;
    bool stopping_ = false;
    int active_ = 0;

    void WorkerLoop();
    void EmitUnlocked(const std::string& event, const Json& data);
    void Emit(const std::string& event, const Json& data);
    void UpdateJob(TaskContext& ctx, const std::function<void(Json&)>& fn, bool forceEmit = false);
    void SetDetail(TaskContext& ctx, const std::string& detail);
    void SetIndeterminate(TaskContext& ctx, bool value);
    void SetProgress(TaskContext& ctx, uint64_t done, uint64_t total);
    void SetProgressFraction(TaskContext& ctx, double fraction);
    void AddLog(TaskContext& ctx, const std::string& line);
    void SetResult(TaskContext& ctx, const Json& result);
};

} // namespace hbc
