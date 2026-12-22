# CyOrbe Architecture

CyOrbe is structured as a layered set of static CMake libraries with strict dependency boundaries. Its maths come from CySkalyr 0.12.1, the maths library shared by every Cyngine library (which itself builds on CySokl 0.4.0):

```text
                 CySokl 0.4.0  ->  CySkalyr 0.12.1  (types, conventions, deterministic results)
                                     |
                       CyOrbe::Core (C++20 STL + CySkalyr::CySkalyr)
                      /       |        |        |        \
             CyOrbe::CAbi   CyOrbe::CyKive*  Cyveyl   Cyphys   CyDSP / CyGameSDK
             (C99/C11 ABI)  (Milestone 4)   (GPU)    (Physics) (Audio / Editor)
```

*`CyOrbe::CyKive` is an opt-in target activated automatically once `CyKive::CyKive` (Milestone 5+) is installed.*

## Conventions

Every Cyngine library shares one frame: **+X forward, +Y right, +Z up, left-handed, 1 unit = 1 cm**. Quaternions are `(x, y, z, w)` with the Hamilton product (`a * b` applies `b` first); a transform scales, then rotates, then translates. World transforms are f64 and every result is the same bits on every machine (see [SchedulerAndDeterminism.md](SchedulerAndDeterminism.md)).

## Core Modules

1. **`cyorbe/core/`**:
   - `Entity.h`: 64-bit `EntityId` (`32 idx | 20 gen | 12 flags`) and O(1) `EntityPool`.
   - `Component.h`: deterministic 64-bit `ComponentId`, `TypeInfo` lifecycle function table (trivial, non-trivial, move-only, dynamic C ABI, zero-byte tags; where a value would be copied, an instance or a clone, a move-only component gets its default value), `ComponentRegistry`.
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
   - `Hierarchy.h`: `LocalTransform` / `WorldTransform` (both `cyskalyr::DTransform`, f64) and the topological depth-sorted `Hierarchy` for parallel level-by-level propagation (`world = parentWorld * local`).
4. **`cyorbe/schedule/`**:
   - `Observer.h`: `OnAdd<T>`, `OnRemove<T>`, `OnSet<T>` with immediate and deferred sync-point flushing.
   - `CommandBuffer.h`: per-worker 16 KB block linear arena `ThreadCommandBuffer` + canonical sorted `CommandBufferSet::playback()`.
   - `Phase.h`, `Scheduler.h`: automatic Read/Write conflict DAG grouped into parallel stages across ordered phases.
5. **`cyorbe/world/`**:
   - `Prefab.h`: in-memory hierarchical Prefabs, `InstanceOf` instantiation, local overrides, and automatic propagation.
   - `SectorManager.h`: in-memory sectors (`cyskalyr::SectorCoord`, i64 x 3, `cyskalyr::sectorOf`, 65 536 cm cubes by default) backed by fragmenting `InSector` relations.
   - `World.h`: unified façade + canonical `stateHash64()`. Padding bytes are left out of it; a component that is not trivially copyable counts by its presence only, unless its `ComponentTraits<T>::hash(value, seed)` says more.
6. **`cyorbe/c_api/`**:
   - `cyorbe_c.h`: pure C99/C11 ABI (`CyOrbe::CAbi`) for scripting & FFI hosts.
