---
id: persistence
title: Persistence, streaming and replication
description: Register persistent data, load sectors and manage snapshots with optional CyKive support.
section: Optional modules
order: 30
revision: 3
---

## Enable the module {#setup}

`CyOrbe::CyKive` requires **CyKive 0.6.0 or later, built with its CySkalyr adapter** (`CYKIVE_WITH_CYSKALYR=ON`: target `CyKive::CySkalyr`, header `cykive/reflect/CySkalyrAdapters.h`). That header holds the only `cykive::TypeSchema` of the CySkalyr types (`CySkalyr.DVec3`, `CySkalyr.DQuat`, `CySkalyr.SectorCoord`, version 1): CyOrbe never specialises one itself. CMake checks the target and the canonical form by a trial compilation; without them `-DCYORBE_ENABLE_CYKIVE=ON` stops with the reason and `AUTO` warns and builds Core and CAbi only. `CyOrbe.FormatBytesRegression` compares world documents and prefab assets with `tests/data/format-v2` (recorded with CyKive 0.3.0), prefab patches and replication packets with `tests/data/format-0.5` (CyKive 0.6.0).

Build with an installed CyKive package and `CYORBE_ENABLE_CYKIVE=ON`, then link `CyOrbe::CyKive`. Include the specific public headers under `cyorbe/persistence/`. Core and the C interface remain usable without this module. See [build configuration](doc:build#cykive).

## Register and save data {#serialization}

Create a `PersistenceRegistry` and register the component types that need serialization, with their `cykive::TypeSchema<T>` descriptions. Register tags separately. Keep the registry alive for serializers and other objects that reference it. Stable field IDs and schema versions are part of the file format; register migrations for older data of your own components through `registry.migrations()`. World documents carry `kWorldFormatVersion` (2 since CyOrbe 0.2), prefab override patches `kPrefabOverridePatchVersion` (2) and replication packets a header with `kReplicationProtocolVersion` (2; 4 when a tag is registered as replicated, 3 for the [replica of a whole world](doc:persistence#replication)). Any other version, including the data of CyOrbe 0.1, is refused with `StatusCode::Unsupported` and a message that names it: export such data again.

`WorldSerializer` provides these public operations:

| Operation | Input / result |
| --- | --- |
| `saveBinary(world, options, remap)` | `Expected<std::vector<uint8_t>>` containing `.cykive` bytes |
| `loadBinary(bytes, world, options, remap)` | `Status` |
| `saveJson(world, options, remap)` | `Expected<std::string>` |
| `loadJson(text, world, options, remap)` | `Status` |

Check each status/result before using its value. `WorldLoadOptions::clearWorldBeforeLoad` defaults to `true`. Configure load limits for your data. `EntityRef` and built-in relations use `EntityRemapContext` to resolve serialized identities to runtime handles; raw transient entity IDs are not portable references.

A load that fails leaves nothing half loaded: the world is empty with `clearWorldBeforeLoad`, without the entities of the document otherwise. To get the previous content back, set it aside with `World::takeContent()` and return it with `putContent()`. Component types that the registry does not know are left out; `WorldLoadOptions::unknownTypes` receives their names, so that you can refuse to save over the document. A load that clears the world also removes its observers: subscribe again after it. With `clearWorldBeforeLoad = false` they stay, and are called at the end of the load, when the entities are linked and their references resolved.

## Prefab assets {#prefab-assets}

`PrefabAsset` support saves and loads prefab assets; the loaded root is the entity whose parent was not loaded with it. `saveInstanceOverrides` and `instantiateWithOverrides` use CyKive delta patches for field-level persistent overrides. Fields without an override can inherit upgraded prefab values. Register the corresponding schemas on both save and load paths.

## Load sectors asynchronously {#streaming}

Construct `SectorStreamer` with a registry and an `ISectorStorageBackend`. `DiskSectorStorage` uses files; `MemorySectorStorage` stores sector blobs in memory. Keep both dependencies alive while the streamer is active.

1. Use `saveSector` to write a sector: its root entities and all their descendants, wherever those are filed. A disk file is replaced in one step.
2. Call `requestLoadSector(coord)` to deserialize into an isolated staging world.
3. Poll `isSectorReady`, or use `waitAll()` when blocking is appropriate.
4. Call `mergeReadySectors(targetWorld, sectors, remap)` at a safe point on the world-owning thread and check the result. Every ready sector is merged; an error names the first sector that failed. A sector whose entities are in the world already gives `AlreadyExists` and is left as it is: unload it first. The call ends with the `onAdd`, then `onSet` observers of the merged components, once the whole batch is in the world with its relations and references: create GPU and physics objects there, and release them in `onRemove`, which unloading calls.

Relations that leave a sector, such as the link of an instance to its prefab, need a name for their target: a `PersistentId` component, or a remapping context that you keep for the whole session. Without either, `saveSector` returns an error and writes nothing. A relation whose target is not loaded yet waits in `pendingRelations()` until it is.

References between the entities of one merged batch resolve on their own; pass a shared remapping context, with the live entities bound in it, when references leave the batch. Merge time depends on workload and hardware; asynchronous parsing does not remove the live-world merge cost.

## Replication and rollback {#replication}

`NetworkReplicator::buildDeltaSnapshot` encodes entities carrying `ReplicatedTag` relative to a `ReplicationBaseline` and advances that baseline. `applyDeltaSnapshot` updates a client world and its `ReplicationClientState`. It calls `onRemove` at once, and `onAdd` and `onSet` once the whole packet is in the world, with the received values: `onSet` for each component the packet changes. The host must coordinate baselines with packet delivery and acknowledgements; this API does not supply a network transport.

Components and tags are replicated when they are registered with `replicated = true`. With `NetworkReplicator(registry, ReplicationScope::WholeWorld)` the packets carry every entity that has a `PersistentId`, with all its registered components, tags and relations: the replica is the same world, except for the flags of the entities and the list of what is customized on prefab instances. Both sides use the same scope and the same registry.

`RollbackBuffer` captures registered rollback components on `RollbackStateTag` entities. Use `captureTick`, `hasTick` and `restoreTick` to manage bounded history. A restore gives back the entities that existed, under the same ids, with their flags, relations and rollback components; it returns an error and changes nothing when that is not possible, for instance when the parent of a captured entity did not carry `RollbackStateTag` and was destroyed. Components not registered for rollback are not given back to an entity that had been destroyed. Deterministic re-simulation also requires the same inputs and deterministic application systems. The buffer does not restore external physics engines, files or other state outside its registered world data.
