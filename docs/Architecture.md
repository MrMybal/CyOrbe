# CyOrbe Architecture

CyOrbe is structured as a layered set of static CMake libraries with strict dependency boundaries:

```text
                       CyOrbe::Core (0 dependencies, C++20 STL)
                      /       |        |        |        \
             CyOrbe::CAbi   CyOrbe::CyKive*  Cyveyl   Cyphys   CyDSP / CyGameSDK
             (C99/C11 ABI)  (Milestone 4)   (GPU)    (Physics) (Audio / Editor)
```

*`CyOrbe::CyKive` is an opt-in target activated automatically once `CyKive::CyKive` (Milestone 5+) is installed.*

## Core Modules

1. **`cyorbe/core/`**:
   - `Entity.h`: 64-bit `EntityId` (`32 idx | 20 gen | 12 flags`) and O(1) `EntityPool`.
   - `Component.h`: deterministic 64-bit `ComponentId`, `TypeInfo` lifecycle function table (trivial, non-trivial, move-only, dynamic C ABI, zero-byte tags), `ComponentRegistry`.
   - `Hash.h`: deterministic FNV-1a + SplitMix64 hashing independent of platform/ABI.
   - `JobSystem.h`: pluggable `IJobSystem` interface with `InlineJobSystem` and `WorkStealingJobSystem`.
   - `Status.h`, `Version.h`: lightweight error handling without mandatory exceptions.
2. **`cyorbe/storage/`**:
   - `Chunk.h`: reusable 16 KB (`16384` bytes), 64-byte-aligned SoA `Chunk` + `ChunkPool`.
   - `Archetype.h`: sorted `ArchetypeSignature`, O(1) add/remove transition edges, O(1) swap-with-last row removal, per-column `VersionTicks`.
   - `EntityIndex.h`: O(1) dense lookup from `EntityId::index()` to `(Archetype*, chunkIdx, rowIdx)`.
   - `Relations.h`: first-class `Pair(RelationId, TargetEntity)` relations (`ChildOf`, `InstanceOf`, `InSector`, `InLocalGrid`) with configurable `OnDeleteTarget` policies (`Cascade`, `Remove`, `Keep`).
3. **`cyorbe/query/`**:
   - `QueryCache.h`: thread-safe (`std::shared_mutex`) incremental archetype cache.
   - `Query.h`: `QueryBuilder` supporting `Read<T>`, `Write<T>`, `With<T>`, `Without<T>`, `Changed<T>`, `each`, `eachChunk`, and `parallelEachChunk`.
   - `Hierarchy.h`: topological depth-sorted `Hierarchy` for parallel level-by-level LWC `double3` transform propagation.
4. **`cyorbe/schedule/`**:
   - `Observer.h`: `OnAdd<T>`, `OnRemove<T>`, `OnSet<T>` with immediate and deferred sync-point flushing.
   - `CommandBuffer.h`: per-worker 16 KB block linear arena `ThreadCommandBuffer` + canonical sorted `CommandBufferSet::playback()`.
   - `Phase.h`, `Scheduler.h`: automatic Read/Write conflict DAG grouped into parallel stages across ordered phases.
5. **`cyorbe/world/`**:
   - `Prefab.h`: in-memory hierarchical Prefabs, `InstanceOf` instantiation, local overrides, and automatic propagation.
   - `SectorManager.h`: in-memory LWC `int64x3` sector management backed by fragmenting `InSector` relations.
   - `World.h`: unified façade + canonical `stateHash64()`.
6. **`cyorbe/c_api/`**:
   - `cyorbe_c.h`: pure C99/C11 ABI (`CyOrbe::CAbi`) for scripting & FFI hosts.
