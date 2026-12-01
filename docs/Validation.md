# CyOrbe Validation & Benchmarks

Results of CyOrbe **0.2.1** (CySkalyr 0.10.0, CySokl 0.2.0, CyKive 0.4.0). CySkalyr 0.6.0 to 0.8.0 and CyKive 0.3.0 give the same results: the same bytes for the six formats and the same fingerprints. The benchmark figures below were measured with 0.2.0 (CySkalyr 0.8.0, CyKive 0.3.0). The figures of 0.1.0 are kept in the git history of this file.

## 1. Automated Validation Matrix

Executed via `python scripts/validate.py --cykive-prefix ../CyKive/build/install --install-release` on Windows x64 (MSVC 19.40, Ninja, `/W4 /permissive- /fp:precise`, zero warnings). The CySkalyr and CySokl packages of each preset are chosen by `scripts/deps.py`, which builds the Debug and ASan variants from the last commit of each repository:

| Preset | CySkalyr / CySokl | Targets Built | Test Suites | Result |
| --- | --- | --- | --- | --- |
| `debug` | Debug, built into `build/deps/windows-debug` | `Core`, `CAbi` | 6/6 (`Contracts`, `ArchetypeQueryRegression`, `RelationsPrefabRegression`, `SchedulerDeterminismRegression`, `CySkalyrLink`, `CAbiRegression`) | **PASS** |
| `release` (with `CyKive`) | installed static packages | `Core`, `CAbi`, `CyKive` | 9/9 (+ `CyKivePersistenceRegression`, `FormatVersionRegression`, `FormatBytesRegression`) | **PASS** |
| `asan` (with `CyKive`) | ASan-instrumented, built into `build/deps/windows-asan` | `Core`, `CAbi`, `CyKive` | 9/9 under `/fsanitize=address` | **PASS** |
| `shared` (with `CyKive`) | installed shared packages (`cyskalyr.dll`, `cysokl.dll`) | `Core`, `CAbi`, `CyKive` | 9/9 | **PASS** |

`CyOrbe::CyKive` is built with CyKive's CySkalyr adapter (`CyKive::CySkalyr`, `cykive/reflect/CySkalyrAdapters.h`), checked at configuration by a trial compilation. CyKive 0.1 is refused: `-DCYORBE_ENABLE_CYKIVE=ON` stops with "requested version 0.3", `AUTO` warns and builds Core and CAbi.

Other platforms, same sources:

| Platform | Toolchain | Tests | Bytes of the six formats |
| --- | --- | --- | --- |
| Linux x64 (WSL, Ubuntu 24.04) | GCC 13.3 static, Clang 18.1 static, GCC 13.3 shared | 8/8 each | identical to `tests/data/format-v2` |
| Android arm64-v8a | NDK 27.2 (`scripts/build_android.py`), run on a Meta Quest 3 through `adb` | 8/8 on the device | identical to `tests/data/format-v2` |

The shared Linux build finds `libcyskalyr.so` and `libcysokl.so` without `LD_LIBRARY_PATH`. macOS has never been built.

### Verified Contracts & Regressions
- `CySkalyrLink`: `cyskalyr::linkedVersion() == kCySkalyrVersion` (0.6 or later), `cysokl::linkedVersion() == kCySoklVersion`, CySkalyr built against the CySokl that is linked, and `floatEnvironmentIsStrict()` / `libraryFloatEnvironmentIsStrict()` (no contraction, no fast-math).
- `FormatVersionRegression`: world documents (binary and JSON), prefab override patches and replication packets of version 2 round-trip; versions 1 and 3, documents without a version and header-less packets are refused with `StatusCode::Unsupported` and a message naming the version. Real data written by CyOrbe 0.1.0 (a `.cykive` world, a JSON world, a prefab patch and a replication packet) was also checked: all four are refused.
- `FormatBytesRegression`: the world document (binary and JSON), the prefab asset, the prefab override patch and the two replication packets of a fixed scene are byte-identical to `tests/data/format-v2` (recorded with CyKive 0.3.0, provenance in its `README.md`); the test requires CyKive 0.3 or later at compile time.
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
- CMake package export installed & verified at `build/install` (`CyOrbeConfig.cmake` with `find_dependency(CySkalyr 0.6)` and `find_dependency(CyKive 0.3)`, `CyOrbeTargets.cmake`, `cyorbe_core.lib`, `cyorbe_cabi.lib`, `cyorbe_cykive.lib`), consumed by a separate project through `find_package(CyOrbe 0.2)`.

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
