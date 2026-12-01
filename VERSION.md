# CyOrbe — version history

[Français](VERSION.fr.md) · [README](README.md)

The version is defined in `include/cyorbe/core/Version.h`, `src/core/Version.cpp` and `CMakeLists.txt`. While the major version is 0, every minor version may change the API, the ABI and the data formats.

## 0.2.1 — validated against CySkalyr 0.10.0 and CyKive 0.4.0

Rebuilt and validated against **CySkalyr 0.10.0** (`cb58923`) and **CyKive 0.4.0** (`050b05a`). No result changes: no API, ABI or data format change, the same bytes for the six formats of `tests/data/format-v2` and the same fingerprints as 0.2.0, on Windows x64 (`debug`, `release`, `asan`, `shared`), Linux x64 (GCC 13.3 and Clang 18.1, static and shared, through WSL) and Android arm64-v8a (Meta Quest 3). The two functions that change in CySkalyr 0.10.0, `transformed(WorldRigidTransform, Aabb)` and `transformPoint(WorldRigidTransform, DVec3)`, are not used by CyOrbe. The requirements are unchanged: CySkalyr 0.6 or later, and for `CyOrbe::CyKive` CyKive 0.3 or later with its CySkalyr adapter (CyKive 0.4's adapter itself asks for CySkalyr 0.9).

## 0.2.0 — CySkalyr, the shared maths of Cyngine

CyOrbe now builds on **CySkalyr 0.6** (maths) and **CySokl 0.2** (foundation): the same types, conventions and results, bit for bit, as the other Cyngine libraries. This version breaks the API and the data formats of 0.1.0.

### Conventions

- One frame for all of Cyngine: **+X forward, +Y right, +Z up, left-handed, 1 unit = 1 cm** (Unreal's). Positions, sector sizes and velocities are in centimetres.
- Quaternions `(x, y, z, w)`, Hamilton product, `a * b` applies `b` first; `world = parent * local`; a transform scales, then rotates, then translates.
- World transforms are f64 (`cyskalyr::DTransform`). Every result is the same on every machine: no fast-math and no FMA contraction (`CySkalyr::CySkalyr` propagates `-ffp-contract=off` to GCC and Clang).

### API changes

- Removed, with no alias: `cyorbe::Double3` (use `cyskalyr::DVec3`), `cyorbe::Quat` (`cyskalyr::DQuat`), `cyorbe::SectorCoord` (`cyskalyr::SectorCoord`), `quatMul` (`a * b`), `quatRotate` (`cyskalyr::rotate`) and `composeTransform` (`WorldTransform{parent * local}`).
- `LocalTransform` and `WorldTransform` derive from `cyskalyr::DTransform`: fields `translation` (was `position`), `rotation`, `scale`; constructors `(translation, rotation, scale = one)` and, explicitly, from a `DTransform` (`DTransform::fromTranslation(p)` for a position alone). Their component names, hence their `ComponentId`, are unchanged. Their memory layout is not, so `World::stateHash64()` values differ from 0.1.0.
- Sectors follow `cyskalyr/lwc/Sectors.h`: `SectorManager::worldToSector(DVec3)` is `cyskalyr::sectorOf` and returns a `cyskalyr::SectorCoord`; `sectorOrigin` returns a `DVec3`. **The default sector size is 65 536 cm (655.36 m)** instead of 1024. A position that is NaN, infinite or beyond 2^63 sectors now gives a defined coordinate (0 for NaN, saturated otherwise).
- `SectorInfo::coord`, `SectorStreamer` and the sector storages use `cyskalyr::SectorCoord`.
- The C ABI is unchanged apart from its version numbers.

### Data formats (old versions are refused, not converted)

- World documents (`.cykive` and JSON, hence prefab assets and sector files): `kWorldFormatVersion` = 2; `LocalTransform` and `WorldTransform` schemas version 2, JSON field `translation`; the CySkalyr types use the canonical schemas `CySkalyr.DVec3`, `CySkalyr.DQuat` and `CySkalyr.SectorCoord` (version 1).
- Prefab instance override patches: `kPrefabOverridePatchVersion` = 2.
- Replication packets: a 48-bit header (`kReplicationPacketMagic`, `kReplicationProtocolVersion` = 2), 6 more bytes per packet.
- Data of CyOrbe 0.1 is refused with `StatusCode::Unsupported` and a message naming the version: export it again with 0.2. Server and clients must run the same protocol version.

### Results that changed

- Rotations of propagated world transforms: CySkalyr's order of operations, a few units in the last place at most (5.6e-16 measured). Positions and scales are unchanged.
- Sector membership with the default size, and `World::stateHash64()` (component layout).
- Prefab override patches and replication packets are smaller, through the delta encoding of CyKive 0.3: for the scene of `CyOrbeMeasurements`, 4,309 bytes for a full packet and 124 for a delta, against 6,201 and 165 in 0.1.0.

### Build

- `find_package(CySkalyr 0.6 CONFIG REQUIRED)` (validated with 0.6.0, 0.7.0 and 0.8.0, which give the same results); `CyOrbe::Core` links `CySkalyr::CySkalyr` publicly and the package calls `find_dependency(CySkalyr 0.6)`. `CyOrbe::CyKive` requires `CyKive 0.3` (`find_dependency(CyKive 0.3)`).
- New preset `shared` (shared CySkalyr and CySokl). The `debug` and `asan` presets build CySokl and CySkalyr from their committed `HEAD`, out of their trees, into `build/deps/` (`scripts/deps.py`), because the installed packages are Release only. With MSVC, every ASan build turns the STL container annotations off, with or without CyKive.
- New tests: `CyOrbe.CySkalyrLink` (linked versions, strict floating-point environment), `CyOrbe.FormatVersionRegression` and `CyOrbe.FormatBytesRegression` (the bytes of every format against `tests/data/format-v2`).

### Limitations

- Those of 0.1.0 below, apart from the platforms. Validated on Windows x64 (MSVC 19.40: `debug`, `release`, `asan`, `shared`), Linux x64 (GCC 13.3 and Clang 18.1, static and shared, through WSL) and Android arm64-v8a (NDK 27.2: the tests run on a Meta Quest 3). macOS has never been built.
- `CyOrbe::CyKive` requires **CyKive 0.3 or later, built with its CySkalyr adapter** (`CYKIVE_WITH_CYSKALYR=ON`: target `CyKive::CySkalyr`, header `cykive/reflect/CySkalyrAdapters.h`). That header holds the only `cykive::TypeSchema` of the CySkalyr types (`CySkalyr.DVec3`, `CySkalyr.DQuat`, `CySkalyr.SectorCoord`, version 1): CyOrbe never specialises one itself. CMake checks the target and the canonical form by a trial compilation; without them `-DCYORBE_ENABLE_CYKIVE=ON` stops with the reason and `AUTO` warns and builds Core and CAbi only. `CyOrbe.FormatBytesRegression` compares every format with `tests/data/format-v2` (recorded with CyKive 0.3.0, the same bytes on Windows, Linux and Android).

## 0.1.0

### Distribution

Version `0.1.0` is the source version declared by CMake and the public version API. The project does not declare a maturity stage. Build from source with C++20 and CMake 3.24+; the supplied presets use Ninja. The documentation reader uses CyDoc **0.2.0**, independently of the CyOrbe version.

### Included functionality

- Generational entities, archetypes, aligned SoA chunks, typed queries and change detection.
- Relations, double-precision transform hierarchies, prefabs, instance overrides and observers.
- Parallel scheduling with declared component access and deterministic command ordering.
- C99/C11-facing ABI for application-provided FFI bindings.
- Optional CyKive persistence, schema migrations, prefab patches, sector streaming, replication and rollback.
- English and French offline HTML manual and matching README editions.

### Limitations and known issues

- The locally exercised configuration is Windows x64 with MSVC. Android ARM64 has a build helper; target runtime compatibility needs separate validation.
- Persistence requires an installed, compatible CyKive package. Core and CAbi do not require it.
- `Changed<T>` selects whole chunks rather than individual changed entities.
- Structural mutation can invalidate component addresses; defer it during parallel iteration. Determinism depends on correct access declarations, canonical command keys and deterministic application systems. It is not a cross-platform floating-point guarantee.
- Replication provides snapshot encoding/application; the host supplies transport, packet delivery and baseline management.
- Performance depends on hardware, workload and build settings. Example timings are not latency guarantees.

There is no separate confirmed-bug list in these notes. Report reproducible problems through the [issue tracker](https://github.com/MrMybal/CyOrbe/issues).
