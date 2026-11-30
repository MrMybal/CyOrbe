# CyOrbe Validation & Benchmarks

Results of CyOrbe **0.2.0** (CySkalyr 0.6, CySokl 0.2). The figures of 0.1.0 are kept in the git history of this file.

## 0. Current state: `CyOrbe::CyKive` frozen

`CyOrbe::CyKive` is frozen until CyKive ships its CySkalyr adapter (see [VERSION.md](../VERSION.md)). With the freeze, `python scripts/validate.py --install-release` builds and tests Core and CAbi only:

| Preset | Test Suites | Result |
| --- | --- | --- |
| `debug` | 6/6 (`Contracts`, `ArchetypeQueryRegression`, `RelationsPrefabRegression`, `SchedulerDeterminismRegression`, `CySkalyrLink`, `CAbiRegression`) | **PASS** |
| `release` | 6/6 | **PASS** (repeated 10 times, 6 tests in parallel) |
| `asan` | 6/6 under `/fsanitize=address` | **PASS** |
| `shared` | 6/6 | **PASS** |

The freeze itself was checked: with the installed CyKive, `-DCYORBE_ENABLE_CYKIVE=ON` stops with the explanation and `AUTO` warns and builds Core and CAbi; with a test copy of CyKive that exports `CyKive::CySkalyr` and `cykive/reflect/CySkalyrAdapters.h` with the three canonical schemas, the module is enabled by itself and all 9 tests pass, `CyOrbe.FormatBytesRegression` included (the six formats are byte-identical to `tests/data/format-v2`); an adapter with a non-canonical type name is refused at configuration.

The matrix below is the last run with `CyOrbe::CyKive` built, before the freeze.

## 1. Automated Validation Matrix (before the freeze)

Executed via `python scripts/validate.py --cykive-prefix ../CyKive/build/install --install-release` on Windows x64 (MSVC 19.40, Ninja, `/W4 /permissive- /fp:precise`, zero warnings). The CySkalyr and CySokl packages of each preset are chosen by `scripts/deps.py`:

| Preset | CySkalyr / CySokl | Targets Built | Test Suites | Result |
| --- | --- | --- | --- | --- |
| `debug` | Debug, built into `build/deps/windows-debug` | `Core`, `CAbi` | 6/6 (`Contracts`, `ArchetypeQueryRegression`, `RelationsPrefabRegression`, `SchedulerDeterminismRegression`, `CySkalyrLink`, `CAbiRegression`) | **PASS** |
| `release` (with `CyKive`) | installed static packages | `Core`, `CAbi`, `CyKive` | 8/8 (+ `CyKivePersistenceRegression`, `FormatVersionRegression`) | **PASS** |
| `asan` (with `CyKive`) | ASan-instrumented, built into `build/deps/windows-asan` | `Core`, `CAbi`, `CyKive` | 8/8 under `/fsanitize=address` | **PASS** |
| `shared` (with `CyKive`) | installed shared packages (`cyskalyr.dll`, `cysokl.dll`) | `Core`, `CAbi`, `CyKive` | 8/8 | **PASS** |

Repeated without failure: `release` 20 times with 6 tests in parallel, `asan` 5 times. `scripts/build_android.py` cross-compiles the static libraries for Android arm64-v8a (NDK 27.2) against the Android packages of CySkalyr and CySokl; no test runs on a device.

### Verified Contracts & Regressions
- `CySkalyrLink`: `cyskalyr::linkedVersion() == kCySkalyrVersion` (0.6), `cysokl::linkedVersion() == kCySoklVersion`, CySkalyr built against the CySokl that is linked, and `floatEnvironmentIsStrict()` / `libraryFloatEnvironmentIsStrict()` (no contraction, no fast-math).
- `FormatVersionRegression`: world documents (binary and JSON), prefab override patches and replication packets of version 2 round-trip; versions 1 and 3, documents without a version and header-less packets are refused with `StatusCode::Unsupported` and a message naming the version. Real data written by CyOrbe 0.1.0 (a `.cykive` world, a JSON world, a prefab patch and a replication packet) was also checked: all four are refused.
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
- CMake package export installed & verified at `build/install` (`CyOrbeConfig.cmake` with `find_dependency(CySkalyr 0.6)`, `CyOrbeTargets.cmake`, `cyorbe_core.lib`, `cyorbe_cabi.lib`, `cyorbe_cykive.lib`), consumed by a separate project through `find_package(CyOrbe 0.2)`.

### Results against 0.1.0
- Transform propagation with identity rotations, sectors of an explicit size and everything that does not rotate: identical bits.
- Propagated rotations: CySkalyr's order of operations; on 1,000 random hierarchy nodes, 2,358 of 4,000 rotation components differ, by 5.6e-16 at most. Positions and scales are identical.
- Sector membership with the default size (65,536 cm instead of 1,024), `World::stateHash64()` (component layout) and the bytes of every format (version 2, field `translation`, 48-bit packet header) change by design.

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
| Async LWC Sector merge (`StagingWorld` -> live `World`, 1,000 entities) | `0.417 / 0.532 ms` | `0.427 / 0.497 ms` |
| Network Delta-Snapshot (200 replicated entities, 5 moving) | `0.081 / 0.086 ms`, `6,201 B -> 165 B` | `0.083 / 0.085 ms`, `6,207 B -> 171 B` (packet header) |

A focused benchmark of the two maths loops (10 runs of 30 repetitions, alternated) puts transform propagation at parity (ratio 1.00 to 1.02) and `SectorManager::syncEntitySectors` 2 to 6 % slower: `cyskalyr::sectorOf` uses a portable, deterministic `floor` and defines the NaN and out-of-range cases (about 25 ns per point against 18 ns for the undefined `static_cast` of 0.1.0). Timings depend on hardware, load and build settings; they are not latency guarantees.
