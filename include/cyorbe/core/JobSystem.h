#pragma once

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <span>
#include <thread>
#include <vector>

namespace cyorbe {

/// Abstract job system interface allowing Cyngine or custom engines to plug their own thread pool.
class IJobSystem {
public:
    virtual ~IJobSystem() = default;

    [[nodiscard]] virtual uint32_t workerCount() const noexcept = 0;
    [[nodiscard]] virtual uint32_t currentWorkerIndex() const noexcept = 0;

    /// Executes fn(begin, end, workerIdx) over [0, count) partitioned into slices of at least grainSize.
    virtual void parallelFor(
        uint32_t count,
        uint32_t grainSize,
        const std::function<void(uint32_t begin, uint32_t end, uint32_t workerIdx)>& fn) = 0;

    /// Executes an independent batch of tasks in parallel and blocks until all complete.
    virtual void executeBatch(std::span<const std::function<void(uint32_t workerIdx)>> tasks) = 0;
};

/// Single-threaded deterministic inline job system (zero threads spawned).
class InlineJobSystem final : public IJobSystem {
public:
    [[nodiscard]] uint32_t workerCount() const noexcept override { return 1; }
    [[nodiscard]] uint32_t currentWorkerIndex() const noexcept override { return 0; }

    void parallelFor(
        uint32_t count,
        uint32_t grainSize,
        const std::function<void(uint32_t begin, uint32_t end, uint32_t workerIdx)>& fn) override;

    void executeBatch(std::span<const std::function<void(uint32_t workerIdx)>> tasks) override;
};

/// Default multi-threaded work-stealing job system (C++20 STL only).
/// Worker 0 is the calling thread; workers 1..(workerCount-1) are background threads.
class WorkStealingJobSystem final : public IJobSystem {
public:
    /// If numWorkers == 0, uses std::thread::hardware_concurrency() (minimum 1).
    explicit WorkStealingJobSystem(uint32_t numWorkers = 0);
    ~WorkStealingJobSystem() override;

    WorkStealingJobSystem(const WorkStealingJobSystem&) = delete;
    WorkStealingJobSystem& operator=(const WorkStealingJobSystem&) = delete;

    [[nodiscard]] uint32_t workerCount() const noexcept override { return workerCount_; }
    [[nodiscard]] uint32_t currentWorkerIndex() const noexcept override;

    void parallelFor(
        uint32_t count,
        uint32_t grainSize,
        const std::function<void(uint32_t begin, uint32_t end, uint32_t workerIdx)>& fn) override;

    void executeBatch(std::span<const std::function<void(uint32_t workerIdx)>> tasks) override;

private:
    struct TaskItem {
        std::function<void(uint32_t workerIdx)> fn;
        std::atomic<uint32_t>* remaining{nullptr};
    };

    struct WorkerQueue {
        std::mutex mutex;
        std::deque<TaskItem> deque;
    };

    bool popLocalOrSteal(uint32_t workerIdx, TaskItem& outTask);
    void workerLoop(uint32_t workerIdx);

    uint32_t workerCount_{1};
    std::vector<std::unique_ptr<WorkerQueue>> queues_;
    std::vector<std::thread> threads_;

    void run(TaskItem& task, uint32_t workerIdx);

    std::mutex wakeMutex_;
    std::condition_variable wakeCv_; ///< Workers without a task: one was queued.
    std::condition_variable doneCv_; ///< Callers at the end of a batch: it is over, or a task was queued.
    std::atomic<bool> stop_{false};
    /// Tasks in the queues, not those that run: a thread has nothing to do while others finish theirs.
    /// Counted before they are queued, so never below what is there.
    std::atomic<uint64_t> queuedTasks_{0};
};

} // namespace cyorbe
