#include "cyorbe/persistence/PrefabAsset.h"
#include "cyorbe/persistence/Replication.h"
#include "cyorbe/persistence/SectorStreamer.h"
#include "cyorbe/persistence/WorldSerializer.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace {

int gFailures = 0;

void checkImpl(bool cond, const char* expr, const char* file, int line) {
    if (!cond) {
        std::fprintf(stderr, "[CYKIVE FAIL] %s:%d: %s\n", file, line, expr);
        ++gFailures;
    }
}

#define CHECK(expr) checkImpl(static_cast<bool>(expr), #expr, __FILE__, __LINE__)

struct ShipStats {
    std::string name{"Frigate"};
    int32_t attack{100};
    int32_t armor{50};
    float speed{25.0f};
    std::vector<int32_t> weaponSlots{1, 2, 3};

    bool operator==(const ShipStats&) const = default;
};

struct TargetLink {
    cyorbe::EntityRef target{};
    std::string role{"escort"};
};

struct HostileTag {};

// Versioned component for v1 -> v2 migration test
struct HealthV1 {
    int32_t hp{100};
};

struct HealthV2 {
    float currentHp{100.0f};
    float maxHp{200.0f};
    float shield{50.0f};
};

} // namespace

namespace cyorbe {
template <>
struct ComponentTraits<ShipStats> {
    static constexpr std::string_view kCustomName = "cyorbe.test.ShipStats";
};
template <>
struct ComponentTraits<TargetLink> {
    static constexpr std::string_view kCustomName = "cyorbe.test.TargetLink";
};
template <>
struct ComponentTraits<HostileTag> {
    static constexpr std::string_view kCustomName = "cyorbe.test.HostileTag";
};
template <>
struct ComponentTraits<HealthV1> {
    static constexpr std::string_view kCustomName = "cyorbe.test.Health";
};
template <>
struct ComponentTraits<HealthV2> {
    static constexpr std::string_view kCustomName = "cyorbe.test.Health";
};
} // namespace cyorbe

namespace cykive {

template <>
struct TypeSchema<ShipStats> {
    static constexpr std::string_view kTypeName = "cyorbe.test.ShipStats";
    static constexpr SchemaVersion kVersion = 1;

    static void describe(auto& s) {
        s.template field<1>("name", &ShipStats::name).defaultValue(std::string("Frigate"));
        s.template field<2>("attack", &ShipStats::attack).defaultValue(int32_t{100});
        s.template field<3>("armor", &ShipStats::armor).defaultValue(int32_t{50});
        s.template field<4>("speed", &ShipStats::speed).defaultValue(25.0f);
        s.template field<5>("weaponSlots", &ShipStats::weaponSlots);
    }
};

template <>
struct TypeSchema<TargetLink> {
    static constexpr std::string_view kTypeName = "cyorbe.test.TargetLink";
    static constexpr SchemaVersion kVersion = 1;

    static void describe(auto& s) {
        s.template field<1>("target", &TargetLink::target);
        s.template field<2>("role", &TargetLink::role).defaultValue(std::string("escort"));
    }
};

template <>
struct TypeSchema<HealthV1> {
    static constexpr std::string_view kTypeName = "cyorbe.test.Health";
    static constexpr SchemaVersion kVersion = 1;

    static void describe(auto& s) {
        s.template field<1>("hp", &HealthV1::hp).defaultValue(int32_t{100});
    }
};

template <>
struct TypeSchema<HealthV2> {
    static constexpr std::string_view kTypeName = "cyorbe.test.Health";
    static constexpr SchemaVersion kVersion = 2;

    static void describe(auto& s) {
        s.template field<1>("currentHp", &HealthV2::currentHp).defaultValue(100.0f);
        s.template field<2>("maxHp", &HealthV2::maxHp).defaultValue(200.0f);
        s.template field<3>("shield", &HealthV2::shield).defaultValue(50.0f);
    }
};

} // namespace cykive

namespace {

void registerCommonTypes(cyorbe::PersistenceRegistry& reg) {
    reg.registerComponent<ShipStats>({}, {}, true, true);
    reg.registerComponent<TargetLink>(
        [](TargetLink& link, const cyorbe::World& w, cyorbe::EntityRemapContext& remap) {
            remap.encodeRef(w, link.target);
        },
        [](TargetLink& link, const cyorbe::EntityRemapContext& remap) {
            remap.decodeRef(link.target);
        },
        false, false);
    reg.registerTag<HostileTag>("cyorbe.test.HostileTag", false, true);
}

void testBinaryAndJsonRoundTripWithEntityRefRemap() {
    cyorbe::PersistenceRegistry reg;
    registerCommonTypes(reg);
    cyorbe::WorldSerializer serializer(reg);

    cyorbe::World srcWorld;
    auto flagship = srcWorld.createEntity();
    srcWorld.add<cyorbe::PersistentId>(flagship, 1001ULL);
    srcWorld.add<cyorbe::LocalTransform>(flagship, cyskalyr::DTransform::fromTranslation(cyskalyr::DVec3{1.0e7, -250.5, 42.0}));
    srcWorld.add<ShipStats>(flagship, ShipStats{"Dreadnought", 900, 400, 12.5f, {10, 20, 30, 40}});
    srcWorld.add<HostileTag>(flagship);

    auto turret = srcWorld.createEntity();
    srcWorld.add<cyorbe::PersistentId>(turret, 1002ULL);
    srcWorld.add<cyorbe::LocalTransform>(turret, cyskalyr::DTransform::fromTranslation(cyskalyr::DVec3{0.0, 5.0, 0.0}));
    srcWorld.addRelation<cyorbe::ChildOf>(turret, flagship);

    auto drone = srcWorld.createEntity();
    srcWorld.add<cyorbe::PersistentId>(drone, 1003ULL);
    srcWorld.add<cyorbe::LocalTransform>(drone, cyskalyr::DTransform::fromTranslation(cyskalyr::DVec3{1.0e7 + 50.0, 0.0, 0.0}));
    srcWorld.add<TargetLink>(drone, TargetLink{cyorbe::EntityRef{flagship, 0ULL}, "defender"});

    // Binary .cykive round-trip + determinism check
    auto bin1 = serializer.saveBinary(srcWorld);
    auto bin2 = serializer.saveBinary(srcWorld);
    CHECK(bin1.ok() && bin2.ok());
    CHECK(bin1.value() == bin2.value()); // Strictly deterministic binary output!

    cyorbe::World loadedBin;
    cyorbe::EntityRemapContext binRemap;
    CHECK(serializer.loadBinary(bin1.value(), loadedBin, {}, &binRemap).ok());
    CHECK(loadedBin.entityCount() == 3u);

    const auto loadedFlag = binRemap.findEntity(1001ULL);
    const auto loadedTurret = binRemap.findEntity(1002ULL);
    const auto loadedDrone = binRemap.findEntity(1003ULL);
    CHECK(loadedFlag.isValid() && loadedTurret.isValid() && loadedDrone.isValid());
    CHECK(loadedBin.has<HostileTag>(loadedFlag));
    CHECK(loadedBin.get<ShipStats>(loadedFlag)->name == "Dreadnought");
    CHECK(loadedBin.get<ShipStats>(loadedFlag)->weaponSlots.size() == 4u);
    CHECK(loadedBin.parentOf(loadedTurret) == loadedFlag);
    CHECK(loadedBin.get<TargetLink>(loadedDrone)->target.entity == loadedFlag);
    CHECK(loadedBin.get<TargetLink>(loadedDrone)->role == "defender");

    // JSON round-trip + determinism check
    auto json1 = serializer.saveJson(srcWorld);
    auto json2 = serializer.saveJson(srcWorld);
    CHECK(json1.ok() && json2.ok());
    CHECK(json1.value() == json2.value());

    cyorbe::World loadedJson;
    cyorbe::EntityRemapContext jsonRemap;
    CHECK(serializer.loadJson(json1.value(), loadedJson, {}, &jsonRemap).ok());
    CHECK(loadedJson.entityCount() == 3u);

    const auto jFlag = jsonRemap.findEntity(1001ULL);
    const auto jTurret = jsonRemap.findEntity(1002ULL);
    const auto jDrone = jsonRemap.findEntity(1003ULL);
    CHECK(loadedJson.parentOf(jTurret) == jFlag);
    CHECK(loadedJson.get<ShipStats>(jFlag)->attack == 900);
    CHECK(loadedJson.get<TargetLink>(jDrone)->target.entity == jFlag);
    CHECK(loadedBin.stateHash64() == loadedJson.stateHash64());
}

void testComponentSchemaMigrationV1ToV2() {
    // 1. Save world with HealthV1 in BOTH binary .cykive and JSON
    cyorbe::PersistenceRegistry regV1;
    regV1.registerComponent<HealthV1>();
    cyorbe::WorldSerializer serV1(regV1);

    cyorbe::World oldWorld;
    auto hero = oldWorld.createEntity();
    oldWorld.add<cyorbe::PersistentId>(hero, 77ULL);
    oldWorld.add<HealthV1>(hero, HealthV1{125});

    auto v1Binary = serV1.saveBinary(oldWorld);
    auto v1Json = serV1.saveJson(oldWorld);
    CHECK(v1Binary.ok() && v1Json.ok());

    // 2. Load BOTH v1 Binary and v1 JSON into a v2 World using CyKive::MigrationRegistry
    cyorbe::PersistenceRegistry regV2;
    regV2.registerComponent<HealthV2>();
    auto migStatus = regV2.migrations().addMigration<HealthV1, HealthV2>(
        [](const HealthV1& oldH, HealthV2& newH) {
            newH.currentHp = static_cast<float>(oldH.hp);
            newH.maxHp = static_cast<float>(oldH.hp) * 2.0f;
            newH.shield = 50.0f;
        });
    CHECK(migStatus.isOk());
    regV2.migrations().attachJsonDecoder<HealthV1>();
    CHECK(regV2.migrations().validate().isOk());

    cyorbe::WorldSerializer serV2(regV2);

    // Binary v1 -> v2 migration
    cyorbe::World newWorldBin;
    cyorbe::EntityRemapContext binRemap;
    CHECK(serV2.loadBinary(v1Binary.value(), newWorldBin, {}, &binRemap).ok());
    const auto hBin = binRemap.findEntity(77ULL);
    CHECK(hBin.isValid());
    const auto* hv2Bin = newWorldBin.get<HealthV2>(hBin);
    CHECK(hv2Bin != nullptr);
    if (hv2Bin != nullptr) {
        CHECK(hv2Bin->currentHp == 125.0f);
        CHECK(hv2Bin->maxHp == 250.0f);
        CHECK(hv2Bin->shield == 50.0f);
    }

    // JSON v1 -> v2 migration
    cyorbe::World newWorldJson;
    cyorbe::EntityRemapContext jsonRemap;
    CHECK(serV2.loadJson(v1Json.value(), newWorldJson, {}, &jsonRemap).ok());
    const auto hJson = jsonRemap.findEntity(77ULL);
    CHECK(hJson.isValid());
    const auto* hv2Json = newWorldJson.get<HealthV2>(hJson);
    CHECK(hv2Json != nullptr);
    if (hv2Json != nullptr) {
        CHECK(hv2Json->currentHp == 125.0f);
        CHECK(hv2Json->maxHp == 250.0f);
        CHECK(hv2Json->shield == 50.0f);
    }
}

void testPrefabAssetAndDeltaCodecOverrides() {
    cyorbe::PersistenceRegistry reg;
    registerCommonTypes(reg);

    cyorbe::World worldA;
    auto cruiserPrefab = worldA.createPrefab();
    worldA.add<ShipStats>(cruiserPrefab, ShipStats{"Cruiser_Mk1", 200, 100, 30.0f, {1, 2, 3}});

    // Save Prefab asset to binary .cykive
    auto prefabBytes = cyorbe::PrefabAsset::savePrefabBinary(worldA, cruiserPrefab, reg);
    CHECK(prefabBytes.ok());

    // Instantiate & override ONLY armor (100 -> 999), leaving name/attack/speed inherited
    auto instA = worldA.instantiatePrefab(cruiserPrefab);
    worldA.getMut<ShipStats>(instA)->armor = 999;

    auto overrideBytes = cyorbe::PrefabAsset::saveInstanceOverrides(worldA, instA, reg);
    CHECK(overrideBytes.ok());

    // Load Prefab into a fresh World, UPGRADE the Prefab template, then reapply saved overrides!
    cyorbe::World worldB;
    auto loadedPrefabRes = cyorbe::PrefabAsset::loadPrefabBinary(prefabBytes.value(), worldB, reg);
    CHECK(loadedPrefabRes.ok());
    const auto loadedPrefab = loadedPrefabRes.value();

    // Upgrade Prefab's attack and name
    worldB.set<ShipStats>(loadedPrefab, ShipStats{"Cruiser_Mk2", 550, 100, 45.0f, {1, 2, 3}});

    // Instantiate with DeltaCodec overrides -> armor stays 999, while name/attack/speed inherit Mk2!
    auto rebuiltRes = cyorbe::PrefabAsset::instantiateWithOverrides(
        worldB, loadedPrefab, overrideBytes.value(), reg);
    CHECK(rebuiltRes.ok());
    const auto* stats = worldB.get<ShipStats>(rebuiltRes.value());
    CHECK(stats != nullptr);
    if (stats != nullptr) {
        CHECK(stats->armor == 999);          // Preserved local override!
        CHECK(stats->name == "Cruiser_Mk2"); // Inherited from upgraded Prefab!
        CHECK(stats->attack == 550);         // Inherited from upgraded Prefab!
        CHECK(stats->speed == 45.0f);        // Inherited from upgraded Prefab!
    }
}

void testSectorStreamingAndCrossSectorRefs() {
    cyorbe::PersistenceRegistry reg;
    registerCommonTypes(reg);

    const auto tempDir = std::filesystem::temp_directory_path() / "cyorbe_sector_test_dir";
    std::error_code ec;
    std::filesystem::remove_all(tempDir, ec);

    cyorbe::DiskSectorStorage diskStorage(tempDir);
    cyorbe::SectorStreamer streamer(reg, diskStorage);

    cyorbe::World world;
    cyorbe::SectorManager sectors(1000.0);
    cyorbe::EntityRemapContext saveRemap;

    const cyskalyr::SectorCoord secA{0, 0, 0};
    const cyskalyr::SectorCoord secB{5, 0, -2};

    auto station = world.createEntity();
    world.add<cyorbe::PersistentId>(station, 50001ULL);
    world.add<cyorbe::WorldTransform>(station, cyskalyr::DTransform::fromTranslation(cyskalyr::DVec3{250.0, 0.0, 250.0}));
    world.add<ShipStats>(station, ShipStats{"OrbitalStation", 0, 5000, 0.0f, {}});
    CHECK(sectors.assignEntity(world, station, secA));

    auto scout = world.createEntity();
    world.add<cyorbe::PersistentId>(scout, 50002ULL);
    world.add<cyorbe::WorldTransform>(scout, cyskalyr::DTransform::fromTranslation(cyskalyr::DVec3{5200.0, 0.0, -1800.0}));
    world.add<ShipStats>(scout, ShipStats{"Scout", 40, 20, 80.0f, {1}});
    // Cross-sector reference: scout in secB references station in secA!
    world.add<TargetLink>(scout, TargetLink{cyorbe::EntityRef{station, 50001ULL}, "home_base"});
    CHECK(sectors.assignEntity(world, scout, secB));

    // Save both sectors to disk & unload them
    CHECK(streamer.unloadSector(world, sectors, secA, true, &saveRemap).ok());
    CHECK(streamer.unloadSector(world, sectors, secB, true, &saveRemap).ok());
    CHECK(world.entityCount() == 0u);
    CHECK(diskStorage.exists(secA) && diskStorage.exists(secB));

    // Stream both sectors asynchronously into isolated StagingWorlds and merge!
    streamer.requestLoadSector(secA);
    streamer.requestLoadSector(secB);
    streamer.waitAll();
    CHECK(streamer.isSectorReady(secA) && streamer.isSectorReady(secB));

    cyorbe::EntityRemapContext loadRemap;
    auto mergedRes = streamer.mergeReadySectors(world, sectors, &loadRemap);
    CHECK(mergedRes.ok() && mergedRes.value() == 2u);

    const auto liveStation = loadRemap.findEntity(50001ULL);
    const auto liveScout = loadRemap.findEntity(50002ULL);
    CHECK(liveStation.isValid() && liveScout.isValid());
    CHECK(world.get<ShipStats>(liveStation)->name == "OrbitalStation");
    CHECK(world.get<ShipStats>(liveScout)->name == "Scout");
    CHECK(world.get<TargetLink>(liveScout)->target.entity == liveStation);
    CHECK(sectors.entitiesInSector(world, secA).size() == 1u);
    CHECK(sectors.entitiesInSector(world, secB).size() == 1u);

    std::filesystem::remove_all(tempDir, ec);
}

void testNetworkDeltaSnapshotsAndRollback() {
    cyorbe::PersistenceRegistry reg;
    registerCommonTypes(reg);

    cyorbe::NetworkReplicator replicator(reg);
    cyorbe::ReplicationBaseline serverBaseline;
    cyorbe::ReplicationClientState clientState;

    cyorbe::World serverWorld;
    cyorbe::World clientWorld;

    constexpr uint32_t kEntityCount = 50u;
    std::vector<cyorbe::EntityId> serverEnts;
    for (uint32_t i = 0u; i < kEntityCount; ++i) {
        auto e = serverWorld.createEntity();
        serverWorld.add<cyorbe::ReplicatedTag>(e);
        serverWorld.add<cyorbe::NetworkId>(e, 1000ULL + i);
        serverWorld.add<cyorbe::LocalTransform>(e, cyskalyr::DTransform::fromTranslation(cyskalyr::DVec3{static_cast<double>(i) * 10.0, 0.0, 0.0}));
        serverWorld.add<ShipStats>(e, ShipStats{"Fighter_" + std::to_string(i), 50, 30, 40.0f, {1, 2}});
        serverEnts.push_back(e);
    }

    // 1. Initial full spawn snapshot
    auto fullPacket = replicator.buildDeltaSnapshot(serverWorld, serverBaseline, 1ULL);
    CHECK(fullPacket.ok());
    CHECK(replicator.applyDeltaSnapshot(clientWorld, fullPacket.value(), clientState).ok());
    CHECK(clientWorld.entityCount() == kEntityCount);

    // 2. Zero-change tick -> minimal header-only packet!
    auto emptyDelta = replicator.buildDeltaSnapshot(serverWorld, serverBaseline, 2ULL);
    CHECK(emptyDelta.ok());
    CHECK(emptyDelta.value().size() < 32u);
    CHECK(replicator.applyDeltaSnapshot(clientWorld, emptyDelta.value(), clientState).ok());

    // 3. Modify ONLY 2 entities -> tiny bit-packed delta packet!
    serverWorld.getMut<cyorbe::LocalTransform>(serverEnts[5])->translation.x = 777.5;
    serverWorld.getMut<ShipStats>(serverEnts[10])->armor = 88;

    auto smallDelta = replicator.buildDeltaSnapshot(serverWorld, serverBaseline, 3ULL);
    CHECK(smallDelta.ok());
    CHECK(smallDelta.value().size() < fullPacket.value().size() / 5u);
    CHECK(replicator.applyDeltaSnapshot(clientWorld, smallDelta.value(), clientState).ok());

    const auto clientE5 = clientState.netToLocal[1005ULL];
    const auto clientE10 = clientState.netToLocal[1010ULL];
    CHECK(clientWorld.get<cyorbe::LocalTransform>(clientE5)->translation.x == 777.5);
    CHECK(clientWorld.get<ShipStats>(clientE10)->armor == 88);
    CHECK(clientWorld.get<ShipStats>(clientE10)->name == "Fighter_10");

    // 4. Destroy 3 entities on server -> delta destroys them on client
    serverWorld.destroyEntity(serverEnts[0]);
    serverWorld.destroyEntity(serverEnts[1]);
    serverWorld.destroyEntity(serverEnts[2]);
    auto destroyDelta = replicator.buildDeltaSnapshot(serverWorld, serverBaseline, 4ULL);
    CHECK(destroyDelta.ok());
    CHECK(replicator.applyDeltaSnapshot(clientWorld, destroyDelta.value(), clientState).ok());
    CHECK(clientWorld.entityCount() == kEntityCount - 3u);

    // 5. Deterministic RollbackBuffer test
    cyorbe::World simWorld;
    cyorbe::RollbackBuffer rollback(reg, 64u);

    std::vector<cyorbe::EntityId> actors;
    for (uint32_t i = 0u; i < 20u; ++i) {
        auto e = simWorld.createEntity();
        simWorld.add<cyorbe::RollbackStateTag>(e);
        simWorld.add<cyorbe::LocalTransform>(e, cyskalyr::DTransform::fromTranslation(cyskalyr::DVec3{static_cast<double>(i), 0.0, 0.0}));
        simWorld.add<ShipStats>(e, ShipStats{"Unit", 100, 50, 10.0f, {1}});
        actors.push_back(e);
    }

    auto stepSimulation = [&](uint64_t tick) {
        simWorld.query<cyorbe::Write<cyorbe::LocalTransform>, cyorbe::Write<ShipStats>>().each(
            [&](cyorbe::LocalTransform& lt, ShipStats& st) {
                lt.translation.x += static_cast<double>(st.speed) * 0.1;
                if ((tick % 3ULL) == 0ULL) {
                    st.armor -= 1;
                }
            });
    };

    uint64_t hashAtTick12 = 0ULL;
    uint64_t hashAtTick20 = 0ULL;

    for (uint64_t tick = 10ULL; tick <= 20ULL; ++tick) {
        stepSimulation(tick);
        CHECK(rollback.captureTick(simWorld, tick).ok());
        if (tick == 12ULL) {
            hashAtTick12 = simWorld.stateHash64();
        }
        if (tick == 20ULL) {
            hashAtTick20 = simWorld.stateHash64();
        }
    }

    // Spawn a mispredicted entity after tick 12 and corrupt state
    auto mispredicted = simWorld.createEntity();
    simWorld.add<cyorbe::RollbackStateTag>(mispredicted);
    simWorld.getMut<cyorbe::LocalTransform>(actors[0])->translation.x = -99999.0;

    // Rollback to tick 12 -> bit-identical to original tick 12!
    CHECK(rollback.restoreTick(simWorld, 12ULL).ok());
    CHECK(!simWorld.isAlive(mispredicted));
    CHECK(simWorld.stateHash64() == hashAtTick12);

    // Re-simulate ticks 13..20 -> bit-identical to original tick 20!
    for (uint64_t tick = 13ULL; tick <= 20ULL; ++tick) {
        stepSimulation(tick);
    }
    CHECK(simWorld.stateHash64() == hashAtTick20);
}

// A small simulation: every entity with a LocalTransform moves, the hierarchy is propagated, the
// tick advances. A lone root is born after the last ChildOf change (fix 1).
void buildReloadScene(cyorbe::World& world) {
    auto parent = world.createEntity();
    world.add<cyorbe::PersistentId>(parent, 7001ULL);
    world.add<cyorbe::LocalTransform>(parent, cyskalyr::DTransform::fromTranslation(cyskalyr::DVec3{100.0, 0.0, 0.0}));
    world.add<cyorbe::WorldTransform>(parent);
    auto child = world.createEntity();
    world.add<cyorbe::PersistentId>(child, 7002ULL);
    world.add<cyorbe::LocalTransform>(child, cyskalyr::DTransform::fromTranslation(cyskalyr::DVec3{0.0, 3.0, 0.0}));
    world.add<cyorbe::WorldTransform>(child);
    world.addRelation<cyorbe::ChildOf>(child, parent);
    world.propagateTransforms();
    world.advanceTick();

    auto lone = world.createEntity();
    world.add<cyorbe::PersistentId>(lone, 7003ULL);
    world.add<cyorbe::LocalTransform>(lone, cyskalyr::DTransform::fromTranslation(cyskalyr::DVec3{-40.0, 12.0, 6.0}));
    world.add<cyorbe::WorldTransform>(lone);
    world.add<ShipStats>(lone, ShipStats{"Late root", 1, 2, 3.0f, {4}});
    world.advanceTick();
}

void stepReloadScene(cyorbe::World& world) {
    world.query<cyorbe::Write<cyorbe::LocalTransform>>().each([](cyorbe::LocalTransform& lt) {
        lt.translation.x += 1.5;
        lt.translation.z -= 0.25;
    });
    world.propagateTransforms();
    world.advanceTick();
}

// Save, load, save: the same bytes (the tick of the document is read back, fix 2). And a world
// saved, loaded and advanced by N steps gives the same state as the original advanced by N steps.
void testSaveLoadSaveAndReloadedSimulation() {
    cyorbe::PersistenceRegistry reg;
    registerCommonTypes(reg);
    cyorbe::WorldSerializer serializer(reg);

    cyorbe::World original;
    buildReloadScene(original);
    CHECK(original.currentTick() > 1u);

    const auto bin = serializer.saveBinary(original);
    const auto json = serializer.saveJson(original);
    CHECK(bin.ok() && json.ok());

    cyorbe::World fromBin;
    CHECK(serializer.loadBinary(bin.value(), fromBin).ok());
    CHECK(fromBin.currentTick() == original.currentTick());
    const auto binAgain = serializer.saveBinary(fromBin);
    CHECK(binAgain.ok() && binAgain.value() == bin.value());

    cyorbe::World fromJson;
    CHECK(serializer.loadJson(json.value(), fromJson).ok());
    CHECK(fromJson.currentTick() == original.currentTick());
    const auto jsonAgain = serializer.saveJson(fromJson);
    CHECK(jsonAgain.ok() && jsonAgain.value() == json.value());

    constexpr int kSteps = 5;
    for (int i = 0; i < kSteps; ++i) {
        stepReloadScene(original);
        stepReloadScene(fromBin);
        stepReloadScene(fromJson);
    }
    const auto finalOriginal = serializer.saveBinary(original);
    const auto finalBin = serializer.saveBinary(fromBin);
    const auto finalJson = serializer.saveBinary(fromJson);
    CHECK(finalOriginal.ok() && finalBin.ok() && finalJson.ok());
    CHECK(finalBin.value() == finalOriginal.value());
    CHECK(finalJson.value() == finalOriginal.value());
    CHECK(fromBin.stateHash64() == original.stateHash64());
    CHECK(fromJson.stateHash64() == original.stateHash64());

    // The late root's world transform is its local transform, in the three worlds.
    for (cyorbe::World* w : {&original, &fromBin, &fromJson}) {
        bool found = false;
        w->query<cyorbe::Read<cyorbe::PersistentId>, cyorbe::Read<cyorbe::LocalTransform>, cyorbe::Read<cyorbe::WorldTransform>>()
            .each([&](const cyorbe::PersistentId& id, const cyorbe::LocalTransform& lt, const cyorbe::WorldTransform& wt) {
                if (id.uuid == 7003ULL) {
                    found = true;
                    CHECK(wt.translation == lt.translation);
                    CHECK(wt.translation == (cyskalyr::DVec3{-40.0 + 1.5 * kSteps, 12.0, 6.0 - 0.25 * kSteps}));
                }
            });
        CHECK(found);
    }
}

// A sector load runs where the host says (setBackgroundRunner); SectorManager::rebuild finds the
// sectors of a world loaded from a save.
void testSectorLoadRunnerAndManagerRebuild() {
    cyorbe::PersistenceRegistry reg;
    registerCommonTypes(reg);

    const auto tempDir = std::filesystem::temp_directory_path() / "cyorbe_sector_runner_test_dir";
    std::error_code ec;
    std::filesystem::remove_all(tempDir, ec);

    cyorbe::DiskSectorStorage diskStorage(tempDir);
    cyorbe::SectorStreamer streamer(reg, diskStorage);
    cyorbe::World world;
    cyorbe::SectorManager sectors(1000.0);
    const cyskalyr::SectorCoord secA{1, 0, 0};
    const cyskalyr::SectorCoord secB{-2, 3, 0};

    auto ship = world.createEntity();
    world.add<cyorbe::PersistentId>(ship, 61001ULL);
    world.add<cyorbe::WorldTransform>(ship, cyskalyr::DTransform::fromTranslation(cyskalyr::DVec3{1500.0, 0.0, 0.0}));
    world.add<ShipStats>(ship, ShipStats{"Runner", 1, 1, 1.0f, {}});
    CHECK(sectors.assignEntity(world, ship, secA));
    CHECK(streamer.unloadSector(world, sectors, secA, true).ok());

    // The host's runner keeps the task; nothing runs until the host runs it.
    std::vector<std::function<void()>> queued;
    streamer.setBackgroundRunner([&](std::function<void()> task) { queued.push_back(std::move(task)); });
    streamer.requestLoadSector(secA);
    streamer.requestLoadSector(secA); // already in flight: not handed out twice
    CHECK(queued.size() == 1u);
    CHECK(streamer.isLoadPending(secA));
    CHECK(!streamer.isSectorReady(secA));
    for (auto& task : queued) {
        task();
    }
    queued.clear();
    CHECK(streamer.isSectorReady(secA));
    auto merged = streamer.mergeReadySectors(world, sectors);
    CHECK(merged.ok() && merged.value() == 1u);
    CHECK(world.query<cyorbe::Read<ShipStats>>().count() == 1u);
    CHECK(sectors.sectorCount() == 1u && sectors.entitiesInSector(world, secA).size() == 1u);

    // A second sector, and a world saved and loaded: the manager learns its sectors again.
    auto other = world.createEntity();
    world.add<cyorbe::PersistentId>(other, 61002ULL);
    world.add<cyorbe::WorldTransform>(other, cyskalyr::DTransform::fromTranslation(cyskalyr::DVec3{-1500.0, 3500.0, 0.0}));
    CHECK(sectors.assignEntity(world, other, secB));
    CHECK(sectors.sectorCount() == 2u);

    cyorbe::WorldSerializer serializer(reg);
    const auto bytes = serializer.saveBinary(world);
    CHECK(bytes.ok());
    cyorbe::World loaded;
    CHECK(serializer.loadBinary(bytes.value(), loaded).ok());
    cyorbe::SectorManager loadedSectors(1000.0);
    loadedSectors.rebuild(loaded);
    CHECK(loadedSectors.sectorCount() == 2u);
    CHECK(loadedSectors.entitiesInSector(loaded, secA).size() == 1u);
    CHECK(loadedSectors.entitiesInSector(loaded, secB).size() == 1u);
    // The sector entities carry no PersistentId and receive automatic ids. The ship saved first is
    // 61001 and the entity saved third is 61002: an automatic id may never take 61002, or the
    // ship's InSector would be read back as pointing at that entity.
    loaded.query<cyorbe::Read<ShipStats>>().each([&](cyorbe::EntityId e, const ShipStats&) {
        const cyorbe::EntityId sector = loaded.sectorOf(e);
        CHECK(sector.isValid() && loaded.has<cyorbe::SectorInfo>(sector));
    });

    std::filesystem::remove_all(tempDir, ec);
}

// A hierarchy leaves with its root, a damaged sector does not take the others with it,
// references are repaired without a caller's table, and a sector file is replaced in one step.
void testSectorHierarchiesBatchesAndReferences() {
    cyorbe::PersistenceRegistry reg;
    registerCommonTypes(reg);
    const cyskalyr::SectorCoord secA{0, 0, 0};
    const cyskalyr::SectorCoord secB{1, 0, 0};
    const cyskalyr::SectorCoord secC{2, 0, 0};
    const auto named = [](cyorbe::World& world, const char* name) {
        cyorbe::EntityId found = cyorbe::EntityId::null();
        world.query<cyorbe::Read<ShipStats>>().each([&](cyorbe::EntityId e, const ShipStats& stats) {
            if (stats.name == name) {
                found = e;
            }
        });
        return found;
    };

    // --- the child of a parent of A, filed under B, leaves and comes back with A ---
    {
        cyorbe::MemorySectorStorage storage;
        cyorbe::SectorStreamer streamer(reg, storage);
        cyorbe::World world;
        cyorbe::SectorManager sectors(1000.0);

        auto truck = world.createEntity();
        world.add<ShipStats>(truck, ShipStats{"Truck", 1, 1, 1.0f, {}});
        CHECK(sectors.assignEntity(world, truck, secA));
        auto trailer = world.createEntity();
        world.add<ShipStats>(trailer, ShipStats{"Trailer", 2, 2, 2.0f, {}});
        // It points at the truck (same hierarchy) and at the rock (another sector).
        auto rock = world.createEntity();
        world.add<cyorbe::PersistentId>(rock, 900ULL);
        world.add<ShipStats>(rock, ShipStats{"Rock", 3, 3, 3.0f, {}});
        CHECK(sectors.assignEntity(world, rock, secB));
        world.add<TargetLink>(trailer, TargetLink{cyorbe::EntityRef{truck, 0ULL}, "pulled_by"});
        CHECK(world.addRelation<cyorbe::ChildOf>(trailer, truck));
        CHECK(sectors.assignEntity(world, trailer, secB));
        auto wheel = world.createEntity(); // filed under A, but its root (the rock) is of B
        world.add<ShipStats>(wheel, ShipStats{"Wheel", 4, 4, 4.0f, {}});
        world.add<TargetLink>(wheel, TargetLink{cyorbe::EntityRef{rock, 0ULL}, "leans_on"});
        CHECK(world.addRelation<cyorbe::ChildOf>(wheel, rock));
        CHECK(sectors.assignEntity(world, wheel, secA));

        CHECK(sectors.hierarchiesOfSector(world, secA).size() == 2u); // truck + trailer
        CHECK(sectors.hierarchiesOfSector(world, secB).size() == 2u); // rock + wheel

        const auto unloaded = streamer.unloadSector(world, sectors, secA, true);
        CHECK(unloaded.ok() && unloaded.value() == 2u);
        CHECK(!world.isAlive(truck) && !world.isAlive(trailer));
        CHECK(world.isAlive(rock) && world.isAlive(wheel)); // B stays whole
        CHECK(world.parentOf(wheel) == rock);
        CHECK(!world.sectorOf(wheel).isValid()); // its sector went; the next sync files it again

        streamer.requestLoadSector(secA);
        streamer.waitAll(); // the loads run on threads of CyOrbe (no runner)
        const auto merged = streamer.mergeReadySectors(world, sectors); // no table
        CHECK(merged.ok() && merged.value() == 2u);
        const auto liveTruck = named(world, "Truck");
        const auto liveTrailer = named(world, "Trailer");
        CHECK(liveTruck.isValid() && liveTrailer.isValid());
        CHECK(world.parentOf(liveTrailer) == liveTruck);
        // The reference inside the batch is repaired, whatever slots the entities got.
        CHECK(world.get<TargetLink>(liveTrailer)->target.entity == liveTruck);

        // B leaves and comes back: the wheel pointed at the rock, saved with it.
        CHECK(streamer.unloadSector(world, sectors, secB, true).ok());
        CHECK(!world.isAlive(rock) && !world.isAlive(wheel));
        // Slots are taken in between: the indices of the staging world name other entities here.
        for (int i = 0; i < 5; ++i) {
            world.add<ShipStats>(world.createEntity(), ShipStats{"Filler", 0, 0, 0.0f, {}});
        }
        streamer.requestLoadSector(secB);
        streamer.waitAll(); // the loads run on threads of CyOrbe (no runner)
        CHECK(streamer.mergeReadySectors(world, sectors).ok());
        const auto liveRock = named(world, "Rock");
        const auto liveWheel = named(world, "Wheel");
        CHECK(liveRock.isValid() && liveWheel.isValid());
        CHECK(world.get<TargetLink>(liveWheel)->target.entity == liveRock);
        CHECK(world.get<ShipStats>(world.get<TargetLink>(liveWheel)->target.entity)->name == "Rock");
    }

    // --- a reference that leaves the batch is left null, never on another entity ---
    {
        cyorbe::MemorySectorStorage storage;
        cyorbe::SectorStreamer streamer(reg, storage);
        cyorbe::World world;
        cyorbe::SectorManager sectors(1000.0);
        auto base = world.createEntity();
        world.add<cyorbe::PersistentId>(base, 700ULL);
        world.add<ShipStats>(base, ShipStats{"Base", 1, 1, 1.0f, {}});
        CHECK(sectors.assignEntity(world, base, secA));
        auto probe = world.createEntity();
        world.add<ShipStats>(probe, ShipStats{"Probe", 2, 2, 2.0f, {}});
        world.add<TargetLink>(probe, TargetLink{cyorbe::EntityRef{base, 700ULL}, "home"});
        CHECK(sectors.assignEntity(world, probe, secB));
        CHECK(streamer.unloadSector(world, sectors, secB, true).ok());
        for (int i = 0; i < 3; ++i) {
            world.add<ShipStats>(world.createEntity(), ShipStats{"Filler", 0, 0, 0.0f, {}});
        }
        streamer.requestLoadSector(secB);
        streamer.waitAll(); // the loads run on threads of CyOrbe (no runner)
        CHECK(streamer.mergeReadySectors(world, sectors).ok());
        const auto liveProbe = named(world, "Probe");
        CHECK(liveProbe.isValid());
        const TargetLink* link = world.get<TargetLink>(liveProbe);
        CHECK(link != nullptr && !link->target.entity.isValid() && link->target.persistentId == 700ULL);

        // With the caller's table, where the live entities are bound, it resolves.
        CHECK(streamer.unloadSector(world, sectors, secB, true).ok());
        cyorbe::EntityRemapContext table;
        table.bind(base, 700ULL);
        streamer.requestLoadSector(secB);
        streamer.waitAll(); // the loads run on threads of CyOrbe (no runner)
        CHECK(streamer.mergeReadySectors(world, sectors, &table).ok());
        const auto again = named(world, "Probe");
        CHECK(again.isValid() && world.get<TargetLink>(again)->target.entity == base);
    }

    // --- one damaged sector: the two others still reach the world ---
    {
        cyorbe::MemorySectorStorage storage;
        cyorbe::SectorStreamer streamer(reg, storage);
        cyorbe::World world;
        cyorbe::SectorManager sectors(1000.0);
        const cyskalyr::SectorCoord coords[3] = {secA, secB, secC};
        const char* const names[3] = {"InA", "InB", "InC"};
        for (int i = 0; i < 3; ++i) {
            auto e = world.createEntity();
            world.add<ShipStats>(e, ShipStats{names[i], i, i, 1.0f, {}});
            CHECK(sectors.assignEntity(world, e, coords[i]));
        }
        for (const auto& coord : coords) {
            CHECK(streamer.unloadSector(world, sectors, coord, true).ok());
        }
        CHECK(world.entityCount() == 0u);
        const std::vector<uint8_t> garbage(64, uint8_t{0xA5});
        CHECK(storage.writeSector(secB, garbage).ok());
        for (const auto& coord : coords) {
            streamer.requestLoadSector(coord);
        }
        streamer.waitAll(); // the loads run on threads of CyOrbe (no runner)
        CHECK(streamer.hasReadySector());
        const auto merged = streamer.mergeReadySectors(world, sectors);
        CHECK(!merged.ok()); // B is reported
        CHECK(named(world, "InA").isValid());
        CHECK(named(world, "InC").isValid()); // and C was not dropped with it
        CHECK(!named(world, "InB").isValid());
        CHECK(!streamer.hasReadySector());
    }

    // --- a sector file is replaced in one step, and nothing is left beside it ---
    {
        const std::filesystem::path dir = std::filesystem::temp_directory_path() / "cyorbe_sector_atomic";
        std::error_code ec;
        std::filesystem::remove_all(dir, ec);
        cyorbe::DiskSectorStorage disk(dir);
        const std::vector<uint8_t> first(4096, uint8_t{1});
        const std::vector<uint8_t> second(128, uint8_t{2});
        CHECK(disk.writeSector(secA, first).ok());
        CHECK(disk.writeSector(secA, second).ok());
        const auto back = disk.readSector(secA);
        CHECK(back.ok() && back.value() == second);
        std::size_t files = 0;
        for (const auto& entry : std::filesystem::directory_iterator(dir, ec)) {
            (void)entry;
            ++files;
        }
        CHECK(files == 1u);
        std::filesystem::remove_all(dir, ec);
    }
}

// WorldSaveOptions::entities: the caller's list gives the bytes the same filter gives, in binary and
// JSON, whatever its order, its duplicates and its dead entities; the filter still applies to it.
void testSaveOptionsEntityList() {
    cyorbe::PersistenceRegistry reg;
    registerCommonTypes(reg);
    cyorbe::World world;
    std::vector<cyorbe::EntityId> all;
    for (int i = 0; i < 12; ++i) {
        auto e = world.createEntity();
        world.add<ShipStats>(e, ShipStats{"Ship" + std::to_string(i), i, i, 1.0f, {}});
        all.push_back(e);
    }
    const auto gone = all[4];
    CHECK(world.destroyEntity(gone));
    // Every third ship, listed backwards, twice for one of them, and with the dead one.
    std::vector<cyorbe::EntityId> list{all[9], all[6], all[3], all[0], all[6], gone};
    const auto inList = [&](cyorbe::EntityId e) {
        return e == all[0] || e == all[3] || e == all[6] || e == all[9];
    };

    cyorbe::WorldSerializer serializer(reg);
    cyorbe::WorldSaveOptions byFilter{};
    byFilter.entityFilter = inList;
    cyorbe::WorldSaveOptions byList{};
    byList.entities = list;
    const auto binFilter = serializer.saveBinary(world, byFilter);
    const auto binList = serializer.saveBinary(world, byList);
    CHECK(binFilter.ok() && binList.ok());
    CHECK(binFilter.ok() && binList.ok() && binFilter.value() == binList.value());
    const auto jsonFilter = serializer.saveJson(world, byFilter);
    const auto jsonList = serializer.saveJson(world, byList);
    CHECK(jsonFilter.ok() && jsonList.ok() && jsonFilter.value() == jsonList.value());

    // The filter applies to the list too.
    cyorbe::WorldSaveOptions both{};
    both.entities = list;
    both.entityFilter = [&](cyorbe::EntityId e) { return e == all[3]; };
    cyorbe::WorldSaveOptions one{};
    one.entityFilter = [&](cyorbe::EntityId e) { return e == all[3]; };
    const auto binBoth = serializer.saveBinary(world, both);
    const auto binOne = serializer.saveBinary(world, one);
    CHECK(binBoth.ok() && binOne.ok() && binBoth.value() == binOne.value());

    // Loaded back: four entities, and boundEntities() gives them sorted by index.
    cyorbe::World loaded;
    cyorbe::EntityRemapContext remap;
    CHECK(serializer.loadBinary(binList.value(), loaded, {}, &remap).ok());
    CHECK(loaded.entityCount() == 4u);
    const auto bound = remap.boundEntities();
    CHECK(bound.size() == 4u);
    bool sorted = true;
    for (size_t i = 1u; i < bound.size(); ++i) {
        sorted = sorted && bound[i - 1u].index() < bound[i].index();
    }
    CHECK(sorted);
}

// The root of a prefab asset is found by what it is, not by the id 1, and an instance
// does not carry the persistent id of its prefab.
void testPrefabRootAndInstanceIds() {
    cyorbe::PersistenceRegistry reg;
    registerCommonTypes(reg);

    cyorbe::World worldA;
    auto prefab = worldA.createPrefab();
    worldA.add<cyorbe::PersistentId>(prefab, 42ULL);
    worldA.add<ShipStats>(prefab, ShipStats{"Hull", 10, 10, 1.0f, {}});
    auto turret = worldA.createPrefab();
    worldA.add<cyorbe::PersistentId>(turret, 1ULL); // the id the loader used to take for the root
    worldA.add<ShipStats>(turret, ShipStats{"Turret", 5, 5, 0.0f, {}});
    CHECK(worldA.addRelation<cyorbe::ChildOf>(turret, prefab));

    const auto bytes = cyorbe::PrefabAsset::savePrefabBinary(worldA, prefab, reg);
    CHECK(bytes.ok());
    cyorbe::World worldB;
    const auto loaded = cyorbe::PrefabAsset::loadPrefabBinary(bytes.value(), worldB, reg);
    CHECK(loaded.ok());
    if (loaded.ok()) {
        CHECK(worldB.get<ShipStats>(loaded.value())->name == "Hull");
        CHECK(worldB.childrenOf(loaded.value()).size() == 1u);
    }

    // Two instances: neither carries 42, and they are two entities under two ids in a save.
    const auto one = worldA.instantiatePrefab(prefab);
    const auto two = worldA.instantiatePrefab(prefab);
    CHECK(one.isValid() && two.isValid());
    const auto* idOne = worldA.get<cyorbe::PersistentId>(one);
    const auto* idTwo = worldA.get<cyorbe::PersistentId>(two);
    CHECK(idOne != nullptr && idOne->uuid != 42ULL);
    CHECK(idTwo != nullptr && idTwo->uuid != 42ULL);
    CHECK(worldA.get<cyorbe::PersistentId>(prefab)->uuid == 42ULL);
    cyorbe::EntityRemapContext remap;
    cyorbe::WorldSerializer serializer(reg);
    CHECK(serializer.saveBinary(worldA, {}, &remap).ok());
    CHECK(remap.findPersistentId(one) != 0ULL);
    CHECK(remap.findPersistentId(one) != remap.findPersistentId(two));
    CHECK(remap.findPersistentId(one) != 42ULL && remap.findPersistentId(two) != 42ULL);
    CHECK(remap.findEntity(42ULL) == prefab);
}

} // namespace

int main() {
    testBinaryAndJsonRoundTripWithEntityRefRemap();
    testComponentSchemaMigrationV1ToV2();
    testPrefabAssetAndDeltaCodecOverrides();
    testSectorStreamingAndCrossSectorRefs();
    testNetworkDeltaSnapshotsAndRollback();
    testSaveLoadSaveAndReloadedSimulation();
    testSectorLoadRunnerAndManagerRebuild();
    testSectorHierarchiesBatchesAndReferences();
    testPrefabRootAndInstanceIds();
    testSaveOptionsEntityList();

    if (gFailures != 0) {
        std::fprintf(stderr, "CyOrbe.CyKivePersistenceRegression FAILED with %d error(s).\n", gFailures);
        return EXIT_FAILURE;
    }
    std::printf("CyOrbe.CyKivePersistenceRegression PASSED.\n");
    return EXIT_SUCCESS;
}
