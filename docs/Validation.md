# CyOrbe Validation & Benchmarks

## 1. Automated Validation Matrix

Executed via `python scripts/validate.py --presets debug release asan --cykive-prefix ../CyKive/build/install --install-release` on Windows x64 (MSVC 19.40, Ninja 1.12.1, CMake 3.31.6, `/W4 /permissive- /fp:precise`, zero warnings):

| Preset | Targets Built | Test Suites | Result |
| --- | --- | --- | --- |
| `debug` (standalone, 0 deps) | `Core`, `CAbi` | 5/5 (`Contracts`, `ArchetypeQueryRegression`, `RelationsPrefabRegression`, `SchedulerDeterminismRegression`, `CAbiRegression`) | **PASS (100%)** |
| `release` (with `CyKive`) | `Core`, `CAbi`, `CyKive` | 6/6 (+ `CyKivePersistenceRegression`) | **PASS (100%, 0.37 s)** |
| `asan` (with `CyKive`) | `Core`, `CAbi`, `CyKive` | 6/6 under `/fsanitize=address` | **PASS (100%, 4.45 s)** |

### Verified Contracts & Regressions
- `sizeof(EntityId) == 8` (`32 idx | 20 gen | 12 flags`), O(1) recycling, stale handle rejection.
- `kChunkSizeBytes == 16384`, `kChunkAlignment == 64`, every SoA column pointer verified `% 64 == 0` in C++ and pure C11 (`CAbiRegression.c`).
- Non-trivial C++ types (`std::string`, `std::vector`) relocated strictly with `std::construct_at` / `std::destroy_at`, exact live count `0` at teardown, zero leaks under ASan.
- `SchedulerDeterminismRegression`: bit-identical `World::stateHash64()`, entity counts, entity IDs, and non-trivial payloads across `1`, `2`, `4`, and `8` threads.
- `CyKivePersistenceRegression`:
  - Deterministic binary `.cykive` & JSON round-trip with `ChildOf` and `EntityRef` remapping.
  - Component schema migration `v1 -> v2` via `CyKive::MigrationRegistry` verified on BOTH `.cykive` and JSON.
  - Prefab asset + `CyKive::DeltaCodec` field override patches preserved over upgraded Prefabs.
  - Async disk LWC sector streaming (`StagingWorld` -> `mergeReadySectors`) with cross-sector `EntityRef` resolution.
  - Bit-packed network Delta-Snapshots (`BitStream` + `DeltaCodec`) and deterministic `RollbackBuffer` restore & re-simulation.
- CMake package export installed & verified at `build/install` (`CyOrbeConfig.cmake`, `CyOrbeTargets.cmake`, `cyorbe_core.lib`, `cyorbe_cabi.lib`, `cyorbe_cykive.lib`).

## 2. Benchmarks (`CyOrbeMeasurements` — Release, Windows x64, 24-worker CPU)

| Benchmark | Measured Result |
| --- | --- |
| Create 1,000,000 entities (`LocalTransform` + `Velocity`) | `229.49 ms` |
| Iterate 1,000,000 entities via `eachChunk` (1 thread) | `7.79 ms` (`128.4 M ent/s`) |
| Iterate 1,000,000 entities via `parallelEachChunk` (24 workers) | `3.930 ms` (`254.4 M ent/s`) |
| Archetype transitions (600,000 add/remove ops across 200k entities) | `46.45 ms` (`12.92 M transitions/s`) |
| Hierarchy 100,000 nodes (10k trees × 10 levels) topological rebuild | `26.44 ms` |
| Hierarchy 100,000 nodes LWC `double3` propagation (1 thread) | `37.237 ms` |
| Hierarchy 100,000 nodes LWC `double3` propagation (24 workers) | `2.989 ms` |
| Chunk-level `Changed<LocalTransform>` skip (500,000 entities, 1 dirty) | `0.0862 ms` (`96 / 500,000` visited) |
| Async LWC Sector merge (`StagingWorld` -> live `World`, 1,000 entities) | **`0.584 ms`** (< 1 ms target) |
| Network Delta-Snapshot (200 replicated entities, 5 moving) | **`0.083 ms`**, `6,201 B -> 165 B` (**97.3% reduction**) |
