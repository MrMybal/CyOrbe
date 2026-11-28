---
id: persistence
title: Persistence, streaming and replication
description: Register persistent data, load sectors and manage snapshots with optional CyKive support.
section: Optional modules
order: 30
revision: 1
---

## Enable the module {#setup}

Build with an installed CyKive package and `CYORBE_ENABLE_CYKIVE=ON`, then link `CyOrbe::CyKive`. Include the specific public headers under `cyorbe/persistence/`. Core and the C interface remain usable without this module. See [build configuration](doc:build#cykive).

## Register and save data {#serialization}

Create a `PersistenceRegistry` and register the component types that need serialization, with their `cykive::TypeSchema<T>` descriptions. Register tags separately. Keep the registry alive for serializers and other objects that reference it. Stable field IDs and schema versions are part of the file format; register migrations for older data through `registry.migrations()`.

`WorldSerializer` provides these public operations:

| Operation | Input / result |
| --- | --- |
| `saveBinary(world, options, remap)` | `Expected<std::vector<uint8_t>>` containing `.cykive` bytes |
| `loadBinary(bytes, world, options, remap)` | `Status` |
| `saveJson(world, options, remap)` | `Expected<std::string>` |
| `loadJson(text, world, options, remap)` | `Status` |

Check each status/result before using its value. `WorldLoadOptions::clearWorldBeforeLoad` defaults to `true`. Configure load limits for your data. `EntityRef` and built-in relations use `EntityRemapContext` to resolve serialized identities to runtime handles; raw transient entity IDs are not portable references.

## Prefab assets {#prefab-assets}

`PrefabAsset` support saves and loads prefab assets. `saveInstanceOverrides` and `instantiateWithOverrides` use CyKive delta patches for field-level persistent overrides. Fields without an override can inherit upgraded prefab values. Register the corresponding schemas on both save and load paths.

## Load sectors asynchronously {#streaming}

Construct `SectorStreamer` with a registry and an `ISectorStorageBackend`. `DiskSectorStorage` uses files; `MemorySectorStorage` stores sector blobs in memory. Keep both dependencies alive while the streamer is active.

1. Use `saveSector` for the entities assigned to a sector.
2. Call `requestLoadSector(coord)` to deserialize into an isolated staging world.
3. Poll `isSectorReady`, or use `waitAll()` when blocking is appropriate.
4. Call `mergeReadySectors(targetWorld, sectors, remap)` at a safe point on the world-owning thread and check the result.

Use a shared remapping context when cross-sector references need to resolve together. Merge time depends on workload and hardware; asynchronous parsing does not remove the live-world merge cost.

## Replication and rollback {#replication}

`NetworkReplicator::buildDeltaSnapshot` encodes entities carrying `ReplicatedTag` relative to a `ReplicationBaseline` and advances that baseline. `applyDeltaSnapshot` updates a client world and its `ReplicationClientState`. The host must coordinate baselines with packet delivery and acknowledgements; this API does not supply a network transport.

`RollbackBuffer` captures registered rollback components on `RollbackStateTag` entities. Use `captureTick`, `hasTick` and `restoreTick` to manage bounded history. Deterministic re-simulation also requires the same inputs and deterministic application systems. The buffer does not restore external physics engines, files or other state outside its registered world data.
