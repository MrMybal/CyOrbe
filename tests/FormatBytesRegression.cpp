// CyOrbe.FormatBytesRegression: the bytes of every CyOrbe format (world document in binary and
// JSON, prefab asset, prefab override patch, replication packets) for one fixed scene, compared
// with the references in tests/data/format-v2/.
//
// The references were recorded on 2026-11-30 with CyKive 0.3.0 and its CySkalyr adapter
// (provenance in tests/data/format-v2/README.md); they are the same bytes on Windows, Linux and
// Android. Never re-record them silently:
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

// CyOrbe is validated against CyKive 0.4.1 (find_package(CyKive 0.4.1)). The delta encoding of CyKive
// 0.1 gave other bytes for the patch and the replication packets.
static_assert(cykive::kVersionMajor == 0 &&
                  (cykive::kVersionMinor > 4 || (cykive::kVersionMinor == 4 && cykive::kVersionPatch >= 1)),
              "CyOrbe requires CyKive 0.4.1 or later (tests/data/format-v2/README.md)");

namespace {

struct Output {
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
    out.push_back({"world.cykive", valueOf(serializer.saveBinary(world), "saveBinary", failures)});
    out.push_back({"world.json", valueOf(serializer.saveJson(world), "saveJson", failures)});

    const auto prefab = world.createPrefab();
    world.add<cyorbe::LocalTransform>(prefab, cyskalyr::DVec3{5.0, 0.0, 0.0}, rotations[1]);
    world.add<cyorbe::WorldTransform>(prefab);
    out.push_back({"prefab.cykive", valueOf(cyorbe::PrefabAsset::savePrefabBinary(world, prefab, reg), "savePrefabBinary", failures)});
    const auto instance = world.instantiatePrefab(prefab);
    world.getMut<cyorbe::LocalTransform>(instance)->translation.x = 125.0;
    world.getMut<cyorbe::LocalTransform>(instance)->rotation = rotations[2];
    out.push_back({"overrides.bin", valueOf(cyorbe::PrefabAsset::saveInstanceOverrides(world, instance, reg), "saveInstanceOverrides", failures)});

    cyorbe::NetworkReplicator replicator(reg);
    cyorbe::ReplicationBaseline baseline;
    out.push_back({"replication-full.bin", valueOf(replicator.buildDeltaSnapshot(world, baseline, 1ULL), "full packet", failures)});
    world.getMut<cyorbe::LocalTransform>(entities[3])->translation.x += 1.5;
    world.getMut<cyorbe::LocalTransform>(entities[5])->rotation = rotations[3];
    world.propagateTransforms();
    out.push_back({"replication-delta.bin", valueOf(replicator.buildDeltaSnapshot(world, baseline, 2ULL), "delta packet", failures)});
    return out;
}

std::vector<uint8_t> readFile(const std::string& path, bool& found) {
    std::ifstream f(path, std::ios::binary);
    found = static_cast<bool>(f);
    return {std::istreambuf_iterator<char>(f), {}};
}

} // namespace

int main(int argc, char** argv) {
    int failures = 0;
    std::printf("  CyKive %u.%u.%u, CySkalyr %u.%u.%u (references recorded with CyKive 0.3.0, CySkalyr 0.7.0)\n",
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
        const std::vector<uint8_t> expected = readFile(std::string(CYORBE_FORMAT_DATA_DIR) + "/" + o.file, found);
        if (!found) {
            std::fprintf(stderr, "[FAIL] missing reference %s\n", o.file);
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

    if (failures != 0) {
        std::fprintf(stderr, "CyOrbe.FormatBytesRegression FAILED with %d error(s).\n", failures);
        return EXIT_FAILURE;
    }
    std::printf("CyOrbe.FormatBytesRegression PASSED (bytes identical to tests/data/format-v2).\n");
    return EXIT_SUCCESS;
}
