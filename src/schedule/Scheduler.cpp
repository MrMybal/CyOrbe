#include "diagnostics/Trace.h"
#include "cyorbe/schedule/Scheduler.h"

#include "cyorbe/world/World.h"

#include <algorithm>

namespace cyorbe {

void AccessDescriptor::canonicalize() {
    std::sort(reads.begin(), reads.end());
    reads.erase(std::unique(reads.begin(), reads.end()), reads.end());
    std::sort(writes.begin(), writes.end());
    writes.erase(std::unique(writes.begin(), writes.end()), writes.end());
}

bool AccessDescriptor::conflictsWith(const AccessDescriptor& other) const noexcept {
    if (exclusiveWorldAccess || other.exclusiveWorldAccess) {
        return true;
    }

    auto intersects = [](const std::vector<ComponentId>& a, const std::vector<ComponentId>& b) {
        size_t i = 0u;
        size_t j = 0u;
        while (i < a.size() && j < b.size()) {
            if (a[i] == b[j]) {
                return true;
            }
            if (a[i] < b[j]) {
                ++i;
            } else {
                ++j;
            }
        }
        return false;
    };

    // Write-Write, Write-Read, or Read-Write conflict
    return intersects(writes, other.writes) ||
           intersects(writes, other.reads) ||
           intersects(reads, other.writes);
}

Scheduler::SystemBuilder::SystemBuilder(Scheduler& scheduler, std::string name, Phase phase)
    : scheduler_(scheduler) {
    desc_.name = std::move(name);
    desc_.phase = phase;
}

uint32_t Scheduler::SystemBuilder::run(SystemCallback callback) {
    desc_.callback = std::move(callback);
    return scheduler_.registerSystem(std::move(desc_));
}

Scheduler::SystemBuilder Scheduler::addSystem(std::string_view name, Phase phase) {
    return SystemBuilder(*this, std::string(name), phase);
}

uint32_t Scheduler::registerSystem(SystemDesc desc) {
    desc.access.canonicalize();
    const uint32_t id = static_cast<uint32_t>(systems_.size());
    systems_.push_back(RegisteredSystem{id, std::move(desc), 0u, false});
    dirty_ = true;
    return id;
}

void Scheduler::compile() {
    CYORBE_TRACE_SCOPE("CyOrbe.Scheduler.Compile");
    for (auto& stages : phaseStages_) {
        stages.clear();
    }

    for (size_t p = 0u; p < kPhaseCount; ++p) {
        const Phase phase = static_cast<Phase>(p);
        std::vector<uint32_t> phaseSys;
        for (const auto& sys : systems_) {
            if (sys.desc.phase == phase && !sys.removed) {
                phaseSys.push_back(sys.orderId);
            }
        }
        if (phaseSys.empty()) {
            continue;
        }

        // Build DAG levels preserving registration order for every conflicting pair (i < j):
        // level[j] = 1 + max(level[i]) over all earlier conflicting systems i.
        std::vector<uint32_t> level(phaseSys.size(), 0u);
        uint32_t maxLevel = 0u;
        for (size_t j = 0u; j < phaseSys.size(); ++j) {
            uint32_t lv = 0u;
            for (size_t i = 0u; i < j; ++i) {
                if (systems_[phaseSys[i]].desc.access.conflictsWith(
                        systems_[phaseSys[j]].desc.access)) {
                    lv = std::max(lv, level[i] + 1u);
                }
            }
            level[j] = lv;
            maxLevel = std::max(maxLevel, lv);
        }

        auto& stages = phaseStages_[p];
        stages.resize(static_cast<size_t>(maxLevel) + 1u);
        for (size_t idx = 0u; idx < phaseSys.size(); ++idx) {
            stages[level[idx]].push_back(phaseSys[idx]);
        }
    }

    dirty_ = false;
}

void Scheduler::run(World& world, IJobSystem& jobSystem, double deltaTime) {
    CYORBE_TRACE_SCOPE("CyOrbe.Scheduler.Run");
    CYORBE_TRACE_VALUE(trace::SystemCount, systems_.size());
    CYORBE_TRACE_VALUE(trace::WorkerCount, jobSystem.workerCount());
    if (dirty_) {
        compile();
    }

    world.advanceTick();
    commandBuffers_.resize(jobSystem.workerCount());

    for (size_t p = 0u; p < kPhaseCount; ++p) {
        runPhase(static_cast<Phase>(p), world, jobSystem, deltaTime);
    }
    CYORBE_TRACE_VALUE(trace::EntityCount, world.entityCount());
}

void Scheduler::runPhase(Phase phase, World& world, IJobSystem& jobSystem, double deltaTime) {
    CYORBE_TRACE_SCOPE("CyOrbe.Scheduler.RunPhase");
    if (dirty_) {
        compile();
    }
    const size_t p = static_cast<size_t>(phase);
    if (p >= kPhaseCount) {
        return;
    }
    CYORBE_TRACE_VALUE(trace::PhaseIndex, p);

    commandBuffers_.resize(jobSystem.workerCount());

    for (const auto& stage : phaseStages_[p]) {
        if (stage.empty()) {
            continue;
        }
        if (contentId_ != world.contentId()) {
            // Another world, or a content that replaced the one of the last run: the ticks noted
            // then may be ahead of everything that is written from now on.
            contentId_ = world.contentId();
            for (auto& sys : systems_) {
                sys.lastRunTick = 0u;
            }
        }
        const uint64_t tick = world.currentTick();

        if (stage.size() == 1u || jobSystem.workerCount() <= 1u) {
            for (uint32_t sysId : stage) {
                auto& sys = systems_[sysId];
                if (sys.desc.callback) {
                    CYORBE_TRACE_SCOPE("CyOrbe.System.Execute");
                    CYORBE_TRACE_VALUE(trace::SystemIndex, sys.orderId);
                    CYORBE_TRACE_LOG(Debug, "CyOrbe.System", sys.desc.name.c_str());
                    SystemContext ctx{world, jobSystem, commandBuffers_, sys.orderId,
                                      sys.lastRunTick, tick, deltaTime};
                    sys.desc.callback(ctx);
                }
                sys.lastRunTick = tick;
            }
        } else {
            std::vector<std::function<void(uint32_t)>> batch;
            batch.reserve(stage.size());
            for (uint32_t sysId : stage) {
                batch.emplace_back([&, sysId](uint32_t /*workerIdx*/) {
                    auto& sys = systems_[sysId];
                    if (sys.desc.callback) {
                        CYORBE_TRACE_SCOPE("CyOrbe.System.Execute");
                        CYORBE_TRACE_VALUE(trace::SystemIndex, sys.orderId);
                        CYORBE_TRACE_LOG(Debug, "CyOrbe.System", sys.desc.name.c_str());
                        SystemContext ctx{world, jobSystem, commandBuffers_, sys.orderId,
                                          sys.lastRunTick, tick, deltaTime};
                        sys.desc.callback(ctx);
                    }
                    sys.lastRunTick = tick;
                });
            }
            jobSystem.executeBatch(batch);
        }

        // What is written from here on is newer than the run of these systems. With one tick for the
        // whole run, a system that came before the writer never saw the write: it noted the very
        // tick the write carried.
        world.advanceTick();

        // Sync point: deterministic canonical playback of thread CommandBuffers + observer flush
        if (commandBuffers_.hasPendingCommands()) {
            commandBuffers_.playback(world);
        }
        world.flushObservers();
    }
}

size_t Scheduler::stageCount(Phase phase) const noexcept {
    const size_t p = static_cast<size_t>(phase);
    return p < kPhaseCount ? phaseStages_[p].size() : 0u;
}

const std::vector<std::vector<uint32_t>>& Scheduler::stages(Phase phase) const noexcept {
    static const std::vector<std::vector<uint32_t>> kEmpty;
    const size_t p = static_cast<size_t>(phase);
    return p < kPhaseCount ? phaseStages_[p] : kEmpty;
}

bool Scheduler::systemsConflict(uint32_t sysA, uint32_t sysB) const noexcept {
    if (sysA >= systems_.size() || sysB >= systems_.size()) {
        return false;
    }
    return systems_[sysA].desc.access.conflictsWith(systems_[sysB].desc.access);
}

bool Scheduler::removeSystem(uint32_t orderId) {
    if (orderId >= systems_.size() || systems_[orderId].removed) {
        return false;
    }
    RegisteredSystem& sys = systems_[orderId];
    sys.removed = true;
    sys.desc.callback = {}; // what it captured goes now, with the code that made it
    sys.desc.access = {};
    commandBuffers_.forgetTypes(); // and what the buffers know of the types it used
    ++removedCount_;
    dirty_ = true;
    return true;
}

void Scheduler::clear() {
    systems_.clear();
    for (auto& st : phaseStages_) {
        st.clear();
    }
    commandBuffers_.reset();
    removedCount_ = 0u;
    dirty_ = true;
}

} // namespace cyorbe
