#pragma once

#include "cyorbe/core/Component.h"
#include "cyorbe/core/Entity.h"
#include "cyorbe/core/Hash.h"
#include "cyorbe/core/Status.h"
#include "cyorbe/query/Hierarchy.h"
#include "cyorbe/query/Query.h"
#include "cyorbe/query/QueryCache.h"
#include "cyorbe/schedule/Observer.h"
#include "cyorbe/storage/Archetype.h"
#include "cyorbe/storage/Chunk.h"
#include "cyorbe/storage/EntityIndex.h"
#include "cyorbe/storage/Relations.h"
#include "cyorbe/world/Prefab.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <string_view>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <vector>

namespace cyorbe {

/// Primary ECS World facade managing entities, 16 KB SoA archetypes, queries, relations,
/// hierarchy propagation, prefabs, observers, and deterministic hashing.
class World {
public:
    World();
    ~World();

    World(const World&) = delete;
    World& operator=(const World&) = delete;

    // -------------------------------------------------------------------------
    // Entity lifecycle
    // -------------------------------------------------------------------------
    [[nodiscard]] EntityId createEntity(EntityFlag flags = EntityFlag::None);
    /// Creates an entity again under the id (and the flags) it had: a state that is put back, such as
    /// a rollback. Empty like a new one. Null when another entity has taken its place since.
    [[nodiscard]] EntityId restoreEntity(EntityId id);
    /// Fast zero-transition clone of an entity's components & tags from `srcWorld` directly into its target Archetype.
    /// A component that can be moved but not copied has its default value on the clone, or is left out.
    /// No observer is called: notifyArrived() does it, once the clones are linked to each other.
    [[nodiscard]] EntityId cloneEntityFrom(const World& srcWorld, EntityId srcEntity,
                                           ComponentId extraTagOrPair = kInvalidComponentId);
    /// Calls OnAdd, then OnSet, for the components these entities have, entity after entity (queues
    /// them when the observers are deferred). For entities that cloneEntityFrom() made, once they are
    /// complete. The callbacks may change the world: what they add is told by the add itself, and
    /// what they remove or destroy is not told.
    void notifyArrived(std::span<const EntityId> entities);
    /// False when the entity is not alive, or is being destroyed already: from an OnRemove callback of
    /// its own, or of an entity destroyed with it. Until the callbacks are done it is alive, and
    /// addRelation refuses it.
    bool destroyEntity(EntityId entity);
    [[nodiscard]] bool isAlive(EntityId entity) const noexcept { return entities_.isAlive(entity); }
    [[nodiscard]] uint32_t entityCount() const noexcept { return entities_.aliveCount(); }
    [[nodiscard]] uint32_t entitySlotCount() const noexcept { return entities_.slotCount(); }
    void reserveEntities(uint32_t capacity);
    /// Empties the world: it is then as a new one, and gives the same ids in the same order.
    ///
    /// Generations start again at 1, on purpose. stateHash64() hashes the id of every entity; if
    /// clear() moved the generations on, a world emptied then loaded would not hash as the same world
    /// loaded into a new World, and two machines would no longer agree. The price: an EntityId kept
    /// from before clear() may name an entity created after it. Whoever keeps ids outside the world
    /// drops them when it is cleared (a load does clear it): contentId() has changed.
    void clear();

    /// All a world holds (entities, components, relations, prefabs, observers, tick), set aside by
    /// takeContent(). Its components are described by the registry of the world it comes from: it goes
    /// back to that world, or is destroyed before it, and no component type is unregistered in
    /// between. Destroying it calls no observer, as clear().
    class Content {
    public:
        Content(Content&&) = default;
        Content& operator=(Content&&) = delete;
        Content(const Content&) = delete;
        Content& operator=(const Content&) = delete;
        ~Content();

    private:
        friend class World;
        Content() = default;

        EntityPool entities;
        EntityIndex entityIndex;
        std::vector<std::unique_ptr<Archetype>> archetypes;
        std::unordered_map<ArchetypeSignature, Archetype*, ArchetypeSignatureHash> archetypeMap;
        Archetype* emptyArchetype{nullptr};
        RelationStore relations;
        Hierarchy hierarchy;
        PrefabManager prefabs;
        ObserverRegistry observers;
        uint64_t currentTick{1};
        uint64_t contentId{0};
    };
    /// Sets the content aside, nothing copied, and leaves the world as clear() does. For a load that
    /// may be refused once the world was filled: putContent() then brings the world back exactly as it
    /// was, ids, generations, observers and contentId() included. Neither from a callback.
    [[nodiscard]] Content takeContent();
    /// Replaces what the world holds by what takeContent() of this world gave.
    void putContent(Content&& content);

    [[nodiscard]] EntityFlag getFlags(EntityId entity) const noexcept { return entities_.getFlags(entity); }
    bool setFlag(EntityId entity, EntityFlag flag) noexcept { return entities_.setFlag(entity, flag); }
    bool clearFlag(EntityId entity, EntityFlag flag) noexcept { return entities_.clearFlag(entity, flag); }
    [[nodiscard]] EntityId currentEntity(uint32_t index) const noexcept { return entities_.currentEntity(index); }

    // -------------------------------------------------------------------------
    // Component registration
    // -------------------------------------------------------------------------
    /// Forgets a component type, so that code compiled again (a module replaced while the host runs)
    /// can register the same name with another layout. Refused (false) while an archetype of the world
    /// still holds the type, even an empty one: clear() the world first. Before the code is unloaded.
    bool unregisterComponent(ComponentId id);

    template <typename T>
    const TypeInfo& registerComponent() {
        return registry_.registerComponent<T>();
    }

    const TypeInfo& registerDynamicComponent(std::string_view name, uint32_t size, uint32_t alignment) {
        return registry_.registerDynamic(name, size, alignment);
    }

    // -------------------------------------------------------------------------
    // Typed component & tag access
    // -------------------------------------------------------------------------
    /// Constructs a T from `args` on the entity (assigns it when the entity already has one) and returns
    /// it. The value is built before the entity moves to its new archetype: an argument may refer to a
    /// component of the world, of this entity included. The reference returned is read after the
    /// observers ran; when one of them removed the component or destroyed the entity, it names a slot
    /// of the world that is not in any entity, as for an entity that is not alive.
    template <typename T, typename... Args>
    auto add(EntityId entity, Args&&... args)
        -> std::conditional_t<std::is_empty_v<std::remove_cvref_t<T>>, void, std::remove_cvref_t<T>&> {
        using CleanT = std::remove_cvref_t<T>;
        const TypeInfo& info = registry_.ensureRegistered<CleanT>();

        if constexpr (std::is_empty_v<CleanT>) {
            addTagRaw(entity, info.id);
            return;
        } else {
            if constexpr (sizeof...(Args) == 0u) {
                return emplaceComponent<CleanT>(entity, info);
            } else {
                CleanT value(std::forward<Args>(args)...);
                return emplaceComponent<CleanT>(entity, info, std::move(value));
            }
        }
    }

    template <typename T>
    auto set(EntityId entity, T value) -> std::remove_cvref_t<T>& {
        using CleanT = std::remove_cvref_t<T>;
        static_assert(!std::is_empty_v<CleanT>, "Use add<Tag>(entity) for zero-byte tags");
        return add<CleanT>(entity, std::move(value));
    }

    template <typename T>
    bool remove(EntityId entity) {
        const ComponentId cid = registry_.idOf<T>();
        return removeRaw(entity, cid);
    }

    template <typename T>
    [[nodiscard]] bool has(EntityId entity) const noexcept {
        return hasRaw(entity, registry_.idOf<T>());
    }

    template <typename T>
    [[nodiscard]] const std::remove_cvref_t<T>* get(EntityId entity) const noexcept {
        using CleanT = std::remove_cvref_t<T>;
        return static_cast<const CleanT*>(getRaw(entity, registry_.idOf<CleanT>()));
    }

    template <typename T>
    [[nodiscard]] std::remove_cvref_t<T>* getMut(EntityId entity) noexcept {
        using CleanT = std::remove_cvref_t<T>;
        return static_cast<CleanT*>(getMutRaw(entity, registry_.idOf<CleanT>()));
    }

    // -------------------------------------------------------------------------
    // Raw / dynamic component API (used by CommandBuffer, Prefab, C ABI)
    // -------------------------------------------------------------------------
    /// `initialData` may point into the world. Returns the component after the observers ran, or
    /// nullptr when there is none (a tag, an entity that is not alive, an observer that removed it).
    /// The value is copied; without one the component gets its default. A type that can be moved only
    /// (or has no default) is refused: nullptr, and the entity is left as it was.
    void* addRaw(EntityId entity, ComponentId compId, const void* initialData = nullptr);
    /// addRaw with a value of the caller's, not in the world, that is moved from. The caller still
    /// destroys it.
    void* addRawMoved(EntityId entity, ComponentId compId, void* value);
    /// False when the entity has it already, or when the id is that of a component with data: it would
    /// be there without a value.
    bool addTagRaw(EntityId entity, ComponentId tagOrPairId);
    bool removeRaw(EntityId entity, ComponentId compId);
    [[nodiscard]] bool hasRaw(EntityId entity, ComponentId compId) const noexcept;
    [[nodiscard]] const void* getRaw(EntityId entity, ComponentId compId) const noexcept;
    [[nodiscard]] void* getMutRaw(EntityId entity, ComponentId compId) noexcept;
    /// Internal / parallel-safe mutable pointer fetch (marks modified tick, skips prefab override mutation).
    [[nodiscard]] void* getMutRawNoOverride(EntityId entity, ComponentId compId) noexcept;

    // -------------------------------------------------------------------------
    // First-class Relations (ChildOf, InstanceOf, InSector, InLocalGrid, custom)
    // -------------------------------------------------------------------------
    void registerRelation(RelationId id, RelationPolicy policy) {
        relations_.registerRelation(id, std::move(policy));
    }

    bool addRelation(EntityId source, RelationId rel, EntityId target);
    bool removeRelation(EntityId source, RelationId rel, EntityId target);
    [[nodiscard]] bool hasRelation(EntityId source, RelationId rel, EntityId target) const noexcept;

    template <typename RelTag>
    bool addRelation(EntityId source, EntityId target) {
        return addRelation(source, RelTag::id, target);
    }

    template <typename RelTag>
    bool removeRelation(EntityId source, EntityId target) {
        return removeRelation(source, RelTag::id, target);
    }

    template <typename RelTag>
    [[nodiscard]] bool hasRelation(EntityId source, EntityId target) const noexcept {
        return hasRelation(source, RelTag::id, target);
    }

    [[nodiscard]] EntityId parentOf(EntityId child) const noexcept {
        return relations_.firstTarget(child, kRelationChildOf);
    }
    [[nodiscard]] std::span<const EntityId> childrenOf(EntityId parent) const noexcept {
        return relations_.sources(kRelationChildOf, parent);
    }
    [[nodiscard]] EntityId prefabOf(EntityId instance) const noexcept {
        return relations_.firstTarget(instance, kRelationInstanceOf);
    }
    [[nodiscard]] std::span<const EntityId> instancesOf(EntityId prefab) const noexcept {
        return relations_.sources(kRelationInstanceOf, prefab);
    }
    [[nodiscard]] EntityId sectorOf(EntityId entity) const noexcept {
        return relations_.firstTarget(entity, kRelationInSector);
    }
    [[nodiscard]] EntityId localGridOf(EntityId entity) const noexcept {
        return relations_.firstTarget(entity, kRelationInLocalGrid);
    }

    [[nodiscard]] RelationStore& relations() noexcept { return relations_; }
    [[nodiscard]] const RelationStore& relations() const noexcept { return relations_; }

    // -------------------------------------------------------------------------
    // Hierarchy & LWC Transform Propagation
    // -------------------------------------------------------------------------
    [[nodiscard]] Hierarchy& hierarchy() noexcept { return hierarchy_; }
    [[nodiscard]] const Hierarchy& hierarchy() const noexcept { return hierarchy_; }

    void propagateTransforms(IJobSystem* jobSystem = nullptr) {
        hierarchy_.propagateTransforms(*this, jobSystem);
    }

    // -------------------------------------------------------------------------
    // Prefabs & Overrides
    // -------------------------------------------------------------------------
    [[nodiscard]] EntityId createPrefab() { return prefabs_.createPrefab(*this); }
    [[nodiscard]] EntityId instantiatePrefab(EntityId prefab) { return prefabs_.instantiate(*this, prefab); }
    void propagatePrefab(EntityId prefab) { prefabs_.propagate(*this, prefab); }

    template <typename T>
    [[nodiscard]] bool isOverridden(EntityId instance) const noexcept {
        return prefabs_.isOverridden(instance, registry_.idOf<T>());
    }

    template <typename T>
    bool revertOverride(EntityId instance) {
        return prefabs_.revertOverride(*this, instance, registry_.idOf<T>());
    }

    [[nodiscard]] PrefabManager& prefabs() noexcept { return prefabs_; }
    [[nodiscard]] const PrefabManager& prefabs() const noexcept { return prefabs_; }

    // -------------------------------------------------------------------------
    // Observers (OnAdd<T>, OnRemove<T>, OnSet<T>)
    // -------------------------------------------------------------------------
    template <typename T, typename Fn>
    ObserverHandle onAdd(Fn&& fn) {
        using CleanT = std::remove_cvref_t<T>;
        const TypeInfo& info = registry_.ensureRegistered<CleanT>();
        if constexpr (std::is_empty_v<CleanT>) {
            return observers_.subscribeRaw(
                ObserverEvent::OnAdd, info.id,
                [f = std::forward<Fn>(fn)](World& w, EntityId e, void*) { f(w, e); });
        } else {
            return observers_.subscribeRaw(
                ObserverEvent::OnAdd, info.id,
                [f = std::forward<Fn>(fn)](World& w, EntityId e, void* ptr) {
                    f(w, e, *static_cast<CleanT*>(ptr));
                });
        }
    }

    template <typename T, typename Fn>
    ObserverHandle onRemove(Fn&& fn) {
        using CleanT = std::remove_cvref_t<T>;
        const TypeInfo& info = registry_.ensureRegistered<CleanT>();
        if constexpr (std::is_empty_v<CleanT>) {
            return observers_.subscribeRaw(
                ObserverEvent::OnRemove, info.id,
                [f = std::forward<Fn>(fn)](World& w, EntityId e, void*) { f(w, e); });
        } else {
            return observers_.subscribeRaw(
                ObserverEvent::OnRemove, info.id,
                [f = std::forward<Fn>(fn)](World& w, EntityId e, void* ptr) {
                    f(w, e, *static_cast<const CleanT*>(ptr));
                });
        }
    }

    template <typename T, typename Fn>
    ObserverHandle onSet(Fn&& fn) {
        using CleanT = std::remove_cvref_t<T>;
        static_assert(!std::is_empty_v<CleanT>, "OnSet<T> requires a data component, not a zero-byte tag");
        const TypeInfo& info = registry_.ensureRegistered<CleanT>();
        return observers_.subscribeRaw(
            ObserverEvent::OnSet, info.id,
            [f = std::forward<Fn>(fn)](World& w, EntityId e, void* ptr) {
                f(w, e, *static_cast<CleanT*>(ptr));
            });
    }

    bool removeObserver(ObserverHandle handle) { return observers_.unsubscribe(handle); }
    void flushObservers() { observers_.flush(*this); }
    [[nodiscard]] ObserverRegistry& observers() noexcept { return observers_; }

    // -------------------------------------------------------------------------
    // Queries & Change Detection ticks
    // -------------------------------------------------------------------------
    template <typename... Terms>
    [[nodiscard]] QueryBuilder<Terms...> query() {
        return QueryBuilder<Terms...>(*this);
    }

    [[nodiscard]] uint64_t currentTick() const noexcept { return currentTick_; }
    uint64_t advanceTick() noexcept { return ++currentTick_; }
    /// For a world read back from a save, which goes on from the tick it was saved at.
    void setCurrentTick(uint64_t tick) noexcept;
    /// Changes when the ticks noted before stop meaning anything: the world was cleared, or its tick
    /// went back. Never the same in two worlds. Whoever keeps a tick for sinceTick() keeps this with
    /// it, and starts again from 0 when it differs (the Scheduler does).
    [[nodiscard]] uint64_t contentId() const noexcept { return contentId_; }

    // -------------------------------------------------------------------------
    // Determinism verification
    // -------------------------------------------------------------------------
    /// Computes a deterministic 64-bit hash of the world state in canonical EntityId::index() order.
    /// The entities, what they have, the relations and the values. Two equal states give one hash on
    /// two machines, within limits that are the types': a type that is not trivially copyable counts
    /// by its presence only unless ComponentTraits<T>::hash says more (TypeInfo::canHash tells), a
    /// pointer or a handle never compares, and the bytes of a dynamic component are taken as they are
    /// (its owner zeroes the padding).
    [[nodiscard]] uint64_t stateHash64() const noexcept;

    // -------------------------------------------------------------------------
    // Low-level accessors
    // -------------------------------------------------------------------------
    [[nodiscard]] ComponentRegistry& registry() noexcept { return registry_; }
    [[nodiscard]] const ComponentRegistry& registry() const noexcept { return registry_; }
    [[nodiscard]] QueryCache& queryCache() noexcept { return queryCache_; }
    [[nodiscard]] ChunkPool& chunkPool() noexcept { return chunkPool_; }
    [[nodiscard]] const std::vector<std::unique_ptr<Archetype>>& archetypes() const noexcept {
        return archetypes_;
    }
    [[nodiscard]] EntityLocation entityLocation(EntityId entity) const noexcept {
        return isAlive(entity) ? entityIndex_.get(entity) : EntityLocation{};
    }

private:
    Archetype* getOrCreateArchetype(ArchetypeSignature signature);
    Archetype* transitionAdd(Archetype* src, ComponentId compId);
    Archetype* transitionRemove(Archetype* src, ComponentId compId);

    void moveEntityBetweenArchetypes(EntityId entity, EntityLocation srcLoc, Archetype* dstArch,
                                     uint32_t& outDstChunk, uint32_t& outDstRow);

    /// Moves the entity to the archetype that has the component and returns the slot: not constructed
    /// when the component is new (wasAlreadyPresent_ false). Every pointer into the chunks of the old
    /// archetype is stale from here on, those of the caller included: values are read before.
    void* prepareAddSlot(EntityId entity, const TypeInfo& info);
    /// `value`: nothing (a value-initialized T) or one rvalue T that is not in a chunk.
    template <typename CleanT, typename... Value>
    CleanT& emplaceComponent(EntityId entity, const TypeInfo& info, Value&&... value) {
        void* slot = prepareAddSlot(entity, info);
        if (slot == nullptr) {
            // A dead or invalid entity: the value goes to a slot of this world, discarded with it
            // (never a function-local static, which would hold its allocations until exit).
            return discardSlot<CleanT>();
        }
        const bool isNew = !wasAlreadyPresent_;
        CleanT* ptr = static_cast<CleanT*>(slot);
        if (isNew) {
            ptr = std::construct_at(ptr, std::forward<Value>(value)...);
        } else {
            *ptr = CleanT(std::forward<Value>(value)...);
        }
        ptr = static_cast<CleanT*>(notifyComponentMutation(entity, info.id, ptr, isNew, true));
        return ptr != nullptr ? *ptr : discardSlot<CleanT>();
    }
    /// Runs the OnRemove callbacks of a component that is about to go. False when they are running
    /// already: this is one of them, and the removal that called it goes on.
    bool notifyRemoval(EntityId entity, ComponentId compId);
    /// The two halves of destroyEntity(). The first removes the relations to the entity and returns
    /// the entities to destroy before it; the second removes the entity itself.
    [[nodiscard]] std::vector<EntityId> detachDependents(EntityId entity);
    bool finishDestroy(EntityId entity);
    /// Prefab bookkeeping and observers after a component or a tag was added or set. Returns where the
    /// data is once they ran, or nullptr when the entity no longer has it (always for a tag).
    void* notifyComponentMutation(EntityId entity, ComponentId compId, void* data, bool isAdd, bool isSet);

    EntityPool entities_;
    ComponentRegistry registry_;
    ChunkPool chunkPool_;
    EntityIndex entityIndex_;

    std::vector<std::unique_ptr<Archetype>> archetypes_;
    std::unordered_map<ArchetypeSignature, Archetype*, ArchetypeSignatureHash> archetypeMap_;
    Archetype* emptyArchetype_{nullptr};
    QueryCache queryCache_;

    RelationStore relations_;
    Hierarchy hierarchy_;
    PrefabManager prefabs_;
    ObserverRegistry observers_;

    uint64_t currentTick_{1};
    uint64_t contentId_{0};
    bool wasAlreadyPresent_{false};
    /// The components whose OnRemove is running, from the outermost one in: a few at most.
    std::vector<std::pair<EntityId, ComponentId>> removing_;

    /// add<T>() on an entity that is not alive returns a reference to this slot of the world, one
    /// per C++ type. Not by the address of a constant per type: a linker that merges equal constants
    /// (MSVC /GL with /OPT:ICF) gives one address to several types.
    template <typename T>
    T& discardSlot() {
        const detail::TypeKey key{&typeid(T)};
        auto it = discardSlots_.find(key);
        if (it == discardSlots_.end()) {
            it = discardSlots_.emplace(key, DiscardSlot(new T{}, [](void* value) { delete static_cast<T*>(value); })).first;
        }
        return *static_cast<T*>(it->second.get());
    }
    using DiscardSlot = std::unique_ptr<void, void (*)(void*)>;
    std::unordered_map<detail::TypeKey, DiscardSlot, detail::TypeKeyHash> discardSlots_;
};

// =============================================================================
// QueryBuilder template method implementations
// =============================================================================
template <typename... Terms>
QueryBuilder<Terms...>::QueryBuilder(World& world) : world_(&world) {
    (addTermToFilter<Terms>(), ...);
}

template <typename... Terms>
template <typename Term>
void QueryBuilder<Terms...>::addTermToFilter() {
    using Traits = detail::TermTraits<Term>;
    const ComponentId cid = world_->registry().idOf<typename Traits::Component>();
    if constexpr (Traits::isWith) {
        filter_.withIds.push_back(cid);
    }
    if constexpr (Traits::isWithout) {
        filter_.withoutIds.push_back(cid);
    }
    if constexpr (Traits::isChanged) {
        changedIds_.push_back(cid);
    }
}

template <typename... Terms>
template <typename T>
QueryBuilder<Terms...>& QueryBuilder<Terms...>::with() {
    filter_.withIds.push_back(world_->registry().idOf<T>());
    return *this;
}

template <typename... Terms>
template <typename T>
QueryBuilder<Terms...>& QueryBuilder<Terms...>::without() {
    filter_.withoutIds.push_back(world_->registry().idOf<T>());
    return *this;
}

template <typename... Terms>
template <typename T>
QueryBuilder<Terms...>& QueryBuilder<Terms...>::changed() {
    const ComponentId cid = world_->registry().idOf<T>();
    filter_.withIds.push_back(cid);
    changedIds_.push_back(cid);
    return *this;
}

template <typename... Terms>
template <typename Fn>
void QueryBuilder<Terms...>::eachChunk(Fn&& fn) {
    filter_.canonicalize();
    const auto& matched = world_->queryCache().matchingArchetypes(filter_, world_->archetypes());
    const uint64_t tick = world_->currentTick();
    const auto& reg = world_->registry();

    for (Archetype* arch : matched) {
        const uint32_t nChunks = arch->chunkCount();
        for (uint32_t c = 0u; c < nChunks; ++c) {
            if (arch->chunks()[c].count == 0u) {
                continue;
            }
            if (!chunkPassesChangeFilter(*arch, c)) {
                continue;
            }
            detail::invokeChunkCallback(AccessList{}, fn, *arch, reg, c, tick);
        }
    }
}

template <typename... Terms>
template <typename Fn>
void QueryBuilder<Terms...>::each(Fn&& fn) {
    filter_.canonicalize();
    const auto& matched = world_->queryCache().matchingArchetypes(filter_, world_->archetypes());
    const uint64_t tick = world_->currentTick();
    const auto& reg = world_->registry();

    for (Archetype* arch : matched) {
        const uint32_t nChunks = arch->chunkCount();
        for (uint32_t c = 0u; c < nChunks; ++c) {
            if (arch->chunks()[c].count == 0u) {
                continue;
            }
            if (!chunkPassesChangeFilter(*arch, c)) {
                continue;
            }
            detail::invokeRowCallbacks(AccessList{}, fn, *arch, reg, c, tick);
        }
    }
}

template <typename... Terms>
template <typename Fn>
void QueryBuilder<Terms...>::parallelEachChunk(IJobSystem& jobSystem, Fn&& fn) {
    filter_.canonicalize();
    const auto& matched = world_->queryCache().matchingArchetypes(filter_, world_->archetypes());
    const uint64_t tick = world_->currentTick();
    const auto& reg = world_->registry();

    struct ChunkTask {
        Archetype* arch;
        uint32_t chunkIdx;
    };
    std::vector<ChunkTask> tasks;
    uint64_t rows = 0u;
    for (Archetype* arch : matched) {
        const uint32_t nChunks = arch->chunkCount();
        for (uint32_t c = 0u; c < nChunks; ++c) {
            if (arch->chunks()[c].count == 0u) {
                continue;
            }
            if (!chunkPassesChangeFilter(*arch, c)) {
                continue;
            }
            tasks.push_back(ChunkTask{arch, c});
            rows += arch->chunks()[c].count;
        }
    }

    if (tasks.empty()) {
        return;
    }

    // A batch was one chunk. A relation that splits archetypes (InSector) leaves many
    // chunks with a few rows each, and handing them out one by one cost more than the work. A
    // batch is now about a thousand rows; a query of a few thousand rows runs where it is called.
    // The batches depend on the chunks only, never on the number of threads.
    const uint32_t taskCount = static_cast<uint32_t>(tasks.size());
    if (rows < 4096u) {
        for (uint32_t i = 0u; i < taskCount; ++i) {
            detail::invokeChunkCallback(AccessList{}, fn, *tasks[i].arch, reg, tasks[i].chunkIdx, tick);
        }
        return;
    }
    const uint32_t grain = static_cast<uint32_t>(uint64_t{taskCount} * 1024u / rows);

    jobSystem.parallelFor(taskCount, grain == 0u ? 1u : grain,
                          [&](uint32_t begin, uint32_t end, uint32_t /*workerIdx*/) {
                              for (uint32_t i = begin; i < end; ++i) {
                                  detail::invokeChunkCallback(AccessList{}, fn, *tasks[i].arch,
                                                              reg, tasks[i].chunkIdx, tick);
                              }
                          });
}

template <typename... Terms>
uint32_t QueryBuilder<Terms...>::count() {
    filter_.canonicalize();
    const auto& matched = world_->queryCache().matchingArchetypes(filter_, world_->archetypes());
    uint32_t total = 0u;
    for (Archetype* arch : matched) {
        const uint32_t nChunks = arch->chunkCount();
        for (uint32_t c = 0u; c < nChunks; ++c) {
            const uint32_t cnt = arch->chunks()[c].count;
            if (cnt == 0u) {
                continue;
            }
            if (!chunkPassesChangeFilter(*arch, c)) {
                continue;
            }
            total += cnt;
        }
    }
    return total;
}

} // namespace cyorbe
