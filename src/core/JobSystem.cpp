#include "diagnostics/Trace.h"
#include "cyorbe/core/JobSystem.h"

#include <algorithm>

namespace cyorbe {

namespace {
thread_local uint32_t gCurrentWorkerIndex = 0u;
} // namespace

void InlineJobSystem::parallelFor(
    uint32_t count,
    uint32_t grainSize,
    const std::function<void(uint32_t begin, uint32_t end, uint32_t workerIdx)>& fn) {
    CYORBE_TRACE_SCOPE("CyOrbe.Jobs.InlineParallelFor");
    if (count == 0u || !fn) {
        return;
    }
    const uint32_t step = std::max(1u, grainSize);
    for (uint32_t begin = 0u; begin < count; begin += step) {
        const uint32_t end = std::min(count, begin + step);
        fn(begin, end, 0u);
    }
}

void InlineJobSystem::executeBatch(std::span<const std::function<void(uint32_t workerIdx)>> tasks) {
    CYORBE_TRACE_SCOPE("CyOrbe.Jobs.InlineBatch");
    for (const auto& task : tasks) {
        if (task) {
            task(0u);
        }
    }
}

WorkStealingJobSystem::WorkStealingJobSystem(uint32_t numWorkers) {
    if (numWorkers == 0u) {
        const uint32_t hc = std::thread::hardware_concurrency();
        workerCount_ = hc > 0u ? hc : 1u;
    } else {
        workerCount_ = numWorkers;
    }

    queues_.reserve(workerCount_);
    for (uint32_t i = 0u; i < workerCount_; ++i) {
        queues_.push_back(std::make_unique<WorkerQueue>());
    }

    if (workerCount_ > 1u) {
        threads_.reserve(workerCount_ - 1u);
        for (uint32_t i = 1u; i < workerCount_; ++i) {
            threads_.emplace_back([this, i]() { workerLoop(i); });
        }
    }
}

WorkStealingJobSystem::~WorkStealingJobSystem() {
    {
        std::lock_guard<std::mutex> lock(wakeMutex_);
        stop_.store(true, std::memory_order_release);
    }
    wakeCv_.notify_all();
    for (auto& t : threads_) {
        if (t.joinable()) {
            t.join();
        }
    }
}

uint32_t WorkStealingJobSystem::currentWorkerIndex() const noexcept {
    return gCurrentWorkerIndex < workerCount_ ? gCurrentWorkerIndex : 0u;
}

bool WorkStealingJobSystem::popLocalOrSteal(uint32_t workerIdx, TaskItem& outTask) {
    // Try own deque (LIFO for cache locality)
    {
        auto& q = *queues_[workerIdx];
        std::lock_guard<std::mutex> lock(q.mutex);
        if (!q.deque.empty()) {
            outTask = std::move(q.deque.back());
            q.deque.pop_back();
            queuedTasks_.fetch_sub(1u, std::memory_order_relaxed);
            return true;
        }
    }

    // Steal from other workers (FIFO from front)
    for (uint32_t offset = 1u; offset < workerCount_; ++offset) {
        const uint32_t victim = (workerIdx + offset) % workerCount_;
        auto& q = *queues_[victim];
        std::unique_lock<std::mutex> lock(q.mutex, std::try_to_lock);
        if (lock.owns_lock() && !q.deque.empty()) {
            outTask = std::move(q.deque.front());
            q.deque.pop_front();
            queuedTasks_.fetch_sub(1u, std::memory_order_relaxed);
            return true;
        }
    }

    return false;
}

void WorkStealingJobSystem::run(TaskItem& task, uint32_t workerIdx) {
    if (task.fn) {
        CYORBE_TRACE_SCOPE("CyOrbe.Jobs.Task");
        task.fn(workerIdx);
    }
    // The counter belongs to the caller of the batch, which may return as soon as it reads 0.
    if (task.remaining != nullptr && task.remaining->fetch_sub(1u, std::memory_order_acq_rel) == 1u) {
        { std::lock_guard<std::mutex> lock(wakeMutex_); } // between the caller's last look and its sleep
        doneCv_.notify_all();
    }
}

void WorkStealingJobSystem::workerLoop(uint32_t workerIdx) {
    gCurrentWorkerIndex = workerIdx;
    CYORBE_TRACE_THREAD("CyOrbe worker");

    while (true) {
        TaskItem task{};
        if (popLocalOrSteal(workerIdx, task)) {
            run(task, workerIdx);
            continue;
        }

        std::unique_lock<std::mutex> lock(wakeMutex_);
        wakeCv_.wait(lock, [this]() {
            return stop_.load(std::memory_order_acquire) ||
                   queuedTasks_.load(std::memory_order_acquire) > 0u;
        });

        if (stop_.load(std::memory_order_acquire) &&
            queuedTasks_.load(std::memory_order_acquire) == 0u) {
            break;
        }
    }
}

void WorkStealingJobSystem::parallelFor(
    uint32_t count,
    uint32_t grainSize,
    const std::function<void(uint32_t begin, uint32_t end, uint32_t workerIdx)>& fn) {
    CYORBE_TRACE_SCOPE("CyOrbe.Jobs.ParallelFor");
    if (count == 0u || !fn) {
        return;
    }

    const uint32_t step = std::max(1u, grainSize);
    if (workerCount_ <= 1u || count <= step) {
        for (uint32_t begin = 0u; begin < count; begin += step) {
            const uint32_t end = std::min(count, begin + step);
            fn(begin, end, 0u);
        }
        return;
    }

    const uint32_t numSlices = (count + step - 1u) / step;
    std::vector<std::function<void(uint32_t)>> tasks;
    tasks.reserve(numSlices);
    for (uint32_t s = 0u; s < numSlices; ++s) {
        const uint32_t begin = s * step;
        const uint32_t end = std::min(count, begin + step);
        tasks.emplace_back([&fn, begin, end](uint32_t workerIdx) {
            fn(begin, end, workerIdx);
        });
    }
    executeBatch(tasks);
}

void WorkStealingJobSystem::executeBatch(std::span<const std::function<void(uint32_t workerIdx)>> tasks) {
    CYORBE_TRACE_SCOPE("CyOrbe.Jobs.Batch");
    CYORBE_TRACE_VALUE(trace::TaskCount, tasks.size());
    if (tasks.empty()) {
        return;
    }

    if (workerCount_ <= 1u || tasks.size() == 1u) {
        for (const auto& task : tasks) {
            if (task) {
                task(0u);
            }
        }
        return;
    }

    const uint32_t callerWorker = currentWorkerIndex();
    std::atomic<uint32_t> remaining{0u};
    uint32_t validCount = 0u;
    for (const auto& t : tasks) {
        if (t) {
            ++validCount;
        }
    }
    if (validCount == 0u) {
        return;
    }

    remaining.store(validCount, std::memory_order_relaxed);
    queuedTasks_.fetch_add(validCount, std::memory_order_release);

    // Distribute round-robin across worker queues for balanced immediate start
    uint32_t target = 0u;
    for (const auto& t : tasks) {
        if (!t) {
            continue;
        }
        const uint32_t qIdx = target % workerCount_;
        ++target;
        auto& q = *queues_[qIdx];
        std::lock_guard<std::mutex> lock(q.mutex);
        q.deque.push_back(TaskItem{t, &remaining});
    }

    { std::lock_guard<std::mutex> lock(wakeMutex_); } // between a worker's last look and its sleep
    wakeCv_.notify_all();
    doneCv_.notify_all();

    // Calling thread participates in execution until all tasks in this batch finish. The last ones are
    // most often about to: it looks a few times before it sleeps, which costs more than they take.
    constexpr uint32_t kLooksBeforeSleep = 64u;
    uint32_t looks = 0u;
    while (remaining.load(std::memory_order_acquire) > 0u) {
        TaskItem item{};
        if (popLocalOrSteal(callerWorker, item)) {
            run(item, callerWorker);
            looks = 0u;
        } else if (looks < kLooksBeforeSleep) {
            ++looks;
            std::this_thread::yield();
        } else {
            std::unique_lock<std::mutex> lock(wakeMutex_);
            doneCv_.wait(lock, [&]() {
                return remaining.load(std::memory_order_acquire) == 0u ||
                       queuedTasks_.load(std::memory_order_acquire) > 0u;
            });
        }
    }
}

} // namespace cyorbe
