#include "diagnostics/Trace.h"
#include "cyorbe/persistence/WorldSerializer.h"
#include "schedule/ObserverHold.h"
#include "cyorbe/persistence/Replication.h"

#include <cysokl/diag/Assert.h>

#include <algorithm>
#include <string>
#include <unordered_map>
#include <utility>
#include <variant>
#include <unordered_set>

namespace cyorbe {

namespace {

struct SerializedComponentRecord {
    std::string typeName;
    bool isTag{false};
    std::vector<uint8_t> payload;
};

struct SerializedRelationRecord {
    uint32_t relationId{0};
    uint64_t targetPersistentId{0};
};

struct SerializedEntityRecord {
    uint64_t persistentId{0};
    uint16_t flags{0};
    std::vector<SerializedComponentRecord> components;
    std::vector<SerializedRelationRecord> relations;
};

// What is customized on a prefab instance (PrefabManager), by component type name. It is written as
// one more component record under a reserved name, and only for the entities that have such a list: a
// document without any keeps its bytes, and a reader that does not know the name skips the record.
struct SerializedOverrides {
    std::vector<std::string> components;
};
constexpr std::string_view kOverridesRecordName = "cyorbe.PrefabOverrides";

struct WorldBinaryDocument {
    uint32_t formatVersion{kWorldFormatVersion};
    uint64_t worldTick{1};
    std::vector<SerializedEntityRecord> entities;
};

// Decision of the CyOrbe 0.2 migration: one version is read, older ones are refused (no
// compatibility reader). A document without the field is a version-1 document.
Status checkWorldFormatVersion(uint64_t found) {
    if (found == kWorldFormatVersion) {
        return Status::success();
    }
    return Status::error(StatusCode::Unsupported,
                         "Unsupported CyOrbe world format version " + std::to_string(found) +
                             ": this CyOrbe reads version " + std::to_string(kWorldFormatVersion) +
                             " only (CyOrbe 0.2: CySkalyr types, centimetres, +X forward, +Y right, +Z up). "
                             "Data saved by CyOrbe 0.1 (version 1) is not converted: export it again.");
}

} // namespace

} // namespace cyorbe

namespace cykive {

template <>
struct TypeSchema<cyorbe::SerializedComponentRecord> {
    static constexpr std::string_view kTypeName = "cyorbe.SerializedComponentRecord";
    static constexpr SchemaVersion kVersion = 1;

    static void describe(auto& s) {
        s.template field<1>("typeName", &cyorbe::SerializedComponentRecord::typeName);
        s.template field<2>("isTag", &cyorbe::SerializedComponentRecord::isTag).defaultValue(false);
        s.template field<3>("payload", &cyorbe::SerializedComponentRecord::payload);
    }
};

template <>
struct TypeSchema<cyorbe::SerializedOverrides> {
    static constexpr std::string_view kTypeName = "cyorbe.SerializedOverrides";
    static constexpr SchemaVersion kVersion = 1;

    static void describe(auto& s) { s.template field<1>("components", &cyorbe::SerializedOverrides::components); }
};

template <>
struct TypeSchema<cyorbe::SerializedRelationRecord> {
    static constexpr std::string_view kTypeName = "cyorbe.SerializedRelationRecord";
    static constexpr SchemaVersion kVersion = 1;

    static void describe(auto& s) {
        s.template field<1>("relationId", &cyorbe::SerializedRelationRecord::relationId);
        s.template field<2>("targetPersistentId", &cyorbe::SerializedRelationRecord::targetPersistentId);
    }
};

template <>
struct TypeSchema<cyorbe::SerializedEntityRecord> {
    static constexpr std::string_view kTypeName = "cyorbe.SerializedEntityRecord";
    static constexpr SchemaVersion kVersion = 1;

    static void describe(auto& s) {
        s.template field<1>("persistentId", &cyorbe::SerializedEntityRecord::persistentId);
        s.template field<2>("flags", &cyorbe::SerializedEntityRecord::flags).defaultValue(uint16_t{0});
        s.template field<3>("components", &cyorbe::SerializedEntityRecord::components);
        s.template field<4>("relations", &cyorbe::SerializedEntityRecord::relations);
    }
};

template <>
struct TypeSchema<cyorbe::WorldBinaryDocument> {
    static constexpr std::string_view kTypeName = "cyorbe.WorldBinaryDocument";
    static constexpr SchemaVersion kVersion = 1;

    static void describe(auto& s) {
        s.template field<1>("formatVersion", &cyorbe::WorldBinaryDocument::formatVersion).defaultValue(uint32_t{1});
        s.template field<2>("worldTick", &cyorbe::WorldBinaryDocument::worldTick).defaultValue(uint64_t{1});
        s.template field<3>("entities", &cyorbe::WorldBinaryDocument::entities);
    }
};

} // namespace cykive

namespace cyorbe {

// =============================================================================
// EntityRemapContext
// =============================================================================

namespace {

// Binds the persistent id of every entity to save: first the entities that carry a PersistentId,
// then the others, which receive automatic ids. In the other order an automatic id could take the
// value of a PersistentId met later, and two entities would share it in the document (a relation
// to one would be read back as a relation to the other).
//
// `ownTable`: the table is the document's own, its automatic ids name nothing outside of it. They stay
// clear of the PersistentId of the entities that are not saved, which a reference may be written with.
void bindPersistentIds(const World& world, const std::vector<EntityId>& entities, EntityRemapContext& remap,
                       bool ownTable) {
    size_t explicitIds = 0u;
    for (EntityId e : entities) {
        if (const auto* pid = world.get<PersistentId>(e); pid != nullptr && pid->uuid != 0ULL) {
            (void)remap.getOrAssignPersistentId(world, e);
            ++explicitIds;
        }
    }
    const size_t automatic = entities.size() - explicitIds;
    if (ownTable && automatic != 0u && entities.size() < world.entityCount()) {
        std::vector<const PersistentId*> columns;
        std::vector<uint32_t> counts;
        uint64_t total = 0u;
        const ComponentId idComponent = componentIdOf<PersistentId>();
        for (const auto& archetype : world.archetypes()) {
            if (const uint32_t column = archetype->findDataColumn(idComponent); column != UINT32_MAX) {
                for (uint32_t c = 0u; c < archetype->chunkCount(); ++c) {
                    columns.push_back(static_cast<const PersistentId*>(archetype->columnPtr(c, column)));
                    counts.push_back(archetype->chunks()[c].count);
                    total += counts.back();
                }
            }
        }
        // The automatic ids are the first free values: none is further than this.
        const uint64_t first = remap.nextAutoId();
        const uint64_t reach = static_cast<uint64_t>(automatic) + total;
        for (size_t c = 0u; c < columns.size(); ++c) {
            for (uint32_t row = 0u; row < counts[c]; ++row) {
                if (const uint64_t id = columns[c][row].uuid; id >= first && id - first <= reach) {
                    remap.reserveId(id);
                }
            }
        }
    }
    for (EntityId e : entities) {
        (void)remap.getOrAssignPersistentId(world, e);
    }
    if (ownTable) {
        remap.stopAssigningIds();
    }
}

} // namespace

void EntityRemapContext::clear() {
    entityToPersistent_.clear();
    persistentToEntity_.clear();
    nextAutoId_ = 1ULL;
    fallback_ = nullptr;
    assignsIds_ = true;
}

void EntityRemapContext::bind(EntityId entity, uint64_t persistentId) {
    if (!entity.isValid() || persistentId == 0ULL) {
        return;
    }
    entityToPersistent_[entity.identityKey()] = persistentId;
    persistentToEntity_[persistentId] = entity;
    if (persistentId >= nextAutoId_) {
        nextAutoId_ = persistentId + 1ULL;
    }
}

uint64_t EntityRemapContext::getOrAssignPersistentId(const World& world, EntityId entity) {
    if (!entity.isValid()) {
        return 0ULL;
    }
    if (auto it = entityToPersistent_.find(entity.identityKey()); it != entityToPersistent_.end()) {
        return it->second;
    }
    uint64_t pid = 0ULL;
    if (const auto* comp = world.get<PersistentId>(entity); comp != nullptr && comp->uuid != 0ULL) {
        pid = comp->uuid;
    } else if (!assignsIds_) {
        return 0ULL;
    } else {
        while (nextAutoId_ == 0ULL || persistentToEntity_.find(nextAutoId_) != persistentToEntity_.end()) {
            ++nextAutoId_;
        }
        pid = nextAutoId_++;
    }
    bind(entity, pid);
    return pid;
}

uint64_t EntityRemapContext::findPersistentId(EntityId entity) const noexcept {
    if (!entity.isValid()) {
        return 0ULL;
    }
    if (auto it = entityToPersistent_.find(entity.identityKey()); it != entityToPersistent_.end()) {
        return it->second;
    }
    return 0ULL;
}

EntityId EntityRemapContext::findEntity(uint64_t persistentId) const noexcept {
    if (persistentId == 0ULL) {
        return EntityId::null();
    }
    if (auto it = persistentToEntity_.find(persistentId); it != persistentToEntity_.end()) {
        return it->second;
    }
    return fallback_ != nullptr ? fallback_->findEntity(persistentId) : EntityId::null();
}

std::vector<EntityId> EntityRemapContext::boundEntities() const {
    std::vector<EntityId> entities;
    entities.reserve(persistentToEntity_.size());
    for (const auto& [persistentId, entity] : persistentToEntity_) {
        if (entity.isValid()) {
            entities.push_back(entity);
        }
    }
    std::sort(entities.begin(), entities.end(), [](EntityId a, EntityId b) { return a.index() < b.index(); });
    return entities;
}

void EntityRemapContext::encodeRef(const World& world, EntityRef& ref) {
    if (ref.entity.isValid() && world.isAlive(ref.entity)) {
        ref.persistentId = getOrAssignPersistentId(world, ref.entity);
    } else if (!ref.entity.isValid() && ref.persistentId == 0ULL) {
        ref.persistentId = 0ULL;
    }
}

void EntityRemapContext::decodeRef(EntityRef& ref) const noexcept {
    if (ref.persistentId != 0ULL) {
        ref.entity = findEntity(ref.persistentId);
    } else {
        ref.entity = EntityId::null();
    }
}

// =============================================================================
// PersistenceRegistry
// =============================================================================

PersistenceRegistry::PersistenceRegistry() {
    registerComponent<LocalTransform>({}, {}, true, true);
    registerComponent<WorldTransform>({}, {}, true, true);
    registerComponent<SectorInfo>({}, {}, false, false);
    registerComponent<PersistentId>({}, {}, false, false);
    registerComponent<NetworkId>({}, {}, false, false);

    registerTag<PrefabTag>("cyorbe.PrefabTag", false, false);
    registerTag<ReplicatedTag>("cyorbe.ReplicatedTag", false, false);
    registerTag<RollbackStateTag>("cyorbe.RollbackStateTag", false, false);
}

void PersistenceRegistry::registerCodec(ComponentCodec codec) {
    const ComponentId cid = codec.componentId;
    const auto [named, isNew] = nameToId_.emplace(codec.typeName, cid);
    if (!isNew && named->second != cid) {
        CY_PANIC("CyOrbe: two different components are saved under the same name '%s': one would be read back as "
                 "the other", codec.typeName.c_str());
    }
    byId_[cid] = std::move(codec);

    // Rebuild canonical sorted codec list (sorted by typeName for deterministic iteration)
    ordered_.clear();
    ordered_.reserve(byId_.size());
    for (const auto& [id, c] : byId_) {
        ordered_.push_back(&c);
    }
    std::sort(ordered_.begin(), ordered_.end(), [](const ComponentCodec* a, const ComponentCodec* b) {
        return a->typeName < b->typeName;
    });
}

bool PersistenceRegistry::unregisterComponent(ComponentId cid) {
    const auto it = byId_.find(cid);
    if (it == byId_.end()) {
        return false;
    }
    std::erase_if(nameToId_, [cid](const auto& named) { return named.second == cid; });
    std::erase(ordered_, &it->second);
    byId_.erase(it);
    return true;
}

const ComponentCodec* PersistenceRegistry::findById(ComponentId cid) const noexcept {
    if (auto it = byId_.find(cid); it != byId_.end()) {
        return &it->second;
    }
    return nullptr;
}

const ComponentCodec* PersistenceRegistry::findByName(std::string_view name) const noexcept {
    if (auto it = nameToId_.find(std::string(name)); it != nameToId_.end()) {
        return findById(it->second);
    }
    return nullptr;
}

// =============================================================================
// WorldSerializer — Binary (.cykive)
// =============================================================================

namespace {

// The entities of a save, in canonical EntityId::index() order.
[[nodiscard]] std::vector<EntityId> entitiesToSaveOf(const World& world, const WorldSaveOptions& opts) {
    std::vector<EntityId> entities;
    if (!opts.entities.empty()) {
        // The caller's list, instead of every slot of the world.
        entities.reserve(opts.entities.size());
        for (const EntityId e : opts.entities) {
            if (world.isAlive(e) && (!opts.entityFilter || opts.entityFilter(e))) {
                entities.push_back(e);
            }
        }
        std::sort(entities.begin(), entities.end(), [](EntityId a, EntityId b) { return a.index() < b.index(); });
        entities.erase(std::unique(entities.begin(), entities.end()), entities.end());
        return entities;
    }
    const uint32_t slotCount = world.entitySlotCount();
    entities.reserve(world.entityCount());
    for (uint32_t idx = 0u; idx < slotCount; ++idx) {
        const EntityId e = world.currentEntity(idx);
        if (!e.isValid()) {
            continue;
        }
        if (opts.entityFilter && !opts.entityFilter(e)) {
            continue;
        }
        entities.push_back(e);
    }
    return entities;
}

// The relations of the entities of a save, as they are written.
class SavedRelations {
public:
    /// `callersTable`: the ids of `remap` outlive this save, so that an entity outside of the document
    /// can be given one.
    SavedRelations(const World& world, const WorldSaveOptions& opts, EntityRemapContext& remap, bool callersTable)
        : world_(world), opts_(opts), remap_(remap), callersTable_(callersTable) {
        for (const UnresolvedRelation& link : opts.unresolvedRelations) {
            unresolved_[link.source.identityKey()].push_back(
                SerializedRelationRecord{link.relation, link.targetPersistentId});
        }
    }

    /// Sorted by (relationId, targetPersistentId), whatever the order they were made in.
    [[nodiscard]] std::vector<SerializedRelationRecord> of(EntityId e) const {
        std::vector<SerializedRelationRecord> records;
        for (const Pair& p : world_.relations().allOutgoing(e)) {
            if (!world_.isAlive(p.target)) {
                continue;
            }
            if (const uint64_t targetPid = nameOf(p); targetPid != 0ULL) {
                records.push_back(SerializedRelationRecord{p.relation, targetPid});
            } else if (opts_.unsavedRelations != nullptr) {
                opts_.unsavedRelations->push_back(UnsavedRelation{e, p.relation, p.target});
            }
        }
        if (const auto it = unresolved_.find(e.identityKey()); it != unresolved_.end()) {
            records.insert(records.end(), it->second.begin(), it->second.end());
        }
        const auto key = [](const SerializedRelationRecord& r) { return std::pair{r.relationId, r.targetPersistentId}; };
        std::sort(records.begin(), records.end(), [&key](const auto& a, const auto& b) { return key(a) < key(b); });
        records.erase(std::unique(records.begin(), records.end(),
                                  [&key](const auto& a, const auto& b) { return key(a) == key(b); }),
                      records.end());
        return records;
    }

private:
    [[nodiscard]] uint64_t nameOf(const Pair& p) const {
        if (const uint64_t known = remap_.findPersistentId(p.target); known != 0ULL) {
            return known;
        }
        if (const auto* id = world_.get<PersistentId>(p.target); id != nullptr && id->uuid != 0ULL) {
            return id->uuid;
        }
        // The entity of a sector is made again by whoever merges the sector.
        if (callersTable_ && p.relation != kRelationInSector) {
            return remap_.getOrAssignPersistentId(world_, p.target);
        }
        return 0ULL;
    }

    const World& world_;
    const WorldSaveOptions& opts_;
    EntityRemapContext& remap_;
    bool callersTable_;
    std::unordered_map<uint64_t, std::vector<SerializedRelationRecord>> unresolved_;
};

// The type names of what is customized on `e`, sorted. Components that are not registered are not
// saved, nor is the fact that they are customized.
[[nodiscard]] std::vector<std::string> overridesToSave(const World& world, EntityId e, const PersistenceRegistry& registry) {
    std::vector<std::string> names;
    for (ComponentId cid : world.prefabs().overriddenComponents(e)) {
        if (const ComponentCodec* codec = registry.findById(cid)) {
            names.push_back(codec->typeName);
        }
    }
    std::sort(names.begin(), names.end());
    return names;
}

// Once everything is loaded: the relation to the prefab comes after the values, which were then not
// noted as customized, and the resolution of the references notes what it writes.
void loadOverrides(World& world, EntityId e, const std::vector<std::string>& names, const PersistenceRegistry& registry) {
    std::vector<ComponentId> components;
    for (const std::string& name : names) {
        if (const ComponentCodec* codec = registry.findByName(name)) {
            components.push_back(codec->componentId);
        }
    }
    world.prefabs().setOverriddenComponents(e, components);
}

void noteUnknownType(const WorldLoadOptions& opts, const std::string& typeName) {
    if (opts.unknownTypes != nullptr &&
        std::find(opts.unknownTypes->begin(), opts.unknownTypes->end(), typeName) == opts.unknownTypes->end()) {
        opts.unknownTypes->push_back(typeName);
    }
}

// Takes back what a load had put in the world, unless it went to its end.
class LoadInProgress {
public:
    LoadInProgress(World& world, const WorldLoadOptions& opts, const std::vector<EntityId>& created)
        : world_(world), clearWorld_(opts.clearWorldBeforeLoad), created_(created), hold_(world) {}
    LoadInProgress(const LoadInProgress&) = delete;
    LoadInProgress& operator=(const LoadInProgress&) = delete;
    ~LoadInProgress() {
        if (done_) {
            return;
        }
        if (clearWorld_) {
            world_.clear();
            return;
        }
        // They are told before they go: nothing is removed that was not added.
        const uint64_t content = world_.contentId();
        hold_.release();
        if (world_.contentId() != content) {
            return; // a callback replaced what the world held, the entities of the document with it
        }
        // Backwards: the slots are given again in the order they were.
        for (size_t i = created_.size(); i > 0u; --i) {
            (void)world_.destroyEntity(created_[i - 1u]);
        }
    }
    [[nodiscard]] Status succeed() {
        done_ = true;
        hold_.release();
        return Status::success();
    }

private:
    World& world_;
    bool clearWorld_;
    const std::vector<EntityId>& created_;
    bool done_{false};
    ObserverHold hold_; ///< The entities are told to the observers once they are linked and repaired.
};

// Makes the relation, or reports it when its target is not there.
void loadRelation(World& world, EntityId source, RelationId relation, uint64_t targetPersistentId,
                  const EntityRemapContext& remap, const WorldLoadOptions& opts) {
    const EntityId target = remap.findEntity(targetPersistentId);
    if (target.isValid() && world.isAlive(target)) {
        if (!world.addRelation(source, relation, target) && !world.hasRelation(source, relation, target) &&
            opts.refusedRelations != nullptr) {
            opts.refusedRelations->push_back(UnresolvedRelation{source, relation, targetPersistentId});
        }
    } else if (opts.unresolvedRelations != nullptr) {
        opts.unresolvedRelations->push_back(UnresolvedRelation{source, relation, targetPersistentId});
    }
}

} // namespace

Expected<std::vector<uint8_t>> WorldSerializer::saveBinary(
    const World& world,
    const WorldSaveOptions& opts,
    EntityRemapContext* remapCtx) const {
    CYORBE_TRACE_SCOPE("CyOrbe.Persistence.SaveBinary");
    if (registry_ == nullptr) {
        return Status::error(StatusCode::InvalidState, "WorldSerializer has null PersistenceRegistry");
    }

    EntityRemapContext localRemap;
    EntityRemapContext& remap = remapCtx != nullptr ? *remapCtx : localRemap;

    // Pass 1: collect entities in canonical EntityId::index() order & bind persistentIds
    const std::vector<EntityId> entitiesToSave = entitiesToSaveOf(world, opts);
    bindPersistentIds(world, entitiesToSave, remap, remapCtx == nullptr);
    const SavedRelations relations(world, opts, remap, remapCtx != nullptr);

    cykive::WriteOptions wOpts{};
    wOpts.deterministic = opts.deterministic;
    // A NaN comes back with its bits. Written as another NaN, the world read back did not hash as the
    // one saved.
    wOpts.canonicalizeNaN = false;
    wOpts.embedSchema = opts.embedSchema;
    wOpts.compression = opts.compression;

    WorldBinaryDocument doc{};
    doc.formatVersion = kWorldFormatVersion;
    doc.worldTick = world.currentTick();
    doc.entities.reserve(entitiesToSave.size());

    // Pass 2: serialize components & relations per entity
    for (EntityId e : entitiesToSave) {
        SerializedEntityRecord rec{};
        rec.persistentId = remap.getOrAssignPersistentId(world, e);
        rec.flags = static_cast<uint16_t>(world.getFlags(e));

        const EntityLocation loc = world.entityLocation(e);
        if (loc.isValid()) {
            // Collect registered components present on this entity, sorted by typeName
            std::vector<const ComponentCodec*> codecs;
            for (ComponentId cid : loc.archetype->signature().ids) {
                if (isPairComponentId(cid)) {
                    continue;
                }
                if (const ComponentCodec* codec = registry_->findById(cid)) {
                    codecs.push_back(codec);
                }
            }
            std::sort(codecs.begin(), codecs.end(), [](const ComponentCodec* a, const ComponentCodec* b) {
                return a->typeName < b->typeName;
            });

            for (const ComponentCodec* codec : codecs) {
                SerializedComponentRecord compRec{};
                compRec.typeName = codec->typeName;
                compRec.isTag = codec->isTag;
                if (!codec->isTag && codec->encodeBinary) {
                    auto encoded = codec->encodeBinary(world, e, wOpts, remap);
                    if (!encoded) {
                        return encoded.status();
                    }
                    compRec.payload = std::move(encoded.value());
                }
                rec.components.push_back(std::move(compRec));
            }
        }

        if (SerializedOverrides overrides{overridesToSave(world, e, *registry_)}; !overrides.components.empty()) {
            cykive::BinaryWriter writer(wOpts);
            if (cykive::Status st = writer.writeStruct(overrides); !st) {
                return Status::error(StatusCode::InternalError, st.toString());
            }
            SerializedComponentRecord record{};
            record.typeName = kOverridesRecordName;
            record.payload = writer.takeBuffer();
            rec.components.push_back(std::move(record));
        }
        rec.relations = relations.of(e);
        doc.entities.push_back(std::move(rec));
    }

    auto result = cykive::BinaryWriter::writeDocument(doc, wOpts);
    if (!result) {
        return Status::error(StatusCode::InternalError, result.status().toString());
    }
    return std::move(result.value());
}

Status WorldSerializer::loadBinary(
    std::span<const uint8_t> bytes,
    World& world,
    const WorldLoadOptions& opts,
    EntityRemapContext* remapCtx) const {
    CYORBE_TRACE_SCOPE("CyOrbe.Persistence.LoadBinary");
    if (registry_ == nullptr) {
        return Status::error(StatusCode::InvalidState, "WorldSerializer has null PersistenceRegistry");
    }

    cykive::ReadOptions rOpts{};
    rOpts.compression = opts.compression;
    rOpts.limits = opts.limits;
    rOpts.migrations = &registry_->migrations();

    auto docRes = cykive::BinaryReader::readDocument<WorldBinaryDocument>(bytes, rOpts);
    if (!docRes) {
        return Status::error(StatusCode::InvalidState, docRes.status().toString());
    }
    const WorldBinaryDocument& doc = docRes.value();
    if (Status st = checkWorldFormatVersion(doc.formatVersion); !st) {
        return st;
    }

    if (opts.clearWorldBeforeLoad) {
        world.clear();
        // The document carries the tick it was saved at and nothing read it back, so a
        // world saved again after a load did not give the same bytes.
        world.setCurrentTick(doc.worldTick);
    }

    EntityRemapContext localRemap;
    EntityRemapContext& remap = remapCtx != nullptr ? *remapCtx : localRemap;

    // Pass 1: create entities and register persistentId -> live EntityId bindings
    std::vector<EntityId> createdEntities;
    LoadInProgress load(world, opts, createdEntities);
    createdEntities.reserve(doc.entities.size());
    for (const auto& rec : doc.entities) {
        EntityId e = world.createEntity(static_cast<EntityFlag>(rec.flags));
        if (rec.persistentId != 0ULL) {
            remap.bind(e, rec.persistentId);
        }
        createdEntities.push_back(e);
    }

    // Pass 2: decode all components (running CyKive::MigrationRegistry automatically)
    std::vector<SerializedOverrides> overrides(doc.entities.size());
    for (size_t i = 0; i < doc.entities.size(); ++i) {
        const auto& rec = doc.entities[i];
        const EntityId e = createdEntities[i];

        for (const auto& compRec : rec.components) {
            if (compRec.typeName == kOverridesRecordName) {
                cykive::BinaryReader reader(compRec.payload, rOpts);
                if (cykive::Status st = reader.readStruct(overrides[i]); !st) {
                    return Status::error(StatusCode::InvalidState, st.toString());
                }
                continue;
            }
            const ComponentCodec* codec = registry_->findByName(compRec.typeName);
            if (codec == nullptr) {
                noteUnknownType(opts, compRec.typeName);
                continue;
            }
            if (compRec.isTag || codec->isTag) {
                if (codec->setFromPtr) {
                    codec->setFromPtr(world, e, nullptr);
                } else {
                    world.addTagRaw(e, codec->componentId);
                }
            } else if (codec->decodeBinary) {
                Status st = codec->decodeBinary(world, e, compRec.payload, rOpts);
                if (!st) {
                    return st;
                }
            }
        }
    }

    // Pass 3: restore relations (ChildOf, InstanceOf, InSector, InLocalGrid, custom)
    for (size_t i = 0; i < doc.entities.size(); ++i) {
        const auto& rec = doc.entities[i];
        const EntityId e = createdEntities[i];

        for (const auto& relRec : rec.relations) {
            loadRelation(world, e, relRec.relationId, relRec.targetPersistentId, remap, opts);
        }
    }

    // Pass 4: remap EntityRef fields across all loaded entities
    for (size_t i = 0; i < doc.entities.size(); ++i) {
        const auto& rec = doc.entities[i];
        const EntityId e = createdEntities[i];

        for (const auto& compRec : rec.components) {
            const ComponentCodec* codec = registry_->findByName(compRec.typeName);
            if (codec != nullptr && codec->remapAfterLoad) {
                codec->remapAfterLoad(world, e, remap);
            }
        }
    }

    // Pass 5: what is customized on the prefab instances
    for (size_t i = 0; i < doc.entities.size(); ++i) {
        loadOverrides(world, createdEntities[i], overrides[i].components, *registry_);
    }

    return load.succeed();
}

// =============================================================================
// WorldSerializer — JSON (human-readable + CyKive JSON Migrations)
// =============================================================================

Expected<std::string> WorldSerializer::saveJson(
    const World& world,
    const WorldSaveOptions& opts,
    EntityRemapContext* remapCtx) const {
    CYORBE_TRACE_SCOPE("CyOrbe.Persistence.SaveJson");
    if (registry_ == nullptr) {
        return Status::error(StatusCode::InvalidState, "WorldSerializer has null PersistenceRegistry");
    }

    EntityRemapContext localRemap;
    EntityRemapContext& remap = remapCtx != nullptr ? *remapCtx : localRemap;

    const std::vector<EntityId> entitiesToSave = entitiesToSaveOf(world, opts);
    bindPersistentIds(world, entitiesToSave, remap, remapCtx == nullptr);
    const SavedRelations relations(world, opts, remap, remapCtx != nullptr);

    cykive::JsonWriteOptions jOpts{};
    jOpts.pretty = true;
    jOpts.deterministic = opts.deterministic;
    jOpts.includeTypeMetadata = true;

    cykive::JsonArray entityArray;
    entityArray.reserve(entitiesToSave.size());

    for (EntityId e : entitiesToSave) {
        cykive::JsonObject entObj;
        entObj["persistentId"] = cykive::JsonValue(remap.getOrAssignPersistentId(world, e));
        entObj["flags"] = cykive::JsonValue(static_cast<uint64_t>(world.getFlags(e)));

        cykive::JsonObject compsObj;
        cykive::JsonArray tagsArr;

        const EntityLocation loc = world.entityLocation(e);
        if (loc.isValid()) {
            std::vector<const ComponentCodec*> codecs;
            for (ComponentId cid : loc.archetype->signature().ids) {
                if (isPairComponentId(cid)) {
                    continue;
                }
                if (const ComponentCodec* codec = registry_->findById(cid)) {
                    codecs.push_back(codec);
                }
            }
            std::sort(codecs.begin(), codecs.end(), [](const ComponentCodec* a, const ComponentCodec* b) {
                return a->typeName < b->typeName;
            });

            for (const ComponentCodec* codec : codecs) {
                if (codec->isTag) {
                    tagsArr.push_back(cykive::JsonValue(codec->typeName));
                } else if (codec->encodeJson) {
                    auto jRes = codec->encodeJson(world, e, jOpts, remap);
                    if (!jRes) {
                        return jRes.status();
                    }
                    compsObj[codec->typeName] = std::move(jRes.value());
                }
            }
        }

        entObj["components"] = cykive::JsonValue(std::move(compsObj));
        entObj["tags"] = cykive::JsonValue(std::move(tagsArr));
        if (std::vector<std::string> names = overridesToSave(world, e, *registry_); !names.empty()) {
            cykive::JsonArray overridesArr;
            for (std::string& name : names) {
                overridesArr.push_back(cykive::JsonValue(std::move(name)));
            }
            entObj["prefabOverrides"] = cykive::JsonValue(std::move(overridesArr));
        }

        cykive::JsonArray relsArr;
        const std::vector<SerializedRelationRecord> rels = relations.of(e);
        for (const auto& r : rels) {
            cykive::JsonObject relObj;
            relObj["relationId"] = cykive::JsonValue(static_cast<uint64_t>(r.relationId));
            relObj["targetPersistentId"] = cykive::JsonValue(r.targetPersistentId);
            relsArr.push_back(cykive::JsonValue(std::move(relObj)));
        }
        entObj["relations"] = cykive::JsonValue(std::move(relsArr));

        entityArray.push_back(cykive::JsonValue(std::move(entObj)));
    }

    cykive::JsonObject root;
    root["__type"] = cykive::JsonValue("cyorbe.WorldScene");
    root["formatVersion"] = cykive::JsonValue(uint64_t{kWorldFormatVersion});
    root["worldTick"] = cykive::JsonValue(world.currentTick());
    root["entities"] = cykive::JsonValue(std::move(entityArray));

    return cykive::JsonWriter::formatJson(cykive::JsonValue(std::move(root)), jOpts);
}

Status WorldSerializer::loadJson(
    std::string_view jsonText,
    World& world,
    const WorldLoadOptions& opts,
    EntityRemapContext* remapCtx) const {
    CYORBE_TRACE_SCOPE("CyOrbe.Persistence.LoadJson");
    if (registry_ == nullptr) {
        return Status::error(StatusCode::InvalidState, "WorldSerializer has null PersistenceRegistry");
    }

    cykive::JsonReadOptions jOpts{};
    jOpts.limits = opts.limits;
    jOpts.allowComments = opts.allowJsonComments;
    jOpts.allowTrailingCommas = opts.allowJsonComments;
    jOpts.migrations = &registry_->migrations();

    auto parsed = cykive::JsonReader::parseJson(jsonText, jOpts);
    if (!parsed) {
        return Status::error(StatusCode::InvalidState, parsed.status().toString());
    }
    const auto* rootObj = parsed.value().asObject();
    if (rootObj == nullptr) {
        return Status::error(StatusCode::InvalidState, "Root JSON value must be an object");
    }
    {
        uint64_t version = 1u; // absent: a version-1 document
        if (auto verIt = rootObj->find("formatVersion"); verIt != rootObj->end()) {
            if (const auto* u = std::get_if<uint64_t>(&verIt->second.data)) {
                version = *u;
            } else if (const auto* i = std::get_if<int64_t>(&verIt->second.data)) {
                version = static_cast<uint64_t>(*i);
            } else {
                version = 0u;
            }
        }
        if (Status st = checkWorldFormatVersion(version); !st) {
            return st;
        }
    }
    auto entIt = rootObj->find("entities");
    if (entIt == rootObj->end() || !entIt->second.isArray()) {
        return Status::error(StatusCode::InvalidState, "Missing entities array in World JSON");
    }
    const auto& entArr = *entIt->second.asArray();

    if (opts.clearWorldBeforeLoad) {
        world.clear();
        // As in loadBinary, the tick of the document is read back.
        if (auto tickIt = rootObj->find("worldTick"); tickIt != rootObj->end()) {
            if (const auto* u = std::get_if<uint64_t>(&tickIt->second.data)) {
                world.setCurrentTick(*u);
            } else if (const auto* i = std::get_if<int64_t>(&tickIt->second.data); i != nullptr && *i > 0) {
                world.setCurrentTick(static_cast<uint64_t>(*i));
            }
        }
    }

    EntityRemapContext localRemap;
    EntityRemapContext& remap = remapCtx != nullptr ? *remapCtx : localRemap;

    std::vector<EntityId> createdEntities;
    LoadInProgress load(world, opts, createdEntities);
    createdEntities.reserve(entArr.size());

    // Pass 1: create entities
    for (const auto& item : entArr) {
        const auto* eObj = item.asObject();
        if (eObj == nullptr) {
            return Status::error(StatusCode::InvalidState, "Entity entry must be a JSON object");
        }
        uint64_t pid = 0ULL;
        uint16_t flags = 0u;
        if (auto it = eObj->find("persistentId"); it != eObj->end()) {
            auto r = it->second.toUInt64();
            if (!r) return Status::error(StatusCode::InvalidState, r.status().toString());
            pid = r.value();
        }
        if (auto it = eObj->find("flags"); it != eObj->end()) {
            auto r = it->second.toUInt64();
            if (!r) return Status::error(StatusCode::InvalidState, r.status().toString());
            flags = static_cast<uint16_t>(r.value());
        }
        EntityId e = world.createEntity(static_cast<EntityFlag>(flags));
        if (pid != 0ULL) {
            remap.bind(e, pid);
        }
        createdEntities.push_back(e);
    }

    // Pass 2: decode components & tags
    for (size_t i = 0; i < entArr.size(); ++i) {
        const auto& eObj = *entArr[i].asObject();
        const EntityId e = createdEntities[i];

        if (auto tit = eObj.find("tags"); tit != eObj.end() && tit->second.isArray()) {
            for (const auto& tv : *tit->second.asArray()) {
                if (const auto* s = tv.asString()) {
                    if (const ComponentCodec* codec = registry_->findByName(*s)) {
                        if (codec->setFromPtr) {
                            codec->setFromPtr(world, e, nullptr);
                        } else {
                            world.addTagRaw(e, codec->componentId);
                        }
                    } else {
                        noteUnknownType(opts, *s);
                    }
                }
            }
        }

        if (auto cit = eObj.find("components"); cit != eObj.end() && cit->second.isObject()) {
            for (const auto& [typeName, compVal] : *cit->second.asObject()) {
                const ComponentCodec* codec = registry_->findByName(typeName);
                if (codec == nullptr) {
                    noteUnknownType(opts, typeName);
                    continue;
                }
                if (codec->isTag) { // written when the type had data, as in loadBinary
                    world.addTagRaw(e, codec->componentId);
                    continue;
                }
                if (!codec->decodeJson) {
                    continue;
                }
                Status st = codec->decodeJson(world, e, compVal, jOpts);
                if (!st) {
                    return st;
                }
            }
        }
    }

    // Pass 3: restore relations
    for (size_t i = 0; i < entArr.size(); ++i) {
        const auto& eObj = *entArr[i].asObject();
        const EntityId e = createdEntities[i];
        if (auto rit = eObj.find("relations"); rit != eObj.end() && rit->second.isArray()) {
            for (const auto& rv : *rit->second.asArray()) {
                const auto* rObj = rv.asObject();
                if (rObj == nullptr) {
                    continue;
                }
                auto idIt = rObj->find("relationId");
                auto tgtIt = rObj->find("targetPersistentId");
                if (idIt == rObj->end() || tgtIt == rObj->end()) {
                    continue;
                }
                auto rId = idIt->second.toUInt64();
                auto rTgt = tgtIt->second.toUInt64();
                if (!rId || !rTgt) {
                    continue;
                }
                loadRelation(world, e, static_cast<RelationId>(rId.value()), rTgt.value(), remap, opts);
            }
        }
    }

    // Pass 4: remap EntityRef fields
    for (size_t i = 0; i < entArr.size(); ++i) {
        const auto& eObj = *entArr[i].asObject();
        const EntityId e = createdEntities[i];
        if (auto cit = eObj.find("components"); cit != eObj.end() && cit->second.isObject()) {
            for (const auto& [typeName, _] : *cit->second.asObject()) {
                if (const ComponentCodec* codec = registry_->findByName(typeName);
                    codec != nullptr && codec->remapAfterLoad) {
                    codec->remapAfterLoad(world, e, remap);
                }
            }
        }
    }

    // Pass 5: what is customized on the prefab instances
    for (size_t i = 0; i < entArr.size(); ++i) {
        const auto& eObj = *entArr[i].asObject();
        std::vector<std::string> names;
        if (auto oit = eObj.find("prefabOverrides"); oit != eObj.end() && oit->second.isArray()) {
            for (const auto& value : *oit->second.asArray()) {
                if (const auto* name = value.asString()) {
                    names.push_back(*name);
                }
            }
        }
        loadOverrides(world, createdEntities[i], names, *registry_);
    }

    return load.succeed();
}

} // namespace cyorbe
