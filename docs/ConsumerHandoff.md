# CyOrbe — Consumer Handoff (Cyngine / CyGameSDK / Cyveyl / Cyphys / CyDSP)

## 1. Status

- **Version**: `0.1.0` — **All Milestones (0 through 5) Complete & Validated**
- **Exported Targets**:
  - `CyOrbe::Core` — 0 external dependencies, C++20 static library (`cyorbe_core.lib`)
  - `CyOrbe::CAbi` — pure C99/C11 ABI static library (`cyorbe_cabi.lib`)
  - `CyOrbe::CyKive` — persistence, migrations, Prefab `DeltaCodec` overrides, async LWC `SectorStreamer`, bit-packed `NetworkReplicator` & `RollbackBuffer` (`cyorbe_cykive.lib`, links `CyKive::CyKive`)
  - `CyOrbe::CyOrbe` — umbrella target linking `Core` + `CAbi` (+ `CyKive` when enabled)

## 2. Consuming via CMake (`find_package`)

Install CyOrbe (Release, with `CyKive` enabled):

```bash
python scripts/build.py --preset release --cykive-prefix ../CyKive/build/install --install --install-prefix build/install
```

In your consumer `CMakeLists.txt`:

```cmake
find_package(CyOrbe CONFIG REQUIRED)

# C++20 engine pillars (Cyveyl, Cyphys, CyDSP, CyGameSDK)
target_link_libraries(MyEngineModule PRIVATE CyOrbe::Core)

# Persistence, LWC streaming & netcode replication
target_link_libraries(MyWorldModule PRIVATE CyOrbe::CyKive)

# Scripting / FFI hosts (C#, Lua, Zig, Python)
target_link_libraries(MyScriptingHost PRIVATE CyOrbe::CAbi)
```

Pass `-DCMAKE_PREFIX_PATH="<path-to-CyOrbe>/build/install;<path-to-CyKive>/build/install"` at configure time.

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
