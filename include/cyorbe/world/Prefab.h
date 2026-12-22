#pragma once

#include "cyorbe/core/Component.h"
#include "cyorbe/core/Entity.h"

#include <cstdint>
#include <span>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace cyorbe {

class World;

/// Zero-byte tag attached automatically to Prefab template entities so standard queries can exclude them.
struct PrefabTag {};

template <>
struct ComponentTraits<PrefabTag> {
    static constexpr std::string_view kCustomName = "cyorbe.PrefabTag";
};

/// Component id of cyorbe::PersistentId (cyorbe/persistence/WorldSerializer.h, which checks that the
/// two agree). The persistent id is who an entity is, not what it is made of: an instance never
/// inherits the one of its prefab. CyOrbe::Core names it by its id because it does not see CyKive.
inline constexpr ComponentId kPersistentIdComponentId = stableComponentId("cyorbe.PersistentId");

/// Manages in-memory Prefab templates, InstanceOf instantiation, local component overrides,
/// and propagation of Prefab changes to non-overridden instances.
class PrefabManager {
public:
    PrefabManager() = default;

    void clear();

    /// Creates a new Prefab template entity (marked with EntityFlag::IsPrefab and PrefabTag).
    [[nodiscard]] EntityId createPrefab(World& world);

    /// Instantiates a Prefab (including any ChildOf prefab hierarchy) into a live entity tree.
    /// A component that can be moved but not copied has its default value on the instance (it is left
    /// out when its type has none), and is not changed by propagate().
    [[nodiscard]] EntityId instantiate(World& world, EntityId prefab);

    /// Propagates current component values/tags from `prefab` to all live instances for non-overridden components.
    void propagate(World& world, EntityId prefab);

    /// Propagates a single component update from `prefab` to all non-overridden instances.
    void propagateComponent(World& world, EntityId prefab, ComponentId compId);

    /// Propagates a component removal from `prefab` to all non-overridden instances.
    void propagateRemoval(World& world, EntityId prefab, ComponentId compId);

    // Override tracking per instance
    void markOverridden(EntityId instance, ComponentId compId);
    void clearOverride(EntityId instance, ComponentId compId);
    [[nodiscard]] bool isOverridden(EntityId instance, ComponentId compId) const noexcept;
    void clearAllOverrides(EntityId instance);
    /// The components customized on `instance`, sorted; and the list put back whole.
    [[nodiscard]] std::vector<ComponentId> overriddenComponents(EntityId instance) const;
    void setOverriddenComponents(EntityId instance, std::span<const ComponentId> components);

    /// Reverts an overridden component on `instance` back to the Prefab's current value.
    bool revertOverride(World& world, EntityId instance, ComponentId compId);

    [[nodiscard]] bool isInternalSyncActive() const noexcept { return internalSyncDepth_ > 0; }

private:
    struct InternalSyncGuard {
        int& depth;
        explicit InternalSyncGuard(int& d) : depth(d) { ++depth; }
        ~InternalSyncGuard() { --depth; }
    };

    /// The instance of one prefab entity, without its children.
    [[nodiscard]] EntityId instantiateOne(World& world, EntityId prefab);
    void copyComponentFromPrefab(World& world, EntityId prefab, EntityId instance, ComponentId compId);

    std::unordered_map<uint32_t, std::unordered_set<ComponentId>> overrides_;
    int internalSyncDepth_{0};
};

} // namespace cyorbe
