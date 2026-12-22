# CyOrbe — version history

[Français](VERSION.fr.md) · [README](README.md)

The version is defined in `include/cyorbe/core/Version.h`, `src/core/Version.cpp` and `CMakeLists.txt`. While the major version is 0, every minor version may change the API, the ABI and the data formats.

## 0.5.0 — corrections of the audit of 2026-12-22; CySokl 0.5.0, CyKive 0.6.0

Built and validated against the latest commit of each dependency: **CySokl 0.5.0** (`065c09a`), **CySkalyr 0.12.1** (`b4b8621`), **CyKive 0.6.0** (`1074dc8`). `find_package` and the installed package now ask for CySokl 0.5.0 themselves (CySkalyr 0.12.1 asks for 0.4.0 only) and for CyKive 0.6.0.

**Bytes that change** with CyKive 0.6.0: the prefab override patch and the replication packets (another delta header; the overrides hold absolute values, so an instance keeps its value on a prefab that changed since). Patches saved by CyOrbe 0.2 to 0.4 are still read. World documents, their JSON and prefab assets keep the bytes of `tests/data/format-v2`, which was not re-recorded; the three delta-coded references are now in `tests/data/format-0.5`.

### Changes

- **Build scripts: the packages just built are the ones linked.** CMake keeps the directory of each package in the cache of a build directory and looks there first: `build/release`, configured once with the prefix of `../CySokl`, linked CySokl 0.4.0 under the headers of 0.5.0. `scripts/build.py` and `scripts/validate.py` forget these entries at every configuration.
- **B1. `World::add` reads its arguments before it moves the entity** (`World.h`, `World.cpp`). `world.add<Health>(a, world.get<Bar>(a)->value)` gave `a` the value of another entity: the entity left its row, which the last one of the chunk took, and the argument was read afterwards. The component is now built first, then moved into its slot. `addRaw` (command buffers, prefabs, C ABI) copies its initial value before the move too, and accepts the address of the component it replaces. Pointers and references into the chunks are still invalidated by `add`: only the arguments of the call are safe.
- **B2. Observers may change the entity they are told about** (`Observer.cpp`, `World.cpp`). An `onAdd<T>` that added another component moved the entity; the next callbacks, `OnSet` and the caller of `add` kept the old address, and wrote into a freed row or into another entity. The component is found again before each callback and before `add` / `addRaw` return. A callback is no longer called for a component that an earlier one removed; `add` then returns a slot of the world that belongs to no entity, `addRaw` returns `nullptr`. Deferred observers and `OnRemove` follow the same rule. API: `ObserverRegistry::trigger` returns whether a callback ran.
- **B3. A system that reads `Changed<T>` since its last run no longer misses writes** (`Scheduler.cpp`). The world tick advanced once per `Scheduler::run`; a write made after the reader at the same tick (a later phase, the deferred commands, an observer, the host between two runs) was never seen. The tick now also advances after each stage that has systems, before the playback of its commands. The marks of the systems start again from 0 when the world is cleared or loaded, when its tick goes back, or when the scheduler runs on another world: they used to be ahead of the new content, which stayed invisible. API: `World::contentId()`. **Results:** `World::currentTick()` grows faster than the number of runs, so the `worldTick` written in a save differs; `stateHash64` does not contain it and is unchanged.
- **B4. `RollbackBuffer::restoreTick` restores the captured state, or says that it cannot** (`Replication.cpp`). A captured entity that was destroyed since was skipped, one attached to an entity born after the capture was destroyed with it, and the answer was a success. Destroyed entities are now created again under their id; links newer than the capture are removed before the newer entities go; the flags, every relation (it was `ChildOf` only) and the list of the components customized on a prefab instance are part of the state. When the state cannot be put back (the place or the parent of a captured entity belongs to an entity that is not under rollback), the restore returns `InvalidState` and leaves the world as it is; it returned a success. `captureTick` returns `Unsupported` for a rollback component whose codec cannot copy it. API: `EntityPool::createAt`, `World::restoreEntity`, `PrefabManager::overriddenComponents` / `setOverriddenComponents`; `EntityPool::destroy` is no longer `noexcept`.
- **B5. Relations that leave their sector survive an unload and a reload** (`SectorStreamer.cpp`, `WorldSerializer.cpp`). The merge copied only the relations whose target is in the same file: every prefab instance lost `InstanceOf` at its first reload, and a relation to an entity of another sector was lost, without an error; the next save made it final. They are now made with the entity that the `EntityRemapContext` or a `PersistentId` names, wait in `SectorStreamer::pendingRelations()` while it is not loaded, and are saved with their source until then. A relation from an entity that stays to one that leaves with its sector is made again when it comes back. **Behaviour:** `saveSector` (and `unloadSector` with a save) returns `InvalidState` and changes nothing when the target of such a relation has no `PersistentId` and no table is given. API: `UnresolvedRelation`, `UnsavedRelation`, `WorldSaveOptions::unresolvedRelations` / `unsavedRelations`, `WorldLoadOptions::unresolvedRelations`. **Files:** same format; with a table, relations to entities outside of the document are now written. Relations lost by earlier saves are not in the files: save again from the source.
- **B6. The references of a sector never name an entity of another file by accident** (`SectorStreamer.cpp`, `WorldSerializer.cpp`). Without a table the entities that have no `PersistentId` are numbered from 1 in each file; merged together, two sectors shared these numbers and an `EntityRef` of the first named an entity of the second. The ids of a file are now looked up in that file first; only a `PersistentId`, or the ids of the caller's table, name an entity in another. Found beside it: an id written without a table for an entity outside of the document was either a number that means nothing or a `PersistentId` that an entity of the document had received as its automatic number. The first is now 0 (the reference is null), the automatic numbers skip the second. A merge no longer takes an id of the caller's table away from a live entity. API: `EntityRemapContext::setFallback`, `stopAssigningIds`, `reserveId`.
- **B8. What is customized on a prefab instance survives a save** (`WorldSerializer.cpp`, `SectorStreamer.cpp`). The list of the customized components was never written, and the values were loaded before the link to the prefab: after a load the next change of the prefab replaced every value set on its instances. The list is saved with the entity, in both formats and through sectors (removed components included). The resolution of the `EntityRef` fields no longer marks them as customized either. **Files:** `formatVersion` stays 2; an instance that has customized components carries one more record (`cyorbe.PrefabOverrides` in `.cykive`, `prefabOverrides` in JSON), which earlier versions skip; every other document keeps its bytes. Scenes saved before have no list: save them again from the running scene or the source, or the next change of a prefab replaces the values of their instances.
- **B9. A component that can be moved but not copied is never left without a value** (`Component.h`, `World.cpp`, `Prefab.cpp`, `CommandBuffer.cpp`). `instantiatePrefab`, `cloneEntityFrom`, `addRaw` and the deferred commands reserved the slot, did not construct it, and its destructor ran later on whatever bytes were there. An instance and a clone now get the default value of such a component (or go without it when its type has none), `addRaw` refuses it and leaves the entity as it was, and a command moves the value it owns into the world: `ThreadCommandBuffer::addComponent` works with these types, and no longer copies the others. API: `World::addRawMoved`, `TypeInfo::canCopy` / `canConstructDefault`.
- **B10. Two types that share a component name are never mixed** (`Component.h`, `Component.cpp`, `CommandBuffer.h`, `World.h`). The compiler gives the types of anonymous namespaces the same name in every source file: `Data{float}` of one file and `Data{double[8]}` of another were one component, and the second wrote 64 bytes in columns of 4. Registering the second type in a world now stops the program with a message that names both (`CY_PANIC`), whatever way it comes in: `add`, a deferred command, a clone, a load. Reading does not stop: `has`, `get` and queries answer that the entity does not have the other type. The remedy is a name of its own, `ComponentTraits<T>::kCustomName`. **To check in your code:** a program that has such a pair now stops where it corrupted its memory. The same guard holds for components saved under one name (`PersistenceRegistry::registerCodec`). In C, `cyorbe_component_register` returns `CYORBE_COMPONENT_NULL` for a known name with another size. Also fixed: the slots that `add<T>` returns for an entity that is not alive could be shared by two types under `/GL` + `/OPT:ICF`. API: `TypeInfo::cppType`, `ComponentRegistry::accepts`.
- **B11. A component type has one name** (`Component.h`, `World.h`). `registerComponent<T>("name")` gave the type another id in the world than the one the deferred commands, the scheduler and the saves use: `setComponent<T>` through a command wrote a second, hidden component. **API:** the parameter is gone from `World::registerComponent`, `ComponentRegistry::registerComponent` and `TypeInfo::make`; code that gave a name no longer compiles, and gives it with `ComponentTraits<T>::kCustomName` instead.
- **B12. OnRemove callbacks may remove components and destroy entities** (`World.cpp`, `Entity.h`). `destroyEntity` went through a copy of the list of components: one that a callback had removed on the way got a second `OnRemove`, with a null pointer that the typed callback read. And a callback that destroyed the entity it was called for (or its parent, whose destruction had brought it there) went round without end; so did `remove<T>` from `OnRemove<T>`. Each component is now told once, `destroyEntity` returns false for an entity that is being destroyed, `remove` returns false for a component that is being removed, and `addRelation` refuses an entity that is being destroyed: the relation outlived it.
- **B13. An entity is never its own ancestor** (`Relations.cpp`). `addRelation<ChildOf>` accepted a cycle (an editor that drops a parent on its child): the transforms of the entities went further at each step, and instantiating such a prefab did not end. It is refused, by every way in: `addRelation` returns false and nothing changes. The check costs nothing to an entity without children, and a walk up from the new parent to the others. **To check in your code:** exchanging a parent and its child takes detaching the child first. A file that holds a cycle loads without the relation that closes it, which `WorldLoadOptions::refusedRelations` receives (new). `RollbackBuffer::restoreTick` answers `InvalidState`, the world untouched, when an entity that is not under rollback would close one.
- **B14. `stateHash64` no longer depends on padding** (`Component.h`, `Padding.h`). The hash took the bytes of a component as they are, those between its fields included: two equal worlds could give two hashes, a false desynchronisation between two machines. The padding is left out (MSVC, GCC and Clang, the NDK included; on Clang for the types that have a constexpr default value). And a component that is not trivially copyable was not in the hash, without a word: its presence is all that counts, unless `ComponentTraits<T>::hash(value, seed)` says how to hash it (new), and `TypeInfo::canHash` tells. **Results:** the hash of a world changes only where it has components with padding.
- **O1. Threads without a task sleep** (`JobSystem.cpp`). A thread of `WorkStealingJobSystem` went round as long as a task was running anywhere, and so did the caller at the end of a batch: two tasks of 300 ms on 8 threads took 1,453 ms of processor, and take almost none now. Batches are as fast as before.
- **A1. What the engine's copy had, in the library** (World, Scheduler). `World::takeContent()` / `putContent()` set the content of a world aside and bring it back as it was, for a load that may be refused. `World::unregisterComponent`, `ComponentRegistry::unregisterComponent` and `Scheduler::removeSystem` / `activeSystemCount` let a module be compiled again while the host runs. Beyond the copy: `contentId()` comes back with the content, the handles of observers given in between are not given again, and the command buffers and the world let go of what they kept of a forgotten type (`CommandBufferSet::forgetTypes` for a host that has its own buffers): its functions are in code that is unloaded.
- **C1. A load that fails leaves nothing half loaded** (`WorldSerializer.cpp`). A component that could not be read stopped `loadBinary` / `loadJson` with part of the document in the world. The world is then empty (`clearWorldBeforeLoad`), or without the entities of the document; a document that cannot be read at all leaves it as it was. `World::takeContent` keeps the previous content for the host that wants it back.
- **C2. A tag that became a component with data, in files saved before** (`WorldSerializer.h`, `World.cpp`). The entities that had the tag made the load read a value through a null pointer. The component has its default value; the other way round, the entity gets the tag, in JSON as in binary. `World::addTagRaw` refuses the id of a component with data: it was added without a value.
- **C3. The component types a load does not know are named** (`WorldLoadOptions::unknownTypes`, `SectorStreamer::unknownTypes()`). They were left out without a word, and the next save lost them for good.
- **C4. A NaN keeps its bits** in binary saves, sectors, prefab patches and replication. All were written as one NaN, and the state read back did not hash as the one saved. **Files:** the bytes change only where a component holds a NaN other than the canonical one; JSON has one NaN.

## 0.4.0 — eight defects found by Cyngine; CySokl 0.4.0, CySkalyr 0.12.1

Built and validated against the latest commit of each dependency: **CySokl 0.4.0** (`19bd887`), **CySkalyr 0.12.1** (`87ec6dd`), **CyKive 0.5.0** (`e0543b7`) and, for the optional trace, **CyInsightLib 0.1.1** (`bc84472`, tag `v0.1.1`). The bytes of the six formats of `tests/data/format-v2` are unchanged (the references were not re-recorded).

### Fixes (reported by Cyngine, second handoff of 2026-12-13)

- **A stale handle no longer removes a relation** (`src/storage/Relations.cpp`, `src/world/World.cpp`). Relations compared targets by index alone: removing a relation through a handle of a destroyed entity removed the relation of the entity that took its slot since. The store compares the whole identity (index and generation), and `World::removeRelation` refuses a source or a target that is not alive.
- **`Read<Tag>` and `Write<Tag>` no longer compile** (`include/cyorbe/query/Query.h`). A tag has no column: the query looked for one, found none and indexed the chunk with `UINT32_MAX`. A `static_assert` says to filter with `With<Tag>`.
- **Propagation marks only what moved** (`src/query/Hierarchy.cpp`). Every chunk of `WorldTransform` was marked as modified at every step, so `Changed<WorldTransform>` saw the whole world move; and in the level pass two workers on two rows of one chunk wrote the same tick word at the same time. A world transform is now written and marked only when its bits change; the workers note one byte per node and the columns are marked afterwards on the calling thread. The values are those of 0.3.2.
- **A sector leaves with its hierarchies** (`SectorManager::hierarchiesOfSector`, new). Unloading a sector destroyed the entities filed under it one by one: the children of its hierarchies filed under another, loaded sector went with them (`ChildOf` cascade) and were in no file. What a sector's file holds and what `unloadSector` destroys is now the same: the entities filed under the sector that have no parent, and all their descendants. An entity filed there whose root is elsewhere stays with its parent and loses its sector until the next sync. **This changes what a sector file contains** when a hierarchy crosses sectors.
- **Saving a sector no longer walks the whole world** (`WorldSaveOptions::entities`, `EntityRemapContext::boundEntities()`, new). The caller can give the list of entities to save; the bytes are those the same filter gives.
- **Sector streaming** (`src/persistence/SectorStreamer.cpp`): a sector file is written to `<file>.tmp`, checked once closed, then renamed over the file (an interrupted write left a partial sector); every ready sector of a batch is merged even when one fails, and the first error is returned at the end (the others were dropped, their requests lost); the `EntityRef` fields are resolved once the whole batch is merged, with a table of its own when the caller gives none (without a table they kept the index of the staging world, which names another entity or none); new `hasReadySector()`.
- **The root of a loaded prefab is found by what it is** (`src/persistence/PrefabAsset.cpp`): the one loaded entity whose parent was not loaded with it. It was the entity of persistent id 1: a prefab whose root carried another id was refused and its entities left in the world. With no root or several, the loaded entities are destroyed and `NotFound` is returned.
- **An instance never inherits the `PersistentId` of its prefab** (`src/world/Prefab.cpp`): two entities were saved under one id. An instance of a prefab that has one receives its own, `0`, which the host or the next save replaces. `CyOrbe::Core` names the component by `kPersistentIdComponentId` (`cyorbe/world/Prefab.h`), checked against `PersistentId` in `cyorbe/persistence/WorldSerializer.h`.

### Build

- `find_package(CySkalyr 0.12.1)`, which brings CySokl 0.4.0; the installed package asks for the same through `find_dependency`, and `scripts/deps.py` and `CyOrbe.CySkalyrLink` check both, patch number included. CySkalyr 0.12.1 has the sources of 0.12.0; CySokl's shared library is now SOVERSION 0.4, so a host that links the shared CySokl ships its 0.4 runtime with CyOrbe.
- New tests: `CyOrbe.TagColumnAccess` (control) and `CyOrbe.TagColumnReadRejected` / `CyOrbe.TagColumnWriteRejected` (the build must stop on the `static_assert`); new cases in `CyOrbe.RelationsPrefabRegression` (stale handles, marking) and `CyOrbe.CyKivePersistenceRegression` (sector hierarchies, batches and references, atomic file, prefab root and instance ids, `WorldSaveOptions::entities`).
- Unchanged on purpose: without a background runner, a sector load still runs on a thread of CyOrbe's own (Cyngine's copy runs it on the calling thread); `World::clear()` still starts the generations again at 1.

## 0.3.2 — CySkalyr 0.12.0 and CyKive 0.5.0

Built and validated against the latest commit of each dependency: **CySkalyr 0.12.0** (`a1414a4`), **CySokl 0.3.1** (`a2a6c2d`), **CyKive 0.5.0** (`66360a6`) and, for the optional trace, **CyInsightLib 0.1.1** (`bc84472`, tag `v0.1.1`). The CySokl commit carries the same sources as `b9a4545`, validated with 0.3.1 (its history was rewritten). No interface change, no result change: the bytes of the six formats of `tests/data/format-v2` and the determinism fingerprints are those of 0.3.1.

- The requirements follow them: `find_package(CySkalyr 0.12.0)` and, for `CyOrbe::CyKive`, `find_package(CyKive 0.5.0)`; the installed package asks for the same versions through `find_dependency`. CySkalyr 0.12.0 gives the bits of 0.11 and adds types (`Vec3A`, `Vec3Wide`, `Mat3Wide`) that CyOrbe does not use yet; its shared library's SOVERSION is now 0.12: a host that links the shared CySkalyr ships its 0.12 runtime with CyOrbe.
- CyKive 0.5.0 adds the schema `CySkalyr.Vec3A` to its CySkalyr adapter and keeps the bytes of the 43 others; CyOrbe stores no `Vec3A`, so its formats do not change.
- The official prefixes `build/install` (Windows x64, release) and `build/install/android-arm64` were reinstalled through the verified staging, beside the prefixes of CySkalyr 0.12.0 and CyKive 0.5.0.

## 0.3.1 — CySokl 0.3.1, CySkalyr 0.11.1, CyKive 0.4.1 and CyInsightLib 0.1.1

Built and validated against the latest commit of each dependency: **CySokl 0.3.1** (`b9a4545`), **CySkalyr 0.11.1** (`24ba251`), **CyKive 0.4.1** (`a972acb`) and, for the optional trace, **CyInsightLib 0.1.1** (`bc84472`, tag `v0.1.1`). No interface change, no result change: the bytes of the six formats of `tests/data/format-v2` and the determinism fingerprints are those of 0.3.0.

- The requirements follow them: `find_package(CySkalyr 0.11.1)` (which brings CySokl 0.3.1), `find_package(CyKive 0.4.1)` for `CyOrbe::CyKive`, and `find_package(CyInsightLib 0.1.1)` with `CYORBE_TRACE=ON`; the installed package asks for the same versions through `find_dependency`. `scripts/deps.py` and the tests compare the patch number too.
- The trace fetches CyInsightLib from its public repository at `bc844721f2c1be0d037cc506be4f7d0d921329a4` (v0.1.1, which adds script functions, explicit scopes and coroutine tracks; CyOrbe's instrumentation uses it unchanged).
- Fix: on Windows, the shared runtimes (CySokl and CySkalyr in the shared variant, the trace runtime) are copied beside the executables once, through one target. A copy per executable let parallel links write the same DLL at the same time, and `CyOrbeShutdownAllocationTests` had no copy of its own (it ran only because the other executables had copied the DLLs first).
- `scripts/validate_cyngine.py --cyinsight-source <CyInsightLib checkout>` runs the tiers Debug, Development and Test with `CYORBE_TRACE=ON`, as the engine does.
- The official prefixes `build/install` (Windows x64, release) and `build/install/android-arm64` were reinstalled through the verified staging.

## 0.3.0 — validated against the latest CySokl, CySkalyr and CyKive; three defects found by Cyngine

Built and validated against the latest commit of each dependency: **CySokl 0.3.0** (`db9846e`), **CySkalyr 0.11.0** (`b4f0ab1`) and **CyKive 0.4.0** (`027eb99`). The requirements follow them: `find_package(CySkalyr 0.11)` (which brings CySokl 0.3) and, for `CyOrbe::CyKive`, `find_package(CyKive 0.4)` with its CySkalyr adapter. The bytes of the six formats of `tests/data/format-v2` and the determinism fingerprints are unchanged.

### Fixes

- **Roots born after the last change of a `ChildOf` edge receive their world transform** (`src/query/Hierarchy.cpp`). The hierarchy levels are rebuilt only when a `ChildOf` edge changes, and the roots were taken from level 0: a root created since then kept its `WorldTransform` at the origin, while a world loaded from a save (levels rebuilt) placed it. The roots are now found chunk by chunk, from the archetypes that have both transforms. **This changes a result**: the `WorldTransform` of such a root is now its `LocalTransform`, as for any other root.
- **The tick of a world document is read back** (`WorldSerializer::loadBinary` / `loadJson`, with `clearWorldBeforeLoad`): saving a world that was just loaded gives the same bytes. New `World::setCurrentTick(tick)`.
- **No allocation is kept until the process ends.** `ThreadCommandBuffer` kept the description of each deferred component type (a `TypeInfo` and its name) in a function-local static; each buffer holds them now. `World::add<T>()` on an entity that is not alive returned a function-local static `T`; the value now goes to a slot of the world, destroyed with it. A host that counts its memory at exit (Cyngine) found 160 bytes in 5 blocks.
- **An automatic persistent id no longer takes the value of a `PersistentId`.** A save bound the entities in index order: an entity without `PersistentId` met before an entity whose `PersistentId` was the next free value received that value too, and a relation to one was read back as a relation to the other (an `InSector` pointed at a ship instead of its sector). The entities that carry a `PersistentId` are now bound first. A document whose automatic ids met no explicit id is unchanged.

### Speed (no change in results)

- `RelationPolicy::unorderedSources`: a source leaves its target in constant time (swap with the last) instead of a walk through all the sources; on for `InSector` and `InLocalGrid`, whose `sources()` are now in no particular order.
- `World::addRelation`: changing the target of an exclusive relation that splits archetypes moves the entity once instead of twice.
- `parallelEachChunk`: batches of about 1,000 rows instead of one chunk; under 4,096 rows everything runs on the calling thread. The batches depend on the chunks only, never on the number of threads.
- `Hierarchy::propagateTransforms`: levels 1 and up reach a node and its parent through their location and a per-archetype column table instead of four lookups per child; parallel from 1,024 nodes.

### Additions

- `RelationStore::forEachOutgoing(fn)` and `RelationStore::looseEdgeCount()` (edges that are neither `ChildOf` nor `InSector`).
- `SectorManager::rebuild(world)`: learns the sectors of a world loaded from a save.
- `Hierarchy::levelParents(depth)`: the parent of each entity of a level, in the same order.
- `SectorStreamer::setBackgroundRunner(runner)`: a sector load is handed to the host as a task and CyOrbe creates no thread; without a runner the load runs on a thread of CyOrbe's own, as before.
- `CYORBE_TRACE_ENABLED` follows `CYINSIGHTLIB_ENABLED` when it is not defined.

### Build

- `scripts/deps.py` builds CySokl, CySkalyr **and CyKive** from the latest commit of their checkouts for **every** preset (Debug runtime, AddressSanitizer, shared), into `build/deps/`; the installed packages of the sibling checkouts are no longer used. `build.py` and `validate.py` always build `CyOrbe::CyKive` (the `debug` preset too); `validate.py` prints the revision of each dependency.
- `CYORBE_CYNGINE_STRICT` / `CYORBE_CYNGINE_TIER` reproduce Cyngine's compiler options and its four tiers; `scripts/validate_cyngine.py` runs them with the engine's Clang 23.1.7 on Windows and in WSL. Under clang-cl, CyOrbe no longer passes `/fp:precise` next to `-ffp-contract=off` (Clang 23 rejects the pair). `docs/BuildManifest.md` lists what a build system other than CMake must know.
- New suite `CyOrbe.ShutdownAllocationRegression`: replaces the global `operator new`, exercises worlds, schedulers, command buffers and job systems, and checks that no heap block is left.

## 0.2.2 — a prefix made only of the repository's files

- The installed prefix no longer contains `cyorbe/persistence/CyKiveCySkalyrAdapter.h`. This header was generated by CMake from `cmake/CyKiveCySkalyrAdapter.h.in`, a remnant of the provisional mechanism that let the name of CyKive's adapter header vary; it only included `<cykive/reflect/CySkalyrAdapters.h>`. `cyorbe/persistence/WorldSerializer.h` now includes CyKive's header directly. Code that included `cyorbe/persistence/CyKiveCySkalyrAdapter.h` includes `<cykive/reflect/CySkalyrAdapters.h>` instead. No result, format or ABI changes.
- `scripts/install_prefix.py` installs a prefix beside the old one (`build/staging/`), checks it, then replaces the prefix file by file and removes the stale files; a prefix nested in another (`build/install/android-arm64`) is left alone. The check refuses a prefix with any file that does not come from the repository: headers and documentation identical to the files tracked by git under `include/cyorbe/` and `Documentation/` (and none of them missing), package files generated from `cmake/CyOrbeConfig.cmake.in` with the version of `CMakeLists.txt`, and only the libraries named by the exported targets. `validate.py --install-release` and `build_android.py` install through it.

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
