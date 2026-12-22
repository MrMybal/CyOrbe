#pragma once

#include "cyorbe/core/Component.h"
#include "cyorbe/core/JobSystem.h"
#include "cyorbe/schedule/CommandBuffer.h"
#include "cyorbe/schedule/Phase.h"

#include <array>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace cyorbe {

class World;

/// Component Read/Write access declaration used by the Scheduler to build a race-free DAG.
struct AccessDescriptor {
    std::vector<ComponentId> reads;
    std::vector<ComponentId> writes;
    bool exclusiveWorldAccess{false};

    void canonicalize();
    [[nodiscard]] bool conflictsWith(const AccessDescriptor& other) const noexcept;
};

/// Execution context passed to every scheduled system.
struct SystemContext {
    World& world;
    IJobSystem& jobSystem;
    CommandBufferSet& commands;
    uint32_t systemOrderId{0};
    /// The tick of the previous run of this system: `.sinceTick(ctx.lastRunTick)` gives what was
    /// written after it, once. 0 on the first run on a world, or on a content put in its place.
    uint64_t lastRunTick{0};
    uint64_t currentTick{0};
    double deltaTime{0.0};

    [[nodiscard]] ThreadCommandBuffer& cmd(uint32_t workerIdx) noexcept {
        return commands.forWorker(workerIdx);
    }

    [[nodiscard]] ThreadCommandBuffer& cmd() noexcept {
        return commands.forWorker(jobSystem.currentWorkerIndex());
    }
};

using SystemCallback = std::function<void(SystemContext&)>;

struct SystemDesc {
    std::string name{};
    Phase phase{Phase::Update};
    AccessDescriptor access{};
    SystemCallback callback{};
};

/// Automatic Read/Write DAG Parallel Scheduler with deterministic canonical CommandBuffer merging.
/// Guarantees bit-identical world states between 1 thread and N threads.
class Scheduler {
public:
    Scheduler() = default;

    /// Fluent registration builder: scheduler.addSystem("Move", Phase::Update).read<Vel>().write<Pos>().run(fn);
    class SystemBuilder {
    public:
        SystemBuilder(Scheduler& scheduler, std::string name, Phase phase);

        template <typename T>
        SystemBuilder& read() {
            desc_.access.reads.push_back(componentIdOf<std::remove_cvref_t<T>>());
            return *this;
        }

        template <typename T>
        SystemBuilder& write() {
            desc_.access.writes.push_back(componentIdOf<std::remove_cvref_t<T>>());
            return *this;
        }

        SystemBuilder& readRaw(ComponentId cid) {
            desc_.access.reads.push_back(cid);
            return *this;
        }

        SystemBuilder& writeRaw(ComponentId cid) {
            desc_.access.writes.push_back(cid);
            return *this;
        }

        SystemBuilder& exclusive() {
            desc_.access.exclusiveWorldAccess = true;
            return *this;
        }

        uint32_t run(SystemCallback callback);

    private:
        Scheduler& scheduler_;
        SystemDesc desc_;
    };

    SystemBuilder addSystem(std::string_view name, Phase phase = Phase::Update);
    uint32_t registerSystem(SystemDesc desc);

    /// Takes a system out: the code that registered it is going away. The other systems keep their
    /// order id, and the next one registered gets a new id: the order of the commands of the systems
    /// that stay does not change. False for an unknown or removed id. Not from a running system.
    bool removeSystem(uint32_t orderId);
    /// Systems registered and not removed.
    [[nodiscard]] size_t activeSystemCount() const noexcept { return systems_.size() - removedCount_; }

    /// Rebuilds the Read/Write dependency DAG into parallel stages for every phase.
    void compile();

    /// Executes all phases in order on `jobSystem`, merging CommandBuffers deterministically.
    /// The world tick advances once at the start, then after each stage: what is written after a
    /// system ran (deferred commands, observers, later stages, the host between two runs) has a
    /// later tick than that run. The ticks do not depend on the number of workers.
    void run(World& world, IJobSystem& jobSystem, double deltaTime = 0.0);

    /// Convenience single-phase execution.
    void runPhase(Phase phase, World& world, IJobSystem& jobSystem, double deltaTime = 0.0);

    /// Introspection for DAG verification & debugging.
    /// systemCount() counts the removed ones too: order ids go from 0 to systemCount() - 1.
    [[nodiscard]] size_t systemCount() const noexcept { return systems_.size(); }
    [[nodiscard]] size_t stageCount(Phase phase) const noexcept;
    [[nodiscard]] const std::vector<std::vector<uint32_t>>& stages(Phase phase) const noexcept;
    [[nodiscard]] bool systemsConflict(uint32_t sysA, uint32_t sysB) const noexcept;

    void clear();

private:
    struct RegisteredSystem {
        uint32_t orderId{0};
        SystemDesc desc{};
        uint64_t lastRunTick{0};
        bool removed{false}; ///< Kept in its slot, so that order ids stay indices.
    };

    static constexpr size_t kPhaseCount = static_cast<size_t>(Phase::Count);

    std::vector<RegisteredSystem> systems_;
    std::array<std::vector<std::vector<uint32_t>>, kPhaseCount> phaseStages_;
    CommandBufferSet commandBuffers_{1u};
    size_t removedCount_{0};
    uint64_t contentId_{0}; ///< The content the lastRunTick of the systems belong to.
    bool dirty_{true};
};

} // namespace cyorbe
