#pragma once

#include "cyorbe/core/Component.h"
#include "cyorbe/core/Entity.h"
#include "cyorbe/storage/Relations.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

namespace cyorbe {

class World;

/// Canonical deterministic sort key independent of OS thread ID or execution timing.
struct CommandSortKey {
    uint32_t systemOrderId{0};
    uint32_t chunkIndex{0};
    uint32_t rowIndex{0};
    uint32_t sequenceIndex{0};

    constexpr bool operator==(const CommandSortKey&) const noexcept = default;
    constexpr auto operator<=>(const CommandSortKey&) const noexcept = default;
};

/// Placeholder handle returned by deferred createEntity() inside a parallel job.
struct DeferredEntity {
    uint32_t workerIdx{0};
    uint32_t localId{0};
    bool valid{false};

    [[nodiscard]] constexpr bool isValid() const noexcept { return valid; }
};

enum class CommandOp : uint8_t {
    CreateEntity = 0,
    DestroyEntity,
    AddComponent,
    SetComponent,
    AddTag,
    RemoveComponent,
    AddRelation,
    RemoveRelation
};

/// Single-thread lock-free command buffer backed by a reusable 16 KB block linear arena.
/// Non-trivial component payloads are constructed in-place in fixed-address blocks (never relocated)
/// and properly destroyed on reset() (zero leaks under ASan/UBSan, zero steady-state allocations).
class ThreadCommandBuffer {
public:
    explicit ThreadCommandBuffer(uint32_t workerIdx = 0u);
    ~ThreadCommandBuffer();

    ThreadCommandBuffer(const ThreadCommandBuffer&) = delete;
    ThreadCommandBuffer& operator=(const ThreadCommandBuffer&) = delete;
    ThreadCommandBuffer(ThreadCommandBuffer&&) noexcept = default;
    ThreadCommandBuffer& operator=(ThreadCommandBuffer&&) noexcept = default;

    /// Destroys all recorded non-trivial payloads and rewinds arena cursors without freeing blocks.
    void reset() noexcept;

    [[nodiscard]] DeferredEntity createEntity(CommandSortKey key, EntityFlag flags = EntityFlag::None);
    void destroyEntity(CommandSortKey key, EntityId entity);

    template <typename T, typename... Args>
    void addComponent(CommandSortKey key, EntityId entity, Args&&... args) {
        using CleanT = std::remove_cvref_t<T>;
        const TypeInfo* info = ensureCachedType<CleanT>();
        if constexpr (std::is_empty_v<CleanT>) {
            pushComponentCmd(CommandOp::AddTag, key, entity, DeferredEntity{}, info, nullptr);
        } else {
            void* mem = allocatePayload(sizeof(CleanT), alignof(CleanT));
            std::construct_at(static_cast<CleanT*>(mem), std::forward<Args>(args)...);
            pushComponentCmd(CommandOp::AddComponent, key, entity, DeferredEntity{}, info, mem);
        }
    }

    template <typename T, typename... Args>
    void addComponent(CommandSortKey key, DeferredEntity entity, Args&&... args) {
        using CleanT = std::remove_cvref_t<T>;
        const TypeInfo* info = ensureCachedType<CleanT>();
        if constexpr (std::is_empty_v<CleanT>) {
            pushComponentCmd(CommandOp::AddTag, key, EntityId::null(), entity, info, nullptr);
        } else {
            void* mem = allocatePayload(sizeof(CleanT), alignof(CleanT));
            std::construct_at(static_cast<CleanT*>(mem), std::forward<Args>(args)...);
            pushComponentCmd(CommandOp::AddComponent, key, EntityId::null(), entity, info, mem);
        }
    }

    template <typename T>
    void setComponent(CommandSortKey key, EntityId entity, T value) {
        using CleanT = std::remove_cvref_t<T>;
        static_assert(!std::is_empty_v<CleanT>, "Use addTag for zero-byte tags");
        const TypeInfo* info = ensureCachedType<CleanT>();
        void* mem = allocatePayload(sizeof(CleanT), alignof(CleanT));
        std::construct_at(static_cast<CleanT*>(mem), std::move(value));
        pushComponentCmd(CommandOp::SetComponent, key, entity, DeferredEntity{}, info, mem);
    }

    template <typename T>
    void removeComponent(CommandSortKey key, EntityId entity) {
        pushComponentCmd(CommandOp::RemoveComponent, key, entity, DeferredEntity{},
                         ensureCachedType<std::remove_cvref_t<T>>(), nullptr);
    }

    void addTagRaw(CommandSortKey key, EntityId entity, ComponentId tagId);
    void addTagRaw(CommandSortKey key, DeferredEntity entity, ComponentId tagId);
    void removeComponentRaw(CommandSortKey key, EntityId entity, ComponentId compId);

    void addRelation(CommandSortKey key, EntityId source, RelationId rel, EntityId target);
    void addRelation(CommandSortKey key, DeferredEntity source, RelationId rel, EntityId target);
    void removeRelation(CommandSortKey key, EntityId source, RelationId rel, EntityId target);

    /// Forgets the descriptions of the component types seen so far: their functions are in code that is
    /// about to be unloaded. Nothing happens while commands are waiting, which use them.
    void forgetTypes() noexcept {
        if (commands_.empty()) {
            cachedTypes_.clear();
        }
    }

    [[nodiscard]] size_t commandCount() const noexcept { return commands_.size(); }
    [[nodiscard]] bool empty() const noexcept { return commands_.empty(); }
    [[nodiscard]] uint32_t workerIndex() const noexcept { return workerIdx_; }

private:
    friend class CommandBufferSet;

    struct Command {
        CommandSortKey key{};
        CommandOp op{CommandOp::CreateEntity};
        EntityId entity{EntityId::null()};
        EntityId relationTarget{EntityId::null()};
        DeferredEntity deferredEntity{};
        RelationId relationId{kInvalidRelationId};
        EntityFlag createFlags{EntityFlag::None};
        ComponentId compId{kInvalidComponentId};
        const TypeInfo* typeInfo{nullptr};
        void* payload{nullptr};
        bool usesDeferredEntity{false};
    };

    struct ArenaBlock {
        std::byte* memory{nullptr};
        size_t capacity{0};
        size_t used{0};
    };

    // The descriptions are kept by the buffer, not in a function-local static. A static
    // TypeInfo owns its name (a std::string) until the process ends, which a host that counts its
    // memory at exit sees as still held. A buffer sees a handful of types: a short scan.
    template <typename T>
    const TypeInfo* ensureCachedType() {
        constexpr ComponentId id = componentIdOf<T>();
        for (const std::unique_ptr<TypeInfo>& info : cachedTypes_) {
            if (info->id == id && detail::isSameType(*info->cppType, typeid(T))) { // two types of one name: see playback
                return info.get();
            }
        }
        cachedTypes_.push_back(std::make_unique<TypeInfo>(TypeInfo::make<T>()));
        return cachedTypes_.back().get();
    }

    void* allocatePayload(size_t size, size_t alignment);
    void pushComponentCmd(CommandOp op, CommandSortKey key, EntityId entity,
                          DeferredEntity deferred, const TypeInfo* info, void* payload);

    uint32_t workerIdx_{0};
    uint32_t nextLocalEntityId_{0};
    std::vector<Command> commands_;
    std::vector<ArenaBlock> blocks_;
    size_t activeBlock_{0};
    std::vector<std::unique_ptr<TypeInfo>> cachedTypes_; // stable addresses: commands point to them
};

/// Per-worker collection of ThreadCommandBuffers that merges and replays all recorded structural
/// mutations in strict canonical CommandSortKey order (1 thread == N threads bit-for-bit).
class CommandBufferSet {
public:
    explicit CommandBufferSet(uint32_t workerCount = 1u);

    void resize(uint32_t workerCount);
    /// ThreadCommandBuffer::forgetTypes for all: before the code of a component type is unloaded.
    void forgetTypes() noexcept {
        for (const auto& buffer : buffers_) {
            buffer->forgetTypes();
        }
    }
    [[nodiscard]] uint32_t workerCount() const noexcept {
        return static_cast<uint32_t>(buffers_.size());
    }

    [[nodiscard]] ThreadCommandBuffer& forWorker(uint32_t workerIdx) noexcept {
        return *buffers_[workerIdx < buffers_.size() ? workerIdx : 0u];
    }

    [[nodiscard]] bool hasPendingCommands() const noexcept;

    /// Sorts all worker commands by CommandSortKey, replays them onto `world`, and resets all buffers.
    void playback(World& world);

    void reset() noexcept;

private:
    std::vector<std::unique_ptr<ThreadCommandBuffer>> buffers_;
};

} // namespace cyorbe
