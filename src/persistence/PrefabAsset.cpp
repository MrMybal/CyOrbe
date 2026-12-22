#include "diagnostics/Trace.h"
#include "cyorbe/persistence/PrefabAsset.h"
#include "schedule/ObserverHold.h"

#include <algorithm>
#include <string>
#include <unordered_set>

namespace cyorbe {

namespace {

struct ComponentOverrideEntry {
    std::string typeName;
    bool removed{false};
    bool isFullComponent{false};
    std::vector<uint8_t> payload; // DeltaCodec bytes (or BinaryWriter bytes if isFullComponent)
};

struct PrefabOverridePatchDoc {
    uint32_t formatVersion{kPrefabOverridePatchVersion};
    std::vector<ComponentOverrideEntry> overrides;
    std::vector<std::string> addedTags;
    std::vector<std::string> removedTags;
};

void collectSubtree(const World& world, EntityId root, std::unordered_set<uint32_t>& outIndices) {
    std::vector<EntityId> pending{root}; // not the call stack: a prefab may be deeper than it is long
    while (!pending.empty()) {
        const EntityId entity = pending.back();
        pending.pop_back();
        if (world.isAlive(entity) && outIndices.insert(entity.index()).second) {
            const auto children = world.childrenOf(entity);
            pending.insert(pending.end(), children.begin(), children.end());
        }
    }
}

} // namespace

} // namespace cyorbe

namespace cykive {

template <>
struct TypeSchema<cyorbe::ComponentOverrideEntry> {
    static constexpr std::string_view kTypeName = "cyorbe.ComponentOverrideEntry";
    static constexpr SchemaVersion kVersion = 1;

    static void describe(auto& s) {
        s.template field<1>("typeName", &cyorbe::ComponentOverrideEntry::typeName);
        s.template field<2>("removed", &cyorbe::ComponentOverrideEntry::removed).defaultValue(false);
        s.template field<3>("isFullComponent", &cyorbe::ComponentOverrideEntry::isFullComponent)
            .defaultValue(false);
        s.template field<4>("payload", &cyorbe::ComponentOverrideEntry::payload);
    }
};

template <>
struct TypeSchema<cyorbe::PrefabOverridePatchDoc> {
    static constexpr std::string_view kTypeName = "cyorbe.PrefabOverridePatchDoc";
    static constexpr SchemaVersion kVersion = 1;

    static void describe(auto& s) {
        s.template field<1>("formatVersion", &cyorbe::PrefabOverridePatchDoc::formatVersion)
            .defaultValue(uint32_t{1});
        s.template field<2>("overrides", &cyorbe::PrefabOverridePatchDoc::overrides);
        s.template field<3>("addedTags", &cyorbe::PrefabOverridePatchDoc::addedTags);
        s.template field<4>("removedTags", &cyorbe::PrefabOverridePatchDoc::removedTags);
    }
};

} // namespace cykive

namespace cyorbe {

Expected<std::vector<uint8_t>> PrefabAsset::savePrefabBinary(
    const World& world,
    EntityId prefab,
    const PersistenceRegistry& registry,
    const WorldSaveOptions& opts) {
    CYORBE_TRACE_SCOPE("CyOrbe.Prefab.SaveAsset");
    if (!world.isAlive(prefab)) {
        return Status::error(StatusCode::StaleEntity, "Prefab entity is not alive");
    }

    std::unordered_set<uint32_t> subtreeIndices;
    collectSubtree(world, prefab, subtreeIndices);

    WorldSaveOptions saveOpts = opts;
    saveOpts.entityFilter = [&subtreeIndices](EntityId e) {
        return subtreeIndices.find(e.index()) != subtreeIndices.end();
    };

    WorldSerializer serializer(registry);
    return serializer.saveBinary(world, saveOpts);
}

Expected<EntityId> PrefabAsset::loadPrefabBinary(
    std::span<const uint8_t> bytes,
    World& world,
    const PersistenceRegistry& registry,
    const WorldLoadOptions& opts) {
    CYORBE_TRACE_SCOPE("CyOrbe.Prefab.LoadAsset");
    WorldLoadOptions loadOpts = opts;
    loadOpts.clearWorldBeforeLoad = false;

    EntityRemapContext remap;
    WorldSerializer serializer(registry);
    Status st = serializer.loadBinary(bytes, world, loadOpts, &remap);
    if (!st) {
        return st;
    }

    // The root is the one loaded entity whose parent was not loaded with it. It used to be the
    // entity of persistent id 1: a prefab whose root carries another id (any entity that has a
    // PersistentId component) was loaded and then refused, its entities left in the world, and a
    // child that carried 1 was returned as the root.
    const std::vector<EntityId> loaded = remap.boundEntities();
    std::unordered_set<uint32_t> loadedIndices;
    loadedIndices.reserve(loaded.size());
    for (const EntityId entity : loaded) {
        loadedIndices.insert(entity.index());
    }
    EntityId root = EntityId::null();
    uint32_t roots = 0u;
    for (const EntityId entity : loaded) {
        if (!world.isAlive(entity)) {
            continue;
        }
        const EntityId parent = world.parentOf(entity);
        if (!parent.isValid() || loadedIndices.find(parent.index()) == loadedIndices.end()) {
            if (roots++ == 0u) {
                root = entity;
            }
        }
    }
    if (roots == 1u) {
        return root;
    }
    // Not a prefab asset: nothing of it stays in the world.
    for (const EntityId entity : loaded) {
        if (world.isAlive(entity)) {
            world.destroyEntity(entity);
        }
    }
    return Status::error(StatusCode::NotFound, roots == 0u ? "Loaded Prefab asset contained no root entity"
                                                           : "Loaded Prefab asset contained several root entities");
}

Expected<std::vector<uint8_t>> PrefabAsset::saveInstanceOverrides(
    const World& world,
    EntityId instance,
    const PersistenceRegistry& registry) {
    CYORBE_TRACE_SCOPE("CyOrbe.Prefab.SaveOverrides");
    if (!world.isAlive(instance)) {
        return Status::error(StatusCode::StaleEntity, "Instance entity is not alive");
    }
    const EntityId prefab = world.prefabOf(instance);
    if (!prefab.isValid() || !world.isAlive(prefab)) {
        return Status::error(StatusCode::InvalidState, "Entity is not an active Prefab instance");
    }

    PrefabOverridePatchDoc doc{};
    const ComponentId prefabTagId = world.registry().idOf<PrefabTag>();
    cykive::DeltaOptions dOpts{};
    dOpts.deterministic = true;
    dOpts.canonicalizeNaN = false; // the value read back has the same bits, and the same hash
    cykive::WriteOptions wOpts{};
    wOpts.deterministic = true;
    wOpts.canonicalizeNaN = false;
    EntityRemapContext dummyRemap;

    for (const ComponentCodec* codec : registry.orderedCodecs()) {
        const ComponentId cid = codec->componentId;
        if (cid == prefabTagId) {
            continue;
        }
        const bool onPrefab = world.hasRaw(prefab, cid);
        const bool onInstance = world.hasRaw(instance, cid);
        const bool overridden = world.prefabs().isOverridden(instance, cid);

        if (codec->isTag) {
            if (!onPrefab && onInstance) {
                doc.addedTags.push_back(codec->typeName);
            } else if (onPrefab && !onInstance) {
                doc.removedTags.push_back(codec->typeName);
            }
            continue;
        }

        if (!overridden && onPrefab == onInstance) {
            continue;
        }

        if (onPrefab && !onInstance) {
            ComponentOverrideEntry entry{};
            entry.typeName = codec->typeName;
            entry.removed = true;
            doc.overrides.push_back(std::move(entry));
        } else if (!onPrefab && onInstance) {
            auto binRes = codec->encodeBinary(world, instance, wOpts, dummyRemap);
            if (!binRes) {
                return binRes.status();
            }
            ComponentOverrideEntry entry{};
            entry.typeName = codec->typeName;
            entry.isFullComponent = true;
            entry.payload = std::move(binRes.value());
            doc.overrides.push_back(std::move(entry));
        } else if (onPrefab && onInstance && overridden) {
            const void* basePtr = codec->getConstPtr(world, prefab);
            const void* curPtr = codec->getConstPtr(world, instance);
            if (basePtr == nullptr || curPtr == nullptr) {
                continue;
            }
            // Skip if current values match prefab identically
            if (codec->equals && codec->equals(basePtr, curPtr, dOpts)) {
                continue;
            }
            auto deltaRes = codec->encodeDeltaBytes(basePtr, curPtr, dOpts);
            if (!deltaRes) {
                return deltaRes.status();
            }
            ComponentOverrideEntry entry{};
            entry.typeName = codec->typeName;
            entry.isFullComponent = false;
            entry.payload = std::move(deltaRes.value());
            doc.overrides.push_back(std::move(entry));
        }
    }

    auto outBytes = cykive::BinaryWriter::writeDocument(doc, wOpts);
    if (!outBytes) {
        return Status::error(StatusCode::InternalError, outBytes.status().toString());
    }
    return std::move(outBytes.value());
}

Status PrefabAsset::applyInstanceOverrides(
    World& world,
    EntityId instance,
    std::span<const uint8_t> overridePatchBytes,
    const PersistenceRegistry& registry) {
    ObserverHold hold(world);
    const Status st = applyPatch(world, instance, overridePatchBytes, registry);
    hold.release(); // after a failure too: what was applied stays
    return st;
}

Status PrefabAsset::applyPatch(
    World& world,
    EntityId instance,
    std::span<const uint8_t> overridePatchBytes,
    const PersistenceRegistry& registry) {
    CYORBE_TRACE_SCOPE("CyOrbe.Prefab.ApplyOverrides");
    if (!world.isAlive(instance)) {
        return Status::error(StatusCode::StaleEntity, "Target instance is not alive");
    }

    cykive::ReadOptions rOpts{};
    rOpts.migrations = &registry.migrations();
    auto docRes = cykive::BinaryReader::readDocument<PrefabOverridePatchDoc>(overridePatchBytes, rOpts);
    if (!docRes) {
        return Status::error(StatusCode::InvalidState, docRes.status().toString());
    }
    const auto& doc = docRes.value();
    if (doc.formatVersion != kPrefabOverridePatchVersion) {
        return Status::error(StatusCode::Unsupported,
                             "Unsupported CyOrbe prefab override patch version " + std::to_string(doc.formatVersion) +
                                 ": this CyOrbe reads version " + std::to_string(kPrefabOverridePatchVersion) +
                                 " only (CyOrbe 0.2: CySkalyr types, centimetres, +X forward, +Y right, +Z up). "
                                 "Patches saved by CyOrbe 0.1 (version 1) are not converted: save them again.");
    }

    cykive::DeltaOptions dOpts{};
    dOpts.deterministic = true;
    dOpts.canonicalizeNaN = false; // the value read back has the same bits, and the same hash

    for (const auto& tagName : doc.addedTags) {
        if (const ComponentCodec* codec = registry.findByName(tagName)) {
            if (codec->setFromPtr) {
                codec->setFromPtr(world, instance, nullptr);
            } else {
                world.addTagRaw(instance, codec->componentId);
            }
            world.prefabs().markOverridden(instance, codec->componentId);
        }
    }

    for (const auto& tagName : doc.removedTags) {
        if (const ComponentCodec* codec = registry.findByName(tagName)) {
            world.removeRaw(instance, codec->componentId);
            world.prefabs().markOverridden(instance, codec->componentId);
        }
    }

    for (const auto& entry : doc.overrides) {
        const ComponentCodec* codec = registry.findByName(entry.typeName);
        if (codec == nullptr || codec->isTag) {
            continue;
        }
        if (entry.removed) {
            world.removeRaw(instance, codec->componentId);
            world.prefabs().markOverridden(instance, codec->componentId);
            continue;
        }
        if (entry.isFullComponent) {
            Status st = codec->decodeBinary(world, instance, entry.payload, rOpts);
            if (!st) {
                return st;
            }
            world.prefabs().markOverridden(instance, codec->componentId);
        } else {
            // On a copy, then set: written in place, the value would reach neither the observers nor
            // the instances of an instance that is a prefab itself.
            const void* current = codec->getConstPtr(world, instance);
            const std::shared_ptr<void> value = current != nullptr ? codec->cloneValue(current) : codec->makeDefault();
            Status st = codec->applyDeltaBytes(value.get(), entry.payload, dOpts);
            if (!st) {
                return st;
            }
            codec->setFromPtr(world, instance, value.get());
            world.prefabs().markOverridden(instance, codec->componentId);
        }
    }

    return Status::success();
}

Expected<EntityId> PrefabAsset::instantiateWithOverrides(
    World& world,
    EntityId prefab,
    std::span<const uint8_t> overridePatchBytes,
    const PersistenceRegistry& registry) {
    CYORBE_TRACE_SCOPE("CyOrbe.Prefab.InstantiateOverrides");
    ObserverHold hold(world); // the instance is told with its own values, not first with the prefab's
    EntityId instance = world.instantiatePrefab(prefab);
    if (!instance.isValid()) {
        return Status::error(StatusCode::StaleEntity, "Failed to instantiate Prefab");
    }
    const Status st = applyPatch(world, instance, overridePatchBytes, registry);
    hold.release();
    if (!st) {
        world.destroyEntity(instance);
        return st;
    }
    return instance;
}

} // namespace cyorbe
