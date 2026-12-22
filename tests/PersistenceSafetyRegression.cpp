// CyOrbe.PersistenceSafetyRegression: saves, sectors, rollback and replication that used to lose
// data without an error (audit of 2026-12-22). Each case names the finding it covers.
//   CyOrbePersistenceSafetyTests [case...]   runs the named cases only.
#include "ExpectPanic.h"
#include "cyorbe/CyOrbe.h"
#include "cyorbe/persistence/PrefabAsset.h"
#include "cyorbe/persistence/Replication.h"
#include "cyorbe/persistence/SectorStreamer.h"
#include "cyorbe/persistence/WorldSerializer.h"

#include <algorithm>
#include <bit>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

int gFailures = 0;

void checkImpl(bool cond, const char* expr, const char* file, int line) {
    if (!cond) {
        std::fprintf(stderr, "[FAIL] %s:%d: %s\n", file, line, expr);
        ++gFailures;
    }
}

#define CHECK(expr) checkImpl(static_cast<bool>(expr), #expr, __FILE__, __LINE__)

struct Life {
    int32_t points{0};
};

struct Title {
    std::string text;
};

struct Link {
    cyorbe::EntityRef target{};
};

struct Owns {
    static constexpr cyorbe::RelationId id = cyorbe::stableRelationId("test.Owns");
};

} // namespace

template <>
struct cykive::TypeSchema<Life> {
    static constexpr std::string_view kTypeName = "test.Life";
    static constexpr SchemaVersion kVersion = 1;
    static void describe(auto& s) { s.template field<1>("points", &Life::points); }
};

template <>
struct cykive::TypeSchema<Title> {
    static constexpr std::string_view kTypeName = "test.Title";
    static constexpr SchemaVersion kVersion = 1;
    static void describe(auto& s) { s.template field<1>("text", &Title::text); }
};

struct ShieldTag {};
struct Shield { // what ShieldTag became
    int32_t strength{7};
};
struct Reading {
    double value{0.0};
};

template <>
struct cykive::TypeSchema<Shield> {
    static constexpr std::string_view kTypeName = "test.Shield";
    static constexpr SchemaVersion kVersion = 1;
    static void describe(auto& s) { s.template field<1>("strength", &Shield::strength); }
};

template <>
struct cykive::TypeSchema<Reading> {
    static constexpr std::string_view kTypeName = "test.Reading";
    static constexpr SchemaVersion kVersion = 1;
    static void describe(auto& s) { s.template field<1>("value", &Reading::value); }
};

template <>
struct cykive::TypeSchema<Link> {
    static constexpr std::string_view kTypeName = "test.Link";
    static constexpr SchemaVersion kVersion = 1;
    static void describe(auto& s) { s.template field<1>("target", &Link::target); }
};

namespace {

cyorbe::PersistenceRegistry makeRollbackRegistry() {
    cyorbe::PersistenceRegistry registry;
    registry.registerComponent<Life>({}, {}, false, true);
    registry.registerComponent<Title>({}, {}, false, true);
    return registry;
}

cyorbe::EntityId spawn(cyorbe::World& world, int32_t points, const char* title = "a title long enough to be on the heap") {
    const auto e = world.createEntity();
    world.add<cyorbe::RollbackStateTag>(e);
    world.add<Life>(e, points);
    world.add<Title>(e, Title{title});
    return e;
}

// B4 (a): what was destroyed after the capture comes back, under its id.
void testRollbackRestoresDestroyedEntities() {
    const auto registry = makeRollbackRegistry();
    cyorbe::World world;
    cyorbe::RollbackBuffer buffer(registry);
    const auto a = spawn(world, 1);
    const auto b = spawn(world, 2);
    const auto child = spawn(world, 3);
    CHECK(world.addRelation<cyorbe::ChildOf>(child, b));
    CHECK(world.addRelation<Owns>(a, b));
    world.setFlag(b, cyorbe::EntityFlag::IsDisabled);
    CHECK(buffer.captureTick(world, 10u).ok());
    const uint64_t captured = world.stateHash64();

    CHECK(world.destroyEntity(b)); // takes its child with it
    world.getMut<Life>(a)->points = 100;
    CHECK(world.entityCount() == 1u);
    CHECK(buffer.restoreTick(world, 10u).ok());
    CHECK(world.entityCount() == 3u);
    CHECK(world.isAlive(b) && world.isAlive(child));
    if (world.isAlive(b) && world.isAlive(child)) {
        CHECK(world.get<Life>(b)->points == 2 && world.get<Title>(b)->text == world.get<Title>(a)->text);
        CHECK(world.parentOf(child).identityKey() == b.identityKey());
        CHECK(world.hasRelation<Owns>(a, b));
    }
    CHECK(world.stateHash64() == captured);

    // The places of the destroyed entities were taken by others since: these go, the ids come back.
    world.destroyEntity(b);
    const auto later = spawn(world, 50);
    const auto later2 = spawn(world, 51);
    CHECK(later.index() == b.index() || later.index() == child.index());
    CHECK(buffer.restoreTick(world, 10u).ok());
    CHECK(world.stateHash64() == captured);
    CHECK(!world.isAlive(later) && !world.isAlive(later2));

    // An id given once is not given again to somebody else after a restore.
    world.destroyEntity(b);
    const auto next = spawn(world, 60);
    const auto next2 = spawn(world, 61);
    for (const auto old : {b, child, later, later2}) {
        CHECK(next.identityKey() != old.identityKey() && next2.identityKey() != old.identityKey());
    }
}

// B4 (b): an entity attached after the capture to one that did not exist then does not die with it.
void testRollbackKeepsEntitiesAttachedToNewerOnes() {
    const auto registry = makeRollbackRegistry();
    cyorbe::World world;
    cyorbe::RollbackBuffer buffer(registry);
    const auto a = spawn(world, 1);
    CHECK(buffer.captureTick(world, 1u).ok());
    const uint64_t captured = world.stateHash64();
    const auto vehicle = spawn(world, 9);
    CHECK(world.addRelation<cyorbe::ChildOf>(a, vehicle));
    CHECK(buffer.restoreTick(world, 1u).ok());
    CHECK(world.isAlive(a) && !world.isAlive(vehicle) && world.entityCount() == 1u);
    CHECK(world.stateHash64() == captured);
}

// B4: flags, relations and overrides are part of the state.
void testRollbackRestoresFlagsRelationsAndOverrides() {
    const auto registry = makeRollbackRegistry();
    cyorbe::World world;
    cyorbe::RollbackBuffer buffer(registry);
    const auto prefab = world.createPrefab();
    world.add<Life>(prefab, 5);
    const auto instance = world.instantiatePrefab(prefab);
    world.add<cyorbe::RollbackStateTag>(instance);
    const auto a = spawn(world, 1);
    const auto b = spawn(world, 2);
    CHECK(world.addRelation<Owns>(a, instance));
    CHECK(world.addRelation<Owns>(a, b));
    CHECK(buffer.captureTick(world, 1u).ok());
    const uint64_t captured = world.stateHash64();

    world.setFlag(a, cyorbe::EntityFlag::IsDisabled);
    CHECK(world.removeRelation<Owns>(a, instance));
    CHECK(world.addRelation<Owns>(b, a));
    CHECK(buffer.restoreTick(world, 1u).ok());
    CHECK(world.stateHash64() == captured);
    const auto owned = world.relations().targets(a, Owns::id);
    CHECK(owned.size() == 2u && owned[0].identityKey() == instance.identityKey());

    // Restoring a value is not customizing it: the instance still follows its prefab.
    CHECK(!world.prefabs().isOverridden(instance, cyorbe::componentIdOf<Life>()));
    world.set<Life>(prefab, Life{6});
    CHECK(world.get<Life>(instance)->points == 6);
    world.destroyEntity(instance);
    CHECK(buffer.restoreTick(world, 1u).ok());
    CHECK(world.isAlive(instance) && world.prefabOf(instance) == prefab);
}

// B4: what cannot be restored is an error, and the world is left as it was.
void testRollbackThatCannotRestoreSaysSo() {
    const auto registry = makeRollbackRegistry();
    {
        cyorbe::World world;
        cyorbe::RollbackBuffer buffer(registry);
        const auto a = spawn(world, 1);
        const auto b = spawn(world, 2);
        CHECK(buffer.captureTick(world, 1u).ok());
        world.destroyEntity(b);
        const auto local = world.createEntity(); // not under rollback: nobody may destroy it
        CHECK(local.index() == b.index());
        world.getMut<Life>(a)->points = 77;
        const uint64_t before = world.stateHash64();
        CHECK(!buffer.restoreTick(world, 1u).ok());
        CHECK(world.isAlive(local) && world.stateHash64() == before);
    }
    {
        cyorbe::World world;
        cyorbe::RollbackBuffer buffer(registry);
        const auto a = spawn(world, 1);
        const auto parent = world.createEntity(); // not under rollback
        CHECK(world.addRelation<cyorbe::ChildOf>(a, parent));
        CHECK(buffer.captureTick(world, 1u).ok());
        CHECK(world.removeRelation<cyorbe::ChildOf>(a, parent));
        world.destroyEntity(parent);
        const uint64_t before = world.stateHash64();
        CHECK(!buffer.restoreTick(world, 1u).ok());
        CHECK(world.stateHash64() == before);
    }
    {
        // The parent of a captured entity hangs from an entity that must go.
        cyorbe::World world;
        cyorbe::RollbackBuffer buffer(registry);
        const auto a = spawn(world, 1);
        const auto seat = world.createEntity();
        CHECK(world.addRelation<cyorbe::ChildOf>(a, seat));
        CHECK(buffer.captureTick(world, 1u).ok());
        const auto vehicle = spawn(world, 2);
        CHECK(world.addRelation<cyorbe::ChildOf>(seat, vehicle));
        const uint64_t before = world.stateHash64();
        CHECK(!buffer.restoreTick(world, 1u).ok());
        CHECK(world.stateHash64() == before && world.isAlive(a));
    }
}

constexpr cyskalyr::SectorCoord kSectorA{0, 0, 0};
constexpr cyskalyr::SectorCoord kSectorB{1, 0, 0};

cyorbe::PersistenceRegistry makeSaveRegistry() {
    cyorbe::PersistenceRegistry registry;
    registry.registerComponent<Life>();
    registry.registerComponent<Title>();
    registry.registerComponent<Link>(
        [](Link& link, const cyorbe::World& world, cyorbe::EntityRemapContext& remap) { remap.encodeRef(world, link.target); },
        [](Link& link, const cyorbe::EntityRemapContext& remap) { remap.decodeRef(link.target); });
    return registry;
}

// The one live entity with this many points, or null.
cyorbe::EntityId findByPoints(cyorbe::World& world, int32_t points) {
    cyorbe::EntityId found = cyorbe::EntityId::null();
    world.query<cyorbe::Read<Life>>().without<cyorbe::PrefabTag>().each([&](cyorbe::EntityId e, const Life& life) {
        if (life.points == points) {
            CHECK(!found.isValid());
            found = e;
        }
    });
    return found;
}

struct SectorScene {
    explicit SectorScene(bool withIds) {
        prefab = world.createPrefab();
        world.add<Life>(prefab, 500);
        instance = world.instantiatePrefab(prefab);
        world.set<Life>(instance, Life{1});
        neighbour = world.createEntity();
        world.add<Life>(neighbour, 2);
        if (withIds) {
            world.add<cyorbe::PersistentId>(prefab, 9000u);
            world.add<cyorbe::PersistentId>(neighbour, 9002u);
        }
        CHECK(sectors.assignEntity(world, instance, kSectorA));
        CHECK(sectors.assignEntity(world, neighbour, kSectorB));
        CHECK(world.addRelation<Owns>(instance, neighbour));
    }

    // The instance is linked to the prefab and to the neighbour, as at the start.
    void checkLinks() {
        const auto a = findByPoints(world, 1);
        const auto b = findByPoints(world, 2);
        CHECK(a.isValid() && b.isValid());
        CHECK(world.prefabOf(a) == prefab);
        const auto owned = world.relations().targets(a, Owns::id);
        CHECK(owned.size() == 1u && owned[0] == b);
    }

    cyorbe::PersistenceRegistry registry = makeSaveRegistry();
    cyorbe::MemorySectorStorage storage;
    cyorbe::SectorStreamer streamer{registry, storage};
    cyorbe::World world;
    cyorbe::SectorManager sectors{1000.0};
    cyorbe::EntityId prefab, instance, neighbour;
};

// B5: relations that leave their sector (InstanceOf always does) come back, both sectors reloaded.
void testSectorRelationsThatLeaveTheSector() {
    for (const bool withIds : {true, false}) {
        SectorScene s(withIds);
        cyorbe::EntityRemapContext table; // the ids of what has none
        cyorbe::EntityRemapContext* remap = withIds ? nullptr : &table;
        for (int round = 0; round < 2; ++round) { // the second save must not lose them either
            CHECK(s.streamer.unloadSector(s.world, s.sectors, kSectorA, true, remap).ok());
            CHECK(s.streamer.unloadSector(s.world, s.sectors, kSectorB, true, remap).ok());
            CHECK(s.world.entityCount() == 1u); // the prefab
            s.streamer.requestLoadSector(kSectorA);
            s.streamer.requestLoadSector(kSectorB);
            s.streamer.waitAll();
            CHECK(s.streamer.mergeReadySectors(s.world, s.sectors, remap).ok());
            s.checkLinks();
            CHECK(s.streamer.pendingRelations().empty());
        }
    }
}

// B5: the target arrives in a later merge than the source, and the source is saved in between.
void testSectorRelationsToASectorLoadedLater() {
    SectorScene s(true);
    CHECK(s.streamer.unloadSector(s.world, s.sectors, kSectorA, true).ok());
    CHECK(s.streamer.unloadSector(s.world, s.sectors, kSectorB, true).ok());
    const auto load = [&](cyskalyr::SectorCoord coord) {
        s.streamer.requestLoadSector(coord);
        s.streamer.waitAll();
        CHECK(s.streamer.mergeReadySectors(s.world, s.sectors).ok());
    };
    load(kSectorA);
    CHECK(s.world.prefabOf(findByPoints(s.world, 1)) == s.prefab);
    CHECK(s.streamer.pendingRelations().size() == 1u);
    if (!s.streamer.pendingRelations().empty()) {
        const auto& waiting = s.streamer.pendingRelations().front();
        CHECK(waiting.source == findByPoints(s.world, 1) && waiting.relation == Owns::id && waiting.targetPersistentId == 9002u);
    }
    CHECK(s.streamer.unloadSector(s.world, s.sectors, kSectorA, true).ok()); // saved without its neighbour
    CHECK(s.streamer.pendingRelations().empty());
    load(kSectorA);
    load(kSectorB);
    s.checkLinks();

    // Only the neighbour leaves and comes back.
    CHECK(s.streamer.unloadSector(s.world, s.sectors, kSectorB, true).ok());
    CHECK(s.world.relations().targets(findByPoints(s.world, 1), Owns::id).empty());
    load(kSectorB);
    s.checkLinks();
}

// B5: a relation to an entity that no later load could name is not lost without a word.
void testSectorSaveRefusesWhatItCannotName() {
    SectorScene s(false);
    CHECK(!s.streamer.unloadSector(s.world, s.sectors, kSectorA, true).ok()); // no ids, no table
    CHECK(s.world.isAlive(s.instance));
    CHECK(!s.storage.exists(kSectorA));
    s.checkLinks();
}

// B5, the serializer: relations whose target is not saved, or not there at load, are reported.
void testSerializerReportsRelationsThatLeaveTheDocument() {
    SectorScene s(true);
    const auto orphan = s.world.createEntity(); // no id
    CHECK(s.world.addRelation<cyorbe::ChildOf>(s.instance, orphan));
    const cyorbe::WorldSerializer serializer(s.registry);
    const std::vector<cyorbe::EntityId> only{s.instance};
    for (const bool json : {false, true}) {
        std::vector<cyorbe::UnsavedRelation> unsaved;
        cyorbe::WorldSaveOptions save{};
        save.entities = only;
        save.unsavedRelations = &unsaved;
        std::vector<cyorbe::UnresolvedRelation> unresolved;
        cyorbe::WorldLoadOptions load{};
        load.unresolvedRelations = &unresolved;
        cyorbe::World copy;
        if (json) {
            const auto text = serializer.saveJson(s.world, save);
            CHECK(text.ok() && serializer.loadJson(text.value(), copy, load).ok());
        } else {
            const auto bytes = serializer.saveBinary(s.world, save);
            CHECK(bytes.ok() && serializer.loadBinary(bytes.value(), copy, load).ok());
        }
        // InSector too: the sector entity has no id.
        CHECK(unsaved.size() == 2u);
        for (const auto& link : unsaved) {
            CHECK(link.source == s.instance && (link.target == orphan || link.relation == cyorbe::kRelationInSector));
        }
        CHECK(unresolved.size() == 2u);
        for (const auto& link : unresolved) {
            CHECK(copy.isAlive(link.source));
            CHECK((link.relation == cyorbe::kRelationInstanceOf && link.targetPersistentId == 9000u) ||
                  (link.relation == Owns::id && link.targetPersistentId == 9002u));
        }
    }
}

// B6: two sectors saved without a table both number their entities from 1. Loaded together, the
// references of each stay in it.
void testSectorReferencesStayInTheirSector() {
    const auto registry = makeSaveRegistry();
    for (const bool withTable : {false, true}) {
        cyorbe::MemorySectorStorage storage;
        cyorbe::SectorStreamer streamer(registry, storage);
        cyorbe::World world;
        cyorbe::SectorManager sectors(1000.0);
        const cyskalyr::SectorCoord coords[2] = {kSectorA, kSectorB};
        for (int s = 0; s < 2; ++s) {
            const auto target = world.createEntity();
            const auto source = world.createEntity();
            world.add<Life>(target, 1 + 50 * s);
            world.add<Life>(source, 2 + 50 * s);
            world.add<Link>(source, Link{cyorbe::EntityRef{target, 0u}});
            CHECK(world.addRelation<Owns>(source, target));
            CHECK(sectors.assignEntity(world, target, coords[s]) && sectors.assignEntity(world, source, coords[s]));
        }
        for (const auto& coord : coords) {
            CHECK(streamer.unloadSector(world, sectors, coord, true).ok());
        }
        const auto live = world.createEntity();
        cyorbe::EntityRemapContext table;
        table.bind(live, 1u); // the number of an entity of each file
        for (const auto& coord : coords) {
            streamer.requestLoadSector(coord);
        }
        streamer.waitAll();
        CHECK(streamer.mergeReadySectors(world, sectors, withTable ? &table : nullptr).ok());
        for (int s = 0; s < 2; ++s) {
            const auto source = findByPoints(world, 2 + 50 * s);
            const auto target = findByPoints(world, 1 + 50 * s);
            CHECK(world.get<Link>(source)->target.entity == target);
            CHECK(world.hasRelation<Owns>(source, target));
        }
        CHECK(table.findEntity(1u) == live); // not taken over by an entity of a file
    }
}

// B6: an id given for one document never names an entity from outside of it.
void testReferencesToEntitiesOutsideOfTheDocument() {
    const auto registry = makeSaveRegistry();
    const cyorbe::WorldSerializer serializer(registry);
    for (const uint64_t outsideId : {uint64_t{0}, uint64_t{1}, uint64_t{2}, uint64_t{3}}) {
        cyorbe::World world;
        const auto first = world.createEntity(); // numbered in the document: they have no PersistentId
        const auto second = world.createEntity();
        world.add<Life>(first, 1);
        world.add<Life>(second, 2);
        const auto outside = world.createEntity();
        world.add<cyorbe::PersistentId>(outside, outsideId);
        world.add<Link>(first, Link{cyorbe::EntityRef{outside, 0u}});
        CHECK(world.addRelation<Owns>(first, outside));
        const std::vector<cyorbe::EntityId> saved{first, second};
        cyorbe::WorldSaveOptions options{};
        options.entities = saved;
        const auto bytes = serializer.saveBinary(world, options);
        CHECK(bytes.ok());
        cyorbe::World copy;
        CHECK(serializer.loadBinary(bytes.value(), copy).ok());
        const auto loaded = findByPoints(copy, 1);
        CHECK(!copy.get<Link>(loaded)->target.entity.isValid());
        CHECK(copy.get<Link>(loaded)->target.persistentId == outsideId);
        CHECK(copy.relations().targets(loaded, Owns::id).empty());
    }
}

struct Stunned {};

// B8: what is customized on an instance is still customized after a save and a load, and nothing else is.
void testCustomizedInstancesSurviveASave() {
    enum class Way { Binary, Json, Sector };
    for (const Way way : {Way::Binary, Way::Json, Way::Sector}) {
        cyorbe::PersistenceRegistry registry = makeSaveRegistry();
        registry.registerTag<Stunned>("test.Stunned");
        cyorbe::World world;
        const auto prefab = world.createPrefab();
        world.add<cyorbe::PersistentId>(prefab, 9000u);
        world.add<Life>(prefab, 100);
        world.add<Title>(prefab, Title{"prefab"});
        world.add<Link>(prefab);
        world.add<Stunned>(prefab);
        const auto custom = world.instantiatePrefab(prefab);
        world.set<Life>(custom, Life{55});
        CHECK(world.remove<Stunned>(custom)); // customized: it does not have it
        const auto plain = world.instantiatePrefab(prefab);
        world.add<cyorbe::PersistentId>(custom, 9001u);
        world.add<cyorbe::PersistentId>(plain, 9002u);

        cyorbe::World loadedWorld;
        cyorbe::World& after = way == Way::Sector ? world : loadedWorld;
        const cyorbe::WorldSerializer serializer(registry);
        if (way == Way::Binary) {
            const auto bytes = serializer.saveBinary(world);
            CHECK(bytes.ok() && serializer.loadBinary(bytes.value(), after).ok());
        } else if (way == Way::Json) {
            const auto text = serializer.saveJson(world);
            CHECK(text.ok() && serializer.loadJson(text.value(), after).ok());
        } else {
            cyorbe::MemorySectorStorage storage;
            cyorbe::SectorStreamer streamer(registry, storage);
            cyorbe::SectorManager sectors(1000.0);
            CHECK(sectors.assignEntity(world, custom, kSectorA) && sectors.assignEntity(world, plain, kSectorA));
            CHECK(streamer.unloadSector(world, sectors, kSectorA, true).ok());
            streamer.requestLoadSector(kSectorA);
            streamer.waitAll();
            CHECK(streamer.mergeReadySectors(world, sectors).ok());
        }

        cyorbe::EntityId p, c, n;
        after.query<cyorbe::Read<cyorbe::PersistentId>>().each([&](cyorbe::EntityId e, const cyorbe::PersistentId& id) {
            (id.uuid == 9000u ? p : id.uuid == 9001u ? c : n) = e;
        });
        CHECK(after.isAlive(p) && after.isAlive(c) && after.isAlive(n));
        CHECK(after.prefabOf(c).identityKey() == p.identityKey() && after.prefabOf(n).identityKey() == p.identityKey());
        for (const auto id : {cyorbe::componentIdOf<Life>(), cyorbe::componentIdOf<Stunned>()}) {
            CHECK(after.prefabs().isOverridden(c, id) && !after.prefabs().isOverridden(n, id));
        }
        for (const auto id : {cyorbe::componentIdOf<Title>(), cyorbe::componentIdOf<Link>()}) {
            CHECK(!after.prefabs().isOverridden(c, id) && !after.prefabs().isOverridden(n, id));
        }
        after.set<Life>(p, Life{120});
        after.set<Title>(p, Title{"changed"});
        after.prefabs().propagate(after, p);
        CHECK(after.get<Life>(c)->points == 55 && after.get<Life>(n)->points == 120);
        CHECK(after.get<Title>(c)->text == "changed" && after.get<Title>(n)->text == "changed");
        CHECK(!after.has<Stunned>(c) && after.has<Stunned>(n));
    }
}

// B13: a file that holds a cycle of parents (saved by an earlier version) loads without it, and says so.
void testLoadedParentCycle() {
    const cyorbe::PersistenceRegistry registry = makeSaveRegistry();
    const cyorbe::WorldSerializer serializer(registry);
    cyorbe::World world;
    const auto a = world.createEntity(), b = world.createEntity(), c = world.createEntity();
    world.add<cyorbe::PersistentId>(a, 101u);
    world.add<cyorbe::PersistentId>(b, 102u);
    world.add<cyorbe::PersistentId>(c, 103u);
    world.addRelation<cyorbe::ChildOf>(b, a);
    world.addRelation<cyorbe::ChildOf>(c, b);
    auto saved = serializer.saveJson(world);
    CHECK(saved.ok());
    // b is the child of c instead of a.
    std::string text = saved.value();
    const std::string from = "\"targetPersistentId\": 101";
    const size_t at = text.find(from);
    CHECK(at != std::string::npos);
    if (at == std::string::npos) {
        return;
    }
    text.replace(at, from.size(), "\"targetPersistentId\": 103");
    cyorbe::World loaded;
    std::vector<cyorbe::UnresolvedRelation> refused;
    cyorbe::WorldLoadOptions options{};
    options.refusedRelations = &refused;
    CHECK(serializer.loadJson(text, loaded, options).ok());
    CHECK(refused.size() == 1u && refused[0].relation == cyorbe::kRelationChildOf);
    size_t children = 0u;
    loaded.query<cyorbe::Read<cyorbe::PersistentId>>().each([&](cyorbe::EntityId e, const cyorbe::PersistentId&) {
        children += loaded.parentOf(e).isValid() ? 1u : 0u;
    });
    CHECK(loaded.entityCount() == 3u && children == 1u);
}

// B13: a rollback that would close a cycle through an entity it does not restore refuses, and changes nothing.
void testRollbackParentCycle() {
    const cyorbe::PersistenceRegistry registry = makeRollbackRegistry();
    cyorbe::RollbackBuffer rollback(registry, 4u);
    cyorbe::World world;
    const auto tracked = world.createEntity(), outside = world.createEntity();
    world.add<cyorbe::RollbackStateTag>(tracked);
    world.add<Life>(tracked, 1);
    world.addRelation<cyorbe::ChildOf>(tracked, outside);
    CHECK(rollback.captureTick(world, 1u).ok());
    world.removeRelation<cyorbe::ChildOf>(tracked, outside);
    world.addRelation<cyorbe::ChildOf>(outside, tracked);
    world.set<Life>(tracked, Life{2});
    CHECK(rollback.restoreTick(world, 1u).code == cyorbe::StatusCode::InvalidState);
    CHECK(world.get<Life>(tracked)->points == 2 && world.parentOf(outside) == tracked && !world.parentOf(tracked).isValid());
    world.removeRelation<cyorbe::ChildOf>(outside, tracked);
    CHECK(rollback.restoreTick(world, 1u).ok());
    CHECK(world.get<Life>(tracked)->points == 1 && world.parentOf(tracked) == outside);
}

// Saves with one registry and loads with another, in both formats.
struct Document {
    std::vector<uint8_t> binary;
    std::string json;
};
Document saveBoth(const cyorbe::World& world, const cyorbe::PersistenceRegistry& registry) {
    const cyorbe::WorldSerializer serializer(registry);
    auto binary = serializer.saveBinary(world);
    auto json = serializer.saveJson(world);
    CHECK(binary.ok() && json.ok());
    return Document{std::move(binary.value()), std::move(json.value())};
}
cyorbe::Status loadOne(const Document& document, bool binary, cyorbe::World& world,
                       const cyorbe::PersistenceRegistry& registry, const cyorbe::WorldLoadOptions& options = {}) {
    const cyorbe::WorldSerializer serializer(registry);
    return binary ? serializer.loadBinary(document.binary, world, options) : serializer.loadJson(document.json, world, options);
}

// C1: a load that fails leaves nothing half loaded.
void testFailedLoadLeavesNothing() {
    const cyorbe::PersistenceRegistry registry = makeSaveRegistry();
    cyorbe::World source;
    for (int i = 0; i < 3; ++i) {
        const auto e = source.createEntity();
        source.add<Life>(e, i);
        if (i == 2) {
            source.add<Title>(e, Title{"the last one"});
        }
    }
    const Document document = saveBoth(source, registry);
    cyorbe::PersistenceRegistry broken = makeSaveRegistry();
    cyorbe::ComponentCodec title = *broken.findById(cyorbe::componentIdOf<Title>());
    title.decodeBinary = [](cyorbe::World&, cyorbe::EntityId, std::span<const uint8_t>, const cykive::ReadOptions&) {
        return cyorbe::Status::error(cyorbe::StatusCode::InvalidState, "broken");
    };
    title.decodeJson = [](cyorbe::World&, cyorbe::EntityId, const cykive::JsonValue&, const cykive::JsonReadOptions&) {
        return cyorbe::Status::error(cyorbe::StatusCode::InvalidState, "broken");
    };
    broken.registerCodec(std::move(title));

    for (const bool binary : {true, false}) {
        for (const bool clear : {true, false}) {
            cyorbe::World world;
            world.add<Life>(world.createEntity(), 50);
            const uint64_t before = world.stateHash64();
            cyorbe::WorldLoadOptions options{};
            options.clearWorldBeforeLoad = clear;
            CHECK(!loadOne(document, binary, world, broken, options).ok());
            CHECK(clear ? world.entityCount() == 0u && world.currentTick() == 1u : world.stateHash64() == before);
            CHECK(loadOne(document, binary, world, registry, options).ok());
            CHECK(world.entityCount() == (clear ? 3u : 4u));
        }
    }
    // An entry that is not an entity, after some that are.
    for (const char* entry : {"5", "{\"persistentId\": \"x\"}", "{\"flags\": \"x\"}"}) {
        cyorbe::World world;
        const std::string text = std::string("{\"formatVersion\": 2, \"entities\": [{\"persistentId\": 1}, ") + entry + "]}";
        CHECK(!cyorbe::WorldSerializer(registry).loadJson(text, world).ok());
        CHECK(world.entityCount() == 0u);
    }
}

// C2: a type that was a tag when the file was saved has data now, or the other way round.
void testTagBecameData() {
    cyorbe::PersistenceRegistry asTag;
    asTag.registerTag<ShieldTag>("test.Shield");
    cyorbe::PersistenceRegistry asData;
    asData.registerComponent<Shield>();
    cyorbe::World tagged, valued;
    tagged.add<ShieldTag>(tagged.createEntity());
    valued.add<Shield>(valued.createEntity(), 3);
    const Document tags = saveBoth(tagged, asTag);
    const Document values = saveBoth(valued, asData);
    for (const bool binary : {true, false}) {
        cyorbe::World world;
        CHECK(loadOne(tags, binary, world, asData).ok());
        const auto e = world.currentEntity(0u);
        CHECK(world.has<Shield>(e) && world.get<Shield>(e)->strength == 7); // its default value
        cyorbe::World back;
        CHECK(loadOne(values, binary, back, asTag).ok());
        CHECK(back.has<ShieldTag>(back.currentEntity(0u)));
    }
    // By its id alone, a component is not added without a value.
    const auto e = valued.createEntity();
    CHECK(!valued.addTagRaw(e, cyorbe::componentIdOf<Shield>()) && !valued.has<Shield>(e));

    // The same in the patch of a prefab instance.
    const auto prefab = tagged.createPrefab();
    const auto instance = tagged.instantiatePrefab(prefab);
    tagged.add<ShieldTag>(instance);
    const auto patch = cyorbe::PrefabAsset::saveInstanceOverrides(tagged, instance, asTag);
    CHECK(patch.ok());
    cyorbe::World target;
    const auto other = target.instantiatePrefab(target.createPrefab());
    CHECK(cyorbe::PrefabAsset::applyInstanceOverrides(target, other, patch.value(), asData).ok());
    CHECK(target.has<Shield>(other) && target.get<Shield>(other)->strength == 7);
}

// C3: what a document holds and the registry does not know is named.
void testUnknownTypesAreNamed() {
    cyorbe::PersistenceRegistry full = makeSaveRegistry();
    full.registerTag<ShieldTag>("test.ShieldTag");
    cyorbe::World source;
    cyorbe::SectorManager sectors(1000.0);
    for (int i = 0; i < 2; ++i) {
        const auto e = source.createEntity();
        source.add<Life>(e, i);
        source.add<Title>(e, Title{"t"});
        source.add<ShieldTag>(e);
        sectors.assignEntity(source, e, kSectorA);
    }
    const Document document = saveBoth(source, full);
    cyorbe::PersistenceRegistry partial;
    partial.registerComponent<Life>();
    const std::vector<std::string> expected{"test.ShieldTag", "test.Title"};
    for (const bool binary : {true, false}) {
        cyorbe::World world;
        std::vector<std::string> unknown;
        cyorbe::WorldLoadOptions options{};
        options.unknownTypes = &unknown;
        CHECK(loadOne(document, binary, world, partial, options).ok());
        std::sort(unknown.begin(), unknown.end());
        CHECK(unknown == expected);
    }
    cyorbe::MemorySectorStorage storage;
    CHECK(cyorbe::SectorStreamer(full, storage).unloadSector(source, sectors, kSectorA, true).ok());
    cyorbe::SectorStreamer streamer(partial, storage);
    streamer.requestLoadSector(kSectorA);
    streamer.waitAll();
    CHECK(streamer.mergeReadySectors(source, sectors).ok());
    std::vector<std::string> unknown = streamer.unknownTypes();
    std::sort(unknown.begin(), unknown.end());
    CHECK(unknown == expected);
}

// C4: a NaN comes back with its bits.
void testNaNKeepsItsBits() {
    cyorbe::PersistenceRegistry registry;
    registry.registerComponent<Reading>({}, {}, true);
    const double nan = std::bit_cast<double>(uint64_t{0xFFF8000000001234ULL});
    const auto bitsOf = [](const Reading* reading) { return reading != nullptr ? std::bit_cast<uint64_t>(reading->value) : 0u; };
    const uint64_t bits = std::bit_cast<uint64_t>(nan);

    cyorbe::World world;
    const auto e = world.createEntity();
    world.add<Reading>(e, nan);
    const cyorbe::WorldSerializer serializer(registry);
    cyorbe::World loaded;
    CHECK(serializer.loadBinary(serializer.saveBinary(world).value(), loaded).ok());
    CHECK(bitsOf(loaded.get<Reading>(loaded.currentEntity(0u))) == bits && loaded.stateHash64() == world.stateHash64());

    world.add<cyorbe::ReplicatedTag>(e);
    world.add<cyorbe::NetworkId>(e, 1u);
    const cyorbe::NetworkReplicator replicator(registry);
    cyorbe::ReplicationBaseline baseline;
    cyorbe::ReplicationClientState client;
    cyorbe::World replica;
    const auto packet = replicator.buildDeltaSnapshot(world, baseline, 1u);
    CHECK(packet.ok() && replicator.applyDeltaSnapshot(replica, packet.value(), client).ok());
    CHECK(bitsOf(replica.get<Reading>(replica.currentEntity(0u))) == bits);

    const auto prefab = world.createPrefab();
    world.add<Reading>(prefab, 1.0);
    const auto instance = world.instantiatePrefab(prefab);
    world.set<Reading>(instance, Reading{nan});
    const auto patch = cyorbe::PrefabAsset::saveInstanceOverrides(world, instance, registry);
    const auto other = world.instantiatePrefab(prefab);
    CHECK(patch.ok() && cyorbe::PrefabAsset::applyInstanceOverrides(world, other, patch.value(), registry).ok());
    CHECK(bitsOf(world.get<Reading>(other)) == bits);
}

// A1: a server and its replica of the whole world.
struct Mirror {
    cyorbe::PersistenceRegistry registry = [] {
        cyorbe::PersistenceRegistry r = makeSaveRegistry();
        r.registerTag<Stunned>("test.Stunned");
        return r;
    }();
    cyorbe::NetworkReplicator replicator{registry, cyorbe::ReplicationScope::WholeWorld};
    cyorbe::ReplicationBaseline baseline;
    cyorbe::ReplicationClientState client;
    cyorbe::World server, replica;
    uint64_t tick{0};
    size_t bytes{0}; // of the last packet

    cyorbe::EntityId spawnNamed(uint64_t id, int32_t points) {
        const auto e = server.createEntity();
        server.add<cyorbe::PersistentId>(e, id);
        server.add<Life>(e, points);
        return e;
    }
    cyorbe::EntityId local(uint64_t id) {
        const auto it = client.netToLocal.find(id);
        return it != client.netToLocal.end() ? it->second : cyorbe::EntityId::null();
    }
    bool send() {
        const auto packet = replicator.buildDeltaSnapshot(server, baseline, ++tick);
        CHECK(packet.ok());
        bytes = packet.value().size();
        return replicator.applyDeltaSnapshot(replica, packet.value(), client).ok();
    }
    // Every entity with its components, its tags and its relations, by persistent id.
    std::string describe(cyorbe::World& world) {
        std::map<uint64_t, std::string> lines;
        world.query<cyorbe::Read<cyorbe::PersistentId>>().each([&](cyorbe::EntityId e, const cyorbe::PersistentId& id) {
            std::string& line = lines[id.uuid];
            if (const auto* life = world.get<Life>(e)) {
                line += " life " + std::to_string(life->points);
            }
            if (const auto* title = world.get<Title>(e)) {
                line += " title " + title->text;
            }
            line += world.has<Stunned>(e) ? " stunned" : "";
            for (const cyorbe::Pair& link : world.relations().allOutgoing(e)) {
                line += " " + std::to_string(link.relation) + ">" + std::to_string(world.get<cyorbe::PersistentId>(link.target)->uuid);
            }
        });
        std::string all;
        for (const auto& [id, line] : lines) {
            all += std::to_string(id) + ":" + line + "\n";
        }
        return all;
    }
    bool same() { return server.entityCount() == replica.entityCount() && describe(server) == describe(replica); }
};

void testWholeWorldReplica() {
    Mirror m;
    const auto a = m.spawnNamed(1u, 10), b = m.spawnNamed(2u, 20), c = m.spawnNamed(3u, 30);
    m.server.add<Title>(b, Title{"b"});
    m.server.add<Stunned>(c);
    m.server.addRelation<cyorbe::ChildOf>(b, a);
    m.server.addRelation<cyorbe::ChildOf>(a, c); // to one that comes later in the packet
    CHECK(m.send() && m.same());
    CHECK(m.send() && m.same());
    const size_t nothing = m.bytes;
    CHECK(nothing < 24u); // nothing changed: a header

    m.server.set<Life>(a, Life{11});
    m.server.remove<Title>(b);
    m.server.add<Title>(c, Title{"c"});
    m.server.remove<Stunned>(c);
    m.server.add<Stunned>(b);
    CHECK(m.send() && m.same());

    // c > a > b becomes b > a > c.
    m.server.removeRelation<cyorbe::ChildOf>(b, a);
    m.server.removeRelation<cyorbe::ChildOf>(a, c);
    m.server.addRelation<cyorbe::ChildOf>(c, a);
    m.server.addRelation<cyorbe::ChildOf>(a, b);
    CHECK(m.send() && m.same());

    m.server.destroyEntity(c);
    m.spawnNamed(4u, 40);
    CHECK(m.send() && m.same());

    // The two scopes do not read each other.
    const cyorbe::NetworkReplicator tagged(m.registry);
    cyorbe::ReplicationBaseline fresh;
    cyorbe::ReplicationClientState state;
    cyorbe::World other;
    const auto packet = m.replicator.buildDeltaSnapshot(m.server, fresh, 1u);
    CHECK(packet.ok() && tagged.applyDeltaSnapshot(other, packet.value(), state).code == cyorbe::StatusCode::Unsupported);
    CHECK(other.entityCount() == 0u);
}

// A1: the replica of a customized prefab instance stays that of the server's.
void testWholeWorldReplicaOfPrefabs() {
    Mirror m;
    const auto prefab = m.server.createPrefab();
    m.server.add<Life>(prefab, 100);
    const auto custom = m.server.instantiatePrefab(prefab), plain = m.server.instantiatePrefab(prefab);
    m.server.add<cyorbe::PersistentId>(prefab, 50u); // after its instances, in the order of the packet
    m.server.add<cyorbe::PersistentId>(custom, 51u);
    m.server.add<cyorbe::PersistentId>(plain, 5u);
    m.server.set<Life>(custom, Life{55});
    m.server.add<Title>(custom, Title{"own"});
    m.server.remove<Title>(custom); // customized: it has none
    CHECK(m.send() && m.same());
    m.server.set<Life>(prefab, Life{120});
    m.server.add<Title>(prefab, Title{"of the prefab"});
    m.server.add<Stunned>(prefab);
    CHECK(m.server.get<Life>(custom)->points == 55 && !m.server.has<Title>(custom) && m.server.has<Title>(plain));
    CHECK(m.send() && m.same());
    m.server.remove<Life>(prefab);
    CHECK(m.server.has<Life>(custom) && !m.server.has<Life>(plain));
    CHECK(m.send() && m.same());
}

// A1: a codec is forgotten, and its name can be another type's.
void testCodecIsForgotten() {
    cyorbe::PersistenceRegistry registry = makeSaveRegistry();
    const auto id = cyorbe::componentIdOf<Life>();
    const size_t count = registry.orderedCodecs().size();
    CHECK(registry.unregisterComponent(id) && !registry.unregisterComponent(id));
    CHECK(registry.findById(id) == nullptr && registry.findByName("test.Life") == nullptr);
    CHECK(registry.orderedCodecs().size() == count - 1u);
    registry.registerTag<ShieldTag>("test.Life");
    CHECK(registry.findByName("test.Life") != nullptr && registry.orderedCodecs().size() == count);
}

// B15: a tag registered as replicated is replicated.
void testReplicatedTags() {
    cyorbe::PersistenceRegistry registry;
    registry.registerComponent<Life>({}, {}, true);
    registry.registerTag<Stunned>("test.Stunned", true);
    registry.registerTag<ShieldTag>("test.ShieldTag"); // not replicated
    const cyorbe::NetworkReplicator replicator(registry);
    cyorbe::World server, replica;
    cyorbe::ReplicationBaseline baseline;
    cyorbe::ReplicationClientState client;
    const auto spawnReplicated = [&](uint64_t id) {
        const auto e = server.createEntity();
        server.add<cyorbe::ReplicatedTag>(e);
        server.add<cyorbe::NetworkId>(e, id);
        server.add<Life>(e, static_cast<int32_t>(id));
        return e;
    };
    uint64_t tick = 0;
    const auto send = [&] {
        const auto packet = replicator.buildDeltaSnapshot(server, baseline, ++tick);
        CHECK(packet.ok() && replicator.applyDeltaSnapshot(replica, packet.value(), client).ok());
        return packet.value().size();
    };
    const auto has = [&](uint64_t id) { return replica.has<Stunned>(client.netToLocal.at(id)); };
    const auto a = spawnReplicated(1u), b = spawnReplicated(2u);
    server.add<Stunned>(a);
    server.add<ShieldTag>(a);
    send();
    CHECK(has(1u) && !has(2u) && !replica.has<ShieldTag>(client.netToLocal.at(1u)));
    server.add<Stunned>(b); // the tag alone changes
    server.remove<Stunned>(a);
    const size_t changed = send();
    CHECK(!has(1u) && has(2u));
    CHECK(send() < changed); // nothing new: a header
    server.set<Life>(b, Life{20});
    send();
    CHECK(has(2u) && replica.get<Life>(client.netToLocal.at(2u))->points == 20);

    // A side that does not replicate the tag does not misread the packet.
    cyorbe::PersistenceRegistry other;
    other.registerComponent<Life>({}, {}, true);
    cyorbe::ReplicationBaseline fresh;
    cyorbe::ReplicationClientState state;
    cyorbe::World world;
    const auto packet = replicator.buildDeltaSnapshot(server, fresh, 1u);
    CHECK(cyorbe::NetworkReplicator(other).applyDeltaSnapshot(world, packet.value(), state).code == cyorbe::StatusCode::Unsupported);
    CHECK(world.entityCount() == 0u);
}

// B16: a sector that is there is not loaded over itself.
void testSectorIsNotLoadedTwice() {
    const cyorbe::PersistenceRegistry registry = makeSaveRegistry();
    for (const bool withIds : {true, false}) {
        cyorbe::MemorySectorStorage storage;
        cyorbe::SectorStreamer streamer(registry, storage);
        cyorbe::World world;
        cyorbe::SectorManager sectors(1000.0);
        const auto addTo = [&](cyskalyr::SectorCoord coord, uint64_t id) {
            const auto e = spawn(world, static_cast<int32_t>(id));
            if (withIds) {
                world.add<cyorbe::PersistentId>(e, id);
            }
            sectors.assignEntity(world, e, coord);
            return e;
        };
        const auto load = [&](cyorbe::SectorStreamer& from) {
            from.requestLoadSector(kSectorA);
            from.requestLoadSector(kSectorB);
            from.waitAll();
            return from.mergeReadySectors(world, sectors).status().code;
        };
        const auto count = [&](cyskalyr::SectorCoord coord) { return sectors.entitiesInSector(world, coord).size(); };
        addTo(kSectorA, 1u);
        addTo(kSectorA, 2u);
        addTo(kSectorB, 3u);
        CHECK(streamer.unloadSector(world, sectors, kSectorA, true).ok());
        CHECK(streamer.unloadSector(world, sectors, kSectorB, true).ok());

        const auto visitor = addTo(kSectorA, 9u); // someone else in the sector does not prevent it
        CHECK(load(streamer) == cyorbe::StatusCode::Ok && count(kSectorA) == 3u && count(kSectorB) == 1u);
        const uint64_t before = world.stateHash64();
        CHECK(load(streamer) == cyorbe::StatusCode::AlreadyExists);
        CHECK(world.stateHash64() == before);
        CHECK(world.destroyEntity(visitor));

        // One of the two is there: the other is loaded.
        CHECK(streamer.unloadSector(world, sectors, kSectorB).ok());
        CHECK(load(streamer) == cyorbe::StatusCode::AlreadyExists && count(kSectorA) == 2u && count(kSectorB) == 1u);

        // Saved and still there; then taken out by the host itself.
        const auto late = addTo(kSectorA, 4u);
        CHECK(streamer.saveSector(world, sectors, kSectorA).ok());
        CHECK(load(streamer) == cyorbe::StatusCode::AlreadyExists && count(kSectorA) == 3u && world.isAlive(late));
        CHECK(sectors.unloadSector(world, kSectorA, true) == 3u);
        CHECK(load(streamer) == cyorbe::StatusCode::AlreadyExists && count(kSectorA) == 3u && count(kSectorB) == 1u);

        // Another streamer knows them by their persistent ids.
        cyorbe::SectorStreamer second(registry, storage);
        if (withIds) {
            CHECK(load(second) == cyorbe::StatusCode::AlreadyExists && world.entityCount() == 6u);
        }
        // Another content of the world: nothing of it is there.
        world.clear();
        sectors = cyorbe::SectorManager(1000.0);
        CHECK(load(streamer) == cyorbe::StatusCode::Ok && count(kSectorA) == 3u && count(kSectorB) == 1u);
    }
}

// B17: the size of the stack does not limit the depth of a prefab.
void testDeepPrefabAsset() {
    constexpr uint32_t kDepth = 50'000u;
    cyorbe::PersistenceRegistry registry = makeSaveRegistry();
    cyorbe::World world;
    const auto root = world.createPrefab();
    auto last = root;
    for (uint32_t i = 1u; i < kDepth; ++i) {
        const auto e = world.createPrefab();
        world.addRelation<cyorbe::ChildOf>(e, last);
        last = e;
    }
    (void)world.createEntity(); // outside of it
    const auto bytes = cyorbe::PrefabAsset::savePrefabBinary(world, root, registry);
    CHECK(bytes.ok());
    cyorbe::World loaded;
    CHECK(cyorbe::PrefabAsset::loadPrefabBinary(bytes.value(), loaded, registry).ok());
    CHECK(loaded.entityCount() == kDepth);
}

// B7: a scene of two sectors, to unload and load again.
struct ObservedScene {
    cyorbe::PersistenceRegistry registry = [] {
        cyorbe::PersistenceRegistry r = makeSaveRegistry();
        r.registerTag<Stunned>("test.Stunned");
        return r;
    }();
    cyorbe::MemorySectorStorage storage;
    cyorbe::SectorStreamer streamer{registry, storage};
    cyorbe::World world;
    cyorbe::SectorManager sectors{1000.0};
    cyorbe::EntityId prefab;

    ObservedScene() {
        prefab = world.createPrefab();
        world.add<cyorbe::PersistentId>(prefab, 100u);
        world.add<Life>(prefab, 10);
        world.add<Title>(prefab, Title{"of the prefab"});
        const auto a = named(1u), child = named(2u), b = named(3u), instance = world.instantiatePrefab(prefab);
        world.set<cyorbe::PersistentId>(instance, cyorbe::PersistentId{4u});
        world.set<Life>(instance, Life{4}); // customized
        world.add<Stunned>(child);
        world.add<Link>(a, Link{{b, 3u}}); // to the sector that is merged after its own
        CHECK(world.addRelation<cyorbe::ChildOf>(child, a) && world.addRelation<Owns>(a, b));
        for (const auto e : {a, child, instance}) {
            sectors.assignEntity(world, e, kSectorA);
        }
        sectors.assignEntity(world, b, kSectorB);
    }
    cyorbe::EntityId named(uint64_t id) {
        const auto e = world.createEntity();
        world.add<cyorbe::PersistentId>(e, id);
        world.add<Life>(e, static_cast<int32_t>(id));
        return e;
    }
    void unload() {
        CHECK(streamer.unloadSector(world, sectors, kSectorA, true).ok());
        CHECK(streamer.unloadSector(world, sectors, kSectorB, true).ok());
        CHECK(world.isAlive(prefab));
    }
    cyorbe::StatusCode load() {
        streamer.requestLoadSector(kSectorA);
        streamer.requestLoadSector(kSectorB);
        streamer.waitAll();
        return streamer.mergeReadySectors(world, sectors).status().code;
    }
};

// B7: what a sector brings is told to the observers as what it takes away, once the batch is there.
void testLoadedSectorsTellTheirObservers() {
    for (const bool deferred : {false, true}) {
        ObservedScene s;
        std::string added, set, removed;
        int stunned = 0;
        bool complete = true;
        s.world.onAdd<Life>([&](cyorbe::World& w, cyorbe::EntityId e, const Life& life) {
            added += std::to_string(life.points);
            // Everything is in the world, and linked, before the first callback.
            for (const int points : {1, 2, 3, 4}) {
                complete = complete && findByPoints(w, points).isValid();
            }
            const auto a = findByPoints(w, 1), b = findByPoints(w, 3);
            const auto* link = w.get<Link>(a);
            complete = complete && link != nullptr && link->target.entity == b && w.hasRelation<Owns>(a, b) &&
                       w.parentOf(findByPoints(w, 2)) == a && !w.relations().targets(e, cyorbe::kRelationInSector).empty() &&
                       w.prefabOf(findByPoints(w, 4)) == s.prefab;
        });
        s.world.onSet<Life>([&](cyorbe::World&, cyorbe::EntityId, const Life& life) { set += std::to_string(life.points); });
        s.world.onAdd<Stunned>([&](cyorbe::World& w, cyorbe::EntityId e) {
            ++stunned;
            complete = complete && w.get<Life>(e)->points == 2;
        });
        s.world.onRemove<Life>([&](cyorbe::World&, cyorbe::EntityId, const Life& life) { removed += std::to_string(life.points); });
        s.unload();
        std::sort(removed.begin(), removed.end());
        CHECK(removed == "1234" && added.empty() && set.empty());

        s.world.observers().setDeferred(deferred);
        CHECK(s.load() == cyorbe::StatusCode::Ok);
        if (deferred) { // at the next synchronization point, as for any other component
            CHECK(added.empty() && set.empty() && stunned == 0);
            s.world.flushObservers();
        }
        std::sort(added.begin(), added.end());
        std::sort(set.begin(), set.end());
        CHECK(added == "1234" && set == "1234" && stunned == 1 && complete);

        // Being told of a component is not customizing it.
        const auto instance = findByPoints(s.world, 4);
        CHECK(s.world.isOverridden<Life>(instance) && !s.world.isOverridden<Title>(instance));
        s.world.set<Title>(s.prefab, Title{"changed"});
        CHECK(s.world.get<Title>(instance)->text == "changed");
        // A sector that is refused because it is there tells nothing.
        added.clear();
        CHECK(s.load() == cyorbe::StatusCode::AlreadyExists);
        s.world.flushObservers();
        CHECK(added.empty());
    }
}

// B7: a sector that cannot be read does not keep the others from being told.
void testLoadedSectorsTellTheirObserversBesideADamagedOne() {
    ObservedScene s;
    s.unload();
    const std::vector<uint8_t> damaged{1u, 2u, 3u};
    CHECK(s.storage.writeSector(kSectorB, damaged).ok());
    int lives = 0;
    s.world.onAdd<Life>([&](cyorbe::World&, cyorbe::EntityId, const Life&) { ++lives; });
    CHECK(s.load() != cyorbe::StatusCode::Ok && lives == 3);
}

// B7: the callbacks may change the world they are called from.
void testObserversOfASectorChangeTheWorld() {
    {
        ObservedScene s;
        s.unload();
        int lives = 0, titles = 0;
        s.world.onAdd<Life>([&](cyorbe::World& w, cyorbe::EntityId e, Life& life) {
            CHECK(w.isAlive(e) && w.get<Life>(e) == &life);
            if (++lives > 1) {
                return;
            }
            // All of the others: one goes, those that stay are given something.
            const auto b = findByPoints(w, 3);
            CHECK(b.isValid() && w.destroyEntity(b));
            for (const int points : {1, 2}) {
                w.add<Title>(findByPoints(w, points), Title{"added by the callback"});
            }
        });
        s.world.onAdd<Title>([&](cyorbe::World&, cyorbe::EntityId, const Title&) { ++titles; });
        CHECK(s.load() == cyorbe::StatusCode::Ok);
        CHECK(lives == 3); // the one that went was not told
        CHECK(titles == 3); // the two that were added, once each, and the instance's
    }
    {
        ObservedScene s;
        s.unload();
        int lives = 0;
        s.world.onAdd<Life>([&](cyorbe::World& w, cyorbe::EntityId, const Life&) {
            ++lives;
            w.clear();
            (void)w.createEntity(); // under the id of one of those that were loaded, perhaps
        });
        CHECK(s.load() == cyorbe::StatusCode::Ok);
        CHECK(lives == 1 && s.world.entityCount() == 1u);
    }
}

// What the observers of Life are told, in order: + added, = set, - removed, each with its value.
std::shared_ptr<std::string> watchLives(cyorbe::World& world) {
    auto told = std::make_shared<std::string>();
    world.onAdd<Life>([told](cyorbe::World&, cyorbe::EntityId, const Life& life) { *told += "+" + std::to_string(life.points); });
    world.onSet<Life>([told](cyorbe::World&, cyorbe::EntityId, const Life& life) { *told += "=" + std::to_string(life.points); });
    world.onRemove<Life>([told](cyorbe::World&, cyorbe::EntityId, const Life& life) { *told += "-" + std::to_string(life.points); });
    return told;
}

// B7, over the network: the observers of a replica are told the value that was received, not the
// default it is decoded over, and every change, once the packet is in the world.
void testReplicasTellTheirObservers() {
    cyorbe::PersistenceRegistry registry;
    registry.registerComponent<Life>({}, {}, true);
    registry.registerComponent<Title>({}, {}, true);
    for (const auto scope : {cyorbe::ReplicationScope::Tagged, cyorbe::ReplicationScope::WholeWorld}) {
        for (const bool deferred : {false, true}) {
            const cyorbe::NetworkReplicator replicator(registry, scope);
            cyorbe::ReplicationBaseline baseline;
            cyorbe::ReplicationClientState client;
            cyorbe::World server, replica;
            const auto spawnBoth = [&](uint64_t id) {
                const auto e = server.createEntity();
                server.add<cyorbe::PersistentId>(e, id);
                server.add<cyorbe::ReplicatedTag>(e);
                server.add<cyorbe::NetworkId>(e, id);
                server.add<Life>(e, static_cast<int32_t>(id));
                return e;
            };
            const auto a = spawnBoth(1u), b = spawnBoth(2u);
            CHECK(server.addRelation<cyorbe::ChildOf>(a, b)); // to one that comes later in the packet

            const auto told = watchLives(replica);
            std::string titles;
            bool complete = true;
            replica.onAdd<Life>([&](cyorbe::World& w, cyorbe::EntityId, const Life&) {
                const auto first = findByPoints(w, 1), second = findByPoints(w, 2);
                complete = complete && first.isValid() && second.isValid() &&
                           (scope == cyorbe::ReplicationScope::Tagged || w.parentOf(first) == second);
            });
            replica.onAdd<Title>([&](cyorbe::World&, cyorbe::EntityId, const Title& title) { titles += title.text; });
            replica.observers().setDeferred(deferred);
            uint64_t tick = 0u;
            const auto send = [&] {
                told->clear();
                const auto packet = replicator.buildDeltaSnapshot(server, baseline, ++tick);
                CHECK(packet.ok() && replicator.applyDeltaSnapshot(replica, packet.value(), client).ok());
                CHECK(replica.observers().isDeferred() == deferred);
                if (deferred) { // at the next synchronization point, as for any other component
                    CHECK(told->find_first_of("+=") == std::string::npos);
                    replica.flushObservers();
                }
                return *told;
            };
            CHECK(send() == "+1=1+2=2" && complete);
            server.set<Life>(a, Life{5});
            CHECK(send() == "=5");
            CHECK(send().empty());
            server.remove<Life>(b);
            server.add<Title>(b, Title{"received"});
            CHECK(send() == "-2" && titles == "received");
        }
    }
}

// B7: a packet that breaks off tells what it brought, so that nothing is removed that was not added.
void testBrokenPacketTellsWhatItBrought() {
    cyorbe::PersistenceRegistry registry;
    registry.registerComponent<Life>({}, {}, true);
    const cyorbe::NetworkReplicator replicator(registry);
    cyorbe::ReplicationBaseline baseline;
    cyorbe::World server;
    for (uint64_t id = 1u; id <= 3u; ++id) {
        const auto e = server.createEntity();
        server.add<cyorbe::ReplicatedTag>(e);
        server.add<cyorbe::NetworkId>(e, id);
        server.add<Life>(e, static_cast<int32_t>(id));
    }
    auto packet = replicator.buildDeltaSnapshot(server, baseline, 1u);
    CHECK(packet.ok());
    packet.value().resize(packet.value().size() - 14u);
    cyorbe::World replica;
    const auto told = watchLives(replica);
    cyorbe::ReplicationClientState client;
    CHECK(!replicator.applyDeltaSnapshot(replica, packet.value(), client).ok());
    CHECK(!replica.observers().isDeferred() && replica.observers().pendingCount() == 0u);
    CHECK(told->starts_with("+1=1"));
    size_t lives = 0u;
    replica.query<cyorbe::Read<Life>>().each([&](cyorbe::EntityId, const Life&) { ++lives; });
    CHECK(static_cast<size_t>(std::count(told->begin(), told->end(), '+')) == lives);
}

// B7, in the patch of a prefab instance: a value that changes is told, and reaches the instances of
// an instance that is a prefab itself.
void testPrefabPatchesTellTheirObservers() {
    const auto registry = makeSaveRegistry();
    for (const bool deferred : {false, true}) {
        cyorbe::World world;
        const auto prefab = world.createPrefab();
        world.add<Life>(prefab, 1);
        const auto instance = world.instantiatePrefab(prefab);
        world.set<Life>(instance, Life{5});
        const auto patch = cyorbe::PrefabAsset::saveInstanceOverrides(world, instance, registry);
        CHECK(patch.ok());
        const auto told = watchLives(world);
        world.observers().setDeferred(deferred);
        const auto expect = [&](std::string_view wanted) {
            CHECK(world.observers().isDeferred() == deferred);
            world.flushObservers();
            CHECK(*told == wanted);
            told->clear();
        };

        const auto other = world.instantiatePrefab(prefab);
        expect("+1=1");
        CHECK(cyorbe::PrefabAsset::applyInstanceOverrides(world, other, patch.value(), registry).ok());
        expect("=5");
        CHECK(world.isOverridden<Life>(other));
        world.remove<Life>(other);
        expect("-5");
        CHECK(cyorbe::PrefabAsset::applyInstanceOverrides(world, other, patch.value(), registry).ok());
        expect("+5=5");

        // Never the value of the prefab.
        const auto patched = cyorbe::PrefabAsset::instantiateWithOverrides(world, prefab, patch.value(), registry);
        CHECK(patched.ok() && world.get<Life>(patched.value())->points == 5);
        world.flushObservers();
        CHECK(told->starts_with("+5=5") && told->find('1') == std::string::npos && told->rfind('+') == 0u);
        told->clear();

        const auto variant = world.instantiatePrefab(prefab);
        world.add<cyorbe::PrefabTag>(variant);
        world.setFlag(variant, cyorbe::EntityFlag::IsPrefab);
        const auto ofVariant = world.instantiatePrefab(variant);
        CHECK(world.get<Life>(ofVariant)->points == 1);
        CHECK(cyorbe::PrefabAsset::applyInstanceOverrides(world, variant, patch.value(), registry).ok());
        CHECK(world.get<Life>(variant)->points == 5 && world.get<Life>(ofVariant)->points == 5);
        world.flushObservers();
    }
}

// B7, in a document loaded beside what is there (a prefab asset is): its entities are told once they
// are linked and their references resolved. Those of a load that fails are told before they go.
void testLoadedDocumentsTellTheirObservers() {
    const auto registry = makeSaveRegistry();
    cyorbe::World source;
    const auto a = source.createEntity(), b = source.createEntity();
    source.add<Life>(a, 1);
    source.add<Life>(b, 2);
    source.add<Link>(a, Link{{b, 0u}});
    CHECK(source.addRelation<cyorbe::ChildOf>(a, b));
    const Document document = saveBoth(source, registry);
    cyorbe::PersistenceRegistry broken = makeSaveRegistry();
    cyorbe::ComponentCodec link = *broken.findById(cyorbe::componentIdOf<Link>());
    link.decodeBinary = [](cyorbe::World&, cyorbe::EntityId, std::span<const uint8_t>, const cykive::ReadOptions&) {
        return cyorbe::Status::error(cyorbe::StatusCode::InvalidState, "broken");
    };
    link.decodeJson = [](cyorbe::World&, cyorbe::EntityId, const cykive::JsonValue&, const cykive::JsonReadOptions&) {
        return cyorbe::Status::error(cyorbe::StatusCode::InvalidState, "broken");
    };
    broken.registerCodec(std::move(link));
    cyorbe::WorldLoadOptions beside{};
    beside.clearWorldBeforeLoad = false;

    for (const bool binary : {true, false}) {
        for (const bool deferred : {false, true}) {
            cyorbe::World world;
            for (int i = 0; i < 5; ++i) {
                (void)world.createEntity(); // the ids of the document are taken
            }
            const auto told = watchLives(world);
            int links = 0;
            world.onAdd<Link>([&](cyorbe::World& w, cyorbe::EntityId e, const Link& of) {
                const auto target = findByPoints(w, 2);
                CHECK(target.isValid() && of.target.entity == target && w.parentOf(e) == target);
                ++links;
            });
            world.observers().setDeferred(deferred);
            CHECK(loadOne(document, binary, world, registry, beside).ok());
            CHECK(world.observers().isDeferred() == deferred);
            CHECK(told->empty() == deferred);
            world.flushObservers();
            CHECK(*told == "+1=1+2=2" && links == 1);

            told->clear();
            CHECK(!loadOne(document, binary, world, broken, beside).ok());
            CHECK(world.entityCount() == 7u && world.observers().isDeferred() == deferred);
            world.flushObservers();
            const auto count = [&](char sign) { return std::count(told->begin(), told->end(), sign); };
            CHECK(deferred || (count('+') == count('-') && count('+') != 0));
        }
    }
}

struct OtherLife {
    int points{0};
};

// B10: two components saved under one name would be read back as one of them.
void panicOnTwoCodecsOfOneName() {
    cyorbe::PersistenceRegistry registry;
    registry.registerComponent<Life>();
    registry.registerComponent<Life>({}, {}, true); // the same one again: its options change
    cyorbe::ComponentCodec codec = *registry.findById(cyorbe::componentIdOf<Life>());
    codec.componentId = cyorbe::componentIdOf<OtherLife>();
    registry.registerCodec(std::move(codec));
}

struct TestCase {
    const char* name;
    void (*run)();
};

constexpr TestCase kCases[] = {
    {"B4-destroyed", testRollbackRestoresDestroyedEntities},
    {"B4-attached", testRollbackKeepsEntitiesAttachedToNewerOnes},
    {"B4-state", testRollbackRestoresFlagsRelationsAndOverrides},
    {"B4-refused", testRollbackThatCannotRestoreSaysSo},
    {"B5-reload", testSectorRelationsThatLeaveTheSector},
    {"B5-later", testSectorRelationsToASectorLoadedLater},
    {"B5-unnamed", testSectorSaveRefusesWhatItCannotName},
    {"B5-serializer", testSerializerReportsRelationsThatLeaveTheDocument},
    {"B6-batch", testSectorReferencesStayInTheirSector},
    {"B6-outside", testReferencesToEntitiesOutsideOfTheDocument},
    {"B7-observers", testLoadedSectorsTellTheirObservers},
    {"B7-damaged", testLoadedSectorsTellTheirObserversBesideADamagedOne},
    {"B7-callbacks", testObserversOfASectorChangeTheWorld},
    {"B7-replication", testReplicasTellTheirObservers},
    {"B7-packet", testBrokenPacketTellsWhatItBrought},
    {"B7-patch", testPrefabPatchesTellTheirObservers},
    {"B7-document", testLoadedDocumentsTellTheirObservers},
    {"B8-overrides", testCustomizedInstancesSurviveASave},
    {"B13-load", testLoadedParentCycle},
    {"B13-rollback", testRollbackParentCycle},
    {"C1-failure", testFailedLoadLeavesNothing},
    {"C2-tag", testTagBecameData},
    {"C3-unknown", testUnknownTypesAreNamed},
    {"C4-nan", testNaNKeepsItsBits},
    {"A1-whole", testWholeWorldReplica},
    {"A1-prefabs", testWholeWorldReplicaOfPrefabs},
    {"A1-codec", testCodecIsForgotten},
    {"B15-tags", testReplicatedTags},
    {"B16-twice", testSectorIsNotLoadedTwice},
    {"B17-asset", testDeepPrefabAsset},
};

} // namespace

int main(int argc, char** argv) {
    if (argc == 4 && std::string_view(argv[1]) == "--expect-panic" && std::string_view(argv[2]) == "B10-codec") {
        return cyorbe_test::expectPanic(panicOnTwoCodecsOfOneName, argv[3]);
    }
    for (const TestCase& test : kCases) {
        bool selected = argc < 2;
        for (int i = 1; i < argc; ++i) {
            selected = selected || std::string_view(argv[i]) == test.name;
        }
        if (!selected) {
            continue;
        }
        const int before = gFailures;
        std::printf("  %-28s", test.name);
        std::fflush(stdout); // a case that crashes is named
        test.run();
        std::printf("%s\n", gFailures == before ? "ok" : "FAILED");
        std::fflush(stdout);
    }
    if (gFailures != 0) {
        std::fprintf(stderr, "CyOrbe.PersistenceSafetyRegression FAILED with %d error(s).\n", gFailures);
        return EXIT_FAILURE;
    }
    std::printf("CyOrbe.PersistenceSafetyRegression PASSED.\n");
    return EXIT_SUCCESS;
}
