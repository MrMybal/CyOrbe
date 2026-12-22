// CyOrbe.FormatBytesRegression: the bytes of every CyOrbe format (world document in binary and
// JSON, prefab asset, prefab override patch, replication packets) for one fixed scene, compared
// with the references in tests/data/:
//
//   format-v2/   recorded on 2026-11-30 with CyKive 0.3.0 and its CySkalyr adapter: the world
//                document, its JSON and the prefab asset still have these bytes. The three
//                delta-coded files there are what CyOrbe 0.2 to 0.4 wrote: they are read back.
//   format-0.5/  recorded on 2026-12-22 with CyKive 0.6.0: the three delta-coded files.
//
// Provenance in the README of each directory. Never re-record them silently:
//   CyOrbeFormatBytesTests --record <directory>   writes the files (only on an explicit decision).
#include "cyorbe/persistence/PrefabAsset.h"
#include "cyorbe/persistence/Replication.h"
#include "cyorbe/persistence/WorldSerializer.h"

#include <cykive/core/Version.h>
#include <cyskalyr/core/Version.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <type_traits>
#include <vector>

#ifndef CYORBE_FORMAT_DATA_DIR
#error "CYORBE_FORMAT_DATA_DIR must name the directory of the reference bytes"
#endif

// CyOrbe is validated against CyKive 0.6.0 (find_package(CyKive 0.6.0)). Its deltas have a new header,
// and those of a prefab override hold absolute values: other bytes than CyKive 0.3 to 0.5.
static_assert(cykive::kVersionMajor == 0 && cykive::kVersionMinor >= 6,
              "CyOrbe requires CyKive 0.6.0 or later (tests/data/format-0.5/README.md)");

namespace {

struct Output {
    const char* directory; // of the reference, in tests/data
    const char* file;
    std::vector<uint8_t> bytes;
};

std::vector<uint8_t> toBytes(const std::string& text) { return {text.begin(), text.end()}; }

template <typename T>
std::vector<uint8_t> valueOf(cyorbe::Expected<T> result, const char* what, int& failures) {
    if (!result.ok()) {
        std::fprintf(stderr, "[FAIL] %s: %s\n", what, result.status().message.c_str());
        ++failures;
        return {};
    }
    if constexpr (std::is_same_v<T, std::string>) {
        return toBytes(result.value());
    } else {
        return std::move(result.value());
    }
}

// A fixed scene: exact inputs, CySkalyr's deterministic maths, deterministic writers.
std::vector<Output> produce(int& failures) {
    cyorbe::PersistenceRegistry reg;
    cyorbe::WorldSerializer serializer(reg);
    cyorbe::World world;
    const cyskalyr::DQuat rotations[] = {
        {0.0, 0.0, 0.0, 1.0}, {0.0, 0.0, 0.6, 0.8}, {0.48, 0.6, 0.0, 0.64}, {0.0, 0.8, 0.0, 0.6}};
    std::vector<cyorbe::EntityId> entities;
    for (int i = 0; i < 8; ++i) {
        const auto e = world.createEntity();
        world.add<cyorbe::PersistentId>(e, 100ULL + static_cast<uint64_t>(i));
        world.add<cyorbe::LocalTransform>(
            e, cyskalyr::DVec3{1000.5 * i, -250.25 * i, 42.0 + i}, rotations[i % 4],
            cyskalyr::DVec3{1.0, i % 2 == 0 ? 1.0 : 2.0, i % 3 == 0 ? 1.0 : 0.5});
        world.add<cyorbe::WorldTransform>(e);
        world.add<cyorbe::ReplicatedTag>(e);
        if (i % 4 != 0) {
            world.addRelation<cyorbe::ChildOf>(e, entities.back());
        }
        entities.push_back(e);
    }
    world.propagateTransforms();
    cyorbe::SectorManager sectors; // default size, 65,536 cm
    world.getMut<cyorbe::LocalTransform>(entities[4])->translation = cyskalyr::DVec3{70000.0, -131072.5, 3.0};
    world.propagateTransforms();
    (void)sectors.syncEntitySectors(world);

    std::vector<Output> out;
    out.push_back({"format-v2", "world.cykive", valueOf(serializer.saveBinary(world), "saveBinary", failures)});
    out.push_back({"format-v2", "world.json", valueOf(serializer.saveJson(world), "saveJson", failures)});

    const auto prefab = world.createPrefab();
    world.add<cyorbe::LocalTransform>(prefab, cyskalyr::DVec3{5.0, 0.0, 0.0}, rotations[1]);
    world.add<cyorbe::WorldTransform>(prefab);
    out.push_back({"format-v2", "prefab.cykive", valueOf(cyorbe::PrefabAsset::savePrefabBinary(world, prefab, reg), "savePrefabBinary", failures)});
    const auto instance = world.instantiatePrefab(prefab);
    world.getMut<cyorbe::LocalTransform>(instance)->translation.x = 125.0;
    world.getMut<cyorbe::LocalTransform>(instance)->rotation = rotations[2];
    out.push_back({"format-0.5", "overrides.bin", valueOf(cyorbe::PrefabAsset::saveInstanceOverrides(world, instance, reg), "saveInstanceOverrides", failures)});

    cyorbe::NetworkReplicator replicator(reg);
    cyorbe::ReplicationBaseline baseline;
    out.push_back({"format-0.5", "replication-full.bin", valueOf(replicator.buildDeltaSnapshot(world, baseline, 1ULL), "full packet", failures)});
    world.getMut<cyorbe::LocalTransform>(entities[3])->translation.x += 1.5;
    world.getMut<cyorbe::LocalTransform>(entities[5])->rotation = rotations[3];
    world.propagateTransforms();
    out.push_back({"format-0.5", "replication-delta.bin", valueOf(replicator.buildDeltaSnapshot(world, baseline, 2ULL), "delta packet", failures)});
    return out;
}

std::vector<uint8_t> readFile(const std::string& path, bool& found) {
    std::ifstream f(path, std::ios::binary);
    found = static_cast<bool>(f);
    return {std::istreambuf_iterator<char>(f), {}};
}

// The delta-coded files that CyOrbe 0.2 to 0.4 wrote (CyKive 0.3 to 0.5) are still read: the values
// of the scene above come back.
void readOldFiles(int& failures) {
    const auto check = [&](bool ok, const char* what) {
        if (!ok) {
            std::fprintf(stderr, "[FAIL] files of CyOrbe 0.4: %s\n", what);
            ++failures;
        }
    };
    const std::string dir = std::string(CYORBE_FORMAT_DATA_DIR) + "/format-v2/";
    cyorbe::PersistenceRegistry reg;
    bool found = false;

    cyorbe::World world;
    const auto prefab = world.createPrefab();
    world.add<cyorbe::LocalTransform>(prefab, cyskalyr::DVec3{5.0, 0.0, 0.0}, cyskalyr::DQuat{0.0, 0.0, 0.6, 0.8});
    world.add<cyorbe::WorldTransform>(prefab);
    const auto patch = readFile(dir + "overrides.bin", found);
    check(found, "overrides.bin is missing");
    const auto instance = cyorbe::PrefabAsset::instantiateWithOverrides(world, prefab, patch, reg);
    check(instance.ok(), "overrides.bin is refused");
    if (instance.ok()) {
        const auto* transform = world.get<cyorbe::LocalTransform>(instance.value());
        check(transform != nullptr && transform->translation == cyskalyr::DVec3{125.0, 0.0, 0.0} &&
                  transform->rotation == cyskalyr::DQuat{0.48, 0.6, 0.0, 0.64},
              "overrides.bin gives other values");
    }

    cyorbe::NetworkReplicator replicator(reg);
    cyorbe::World client;
    cyorbe::ReplicationClientState state;
    for (const char* file : {"replication-full.bin", "replication-delta.bin"}) {
        const auto packet = readFile(dir + file, found);
        check(found, "a replication packet is missing");
        check(replicator.applyDeltaSnapshot(client, packet, state).ok(), "a replication packet is refused");
    }
    check(client.entityCount() == 8u, "the packets give another number of entities");
}

} // namespace

int main(int argc, char** argv) {
    int failures = 0;
    std::printf("  CyKive %u.%u.%u, CySkalyr %u.%u.%u (references recorded with CyKive 0.3.0 and 0.6.0)\n",
                cykive::kVersionMajor, cykive::kVersionMinor, cykive::kVersionPatch,
                static_cast<unsigned>(cyskalyr::kCySkalyrVersion.major), static_cast<unsigned>(cyskalyr::kCySkalyrVersion.minor),
                static_cast<unsigned>(cyskalyr::kCySkalyrVersion.patch));
    const std::vector<Output> outputs = produce(failures);

    if (argc == 3 && std::strcmp(argv[1], "--record") == 0) {
        for (const Output& o : outputs) {
            std::ofstream f(std::string(argv[2]) + "/" + o.file, std::ios::binary);
            f.write(reinterpret_cast<const char*>(o.bytes.data()), static_cast<std::streamsize>(o.bytes.size()));
            std::printf("recorded %-22s %zu bytes\n", o.file, o.bytes.size());
        }
        return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
    }

    for (const Output& o : outputs) {
        bool found = false;
        const std::vector<uint8_t> expected = readFile(std::string(CYORBE_FORMAT_DATA_DIR) + "/" + o.directory + "/" + o.file, found);
        if (!found) {
            std::fprintf(stderr, "[FAIL] missing reference %s/%s\n", o.directory, o.file);
            ++failures;
            continue;
        }
        if (expected == o.bytes) {
            std::printf("  %-22s %6zu bytes, identical\n", o.file, o.bytes.size());
            continue;
        }
        size_t at = 0;
        while (at < expected.size() && at < o.bytes.size() && expected[at] == o.bytes[at]) {
            ++at;
        }
        std::fprintf(stderr, "[FAIL] %s differs: %zu bytes, reference %zu bytes, first difference at offset %zu\n",
                     o.file, o.bytes.size(), expected.size(), at);
        ++failures;
    }

    readOldFiles(failures);

    if (failures != 0) {
        std::fprintf(stderr, "CyOrbe.FormatBytesRegression FAILED with %d error(s).\n", failures);
        return EXIT_FAILURE;
    }
    std::printf("CyOrbe.FormatBytesRegression PASSED (bytes identical to tests/data).\n");
    return EXIT_SUCCESS;
}
