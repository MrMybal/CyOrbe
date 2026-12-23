# CyOrbe Validation & Benchmarks

Results of CyOrbe **0.5.0**, validated against the latest commit of each dependency: CySokl 0.5.0 (`b883034`), CySkalyr 0.12.1 (`b4b8621`), CyKive 0.6.0 (`f704258`) and, for the trace, CyInsightLib 0.1.1 (`bc84472`, tag `v0.1.1`, built from a local source: nothing was downloaded). World documents, their JSON and prefab assets have the bytes of 0.2.x (`tests/data/format-v2`, not re-recorded); prefab patches and replication packets have those of `tests/data/format-0.5`. The benchmark figures below were measured with 0.2.0 (CySkalyr 0.8.0, CyKive 0.3.0) and were not measured again. The figures of 0.1.0 are kept in the git history of this file.

## 1. Automated Validation Matrix

Executed via `python scripts/validate.py --presets debug release asan shared trace --skip-benchmarks` on Windows x64 (MSVC 19.40, Ninja, `/W4 /permissive- /fp:precise`, zero warnings). For every preset, `scripts/deps.py` builds CySokl, CySkalyr and CyKive (with its CySkalyr adapter) from the latest commit of their checkouts, in the preset's configuration:

| Preset | CySokl / CySkalyr / CyKive | Targets Built | Test Suites | Result |
| --- | --- | --- | --- | --- |
| `debug` | Debug, `build/deps/windows-debug` | `Core`, `CAbi`, `CyKive` | 20/20 | **PASS** |
| `release` | Release, `build/deps/windows-release` | `Core`, `CAbi`, `CyKive` | 20/20 | **PASS** |
| `asan` | ASan-instrumented, `build/deps/windows-asan` | `Core`, `CAbi`, `CyKive` | 20/20 under `/fsanitize=address` | **PASS** |
| `shared` | shared CySokl and CySkalyr (`cysokl.dll`, `cyskalyr.dll`), `build/deps/windows-shared` | `Core`, `CAbi`, `CyKive` | 20/20 | **PASS** |
| `trace` | Release, `build/deps/windows-release`; CyInsightLib v0.1.1 (`bc84472`, the source fetched earlier, `FETCHCONTENT_FULLY_DISCONNECTED=ON`), shared | `Core`, `CAbi`, `CyKive` | 20/20 with `CYORBE_TRACE=ON` | **PASS** |

The 20 tests: `TracingRegression`, `Contracts`, `ArchetypeQueryRegression`, `RelationsPrefabRegression`, `SchedulerDeterminismRegression`, `CySkalyrLink`, `ShutdownAllocationRegression`, `TagColumnAccess`, `TagColumnReadRejected`, `TagColumnWriteRejected` (the build of a target must stop on the `static_assert` of `Query.h`), `CAbiRegression`, `CyKivePersistenceRegression`, `FormatVersionRegression`, `FormatBytesRegression` and, since 0.5.0, `WorldSafetyRegression`, `PersistenceSafetyRegression` and four `Panic.B10-*` (the program must stop, with its message). Both `*SafetyRegression` programs take the names of cases (`CyOrbeWorldSafetyTests B12-destroy`); each case carries the number of the defect of the audit of 2026-12-22 it covers.

Under Cyngine's conditions (`python scripts/validate_cyngine.py --cyinsight-source <CyInsightLib v0.1.1>`, on Windows and in WSL: the engine's Clang 23.1.7, CMake 4.5.1, Ninja 1.13.2, its toolchain file, `CYORBE_CYNGINE_TIER`; CySokl, CySkalyr and CyKive built in the same tier; `CYORBE_TRACE=ON` but in Shipping, as in the engine):

| Platform | Debug | Development | Test | Shipping |
| --- | --- | --- | --- | --- |
| Windows x64 (clang-cl 23.1.7, `/MD`, MSVC STL 14.44) | 20/20 | 20/20 | 20/20 | 20/20 |
| Linux x64 (WSL Ubuntu 24.04, clang++ 23.1.7, libstdc++) | 20/20 | 20/20 | 20/20 | 20/20 |

The Linux run found that the first correction of B10 protected Windows only: with Clang and libstdc++, `std::type_info` compares names (`detail::isSameType` in `Component.h`).

`CyOrbe::CyKive` is built with CyKive's CySkalyr adapter (`CyKive::CySkalyr`, `cykive/reflect/CySkalyrAdapters.h`), checked at configuration by a trial compilation. A CyKive older than 0.6.0 is refused: `-DCYORBE_ENABLE_CYKIVE=ON` stops with "requested version 0.6.0", `AUTO` warns and builds Core and CAbi.

Earlier platforms (0.2.1, same formats): Linux x64 with GCC 13.3 and Clang 18.1, static and shared, and Android arm64-v8a (NDK 27.2, Meta Quest 3) gave the bytes of `tests/data/format-v2`; they were not run again since. For 0.5.0 the Android arm64-v8a prefix (`build/install/android-arm64`, NDK 27.2, API 26, Core and CAbi) was built and installed, not run on a device; CySokl 0.5.0 and CySkalyr 0.12.1 were built for it from their committed sources in `build/deps/android-arm64`. macOS has never been built.

### Verified Contracts & Regressions
- `CySkalyrLink`: `cyskalyr::linkedVersion() == kCySkalyrVersion` (0.12.1 or later, CySokl 0.5.0 or later), `cysokl::linkedVersion() == kCySoklVersion`, CySkalyr built against the CySokl that is linked, and `floatEnvironmentIsStrict()` / `libraryFloatEnvironmentIsStrict()` (no contraction, no fast-math).
- `FormatVersionRegression`: world documents (binary and JSON), prefab override patches and replication packets of version 2 round-trip; versions 1 and 3, documents without a version and header-less packets are refused with `StatusCode::Unsupported` and a message naming the version. Real data written by CyOrbe 0.1.0 (a `.cykive` world, a JSON world, a prefab patch and a replication packet) was also checked: all four are refused.
- `FormatBytesRegression`: for a fixed scene, the world document (binary and JSON) and the prefab asset are byte-identical to `tests/data/format-v2` (recorded with CyKive 0.3.0), the prefab override patch and the two replication packets to `tests/data/format-0.5` (recorded with CyKive 0.6.0; provenance in each `README.md`); the data of `format-v2` is read back too. The test requires CyKive 0.6.0 or later at compile time.
- `sizeof(EntityId) == 8` (`32 idx | 20 gen | 12 flags`), O(1) recycling, stale handle rejection.
- `kChunkSizeBytes == 16384`, `kChunkAlignment == 64`, every SoA column pointer verified `% 64 == 0` in C++ and pure C11 (`CAbiRegression.c`).
- `LocalTransform` / `WorldTransform` are `cyskalyr::DTransform` (80 bytes, trivially copyable, standard layout: `static_assert`).
- Non-trivial C++ types (`std::string`, `std::vector`) relocated strictly with `std::construct_at` / `std::destroy_at`, exact live count `0` at teardown, zero leaks under ASan.
- `SchedulerDeterminismRegression`: bit-identical `World::stateHash64()`, entity counts, entity IDs, and non-trivial payloads across `1`, `2`, `4`, and `8` threads.
- `CyKivePersistenceRegression`:
  - Deterministic binary `.cykive` & JSON round-trip with `ChildOf` and `EntityRef` remapping.
  - Component schema migration `v1 -> v2` via `CyKive::MigrationRegistry` verified on BOTH `.cykive` and JSON.
  - Prefab asset + `CyKive::DeltaCodec` field override patches preserved over upgraded Prefabs.
  - Async disk LWC sector streaming (`StagingWorld` -> `mergeReadySectors`) with cross-sector `EntityRef` resolution.
  - Bit-packed network Delta-Snapshots (`BitStream` + `DeltaCodec`) and deterministic `RollbackBuffer` restore & re-simulation.
- `ShutdownAllocationRegression` (new in 0.3.0): with the global `operator new` replaced, worlds, schedulers, command buffers (component types with names longer than any small-string buffer), `WorkStealingJobSystem` and `add<T>()` on a dead entity leave no heap block once destroyed (0 blocks, 0 bytes).
- `RelationsPrefabRegression` (0.3.0): roots created after the last `ChildOf` change receive `WorldTransform == LocalTransform`, also for 6,000 of them in parallel (same hash as on one thread); `Hierarchy::levelParents`, `RelationStore::forEachOutgoing` / `looseEdgeCount`, and the `InSector` sources after entities hop between sectors.
- `RelationsPrefabRegression` (0.4.0): a stale handle (source or target destroyed, slot taken again) removes no relation, through the world or the store; propagation marks a `WorldTransform` column only where a value changed (nothing moves: no chunk under `Changed<WorldTransform>`, on 4 workers or one thread; one root moves: at most its chunk and its child's).
- `CyKivePersistenceRegression` (0.4.0): a hierarchy crossing sectors leaves and comes back with its root's sector, the other sector staying whole; references inside a merged batch resolve without a caller's table, a reference leaving it stays null with its persistent id, and resolves with a table where the live entity is bound; a damaged sector does not keep the two others of its batch out, and its error is returned; a sector file is replaced with nothing left beside it; a prefab whose root carries persistent id 42 (a child carrying 1) loads with the right root; instances never carry the id of their prefab; `WorldSaveOptions::entities` (unsorted, a duplicate, a dead entity) gives the bytes of the same filter in binary and JSON.
- `TagColumnAccess` (0.4.0): `With<Tag>` selects the tagged entity; `Read<Tag>` and `Write<Tag>` stop the build on the `static_assert` (`TagColumnReadRejected`, `TagColumnWriteRejected` look for its message).
- `CyKivePersistenceRegression` (0.3.0): save, load, save gives the same bytes in binary and JSON (the tick is read back); a world saved, loaded and advanced by 5 steps gives the bytes and `stateHash64()` of the original advanced by 5 steps; `SectorStreamer::setBackgroundRunner` (nothing runs until the host runs the task, a load in flight is not handed out twice); `SectorManager::rebuild` on a loaded world; an entity without `PersistentId` never takes the id of one that has it.
- `WorldSafetyRegression`, `PersistenceSafetyRegression`, `Panic.B10-*` (0.5.0): the defects B1 to B6, B8 to B17, O1 and C1 to C4 of the audit, and what A1 added; what each one checks is in [VERSION.md](../VERSION.md) under its number. Each case failed on the code before its correction.
- CMake package export installed through `scripts/install_prefix.py` (staged, every file checked against the repository) at `build/install` (`CyOrbeConfig.cmake` with `find_dependency(CySkalyr 0.12.1)`, `find_dependency(CyKive 0.6.0)` and, traced, `find_dependency(CyInsightLib 0.1.1)`, `CyOrbeTargets.cmake`, `cyorbe_core.lib`, `cyorbe_cabi.lib`, `cyorbe_cykive.lib`), consumed by a separate project through `find_package(CyOrbe 0.5.0)` with CySokl 0.5.0, CySkalyr 0.12.1 and CyKive 0.6.0 (`build/deps/windows-release/prefix`; Core, CAbi and CyKive linked, version 0.5.0 read back).

### Results against 0.1.0
- Transform propagation with identity rotations, sectors of an explicit size and everything that does not rotate: identical bits.
- Propagated rotations: CySkalyr's order of operations; on 1,000 random hierarchy nodes, 2,358 of 4,000 rotation components differ, by 5.6e-16 at most. Positions and scales are identical.
- Sector membership with the default size (65,536 cm instead of 1,024), `World::stateHash64()` (component layout) and the bytes of every format (version 2, field `translation`, 48-bit packet header) change by design. The prefab override patch and the replication packets are also smaller: CyKive 0.3 encodes deltas more compactly than CyKive 0.1 (its `kWireFormatVersion` stayed 1).

## 2. Benchmarks (`CyOrbeMeasurements` — Release, Windows x64, AMD Ryzen 9 7900X, 24 workers)

0.1.0 and 0.2.0 run alternately, 20 times each, on a lightly loaded machine; minimum and median of the 20 runs:

| Benchmark | 0.1.0 min / median | 0.2.0 min / median |
| --- | --- | --- |
| Create 1,000,000 entities (`LocalTransform` + `Velocity`) | `212.2 / 221.8 ms` | `215.3 / 228.4 ms` |
| Iterate 1,000,000 entities via `eachChunk` (1 thread) | `6.45 / 6.95 ms` | `6.67 / 7.50 ms` |
| Iterate 1,000,000 entities via `parallelEachChunk` (24 workers) | `3.29 / 3.46 ms` | `3.36 / 3.63 ms` |
| Archetype transitions (600,000 add/remove ops across 200k entities) | `44.65 / 46.94 ms` | `44.68 / 47.20 ms` |
| Hierarchy 100,000 nodes (10k trees × 10 levels) topological rebuild | `16.22 / 20.79 ms` | `17.26 / 20.98 ms` |
| Hierarchy 100,000 nodes f64 propagation (1 thread) | `24.70 / 29.88 ms` | `27.71 / 30.37 ms` |
| Hierarchy 100,000 nodes f64 propagation (24 workers) | `2.31 / 2.64 ms` | `2.35 / 2.80 ms` |
| Chunk-level `Changed<LocalTransform>` skip (500,000 entities, 1 dirty) | `0.061 / 0.071 ms` | `0.063 / 0.074 ms` |
| Async LWC Sector merge (`StagingWorld` -> live `World`, 1,000 entities) ¹ | `0.445 / 0.508 ms` | `0.416 / 0.458 ms` |
| Network Delta-Snapshot (200 replicated entities, 5 moving) ¹ | `0.082 / 0.085 ms`, `6,201 B -> 165 B` | `0.042 / 0.043 ms`, `4,309 B -> 124 B` |

¹ Measured again once `CyOrbe::CyKive` was built against CyKive 0.3.0 (0.1.0 keeps the CyKive 0.1 it was built with), 12 alternated runs. Against CyKive 0.1, 0.2.0 sent `6,207 B -> 171 B` (6 bytes of packet header more than 0.1.0); CyKive 0.3's delta encoding brings the packets to `4,309 B -> 124 B` and halves the snapshot time.

A focused benchmark of the two maths loops (10 runs of 30 repetitions, alternated) puts transform propagation at parity (ratio 1.00 to 1.02). With CySkalyr 0.6, `SectorManager::syncEntitySectors` was 2 to 6 % slower (`cyskalyr::sectorOf` took about 25 ns per point against 18 ns for the undefined `static_cast` of 0.1.0). CySkalyr 0.7.0 (and 0.8.0) makes `sectorOf` 2.3 to 2.6 times faster than the formula of 0.1.0 (about 6 to 8 ns per point against 15 to 19 ns, three runs of 40 repetitions over 1M points), with the same results, and `syncEntitySectors` as a whole is at parity: the fastest of 10 alternated runs of 30 repetitions is 24.88 ms for both (measured while other programs loaded the machine, so the medians are noisy). Timings depend on hardware, load and build settings; they are not latency guarantees.
