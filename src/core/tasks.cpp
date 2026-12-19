#include "tasks.hpp"

#include <algorithm>
#include <cmath>

namespace hbc {

struct TaskJob {
    std::string id;
    Json task;
    TaskFunction fn;
    std::atomic<bool> cancel{false};
    std::chrono::steady_clock::time_point lastTick{};
    std::chrono::steady_clock::time_point lastEmit{};
    uint64_t lastBytes = 0;
    double speedBps = 0;
};

TaskManager::TaskManager(EventEmitter emitter, int workers) : emitter_(std::move(emitter)) {
    for (int i = 0; i < workers; ++i) workers_.emplace_back([this] { WorkerLoop(); });
}

TaskManager::~TaskManager() { Shutdown(); }

void TaskManager::SetEmitter(EventEmitter emitter) {
    std::lock_guard<std::mutex> lock(mutex_);
    emitter_ = std::move(emitter);
}

void TaskManager::Emit(const std::string& event, const Json& data) {
    EventEmitter emitter;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        emitter = emitter_;
    }
    if (emitter) emitter(event, data);
}

std::string TaskManager::Start(const std::string& type, const std::string& title, TaskFunction fn,
                               const std::string& instanceId) {
    auto job = std::make_shared<TaskJob>();
    auto now = NowIso();
    job->id = "task-" + NewId(6);
    job->fn = std::move(fn);
    job->task = Json{
        {"id", job->id},
        {"type", type},
        {"title", title},
        {"detail", ""},
        {"status", "queued"},
        {"progress", 0.0},
        {"bytesDone", 0},
        {"bytesTotal", 0},
        {"speedBps", 0.0},
        {"etaSec", 0},
        {"indeterminate", false},
        {"createdAt", now},
        {"updatedAt", now},
        {"instanceId", instanceId},
        {"logs", Json::array()},
    };
    Json snapshot;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (stopping_) throw AppError("SHUTTING_DOWN", "应用正在退出，无法创建新任务");
        jobs_.push_back(job);
        queue_.push_back(job);
        snapshot = job->task;
    }
    cv_.notify_one();
    Emit("task.updated", snapshot);
    return job->id;
}

Json TaskManager::List() {
    std::lock_guard<std::mutex> lock(mutex_);
    Json out = Json::array();
    for (const auto& job : jobs_) out.push_back(job->task);
    return out;
}

Json TaskManager::Get(const std::string& id) {
    std::lock_guard<std::mutex> lock(mutex_);
    for (const auto& job : jobs_)
        if (job->id == id) return job->task;
    return Json();
}

bool TaskManager::Cancel(const std::string& id) {
    Json snapshot;
    bool emit = false;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        for (const auto& job : jobs_) {
            if (job->id != id) continue;
            auto status = job->task.value("status", "");
            if (status == "completed" || status == "failed" || status == "cancelled") return false;
            job->cancel = true;
            if (status == "queued") {
                job->task["status"] = "cancelled";
                job->task["detail"] = "已取消";
                job->task["updatedAt"] = NowIso();
                snapshot = job->task;
                emit = true;
            }
            break;
        }
    }
    if (emit) Emit("task.updated", snapshot);
    return emit || true;
}

void TaskManager::CancelAll() {
    std::vector<Json> snapshots;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        for (const auto& job : jobs_) {
            auto status = job->task.value("status", "");
            if (status == "queued" || status == "running") {
                job->cancel = true;
                if (status == "queued") {
                    job->task["status"] = "cancelled";
                    job->task["detail"] = "已取消";
                    job->task["updatedAt"] = NowIso();
                    snapshots.push_back(job->task);
                }
            }
        }
    }
    for (const auto& snapshot : snapshots) Emit("task.updated", snapshot);
}

bool TaskManager::WaitAll(int timeoutMs) {
    std::unique_lock<std::mutex> lock(mutex_);
    auto ready = [this] { return active_ == 0 && queue_.empty(); };
    if (timeoutMs <= 0) {
        cv_.wait(lock, ready);
        return true;
    }
    return cv_.wait_for(lock, std::chrono::milliseconds(timeoutMs), ready);
}

void TaskManager::Shutdown() {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (stopping_) return;
        stopping_ = true;
        for (const auto& job : jobs_) job->cancel = true;
    }
    cv_.notify_all();
    for (auto& worker : workers_)
        if (worker.joinable()) worker.join();
    workers_.clear();
}

void TaskManager::UpdateJob(TaskContext& ctx, const std::function<void(Json&)>& fn, bool forceEmit) {
    Json snapshot;
    bool emit = false;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        auto& job = *ctx.job_;
        fn(job.task);
        job.task["updatedAt"] = NowIso();
        auto now = std::chrono::steady_clock::now();
        auto status = job.task.value("status", "");
        bool terminal = status == "completed" || status == "failed" || status == "cancelled";
        if (forceEmit || terminal ||
            std::chrono::duration_cast<std::chrono::milliseconds>(now - job.lastEmit).count() >= 110) {
            job.lastEmit = now;
            snapshot = job.task;
            emit = true;
        }
    }
    if (emit) Emit("task.updated", snapshot);
}

void TaskManager::SetDetail(TaskContext& ctx, const std::string& detail) {
    UpdateJob(ctx, [&](Json& task) { task["detail"] = detail; });
}

void TaskManager::SetIndeterminate(TaskContext& ctx, bool value) {
    UpdateJob(ctx, [&](Json& task) { task["indeterminate"] = value; }, true);
}

void TaskManager::SetProgress(TaskContext& ctx, uint64_t done, uint64_t total) {
    UpdateJob(ctx, [&](Json& task) {
        auto& job = *ctx.job_;
        auto now = std::chrono::steady_clock::now();
        double dt = std::chrono::duration_cast<std::chrono::duration<double>>(now - job.lastTick).count();
        if (dt >= 0.25) {
            double inst = done >= job.lastBytes ? (double)(done - job.lastBytes) / dt : 0.0;
            job.speedBps = job.speedBps <= 0 ? inst : job.speedBps * 0.55 + inst * 0.45;
            job.lastTick = now;
            job.lastBytes = done;
        }
        task["bytesDone"] = done;
        task["bytesTotal"] = total;
        task["indeterminate"] = total == 0;
        task["progress"] = total > 0 ? std::min(1.0, (double)done / (double)total) : 0.0;
        task["speedBps"] = job.speedBps;
        task["etaSec"] = job.speedBps > 1 && total > done ? (int)std::ceil((double)(total - done) / job.speedBps) : 0;
    });
}

void TaskManager::SetProgressFraction(TaskContext& ctx, double fraction) {
    fraction = std::max(0.0, std::min(1.0, fraction));
    UpdateJob(ctx, [&](Json& task) {
        task["progress"] = fraction;
        task["indeterminate"] = false;
    });
}

void TaskManager::AddLog(TaskContext& ctx, const std::string& line) {
    UpdateJob(ctx, [&](Json& task) {
        auto& logs = task["logs"];
        logs.push_back(line);
        while (logs.size() > 120) logs.erase(logs.begin());
    });
}

void TaskManager::SetResult(TaskContext& ctx, const Json& result) {
    UpdateJob(ctx, [&](Json& task) { task["result"] = result; }, true);
}

void TaskManager::WorkerLoop() {
    for (;;) {
        std::shared_ptr<TaskJob> job;
        {
            std::unique_lock<std::mutex> lock(mutex_);
            cv_.wait(lock, [this] { return stopping_ || !queue_.empty(); });
            if (stopping_) return;
            job = queue_.front();
            queue_.pop_front();
        }
        if (job->cancel) {
            Json snapshot;
            {
                std::lock_guard<std::mutex> lock(mutex_);
                job->task["status"] = "cancelled";
                job->task["detail"] = "已取消";
                job->task["updatedAt"] = NowIso();
                snapshot = job->task;
                ++active_;
            }
            Emit("task.updated", snapshot);
            {
                std::lock_guard<std::mutex> lock(mutex_);
                --active_;
            }
            cv_.notify_all();
            continue;
        }
        Json started;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            ++active_;
            job->task["status"] = "running";
            job->task["updatedAt"] = NowIso();
            job->lastTick = std::chrono::steady_clock::now();
            job->lastBytes = (uint64_t)job->task.value("bytesDone", 0LL);
            started = job->task;
        }
        Emit("task.updated", started);

        TaskContext ctx;
        ctx.manager_ = this;
        ctx.job_ = job;
        ctx.id_ = job->id;
        ctx.instanceId_ = job->task.value("instanceId", "");
        bool cancelled = false;
        std::string error;
        try {
            job->fn(ctx);
        } catch (const AppError& e) {
            cancelled = e.code == "CANCELLED";
            if (!cancelled) error = e.what();
        } catch (const std::exception& e) {
            error = e.what();
        } catch (...) {
            error = "未知错误";
        }
        if (job->cancel && error.empty() && !cancelled) cancelled = true;

        Json terminal;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (cancelled) {
                job->task["status"] = "cancelled";
                job->task["detail"] = "已取消";
            } else if (!error.empty()) {
                job->task["status"] = "failed";
                job->task["error"] = error;
                job->task["detail"] = error;
                auto& logs = job->task["logs"];
                logs.push_back("错误: " + error);
                while (logs.size() > 120) logs.erase(logs.begin());
            } else {
                job->task["status"] = "completed";
                job->task["progress"] = 1.0;
                if (job->task.value("bytesTotal", 0LL) > 0)
                    job->task["bytesDone"] = job->task.value("bytesTotal", 0LL);
                job->task["updatedAt"] = NowIso();
            }
            job->task["updatedAt"] = NowIso();
            terminal = job->task;
            --active_;
        }
        Emit("task.updated", terminal);
        cv_.notify_all();
    }
}

bool TaskContext::Cancelled() const { return job_ && job_->cancel.load(); }

void TaskContext::ThrowIfCancelled() {
    if (Cancelled()) throw AppError("CANCELLED", "任务已取消");
}

void TaskContext::SetDetail(const std::string& detail) {
    if (manager_) manager_->SetDetail(*this, detail);
}

void TaskContext::SetIndeterminate(bool indeterminate) {
    if (manager_) manager_->SetIndeterminate(*this, indeterminate);
}

void TaskContext::SetProgress(uint64_t done, uint64_t total) {
    if (manager_) manager_->SetProgress(*this, done, total);
}

void TaskContext::SetProgress(double fraction) {
    if (manager_) manager_->SetProgressFraction(*this, fraction);
}

void TaskContext::Log(const std::string& line) {
    if (manager_) manager_->AddLog(*this, line);
}

void TaskContext::SetResult(const Json& result) {
    if (manager_) manager_->SetResult(*this, result);
}

} // namespace hbc
