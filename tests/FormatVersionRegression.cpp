// CyOrbe.FormatVersionRegression: CyOrbe 0.2 writes version 2 of its world documents, prefab
// override patches and replication packets, reads them back, and refuses every other version with
// StatusCode::Unsupported and a message that names the version (no compatibility reader).
#include "cyorbe/persistence/PrefabAsset.h"
#include "cyorbe/persistence/Replication.h"
#include "cyorbe/persistence/WorldSerializer.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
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

bool contains(const std::string& text, const char* part) { return text.find(part) != std::string::npos; }

void expectRefused(const cyorbe::Status& st, const char* versionText, const char* what) {
    std::printf("  %-44s -> %s\n", what, st.ok() ? "accepted" : st.message.c_str());
    CHECK(!st.ok());
    CHECK(st.code == cyorbe::StatusCode::Unsupported);
    CHECK(contains(st.message, versionText));
}

// Version-1 documents, written with the field identifiers and type names of CyOrbe 0.1.
struct WorldDocumentV1 {
    uint32_t formatVersion{1};
    uint64_t worldTick{1};
};
struct WorldDocumentWithoutVersion {
    uint64_t worldTick{1};
};
struct PrefabPatchV1 {
    uint32_t formatVersion{1};
};

} // namespace

namespace cykive {

template <>
struct TypeSchema<WorldDocumentV1> {
    static constexpr std::string_view kTypeName = "cyorbe.WorldBinaryDocument";
    static constexpr SchemaVersion kVersion = 1;
    static void describe(auto& s) {
        s.template field<1>("formatVersion", &WorldDocumentV1::formatVersion);
        s.template field<2>("worldTick", &WorldDocumentV1::worldTick);
    }
};

template <>
struct TypeSchema<WorldDocumentWithoutVersion> {
    static constexpr std::string_view kTypeName = "cyorbe.WorldBinaryDocument";
    static constexpr SchemaVersion kVersion = 1;
    static void describe(auto& s) { s.template field<2>("worldTick", &WorldDocumentWithoutVersion::worldTick); }
};

template <>
struct TypeSchema<PrefabPatchV1> {
    static constexpr std::string_view kTypeName = "cyorbe.PrefabOverridePatchDoc";
    static constexpr SchemaVersion kVersion = 1;
    static void describe(auto& s) { s.template field<1>("formatVersion", &PrefabPatchV1::formatVersion); }
};

} // namespace cykive

namespace {

void populate(cyorbe::World& world) {
    const auto root = world.createEntity();
    world.add<cyorbe::PersistentId>(root, 42ULL);
    world.add<cyorbe::LocalTransform>(root, cyskalyr::DVec3{1.0e7, -250.5, 42.0},
                                      cyskalyr::DQuat{0.0, 0.0, 0.7071067811865476, 0.7071067811865476});
    world.add<cyorbe::WorldTransform>(root);
    world.add<cyorbe::ReplicatedTag>(root);
}

void testWorldDocument() {
    cyorbe::PersistenceRegistry reg;
    cyorbe::WorldSerializer serializer(reg);
    cyorbe::World world;
    populate(world);

    // Version 2 round trip, binary and JSON.
    auto bin = serializer.saveBinary(world);
    auto json = serializer.saveJson(world);
    CHECK(bin.ok() && json.ok());
    cyorbe::World fromBin, fromJson;
    CHECK(serializer.loadBinary(bin.value(), fromBin).ok());
    CHECK(serializer.loadJson(json.value(), fromJson).ok());
    CHECK(fromBin.stateHash64() == fromJson.stateHash64());
    CHECK(contains(json.value(), "\"formatVersion\": 2"));
    CHECK(contains(json.value(), "\"translation\""));
    CHECK(!contains(json.value(), "\"position\""));

    // Binary documents of version 1, and without a version field.
    cyorbe::World target;
    auto v1 = cykive::BinaryWriter::writeDocument(WorldDocumentV1{});
    auto none = cykive::BinaryWriter::writeDocument(WorldDocumentWithoutVersion{});
    CHECK(v1.isOk() && none.isOk());
    expectRefused(serializer.loadBinary(v1.value(), target), "version 1", "binary world document, version 1");
    expectRefused(serializer.loadBinary(none.value(), target), "version 1", "binary world document, no version");

    // JSON documents of version 1, 3, and without a version field.
    std::string text = json.value();
    const std::string v2Field = "\"formatVersion\": 2";
    const size_t at = text.find(v2Field);
    CHECK(at != std::string::npos);
    std::string jsonV1 = text, jsonV3 = text, jsonNone = text;
    jsonV1.replace(at, v2Field.size(), "\"formatVersion\": 1");
    jsonV3.replace(at, v2Field.size(), "\"formatVersion\": 3");
    jsonNone.replace(at, v2Field.size(), "\"formatVersionRemoved\": 2");
    expectRefused(serializer.loadJson(jsonV1, target), "version 1", "JSON world document, version 1");
    expectRefused(serializer.loadJson(jsonV3, target), "version 3", "JSON world document, version 3");
    expectRefused(serializer.loadJson(jsonNone, target), "version 1", "JSON world document, no version");
    CHECK(target.entityCount() == 0u); // nothing was loaded
}

void testPrefabOverridePatch() {
    cyorbe::PersistenceRegistry reg;
    cyorbe::World world;
    const auto prefab = world.createPrefab();
    world.add<cyorbe::LocalTransform>(prefab);
    const auto instance = world.instantiatePrefab(prefab);
    world.getMut<cyorbe::LocalTransform>(instance)->translation.x = 125.0;

    auto patch = cyorbe::PrefabAsset::saveInstanceOverrides(world, instance, reg);
    CHECK(patch.ok());
    const auto other = world.instantiatePrefab(prefab);
    CHECK(cyorbe::PrefabAsset::applyInstanceOverrides(world, other, patch.value(), reg).ok());
    CHECK(world.get<cyorbe::LocalTransform>(other)->translation.x == 125.0);

    auto v1 = cykive::BinaryWriter::writeDocument(PrefabPatchV1{});
    CHECK(v1.isOk());
    expectRefused(cyorbe::PrefabAsset::applyInstanceOverrides(world, other, v1.value(), reg), "version 1",
                  "prefab override patch, version 1");
}

void testReplicationPacket() {
    cyorbe::PersistenceRegistry reg;
    cyorbe::NetworkReplicator replicator(reg);
    cyorbe::World server;
    populate(server);
    cyorbe::ReplicationBaseline baseline;
    auto packet = replicator.buildDeltaSnapshot(server, baseline, 7ULL);
    CHECK(packet.ok());

    cyorbe::World client;
    cyorbe::ReplicationClientState clientState;
    CHECK(replicator.applyDeltaSnapshot(client, packet.value(), clientState).ok());
    CHECK(client.entityCount() == 1u);

    // CyOrbe 0.1 packet: no header, the 64-bit tick comes first.
    cykive::BitWriter old;
    CHECK(old.writeBits(7ULL, 64u).isOk());
    CHECK(old.writeVarUIntAligned(0ULL).isOk());
    CHECK(old.writeVarUIntAligned(0ULL).isOk());
    const std::vector<uint8_t> oldBytes = old.takeBuffer();
    cyorbe::World client2;
    cyorbe::ReplicationClientState state2;
    expectRefused(replicator.applyDeltaSnapshot(client2, oldBytes, state2), "header is missing",
                  "replication packet of CyOrbe 0.1 (no header)");

    // Right tag, other version.
    cykive::BitWriter v3;
    CHECK(v3.writeBits(cyorbe::kReplicationPacketMagic, 32u).isOk());
    CHECK(v3.writeBits(3u, 16u).isOk());
    CHECK(v3.writeBits(7ULL, 64u).isOk());
    const std::vector<uint8_t> v3Bytes = v3.takeBuffer();
    expectRefused(replicator.applyDeltaSnapshot(client2, v3Bytes, state2), "version 3", "replication packet, version 3");
    CHECK(client2.entityCount() == 0u);
}

} // namespace

int main() {
    testWorldDocument();
    testPrefabOverridePatch();
    testReplicationPacket();

    if (gFailures != 0) {
        std::fprintf(stderr, "CyOrbe.FormatVersionRegression FAILED with %d error(s).\n", gFailures);
        return EXIT_FAILURE;
    }
    std::printf("CyOrbe.FormatVersionRegression PASSED.\n");
    return EXIT_SUCCESS;
}
