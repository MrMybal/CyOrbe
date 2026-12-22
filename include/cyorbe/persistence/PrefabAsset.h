#pragma once

#include "cyorbe/persistence/WorldSerializer.h"

#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace cyorbe {

/// Version of the instance override patch (savePrefabOverrides / applyPrefabOverrides). Version 2
/// (CyOrbe 0.2): CySkalyr types, centimetres, +X forward, +Y right, +Z up. Other versions are refused
/// (StatusCode::Unsupported). Prefab assets themselves are world documents (kWorldFormatVersion).
inline constexpr uint32_t kPrefabOverridePatchVersion = 2u;

/// Persisted Prefab asset and DeltaCodec-compressed instance override patch.
class PrefabAsset {
public:
    /// Serializes a Prefab entity (and its ChildOf sub-hierarchy) into a .cykive binary asset.
    [[nodiscard]] static Expected<std::vector<uint8_t>> savePrefabBinary(
        const World& world,
        EntityId prefab,
        const PersistenceRegistry& registry,
        const WorldSaveOptions& opts = {});

    /// Loads a .cykive Prefab asset into `world` and returns the root Prefab EntityId.
    [[nodiscard]] static Expected<EntityId> loadPrefabBinary(
        std::span<const uint8_t> bytes,
        World& world,
        const PersistenceRegistry& registry,
        const WorldLoadOptions& opts = {});

    /// Encodes ONLY the fields/components overridden on `instance` relative to its source Prefab
    /// using CyKive::DeltaCodec (minimal byte footprint).
    [[nodiscard]] static Expected<std::vector<uint8_t>> saveInstanceOverrides(
        const World& world,
        EntityId instance,
        const PersistenceRegistry& registry);

    /// Instantiates `prefab` and reapplies saved DeltaCodec field overrides. OnAdd and OnSet are called
    /// once the patch is applied, with the values of the instance.
    /// Non-overridden fields automatically inherit any newer Prefab changes!
    [[nodiscard]] static Expected<EntityId> instantiateWithOverrides(
        World& world,
        EntityId prefab,
        std::span<const uint8_t> overridePatchBytes,
        const PersistenceRegistry& registry);

    /// Reapplies saved DeltaCodec field overrides onto an already-instantiated entity. OnSet (and OnAdd
    /// for what the entity did not have) is called once the whole patch is applied.
    [[nodiscard]] static Status applyInstanceOverrides(
        World& world,
        EntityId instance,
        std::span<const uint8_t> overridePatchBytes,
        const PersistenceRegistry& registry);

private:
    [[nodiscard]] static Status applyPatch(
        World& world,
        EntityId instance,
        std::span<const uint8_t> overridePatchBytes,
        const PersistenceRegistry& registry);
};

} // namespace cyorbe
