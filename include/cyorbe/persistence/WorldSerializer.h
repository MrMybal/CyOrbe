#pragma once

#include "cyorbe/CyOrbe.h"

#include <cykive/CyKive.h>

// cykive::TypeSchema of cyskalyr::DVec3, DQuat and SectorCoord: CyKive's CySkalyr adapter (target
// CyKive::CySkalyr; CyOrbe::CyKive is built only when CyKive provides it, see
// cmake/CyKiveCySkalyrAdapter.cmake).
#include <cyskalyr/linear/Quat.h>
#include <cyskalyr/linear/Vec3.h>
#include <cyskalyr/lwc/Sectors.h>
#include <cykive/reflect/CySkalyrAdapters.h>

#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <unordered_map>
#include <vector>

namespace cyorbe {

/// Version of the world document written by WorldSerializer (binary .cykive and JSON), also used by
/// Prefab assets and sector files. Version 2 (CyOrbe 0.2): CySkalyr types, centimetres, +X forward,
/// +Y right, +Z up. Any other version is refused at load time (StatusCode::Unsupported): files of
/// CyOrbe 0.1 (version 1) are not read and must be exported again.
inline constexpr uint32_t kWorldFormatVersion = 2u;

/// Optional stable persistent UUID attached to entities (enables cross-sector EntityRef resolution).
struct PersistentId {
    uint64_t uuid{0};

    constexpr bool operator==(const PersistentId&) const noexcept = default;
};

template <>
struct ComponentTraits<PersistentId> {
    static constexpr std::string_view kCustomName = "cyorbe.PersistentId";
};
static_assert(componentIdOf<PersistentId>() == kPersistentIdComponentId,
              "PrefabManager (CyOrbe::Core) names PersistentId by this id");

/// Cross-entity / cross-sector entity reference resolved automatically during WorldSerializer save/load.
struct EntityRef {
    EntityId entity{EntityId::null()};
    uint64_t persistentId{0};

    constexpr bool operator==(const EntityRef&) const noexcept = default;
};

/// Bidirectional mapping between live EntityId and stable uint64_t persistentId across scenes & sectors.
class EntityRemapContext {
public:
    EntityRemapContext() = default;

    void clear();

    /// Registers an explicit binding (entity <-> persistentId).
    void bind(EntityId entity, uint64_t persistentId);

    /// Returns existing persistentId for `entity`, or assigns a new deterministic one (see
    /// stopAssigningIds). Values you choose for PersistentId are best large (random 64-bit numbers):
    /// an automatic id of a table may already have a small one.
    [[nodiscard]] uint64_t getOrAssignPersistentId(const World& world, EntityId entity);

    [[nodiscard]] uint64_t findPersistentId(EntityId entity) const noexcept;
    [[nodiscard]] EntityId findEntity(uint64_t persistentId) const noexcept;
    /// Every entity bound here, sorted by index: after a load, the entities it made.
    [[nodiscard]] std::vector<EntityId> boundEntities() const;

    /// Translates `ref.entity -> ref.persistentId` prior to serialization.
    void encodeRef(const World& world, EntityRef& ref);

    /// Resolves `ref.persistentId -> ref.entity` after deserialization.
    void decodeRef(EntityRef& ref) const noexcept;

    /// findEntity() asks `other` for the ids that are not bound here. Not owned; null for none.
    void setFallback(const EntityRemapContext* other) noexcept { fallback_ = other; }

    /// For ids that mean nothing outside of one document: from now on, an entity that is not bound and
    /// has no PersistentId gets no id (0) instead of a new one. The automatic ids already given would
    /// otherwise continue with numbers that name other entities in another document.
    void stopAssigningIds() noexcept { assignsIds_ = false; }
    /// Makes the automatic ids skip a value, without binding it.
    void reserveId(uint64_t persistentId) { persistentToEntity_.try_emplace(persistentId, EntityId::null()); }

    void setNextAutoId(uint64_t nextId) noexcept { nextAutoId_ = nextId; }
    [[nodiscard]] uint64_t nextAutoId() const noexcept { return nextAutoId_; }

private:
    std::unordered_map<uint64_t, uint64_t> entityToPersistent_;
    std::unordered_map<uint64_t, EntityId> persistentToEntity_;
    uint64_t nextAutoId_{1ULL};
    const EntityRemapContext* fallback_{nullptr};
    bool assignsIds_{true};
};

} // namespace cyorbe

// =============================================================================
// Built-in CyKive TypeSchemas for CyOrbe Core Types
// =============================================================================
namespace cykive {

// Version 2: centimetres, +X forward / +Y right / +Z up (left-handed), field 1 named "translation".
template <>
struct TypeSchema<cyorbe::LocalTransform> {
    static constexpr std::string_view kTypeName = "cyorbe.LocalTransform";
    static constexpr SchemaVersion kVersion = 2;

    static void describe(auto& s) {
        s.template field<1>("translation", &cyorbe::LocalTransform::translation);
        s.template field<2>("rotation", &cyorbe::LocalTransform::rotation);
        s.template field<3>("scale", &cyorbe::LocalTransform::scale);
    }
};

template <>
struct TypeSchema<cyorbe::WorldTransform> {
    static constexpr std::string_view kTypeName = "cyorbe.WorldTransform";
    static constexpr SchemaVersion kVersion = 2;

    static void describe(auto& s) {
        s.template field<1>("translation", &cyorbe::WorldTransform::translation);
        s.template field<2>("rotation", &cyorbe::WorldTransform::rotation);
        s.template field<3>("scale", &cyorbe::WorldTransform::scale);
    }
};

template <>
struct TypeSchema<cyorbe::SectorInfo> {
    static constexpr std::string_view kTypeName = "cyorbe.SectorInfo";
    static constexpr SchemaVersion kVersion = 1;

    static void describe(auto& s) {
        s.template field<1>("coord", &cyorbe::SectorInfo::coord);
        s.template field<2>("state", &cyorbe::SectorInfo::state);
    }
};

template <>
struct TypeSchema<cyorbe::PersistentId> {
    static constexpr std::string_view kTypeName = "cyorbe.PersistentId";
    static constexpr SchemaVersion kVersion = 1;

    static void describe(auto& s) {
        s.template field<1>("uuid", &cyorbe::PersistentId::uuid).defaultValue(uint64_t{0});
    }
};

template <>
struct TypeSchema<cyorbe::EntityRef> {
    static constexpr std::string_view kTypeName = "cyorbe.EntityRef";
    static constexpr SchemaVersion kVersion = 1;

    static void describe(auto& s) {
        s.template field<1>("persistentId", &cyorbe::EntityRef::persistentId).defaultValue(uint64_t{0});
    }
};

} // namespace cykive

namespace cyorbe {

/// Runtime codec binding a CyOrbe component/tag to CyKive binary, JSON, DeltaCodec, and BitStream.
struct ComponentCodec {
    ComponentId componentId{kInvalidComponentId};
    std::string typeName{};
    bool isTag{false};
    bool replicated{false};
    bool rollback{false};

    // Binary .cykive component payload codec (honors CyKive::MigrationRegistry)
    std::function<Expected<std::vector<uint8_t>>(const World&, EntityId, const cykive::WriteOptions&,
                                                 EntityRemapContext&)>
        encodeBinary;
    std::function<Status(World&, EntityId, std::span<const uint8_t>, const cykive::ReadOptions&)>
        decodeBinary;

    // JSON component codec (honors CyKive::MigrationRegistry & aliases)
    std::function<Expected<cykive::JsonValue>(const World&, EntityId, const cykive::JsonWriteOptions&,
                                              EntityRemapContext&)>
        encodeJson;
    std::function<Status(World&, EntityId, const cykive::JsonValue&, const cykive::JsonReadOptions&)>
        decodeJson;

    // EntityRef resolution pass executed after all entities in a load/merge exist
    std::function<void(World&, EntityId, const EntityRemapContext&)> remapAfterLoad;

    // Field-level DeltaCodec support (used by PrefabAsset & NetworkReplicator)
    std::function<Expected<std::vector<uint8_t>>(const void* basePtr, const void* curPtr,
                                                 const cykive::DeltaOptions&)>
        encodeDeltaBytes;
    std::function<Status(void* targetPtr, std::span<const uint8_t> deltaBytes,
                         const cykive::DeltaOptions&)>
        applyDeltaBytes;

    // BitStream direct delta write/apply + equality check (used by NetworkReplicator)
    std::function<bool(const void* a, const void* b, const cykive::DeltaOptions&)> equals;
    std::function<Status(const void* basePtr, const void* curPtr, cykive::BitWriter&,
                         const cykive::DeltaOptions&)>
        writeBitDelta;
    std::function<Status(void* targetPtr, cykive::BitReader&, const cykive::DeltaOptions&)>
        applyBitDelta;
    std::function<std::shared_ptr<void>(const void* srcPtr)> cloneValue;
    /// Copies a value over one cloneValue made, without allocating a new one. Empty for a type that
    /// cannot be assigned: the caller clones instead.
    std::function<void(void* dstPtr, const void* srcPtr)> assignValue;
    /// Size of a value when two values made of the same bytes are equal (a trivially copyable type),
    /// else 0. Equal bytes then answer `equals` without calling it; different bytes say nothing
    /// (padding, +0 and -0) and `equals` decides.
    size_t bitwiseSize{0};
    std::function<std::shared_ptr<void>()> makeDefault;
    /// Adds the component with the value at `srcPtr`; null for a tag. A data component given null is
    /// added with its default value, and left as it is when the entity already has it.
    std::function<void(World&, EntityId, const void* srcPtr)> setFromPtr;
    std::function<const void*(const World&, EntityId)> getConstPtr;
    std::function<void*(World&, EntityId)> getOrAddMutPtr;
};

/// Registry of CyKive-serializable components, tags, and schema migrations.
class PersistenceRegistry {
public:
    PersistenceRegistry();

    /// Registers a data component specializing cykive::TypeSchema<T>.
    /// Optional remapOnSave(T&, const World&, EntityRemapContext&) and remapOnLoad(T&, const EntityRemapContext&)
    /// hooks automatically resolve EntityRef fields across scenes and sectors.
    template <cykive::HasTypeSchema T>
    void registerComponent(
        std::function<void(T&, const World&, EntityRemapContext&)> remapOnSave = {},
        std::function<void(T&, const EntityRemapContext&)> remapOnLoad = {},
        bool replicated = false,
        bool rollback = false) {
        using CleanT = std::remove_cvref_t<T>;
        const std::string tName(cykive::TypeSchema<CleanT>::kTypeName);
        const ComponentId cid = componentIdOf<CleanT>();

        ComponentCodec codec{};
        codec.componentId = cid;
        codec.typeName = tName;
        codec.isTag = false;
        codec.replicated = replicated;
        codec.rollback = rollback;

        codec.encodeBinary = [remapOnSave](const World& world, EntityId e,
                                           const cykive::WriteOptions& wOpts,
                                           EntityRemapContext& remap) -> Expected<std::vector<uint8_t>> {
            const CleanT* ptr = world.get<CleanT>(e);
            if (ptr == nullptr) {
                return Status::error(StatusCode::NotFound, "Component absent on entity");
            }
            CleanT copy = *ptr;
            if (remapOnSave) {
                remapOnSave(copy, world, remap);
            }
            cykive::BinaryWriter writer(wOpts);
            cykive::Status st = writer.writeStruct(copy);
            if (!st) {
                return Status::error(StatusCode::InternalError, st.toString());
            }
            return writer.takeBuffer();
        };

        codec.decodeBinary = [](World& world, EntityId e, std::span<const uint8_t> bytes,
                                const cykive::ReadOptions& rOpts) -> Status {
            cykive::BinaryReader reader(bytes, rOpts);
            CleanT value{};
            cykive::Status st = reader.readStruct(value);
            if (!st) {
                return Status::error(StatusCode::InvalidState, st.toString());
            }
            world.set<CleanT>(e, std::move(value));
            return Status::success();
        };

        codec.encodeJson = [remapOnSave](const World& world, EntityId e,
                                         const cykive::JsonWriteOptions& jOpts,
                                         EntityRemapContext& remap) -> Expected<cykive::JsonValue> {
            const CleanT* ptr = world.get<CleanT>(e);
            if (ptr == nullptr) {
                return Status::error(StatusCode::NotFound, "Component absent on entity");
            }
            CleanT copy = *ptr;
            if (remapOnSave) {
                remapOnSave(copy, world, remap);
            }
            cykive::JsonWriter writer(jOpts);
            auto res = writer.writeStruct(copy);
            if (!res) {
                return Status::error(StatusCode::InternalError, res.status().toString());
            }
            return std::move(res.value());
        };

        codec.decodeJson = [](World& world, EntityId e, const cykive::JsonValue& val,
                              const cykive::JsonReadOptions& jOpts) -> Status {
            cykive::JsonReader reader(jOpts);
            CleanT value{};
            cykive::Status st = reader.readStruct(val, value);
            if (!st) {
                return Status::error(StatusCode::InvalidState, st.toString());
            }
            world.set<CleanT>(e, std::move(value));
            return Status::success();
        };

        if (remapOnLoad) {
            codec.remapAfterLoad = [remapOnLoad](World& world, EntityId e,
                                                 const EntityRemapContext& remap) {
                if (auto* ptr = world.getMut<CleanT>(e)) {
                    remapOnLoad(*ptr, remap);
                }
            };
        }

        codec.encodeDeltaBytes = [](const void* basePtr, const void* curPtr,
                                    const cykive::DeltaOptions& dOpts) -> Expected<std::vector<uint8_t>> {
            const auto& base = *static_cast<const CleanT*>(basePtr);
            const auto& cur = *static_cast<const CleanT*>(curPtr);
            auto res = cykive::DeltaCodec::encodeDelta(base, cur, dOpts);
            if (!res) {
                return Status::error(StatusCode::InternalError, res.status().toString());
            }
            return std::move(res.value());
        };

        codec.applyDeltaBytes = [](void* targetPtr, std::span<const uint8_t> deltaBytes,
                                   const cykive::DeltaOptions& dOpts) -> Status {
            auto& target = *static_cast<CleanT*>(targetPtr);
            cykive::Status st = cykive::DeltaCodec::applyDeltaBytes(target, deltaBytes, dOpts);
            return st ? Status::success() : Status::error(StatusCode::InvalidState, st.toString());
        };

        codec.equals = [](const void* a, const void* b, const cykive::DeltaOptions& dOpts) -> bool {
            return cykive::DeltaCodec::equals(*static_cast<const CleanT*>(a),
                                              *static_cast<const CleanT*>(b), dOpts);
        };

        codec.writeBitDelta = [](const void* basePtr, const void* curPtr, cykive::BitWriter& bw,
                                 const cykive::DeltaOptions& dOpts) -> Status {
            cykive::Status st = cykive::DeltaCodec::writeDelta(
                *static_cast<const CleanT*>(basePtr), *static_cast<const CleanT*>(curPtr), bw, dOpts);
            return st ? Status::success() : Status::error(StatusCode::InternalError, st.toString());
        };

        codec.applyBitDelta = [](void* targetPtr, cykive::BitReader& br,
                                 const cykive::DeltaOptions& dOpts) -> Status {
            cykive::Status st =
                cykive::DeltaCodec::applyDelta(*static_cast<CleanT*>(targetPtr), br, dOpts);
            return st ? Status::success() : Status::error(StatusCode::InvalidState, st.toString());
        };

        codec.cloneValue = [](const void* srcPtr) -> std::shared_ptr<void> {
            return std::make_shared<CleanT>(*static_cast<const CleanT*>(srcPtr));
        };

        if constexpr (std::is_trivially_copyable_v<CleanT>) {
            codec.bitwiseSize = sizeof(CleanT);
        }
        if constexpr (std::is_copy_assignable_v<CleanT>) {
            codec.assignValue = [](void* dstPtr, const void* srcPtr) {
                *static_cast<CleanT*>(dstPtr) = *static_cast<const CleanT*>(srcPtr);
            };
        }

        codec.makeDefault = []() -> std::shared_ptr<void> {
            return std::make_shared<CleanT>();
        };

        codec.setFromPtr = [](World& world, EntityId e, const void* srcPtr) {
            if (srcPtr == nullptr) { // written when the type was a tag: there is no value to copy
                if (!world.has<CleanT>(e)) {
                    world.add<CleanT>(e);
                }
                return;
            }
            world.set<CleanT>(e, *static_cast<const CleanT*>(srcPtr));
        };

        codec.getConstPtr = [](const World& world, EntityId e) -> const void* {
            return world.get<CleanT>(e);
        };

        codec.getOrAddMutPtr = [](World& world, EntityId e) -> void* {
            if (!world.has<CleanT>(e)) {
                return &world.add<CleanT>(e);
            }
            return world.getMut<CleanT>(e);
        };

        registerCodec(std::move(codec));
    }

    /// Registers a zero-byte tag type for persistence and replication.
    template <TagType TagT>
    void registerTag(std::string_view explicitName = {}, bool replicated = false, bool rollback = false) {
        using CleanT = std::remove_cvref_t<TagT>;
        const std::string tName(explicitName.empty() ? componentNameOf<CleanT>() : explicitName);
        const ComponentId cid = componentIdOf<CleanT>();

        ComponentCodec codec{};
        codec.componentId = cid;
        codec.typeName = tName;
        codec.isTag = true;
        codec.replicated = replicated;
        codec.rollback = rollback;
        codec.setFromPtr = [](World& world, EntityId e, const void*) { world.add<CleanT>(e); };
        registerCodec(std::move(codec));
    }

    void registerCodec(ComponentCodec codec);

    /// Forgets the codec of one type: a module compiled again while the host runs registers it again,
    /// perhaps with other fields. False when it was not registered.
    bool unregisterComponent(ComponentId cid);

    [[nodiscard]] const ComponentCodec* findById(ComponentId cid) const noexcept;
    [[nodiscard]] const ComponentCodec* findByName(std::string_view name) const noexcept;
    [[nodiscard]] const std::vector<const ComponentCodec*>& orderedCodecs() const noexcept {
        return ordered_;
    }

    [[nodiscard]] cykive::MigrationRegistry& migrations() noexcept { return migrations_; }
    [[nodiscard]] const cykive::MigrationRegistry& migrations() const noexcept { return migrations_; }

private:
    std::unordered_map<ComponentId, ComponentCodec> byId_;
    std::unordered_map<std::string, ComponentId> nameToId_;
    std::vector<const ComponentCodec*> ordered_;
    cykive::MigrationRegistry migrations_;
};

/// A relation read from a document whose target is not in the world (nor in the table of ids given
/// to the load): the source, alive, and the persistent id the target had when it was saved.
struct UnresolvedRelation {
    EntityId source{EntityId::null()};
    RelationId relation{kInvalidRelationId};
    uint64_t targetPersistentId{0};
};

/// A relation a save left out, because nothing names its target in the document: it is not saved
/// with the source, it has no PersistentId, and no EntityRemapContext was given.
struct UnsavedRelation {
    EntityId source{EntityId::null()};
    RelationId relation{kInvalidRelationId};
    EntityId target{EntityId::null()};
};

struct WorldSaveOptions {
    bool embedSchema{true};
    bool deterministic{true};
    cykive::ICompressionCodec* compression{nullptr};
    std::function<bool(EntityId)> entityFilter{}; // Optional predicate (e.g. single sector or prefab subtree)
    /// The entities to save, when the caller already knows them (a sector, a hierarchy). Not
    /// empty: only these are looked at (dead ones and duplicates are skipped, the filter still
    /// applies) and they are saved in EntityId::index() order. Empty: every entity of the world
    /// is. Saving a sector of fifty entities with a filter alone went through every slot of the
    /// world.
    std::span<const EntityId> entities{};
    /// Relations of the saved entities whose target is not in the world for now (what a load gave in
    /// WorldLoadOptions::unresolvedRelations): written with the others, so that they are not lost.
    std::span<const UnresolvedRelation> unresolvedRelations{};
    /// Receives the relations that are left out (see UnsavedRelation).
    std::vector<UnsavedRelation>* unsavedRelations{nullptr};
};

struct WorldLoadOptions {
    bool clearWorldBeforeLoad{true};
    cykive::ICompressionCodec* compression{nullptr};
    cykive::ReadLimits limits{};
    bool allowJsonComments{true};
    /// Receives the relations whose target is not in the world. Without this list nothing says
    /// that they were left out.
    std::vector<UnresolvedRelation>* unresolvedRelations{nullptr};
    /// Receives the relations whose target is there and that the world refuses: a ChildOf that would
    /// make an entity its own ancestor. The rest of the document is loaded.
    std::vector<UnresolvedRelation>* refusedRelations{nullptr};
    /// Receives, once each and in the order they are met, the names of the component types the
    /// document holds and the registry does not know. They are left out of the world: without this
    /// list nothing says so, and the next save of the world does not have them.
    std::vector<std::string>* unknownTypes{nullptr};
};

/// Complete binary (.cykive) and JSON world/scene serializer with automatic EntityRef remapping
/// and CyKive::MigrationRegistry schema migrations.
class WorldSerializer {
public:
    explicit WorldSerializer(const PersistenceRegistry& registry) noexcept : registry_(&registry) {}

    [[nodiscard]] Expected<std::vector<uint8_t>> saveBinary(
        const World& world,
        const WorldSaveOptions& opts = {},
        EntityRemapContext* remapCtx = nullptr) const;

    /// loadBinary() and loadJson() leave nothing half loaded. A failure once the reading of the
    /// entities has begun leaves the world empty with `clearWorldBeforeLoad`, without the entities of
    /// the document otherwise (`remapCtx` may still name them). A failure before that (a document that
    /// cannot be read) leaves the world as it was. To have the world back as it was in every case, set
    /// its content aside with World::takeContent() first.
    /// `clearWorldBeforeLoad` removes the observers with the rest. Without it OnAdd and OnSet are called
    /// at the end, once the entities are linked and their references resolved; after a failure too,
    /// before the entities go.
    [[nodiscard]] Status loadBinary(
        std::span<const uint8_t> bytes,
        World& world,
        const WorldLoadOptions& opts = {},
        EntityRemapContext* remapCtx = nullptr) const;

    [[nodiscard]] Expected<std::string> saveJson(
        const World& world,
        const WorldSaveOptions& opts = {},
        EntityRemapContext* remapCtx = nullptr) const;

    [[nodiscard]] Status loadJson(
        std::string_view jsonText,
        World& world,
        const WorldLoadOptions& opts = {},
        EntityRemapContext* remapCtx = nullptr) const;

private:
    const PersistenceRegistry* registry_{nullptr};
};

} // namespace cyorbe
