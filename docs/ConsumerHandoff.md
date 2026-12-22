# CyOrbe — Consumer Handoff (Cyngine / CyGameSDK / Cyveyl / Cyphys / CyDSP)

## 1. Status

- **Version**: `0.5.0` — built on CySkalyr 0.12.1 and CySokl 0.5.0 (see [VERSION.md](../VERSION.md) for what changed since 0.1.0)
- **Exported Targets**:
  - `CyOrbe::Core` — C++20 static library (`cyorbe_core.lib`); links `CySkalyr::CySkalyr` publicly (which brings `CySokl::CySokl`, C++20 and `-ffp-contract=off` for GCC / Clang)
  - `CyOrbe::CAbi` — pure C99/C11 ABI static library (`cyorbe_cabi.lib`)
  - `CyOrbe::CyKive` — requires CyKive 0.6.0+ built with its CySkalyr adapter (`CyKive::CySkalyr`, see [VERSION.md](../VERSION.md)); persistence, migrations, Prefab `DeltaCodec` overrides, async LWC `SectorStreamer`, bit-packed `NetworkReplicator` & `RollbackBuffer` (`cyorbe_cykive.lib`, links `CyKive::CyKive`)
  - `CyOrbe::CyOrbe` — umbrella target linking `Core` + `CAbi` (+ `CyKive` when enabled)

## 2. Consuming via CMake (`find_package`)

Build and install CyOrbe (Release, with `CyKive`); the script builds CySokl 0.5.0, CySkalyr 0.12.1 and CyKive 0.6.0 from the latest commit of the sibling checkouts into `build/deps/windows-release/prefix` (`linux-release` on Linux), which your consumer also puts on `CMAKE_PREFIX_PATH` (or use their own installed packages, of the same versions):

```bash
python scripts/build.py --preset release --install --install-prefix build/install   # builds ../CySokl, ../CySkalyr, ../CyKive from their latest commit
```

In your consumer `CMakeLists.txt`:

```cmake
find_package(CyOrbe 0.5 CONFIG REQUIRED)   # finds CySkalyr 0.12.1 and CySokl 0.5.0 itself

# C++20 engine pillars (Cyveyl, Cyphys, CyDSP, CyGameSDK)
target_link_libraries(MyEngineModule PRIVATE CyOrbe::Core)

# Persistence, LWC streaming & netcode replication
target_link_libraries(MyWorldModule PRIVATE CyOrbe::CyKive)

# Scripting / FFI hosts (C#, Lua, Zig, Python)
target_link_libraries(MyScriptingHost PRIVATE CyOrbe::CAbi)
```

Pass `-DCMAKE_PREFIX_PATH="<path-to-CyOrbe>/build/install;<path-to-CySkalyr>/build/install;<path-to-CySokl>/build/install;<path-to-CyKive>/build/install"` at configure time. Use the `install-shared` prefixes of CySkalyr and CySokl for a process made of several modules (one copy of each per process; never mix static and shared).

## 2b. Types, conventions and formats

- Transforms: `cyorbe::LocalTransform` and `cyorbe::WorldTransform` are `cyskalyr::DTransform` (fields `translation`, `rotation`, `scale`, all f64). Compose with `WorldTransform{parent * local}`; use `cyskalyr::rotate`, `transformPoint`, `DQuat` products directly.
- Frame and units: +X forward, +Y right, +Z up, left-handed, 1 unit = 1 cm. Convert at your own boundaries with `cyskalyr/conventions/CoordinateSystems.h`.
- Sectors: `cyskalyr::SectorCoord` (i64 x 3); `SectorManager` uses `cyskalyr::sectorOf` with 65 536 cm cubes by default.
- Formats: world documents (`kWorldFormatVersion` 2), prefab override patches (`kPrefabOverridePatchVersion` 2) and replication packets (`kReplicationProtocolVersion` 2) refuse every other version with `StatusCode::Unsupported`; data of CyOrbe 0.1 must be exported again.
- Determinism: do not compile code that uses CyOrbe with fast-math, `/fp:fast` or `-march=native`.

## 2c. Moving from 0.4 to 0.5

- **Compile errors:** `registerComponent<T>("name")` and `TypeInfo::make<T>("name")` no longer take a name: specialise `ComponentTraits<T>::kCustomName`. `ObserverRegistry::trigger` and `registerTypeInfo` changed their signatures; code that only goes through `World` does not see it.
- **Calls that now refuse:** `addRelation` with `ChildOf` when it would close a cycle (`false`); two C++ types of one name in a world (the program stops); `addTagRaw` with the id of a component that has data (`false`); `saveSector` when a relation leaves the sector towards an entity that has no `PersistentId` and no place in the table (`InvalidState`); `mergeReadySectors` for a sector whose entities are there already (`AlreadyExists`); `RollbackBuffer::restoreTick` when it cannot restore the state (`InvalidState`).
- **Observers:** `mergeReadySectors` ends with `OnAdd`, then `OnSet`, for the components of the entities it merged. Remove the code that created GPU or physics objects by hand after a merge: they would be made twice. On a client `applyDeltaSnapshot` calls `OnAdd` with the received value (it was the default one) and `OnSet` for each change (it was not called), once the packet is applied; prefab patches and documents loaded with `clearWorldBeforeLoad = false` call them at their end too.
- **Values that change:** the world tick advances after each stage of the scheduler, no longer once per run, so the tick stored in a save is higher; `stateHash64()` no longer counts padding bytes. Do not compare either with values recorded by 0.4.
- **Files:** world documents, prefab assets and prefab patches of 0.2 to 0.4 are read. Scenes with customized prefab instances should be saved again: before 0.5 the list of what is customized was not in the file. The replication packets of 0.4 are read too, unless the registry has a tag registered as replicated; 0.4 was not checked against those of 0.5, whose deltas have another header (CyKive 0.6.0): update the server and the clients together.

## 3. Recommended Integration Patterns

- **`Cyveyl` (GPU Sync)**:
  - Subscribe to `world.onAdd<MeshComponent>` and `world.onRemove<MeshComponent>` to allocate/release GPU instance handles at sync points.
  - Query `world.query<Read<WorldTransform>, Changed<WorldTransform>>().sinceTick(lastUploadTick).eachChunk(...)` to upload only dirty 64-byte-aligned chunks.
- **`Cyphys` (Physics Sync, Local Grids & Rollback)**:
  - Register `FixedPhysics` systems in `Scheduler`.
  - Use `world.onAdd<RigidBodyComponent>` / `world.onRemove<RigidBodyComponent>` for `BodyId` lifecycle and `InLocalGrid` relations for moving ship/vehicle frames.
  - Pair `RollbackBuffer` (`RollbackStateTag`) with `Cyphys` fixed-step replay for deterministic predictive netcode.
- **`CyGameSDK` / `CyUI` / `CyMCPSDK`**:
  - Register components with `cykive::TypeSchema<T>` in `PersistenceRegistry` for automatic `.cykive`/JSON save-load, eternal migrations, Prefab `DeltaCodec` overrides, and editor inspection.
  - Use `World::stateHash64()` for automated determinism checks and `CyOrbe::CAbi` for scripting bindings.
- **Custom JobSystem**:
  - Implement `cyorbe::IJobSystem` to bridge Cyngine's global worker pool directly into `Scheduler::run` and `World::propagateTransforms`.
