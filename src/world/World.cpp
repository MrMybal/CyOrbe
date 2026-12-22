#include "diagnostics/Trace.h"
#include "cyorbe/world/World.h"

#include <algorithm>
#include <atomic>
#include <cassert>
#include <cstddef>
#include <cstring>
#include <new>
#include <utility>

namespace cyorbe {

namespace {

[[nodiscard]] uint64_t nextContentId() noexcept {
    static std::atomic<uint64_t> next{1u};
    return next.fetch_add(1u, std::memory_order_relaxed);
}

// A copy of a component value, held outside the chunks while an entity moves between archetypes.
// The value given to addRaw may be in a chunk of this world (another component of the entity, the
// row that fills its hole, the slot itself): read after the move, it was the value of a neighbour.
class DetachedValue {
public:
    DetachedValue(const TypeInfo& info, const void* source) : info_(info) {
        if (info.size > sizeof(inline_) || info.alignment > kInlineAlignment) {
            heap_ = ::operator new(info.size, heapAlignment());
        }
        info_.copyConstructAt(data(), source);
    }
    ~DetachedValue() {
        if (!moved_) {
            info_.destroyAt(data());
        }
        if (heap_ != nullptr) {
            ::operator delete(heap_, heapAlignment());
        }
    }
    DetachedValue(const DetachedValue&) = delete;
    DetachedValue& operator=(const DetachedValue&) = delete;

    void relocateTo(void* slot) noexcept {
        info_.relocateAt(slot, data());
        moved_ = true;
    }

private:
    static constexpr size_t kInlineAlignment = 64u;
    [[nodiscard]] std::align_val_t heapAlignment() const noexcept {
        return std::align_val_t{std::max<size_t>(info_.alignment, alignof(std::max_align_t))};
    }
    [[nodiscard]] void* data() noexcept { return heap_ != nullptr ? heap_ : static_cast<void*>(inline_); }

    const TypeInfo& info_;
    void* heap_{nullptr};
    bool moved_{false};
    alignas(kInlineAlignment) std::byte inline_[256];
};

} // namespace

World::World() {
    registry_.registerComponent<PrefabTag>();
    registry_.registerComponent<LocalTransform>();
    registry_.registerComponent<WorldTransform>();
    contentId_ = nextContentId();
    emptyArchetype_ = getOrCreateArchetype(ArchetypeSignature{});
}

World::~World() {
    observers_.clear();
    for (auto& arch : archetypes_) {
        arch->destroyAll(chunkPool_);
    }
    archetypes_.clear();
    archetypeMap_.clear();
    queryCache_.clear();
}

void World::reserveEntities(uint32_t capacity) {
    CYORBE_TRACE_SCOPE("CyOrbe.World.Reserve");
    entities_.reserve(capacity);
    entityIndex_.reserve(capacity);
}

void World::clear() {
    CYORBE_TRACE_SCOPE("CyOrbe.World.Clear");
    observers_.clear();
    relations_.clear();
    prefabs_.clear();
    for (auto& arch : archetypes_) {
        arch->destroyAll(chunkPool_);
    }
    archetypes_.clear();
    archetypeMap_.clear();
    queryCache_.clear();
    entities_.clear();
    entityIndex_.clear();
    currentTick_ = 1u;
    contentId_ = nextContentId();
    emptyArchetype_ = getOrCreateArchetype(ArchetypeSignature{});
}

World::Content::~Content() {
    // The blocks are plain aligned allocations: any pool frees them.
    ChunkPool pool;
    for (auto& arch : archetypes) {
        arch->destroyAll(pool);
    }
}

World::Content World::takeContent() {
    CYORBE_TRACE_SCOPE("CyOrbe.World.TakeContent");
    Content content;
    content.entities = std::move(entities_);
    content.entityIndex = std::move(entityIndex_);
    content.archetypes.swap(archetypes_);
    content.archetypeMap.swap(archetypeMap_);
    content.emptyArchetype = emptyArchetype_;
    content.relations = relations_.takeEdges();
    content.hierarchy = std::move(hierarchy_);
    content.prefabs = std::move(prefabs_);
    content.observers = observers_; // copied: the handles this world gives go on from the same number
    content.currentTick = currentTick_;
    content.contentId = contentId_;

    // What a move leaves is not specified (and the plain counters keep their value).
    hierarchy_ = Hierarchy{};
    clear();
    return content;
}

void World::putContent(Content&& content) {
    CYORBE_TRACE_SCOPE("CyOrbe.World.PutContent");
    clear();
    entities_ = std::move(content.entities);
    entityIndex_ = std::move(content.entityIndex);
    // Swapped: `content` leaves with the empty archetype clear() made, and frees it.
    archetypes_.swap(content.archetypes);
    archetypeMap_.swap(content.archetypeMap);
    std::swap(emptyArchetype_, content.emptyArchetype);
    relations_ = std::move(content.relations);
    hierarchy_ = std::move(content.hierarchy);
    prefabs_ = std::move(content.prefabs);
    observers_.restore(std::move(content.observers));
    currentTick_ = content.currentTick;
    contentId_ = content.contentId;
    queryCache_.clear(); // it named the archetypes that just left
}

bool World::unregisterComponent(ComponentId id) {
    for (const auto& arch : archetypes_) {
        if (arch->hasComponent(id)) {
            return false;
        }
    }
    const TypeInfo* info = registry_.find(id);
    if (info == nullptr) {
        return false;
    }
    if (info->cppType != nullptr) {
        discardSlots_.erase(detail::TypeKey{info->cppType}); // a value of the type, and its destructor
    }
    queryCache_.clear();
    return registry_.unregisterComponent(id);
}

void World::setCurrentTick(uint64_t tick) noexcept {
    const uint64_t next = tick == 0u ? 1u : tick;
    if (next < currentTick_) {
        contentId_ = nextContentId();
    }
    currentTick_ = next;
}

EntityId World::createEntity(EntityFlag flags) {
    const EntityId id = entities_.create(flags);
    uint32_t chunkIdx = 0u;
    uint32_t rowIdx = 0u;
    emptyArchetype_->allocateRow(id, currentTick_, chunkPool_, chunkIdx, rowIdx);
    entityIndex_.set(id, EntityLocation{emptyArchetype_, chunkIdx, rowIdx});
    return id;
}

EntityId World::restoreEntity(EntityId entity) {
    const EntityId id = entities_.createAt(entity);
    if (id.isValid()) {
        uint32_t chunkIdx = 0u;
        uint32_t rowIdx = 0u;
        emptyArchetype_->allocateRow(id, currentTick_, chunkPool_, chunkIdx, rowIdx);
        entityIndex_.set(id, EntityLocation{emptyArchetype_, chunkIdx, rowIdx});
    }
    return id;
}

EntityId World::cloneEntityFrom(const World& srcWorld, EntityId srcEntity, ComponentId extraTagOrPair) {
    if (!srcWorld.isAlive(srcEntity)) {
        return EntityId::null();
    }
    const EntityLocation srcLoc = srcWorld.entityLocation(srcEntity);
    if (!srcLoc.isValid()) {
        return createEntity(srcWorld.getFlags(srcEntity));
    }

    // Build destination signature in one shot (excluding source pair tags, optionally adding extraTagOrPair)
    std::vector<ComponentId> dstIds;
    dstIds.reserve(srcLoc.archetype->signature().ids.size() + 1u);
    for (ComponentId cid : srcLoc.archetype->signature().ids) {
        if (isPairComponentId(cid)) {
            continue;
        }
        const TypeInfo* srcInfo = srcWorld.registry().find(cid);
        if (srcInfo == nullptr) {
            continue;
        }
        if (!srcInfo->canCopy() && !srcInfo->canConstructDefault()) {
            continue; // nothing to put in the slot
        }
        registry_.registerTypeInfo(*srcInfo); // stops when this world has another type there
        dstIds.push_back(cid);
    }
    if (extraTagOrPair != kInvalidComponentId) {
        if (registry_.find(extraTagOrPair) == nullptr) {
            registry_.registerPairTag(extraTagOrPair);
        }
        dstIds.push_back(extraTagOrPair);
    }

    Archetype* dstArch = getOrCreateArchetype(ArchetypeSignature(std::move(dstIds)));
    const EntityId dstEnt = entities_.create(srcWorld.getFlags(srcEntity));
    uint32_t dstChunk = 0u;
    uint32_t dstRow = 0u;
    dstArch->allocateRow(dstEnt, currentTick_, chunkPool_, dstChunk, dstRow);

    // Copy all data columns directly into the destination chunk (zero intermediate archetype transitions!)
    const uint32_t srcCols = srcLoc.archetype->dataColumnCount();
    for (uint32_t sc = 0u; sc < srcCols; ++sc) {
        const TypeInfo* info = srcLoc.archetype->dataColumnInfo(sc);
        const uint32_t dc = dstArch->findDataColumn(info->id);
        if (dc != UINT32_MAX) {
            const void* srcPtr = srcLoc.archetype->componentPtr(srcLoc.chunkIndex, sc, srcLoc.rowIndex);
            void* dstPtr = dstArch->componentPtr(dstChunk, dc, dstRow);
            if (info->canCopy()) {
                info->copyConstructAt(dstPtr, srcPtr);
            } else {
                info->constructDefaultAt(dstPtr);
            }
            dstArch->markColumnModified(dstChunk, dc, currentTick_);
        }
    }

    entityIndex_.set(dstEnt, EntityLocation{dstArch, dstChunk, dstRow});
    return dstEnt;
}

bool World::destroyEntity(EntityId entity) {
    if (!entities_.beginDestroy(entity)) {
        return false;
    }
    // One entity whose dependents (its children, with ChildOf) are destroyed before it. They are kept
    // on a list, not on the call stack: a hierarchy may be deeper than the stack is long.
    struct Frame {
        EntityId entity;
        std::vector<EntityId> dependents;
        size_t next{0u};
    };
    // Should a callback throw, the entities can be destroyed again. Nothing to take back otherwise.
    struct Unmark {
        EntityPool& entities;
        EntityId root;
        std::vector<Frame> frames;
        ~Unmark() {
            for (const Frame& frame : frames) {
                entities.endDestroy(frame.entity);
            }
            entities.endDestroy(root);
        }
    } work{entities_, entity, {}};
    const uint64_t content = contentId_; // a callback may clear the world

    std::vector<EntityId> dependents = detachDependents(entity);
    if (dependents.empty()) {
        return finishDestroy(entity);
    }
    work.frames.push_back(Frame{entity, std::move(dependents)});
    bool destroyed = false;
    while (!work.frames.empty()) {
        Frame& frame = work.frames.back();
        if (frame.next < frame.dependents.size()) {
            const EntityId dependent = frame.dependents[frame.next++];
            if (entities_.beginDestroy(dependent)) { // false: gone, or on its way
                work.frames.push_back(Frame{dependent, {}});
                work.frames.back().dependents = detachDependents(dependent); // `frame` is void from here
            }
            continue;
        }
        const EntityId done = frame.entity;
        destroyed = finishDestroy(done);
        if (contentId_ != content) {
            return true;
        }
        entities_.endDestroy(done);
        work.frames.pop_back();
    }
    return destroyed;
}

std::vector<EntityId> World::detachDependents(EntityId entity) {
    std::vector<EntityId> dependents;
    for (const auto& edge : relations_.allIncoming(entity)) {
        const auto& pol = relations_.policy(edge.relation);
        // Remove the edge first to avoid re-entrancy / cycles
        relations_.remove(edge.source, edge.relation, entity);
        if (pol.fragmentByTarget && isAlive(edge.source)) {
            removeRaw(edge.source, makePairComponentId(edge.relation, entity));
        }
        if (pol.onDeleteTarget == OnDeleteTarget::Cascade) {
            dependents.push_back(edge.source);
        }
    }
    relations_.clearIncoming(entity);
    return dependents;
}

bool World::finishDestroy(EntityId entity) {
    const uint64_t content = contentId_;

    // 1. Detach outgoing relations
    relations_.clearOutgoing(entity);

    // 2. Fire OnRemove observers for every component and tag on this entity BEFORE destruction
    {
        const EntityLocation loc = entityIndex_.get(entity);
        if (loc.isValid()) {
            const std::vector<ComponentId> comps = loc.archetype->signature().ids;
            for (ComponentId cid : comps) {
                if (isPairComponentId(cid) || !hasRaw(entity, cid)) {
                    continue; // hasRaw: a callback may have removed it, which has told its observers
                }
                notifyRemoval(entity, cid);
                if (contentId_ != content) {
                    return true;
                }
            }
        }
    }

    // 3. Clear prefab overrides & destroy entity row
    prefabs_.clearAllOverrides(entity);

    const EntityLocation finalLoc = entityIndex_.get(entity);
    if (finalLoc.isValid()) {
        EntityId movedEntity = EntityId::null();
        finalLoc.archetype->destroyRow(finalLoc.chunkIndex, finalLoc.rowIndex,
                                       currentTick_, chunkPool_, movedEntity);
        if (movedEntity.isValid()) {
            entityIndex_.set(movedEntity,
                             EntityLocation{finalLoc.archetype, finalLoc.chunkIndex, finalLoc.rowIndex});
        }
        entityIndex_.remove(entity);
    }

    return entities_.destroy(entity);
}

Archetype* World::getOrCreateArchetype(ArchetypeSignature signature) {
    if (auto it = archetypeMap_.find(signature); it != archetypeMap_.end()) {
        return it->second;
    }
    const uint32_t newId = static_cast<uint32_t>(archetypes_.size());
    auto arch = std::make_unique<Archetype>(newId, signature, registry_);
    Archetype* rawPtr = arch.get();
    archetypes_.push_back(std::move(arch));
    archetypeMap_.emplace(rawPtr->signature(), rawPtr);
    queryCache_.onArchetypeCreated(rawPtr);
    return rawPtr;
}

Archetype* World::transitionAdd(Archetype* src, ComponentId compId) {
    if (Archetype* cached = src->getAddEdge(compId)) {
        return cached;
    }
    ArchetypeSignature dstSig = src->signature().with(compId);
    Archetype* dst = getOrCreateArchetype(std::move(dstSig));
    src->setAddEdge(compId, dst);
    dst->setRemoveEdge(compId, src);
    return dst;
}

Archetype* World::transitionRemove(Archetype* src, ComponentId compId) {
    if (Archetype* cached = src->getRemoveEdge(compId)) {
        return cached;
    }
    ArchetypeSignature dstSig = src->signature().without(compId);
    Archetype* dst = getOrCreateArchetype(std::move(dstSig));
    src->setRemoveEdge(compId, dst);
    dst->setAddEdge(compId, src);
    return dst;
}

void World::moveEntityBetweenArchetypes(EntityId entity, EntityLocation srcLoc, Archetype* dstArch,
                                        uint32_t& outDstChunk, uint32_t& outDstRow) {
    Archetype* srcArch = srcLoc.archetype;
    dstArch->allocateRow(entity, currentTick_, chunkPool_, outDstChunk, outDstRow);

    const uint32_t srcCols = srcArch->dataColumnCount();
    for (uint32_t sc = 0u; sc < srcCols; ++sc) {
        const TypeInfo* info = srcArch->dataColumnInfo(sc);
        void* srcPtr = srcArch->componentPtr(srcLoc.chunkIndex, sc, srcLoc.rowIndex);
        const uint32_t dc = dstArch->findDataColumn(info->id);
        if (dc != UINT32_MAX) {
            void* dstPtr = dstArch->componentPtr(outDstChunk, dc, outDstRow);
            info->relocateAt(dstPtr, srcPtr);
            const uint64_t srcTick = srcArch->columnModifiedTick(srcLoc.chunkIndex, sc);
            if (srcTick > dstArch->columnModifiedTick(outDstChunk, dc)) {
                dstArch->markColumnModified(outDstChunk, dc, srcTick);
            }
        } else {
            info->destroyAt(srcPtr);
        }
    }

    EntityId movedEntity = EntityId::null();
    srcArch->fillVacatedRow(srcLoc.chunkIndex, srcLoc.rowIndex, currentTick_, chunkPool_, movedEntity);
    if (movedEntity.isValid()) {
        entityIndex_.set(movedEntity, EntityLocation{srcArch, srcLoc.chunkIndex, srcLoc.rowIndex});
    }

    entityIndex_.set(entity, EntityLocation{dstArch, outDstChunk, outDstRow});
}

void* World::prepareAddSlot(EntityId entity, const TypeInfo& info) {
    wasAlreadyPresent_ = false;
    if (!entities_.isAlive(entity)) {
        return nullptr;
    }

    const EntityLocation loc = entityIndex_.get(entity);
    if (!loc.isValid()) {
        return nullptr;
    }

    if (loc.archetype->hasComponent(info.id)) {
        wasAlreadyPresent_ = true;
        const uint32_t col = loc.archetype->findDataColumn(info.id);
        if (col == UINT32_MAX) {
            return nullptr;
        }
        loc.archetype->markColumnModified(loc.chunkIndex, col, currentTick_);
        return loc.archetype->componentPtr(loc.chunkIndex, col, loc.rowIndex);
    }

    Archetype* dstArch = transitionAdd(loc.archetype, info.id);
    uint32_t dstChunk = 0u;
    uint32_t dstRow = 0u;
    moveEntityBetweenArchetypes(entity, loc, dstArch, dstChunk, dstRow);

    const uint32_t col = dstArch->findDataColumn(info.id);
    assert(col != UINT32_MAX);
    dstArch->markColumnModified(dstChunk, col, currentTick_);
    return dstArch->componentPtr(dstChunk, col, dstRow);
}

void* World::notifyComponentMutation(EntityId entity, ComponentId compId, void* data,
                                     bool isAdd, bool isSet) {
    if (isPairComponentId(compId)) {
        return data;
    }
    // Whatever runs here (an instance that receives the value, an observer) may move the entity.
    bool mayHaveMoved = false;
    if (!prefabs_.isInternalSyncActive()) {
        if (prefabOf(entity).isValid()) {
            prefabs_.markOverridden(entity, compId);
        }
        if (static_cast<uint16_t>(entities_.getFlags(entity) & EntityFlag::IsPrefab) != 0u) {
            prefabs_.propagateComponent(*this, entity, compId);
            mayHaveMoved = true;
        }
    }
    // False once the entity no longer has the component: the rest of the notification is void.
    const auto relocate = [&]() -> bool {
        if (mayHaveMoved) {
            if (!hasRaw(entity, compId)) {
                data = nullptr;
                return false;
            }
            data = getMutRawNoOverride(entity, compId);
            mayHaveMoved = false;
        }
        return true;
    };

    if (isAdd && relocate()) {
        mayHaveMoved = observers_.trigger(*this, ObserverEvent::OnAdd, compId, entity, data);
    }
    if (isSet && relocate() && data != nullptr) {
        mayHaveMoved = observers_.trigger(*this, ObserverEvent::OnSet, compId, entity, data);
    }
    (void)relocate();
    return data;
}

void* World::addRaw(EntityId entity, ComponentId compId, const void* initialData) {
    if (!entities_.isAlive(entity)) {
        return nullptr;
    }
    const TypeInfo* info = registry_.find(compId);
    if (info == nullptr) {
        return nullptr;
    }
    if (info->isTag || info->size == 0u) {
        addTagRaw(entity, compId);
        return nullptr;
    }

    if (initialData != nullptr ? !info->canCopy() : !info->canConstructDefault() && !hasRaw(entity, compId)) {
        return nullptr; // refused before the entity moves: no slot is left without a value
    }

    void* slot = nullptr;
    bool isNew = false;
    if (initialData != nullptr) {
        DetachedValue value(*info, initialData); // read before the entity moves
        slot = prepareAddSlot(entity, *info);
        if (slot == nullptr) {
            return nullptr;
        }
        isNew = !wasAlreadyPresent_;
        if (!isNew) {
            info->destroyAt(slot);
        }
        value.relocateTo(slot);
    } else {
        slot = prepareAddSlot(entity, *info);
        if (slot == nullptr) {
            return nullptr;
        }
        isNew = !wasAlreadyPresent_;
        if (isNew) {
            info->constructDefaultAt(slot);
        }
    }

    return notifyComponentMutation(entity, compId, slot, isNew, true);
}

void* World::addRawMoved(EntityId entity, ComponentId compId, void* value) {
    const TypeInfo* info = registry_.find(compId);
    if (info == nullptr || value == nullptr || !entities_.isAlive(entity)) {
        return nullptr;
    }
    if (info->isTag || info->size == 0u) {
        addTagRaw(entity, compId);
        return nullptr;
    }
    void* slot = prepareAddSlot(entity, *info);
    if (slot == nullptr) {
        return nullptr;
    }
    const bool isNew = !wasAlreadyPresent_;
    if (!isNew) {
        info->destroyAt(slot);
    }
    info->moveConstructAt(slot, value);
    return notifyComponentMutation(entity, compId, slot, isNew, true);
}

bool World::addTagRaw(EntityId entity, ComponentId tagOrPairId) {
    if (!entities_.isAlive(entity)) {
        return false;
    }
    if (const TypeInfo* info = registry_.find(tagOrPairId); info == nullptr) {
        registry_.registerPairTag(tagOrPairId);
    } else if (!info->isTag) {
        return false;
    }
    const EntityLocation loc = entityIndex_.get(entity);
    if (!loc.isValid() || loc.archetype->hasComponent(tagOrPairId)) {
        return false;
    }

    Archetype* dstArch = transitionAdd(loc.archetype, tagOrPairId);
    uint32_t dstChunk = 0u;
    uint32_t dstRow = 0u;
    moveEntityBetweenArchetypes(entity, loc, dstArch, dstChunk, dstRow);

    notifyComponentMutation(entity, tagOrPairId, nullptr, true, false);
    return true;
}

void World::notifyArrived(std::span<const EntityId> entities) {
    // Listed before the first callback: a component that a callback adds was told already.
    std::vector<std::pair<EntityId, ComponentId>> arrived;
    const Archetype* archetype = nullptr;
    std::vector<ComponentId> observed; // of that archetype: neighbours mostly share one
    for (const EntityId entity : entities) {
        const EntityLocation loc = entityLocation(entity);
        if (!loc.isValid()) {
            continue;
        }
        if (loc.archetype != archetype) {
            archetype = loc.archetype;
            observed.clear();
            for (const ComponentId cid : archetype->signature().ids) {
                if (!isPairComponentId(cid) && (observers_.observes(ObserverEvent::OnAdd, cid) ||
                                                observers_.observes(ObserverEvent::OnSet, cid))) {
                    observed.push_back(cid);
                }
            }
        }
        for (const ComponentId cid : observed) {
            arrived.emplace_back(entity, cid);
        }
    }
    const uint64_t content = contentId_;
    for (const auto& [entity, cid] : arrived) {
        for (const ObserverEvent event : {ObserverEvent::OnAdd, ObserverEvent::OnSet}) {
            // A callback may have removed it, or replaced the whole content of the world.
            if (contentId_ != content) {
                return;
            }
            if (hasRaw(entity, cid) && observers_.observes(event, cid)) {
                observers_.trigger(*this, event, cid, entity, getMutRawNoOverride(entity, cid));
            }
        }
    }
}

bool World::notifyRemoval(EntityId entity, ComponentId compId) {
    const std::pair<EntityId, ComponentId> removal{EntityId{entity.identityKey()}, compId};
    if (std::find(removing_.begin(), removing_.end(), removal) != removing_.end()) {
        return false;
    }
    struct Pop {
        std::vector<std::pair<EntityId, ComponentId>>& removing;
        ~Pop() { removing.pop_back(); }
    };
    removing_.push_back(removal);
    const Pop pop{removing_};
    observers_.trigger(*this, ObserverEvent::OnRemove, compId, entity, getMutRawNoOverride(entity, compId));
    return true;
}

bool World::removeRaw(EntityId entity, ComponentId compId) {
    if (!entities_.isAlive(entity)) {
        return false;
    }
    const EntityLocation loc = entityIndex_.get(entity);
    if (!loc.isValid() || !loc.archetype->hasComponent(compId)) {
        return false;
    }

    if (!isPairComponentId(compId)) {
        if (!notifyRemoval(entity, compId)) {
            return false;
        }
        if (!entities_.isAlive(entity)) {
            return true;
        }
    }

    const EntityLocation curLoc = entityIndex_.get(entity);
    if (!curLoc.isValid() || !curLoc.archetype->hasComponent(compId)) {
        return false;
    }

    Archetype* dstArch = transitionRemove(curLoc.archetype, compId);
    uint32_t dstChunk = 0u;
    uint32_t dstRow = 0u;
    moveEntityBetweenArchetypes(entity, curLoc, dstArch, dstChunk, dstRow);

    if (!prefabs_.isInternalSyncActive() && !isPairComponentId(compId)) {
        if (prefabOf(entity).isValid()) {
            prefabs_.markOverridden(entity, compId);
        }
        if (static_cast<uint16_t>(entities_.getFlags(entity) & EntityFlag::IsPrefab) != 0u) {
            prefabs_.propagateRemoval(*this, entity, compId);
        }
    }

    return true;
}

bool World::hasRaw(EntityId entity, ComponentId compId) const noexcept {
    if (!entities_.isAlive(entity)) {
        return false;
    }
    const EntityLocation loc = entityIndex_.get(entity);
    return loc.isValid() && loc.archetype->hasComponent(compId);
}

const void* World::getRaw(EntityId entity, ComponentId compId) const noexcept {
    if (!entities_.isAlive(entity)) {
        return nullptr;
    }
    const EntityLocation loc = entityIndex_.get(entity);
    if (!loc.isValid()) {
        return nullptr;
    }
    const uint32_t col = loc.archetype->findDataColumn(compId);
    if (col == UINT32_MAX) {
        return nullptr;
    }
    return loc.archetype->componentPtr(loc.chunkIndex, col, loc.rowIndex);
}

void* World::getMutRawNoOverride(EntityId entity, ComponentId compId) noexcept {
    if (!entities_.isAlive(entity)) {
        return nullptr;
    }
    const EntityLocation loc = entityIndex_.get(entity);
    if (!loc.isValid()) {
        return nullptr;
    }
    const uint32_t col = loc.archetype->findDataColumn(compId);
    if (col == UINT32_MAX) {
        return nullptr;
    }
    loc.archetype->markColumnModified(loc.chunkIndex, col, currentTick_);
    return loc.archetype->componentPtr(loc.chunkIndex, col, loc.rowIndex);
}

void* World::getMutRaw(EntityId entity, ComponentId compId) noexcept {
    void* ptr = getMutRawNoOverride(entity, compId);
    if (ptr != nullptr && !prefabs_.isInternalSyncActive() && !isPairComponentId(compId)) {
        if (prefabOf(entity).isValid()) {
            prefabs_.markOverridden(entity, compId);
        }
    }
    return ptr;
}

bool World::addRelation(EntityId source, RelationId rel, EntityId target) {
    if (!entities_.isAlive(source) || !entities_.isAlive(target) || source.index() == target.index()) {
        return false;
    }
    if (entities_.isBeingDestroyed(source) || entities_.isBeingDestroyed(target)) {
        return false; // their relations are detached already: this one would outlive them
    }

    EntityId replacedTarget = EntityId::null();
    if (!relations_.add(source, rel, target, replacedTarget)) {
        return false;
    }

    const auto& pol = relations_.policy(rel);
    if (pol.fragmentByTarget) {
        const ComponentId newPair = makePairComponentId(rel, target);
        if (replacedTarget.isValid()) {
            const ComponentId oldPair = makePairComponentId(rel, replacedTarget);
            // An entity that changes target (an entity that changes sector) moved twice,
            // out of the archetype of the old pair and into the one of the new. It moves once:
            // the archetype in between is only looked up. Pairs have no observer and no prefab
            // bookkeeping, so nothing else happened in the two steps.
            const EntityLocation loc = entityIndex_.get(source);
            if (loc.isValid() && loc.archetype->hasComponent(oldPair) && !loc.archetype->hasComponent(newPair)) {
                if (registry_.find(newPair) == nullptr) {
                    registry_.registerPairTag(newPair);
                }
                Archetype* dstArch = transitionAdd(transitionRemove(loc.archetype, oldPair), newPair);
                uint32_t dstChunk = 0u;
                uint32_t dstRow = 0u;
                moveEntityBetweenArchetypes(source, loc, dstArch, dstChunk, dstRow);
                return true;
            }
            removeRaw(source, oldPair);
        }
        addTagRaw(source, newPair);
    }
    return true;
}

bool World::removeRelation(EntityId source, RelationId rel, EntityId target) {
    // A handle that outlived its entity (a command replayed late) names nothing. The store is
    // keyed by index: without this, it removed the relation of the entity that took the slot since.
    if (!entities_.isAlive(source) || !entities_.isAlive(target)) {
        return false;
    }
    if (!relations_.remove(source, rel, target)) {
        return false;
    }
    const auto& pol = relations_.policy(rel);
    if (pol.fragmentByTarget && entities_.isAlive(source)) {
        removeRaw(source, makePairComponentId(rel, target));
    }
    return true;
}

bool World::hasRelation(EntityId source, RelationId rel, EntityId target) const noexcept {
    if (!entities_.isAlive(source) || !entities_.isAlive(target)) {
        return false;
    }
    return relations_.has(source, rel, target);
}

uint64_t World::stateHash64() const noexcept {
    CYORBE_TRACE_SCOPE("CyOrbe.World.Hash");
    uint64_t h = kFnv1aOffsetBasis64;
    h = hashCombine64(h, static_cast<uint64_t>(entities_.aliveCount()));

    const uint32_t slots = entities_.slotCount();
    for (uint32_t idx = 0u; idx < slots; ++idx) {
        const EntityId e = entities_.currentEntity(idx);
        if (!e.isValid()) {
            continue;
        }
        h = hashCombine64(h, e.raw);

        const EntityLocation loc = entityIndex_.get(e);
        if (loc.isValid()) {
            const Archetype* arch = loc.archetype;
            h = hashCombine64(h, arch->signature().hash);

            const uint32_t cols = arch->dataColumnCount();
            for (uint32_t c = 0u; c < cols; ++c) {
                const TypeInfo* info = arch->dataColumnInfo(c);
                h = hashCombine64(h, info->id);
                const void* ptr = arch->componentPtr(loc.chunkIndex, c, loc.rowIndex);
                info->hashAt(ptr, h);
            }
        }

        // Include outgoing relations in deterministic canonical order
        auto outgoing = relations_.allOutgoing(e);
        if (!outgoing.empty()) {
            std::sort(outgoing.begin(), outgoing.end(), [](const Pair& a, const Pair& b) {
                if (a.relation != b.relation) {
                    return a.relation < b.relation;
                }
                return a.target.raw < b.target.raw;
            });
            for (const Pair& p : outgoing) {
                h = hashCombine64(h, p.toComponentId());
                h = hashCombine64(h, p.target.raw);
            }
        }
    }

    return h;
}

} // namespace cyorbe
