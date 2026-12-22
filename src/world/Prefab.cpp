#include "diagnostics/Trace.h"
#include "cyorbe/world/Prefab.h"

#include "cyorbe/storage/Relations.h"
#include "cyorbe/world/World.h"

#include <algorithm>
#include <vector>

namespace cyorbe {

void PrefabManager::clear() {
    overrides_.clear();
    internalSyncDepth_ = 0;
}

EntityId PrefabManager::createPrefab(World& world) {
    EntityId prefab = world.createEntity(EntityFlag::IsPrefab);
    world.add<PrefabTag>(prefab);
    return prefab;
}

void PrefabManager::copyComponentFromPrefab(World& world, EntityId prefab, EntityId instance,
                                            ComponentId compId) {
    const ComponentId prefabTagId = world.registry().idOf<PrefabTag>();
    if (compId == prefabTagId || isPairComponentId(compId)) {
        return;
    }
    // The persistent id is who the prefab is. Copied, every instance carried the id of its prefab:
    // two entities under one id in a save, and only one of them found again by it.
    if (compId == kPersistentIdComponentId) {
        return;
    }
    const TypeInfo* info = world.registry().find(compId);
    if (info == nullptr) {
        return;
    }

    InternalSyncGuard guard(internalSyncDepth_);
    if (info->isTag || info->size == 0u) {
        world.addTagRaw(instance, compId);
    } else {
        if (!info->canCopy()) {
            // The prefab keeps its value (a handle, a buffer it owns). The instance gets the component
            // with a default one of its own, once, or goes without when the type has none.
            if (!world.hasRaw(instance, compId)) {
                world.addRaw(instance, compId);
            }
            return;
        }
        const void* srcData = world.getRaw(prefab, compId);
        if (srcData != nullptr) {
            world.addRaw(instance, compId, srcData);
        }
    }
}

EntityId PrefabManager::instantiate(World& world, EntityId prefab) {
    CYORBE_TRACE_SCOPE("CyOrbe.Prefab.Instantiate");
    const EntityId root = instantiateOne(world, prefab);
    if (!root.isValid()) {
        return root;
    }
    // The children, each before its own and before the next one. They wait on a list, not on the call
    // stack: a prefab may be deeper than the stack is long.
    struct Waiting {
        EntityId prefab;
        EntityId parent; // an instance
    };
    std::vector<Waiting> waiting;
    const auto pushChildren = [&](EntityId of, EntityId parent) {
        const auto children = world.childrenOf(of);
        for (size_t i = children.size(); i > 0u; --i) {
            waiting.push_back(Waiting{children[i - 1u], parent});
        }
    };
    pushChildren(prefab, root);
    while (!waiting.empty()) {
        const Waiting child = waiting.back();
        waiting.pop_back();
        const EntityId instance = instantiateOne(world, child.prefab);
        if (instance.isValid()) {
            world.addRelation<ChildOf>(instance, child.parent);
            pushChildren(child.prefab, instance);
        }
    }
    return root;
}

EntityId PrefabManager::instantiateOne(World& world, EntityId prefab) {
    if (!world.isAlive(prefab)) {
        return EntityId::null();
    }

    const EntityLocation prefabLoc = world.entityLocation(prefab);
    if (!prefabLoc.isValid()) {
        return EntityId::null();
    }

    EntityId instance = world.createEntity(EntityFlag::None);

    // Copy all non-internal components and tags from prefab
    {
        InternalSyncGuard guard(internalSyncDepth_);
        // Copy signature vector because archetype transitions during addRaw may reallocate/move
        const std::vector<ComponentId> comps = prefabLoc.archetype->signature().ids;
        for (ComponentId cid : comps) {
            copyComponentFromPrefab(world, prefab, instance, cid);
        }
        world.addRelation<InstanceOf>(instance, prefab);
    }
    // A prefab that is saved under an id gives instances that are too, each under an id of its own:
    // 0 here (PersistentId's default), which the host (or the next save) replaces by a new one.
    if (world.hasRaw(prefab, kPersistentIdComponentId)) {
        world.addRaw(instance, kPersistentIdComponentId);
    }

    return instance;
}

void PrefabManager::propagate(World& world, EntityId prefab) {
    CYORBE_TRACE_SCOPE("CyOrbe.Prefab.Propagate");
    if (!world.isAlive(prefab)) {
        return;
    }
    const EntityLocation prefabLoc = world.entityLocation(prefab);
    if (!prefabLoc.isValid()) {
        return;
    }

    const std::vector<ComponentId> prefabComps = prefabLoc.archetype->signature().ids;
    const auto instancesSpan = world.relations().sources(kRelationInstanceOf, prefab);
    std::vector<EntityId> instances(instancesSpan.begin(), instancesSpan.end());

    for (EntityId inst : instances) {
        if (!world.isAlive(inst)) {
            continue;
        }
        for (ComponentId cid : prefabComps) {
            if (isOverridden(inst, cid)) {
                continue;
            }
            copyComponentFromPrefab(world, prefab, inst, cid);
        }
    }
}

void PrefabManager::propagateComponent(World& world, EntityId prefab, ComponentId compId) {
    const ComponentId prefabTagId = world.registry().idOf<PrefabTag>();
    if (compId == prefabTagId || isPairComponentId(compId) || !world.isAlive(prefab)) {
        return;
    }

    const auto instancesSpan = world.relations().sources(kRelationInstanceOf, prefab);
    std::vector<EntityId> instances(instancesSpan.begin(), instancesSpan.end());

    for (EntityId inst : instances) {
        if (!world.isAlive(inst) || isOverridden(inst, compId)) {
            continue;
        }
        copyComponentFromPrefab(world, prefab, inst, compId);
    }
}

void PrefabManager::propagateRemoval(World& world, EntityId prefab, ComponentId compId) {
    const ComponentId prefabTagId = world.registry().idOf<PrefabTag>();
    if (compId == prefabTagId || isPairComponentId(compId)) {
        return;
    }

    const auto instancesSpan = world.relations().sources(kRelationInstanceOf, prefab);
    std::vector<EntityId> instances(instancesSpan.begin(), instancesSpan.end());

    InternalSyncGuard guard(internalSyncDepth_);
    for (EntityId inst : instances) {
        if (!world.isAlive(inst) || isOverridden(inst, compId)) {
            continue;
        }
        world.removeRaw(inst, compId);
    }
}

void PrefabManager::markOverridden(EntityId instance, ComponentId compId) {
    if (!instance.isValid() || isPairComponentId(compId)) {
        return;
    }
    overrides_[instance.index()].insert(compId);
}

void PrefabManager::clearOverride(EntityId instance, ComponentId compId) {
    if (auto it = overrides_.find(instance.index()); it != overrides_.end()) {
        it->second.erase(compId);
        if (it->second.empty()) {
            overrides_.erase(it);
        }
    }
}

bool PrefabManager::isOverridden(EntityId instance, ComponentId compId) const noexcept {
    auto it = overrides_.find(instance.index());
    if (it == overrides_.end()) {
        return false;
    }
    return it->second.find(compId) != it->second.end();
}

void PrefabManager::clearAllOverrides(EntityId instance) {
    overrides_.erase(instance.index());
}

std::vector<ComponentId> PrefabManager::overriddenComponents(EntityId instance) const {
    std::vector<ComponentId> result;
    if (auto it = overrides_.find(instance.index()); it != overrides_.end()) {
        result.assign(it->second.begin(), it->second.end());
        std::sort(result.begin(), result.end());
    }
    return result;
}

void PrefabManager::setOverriddenComponents(EntityId instance, std::span<const ComponentId> components) {
    clearAllOverrides(instance);
    for (ComponentId cid : components) {
        markOverridden(instance, cid);
    }
}

bool PrefabManager::revertOverride(World& world, EntityId instance, ComponentId compId) {
    if (!world.isAlive(instance)) {
        return false;
    }
    const EntityId prefab = world.relations().firstTarget(instance, kRelationInstanceOf);
    if (!prefab.isValid() || !world.isAlive(prefab)) {
        return false;
    }
    clearOverride(instance, compId);
    if (world.hasRaw(prefab, compId)) {
        copyComponentFromPrefab(world, prefab, instance, compId);
    } else {
        InternalSyncGuard guard(internalSyncDepth_);
        world.removeRaw(instance, compId);
    }
    return true;
}

} // namespace cyorbe
