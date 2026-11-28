# LWC Sectors, Streaming & Replication

## In-Memory LWC Sectors (`CyOrbe::Core`)

`SectorManager` organizes Large World Coordinates (`Double3`) into 64-bit integer sectors (`SectorCoord { int64_t x, y, z }`):

- `worldToSector(pos)` derives integer sector coordinates by floor-dividing double-precision positions. Precision remains bounded by the input representation.
- `syncEntitySectors(world)` updates `InSector` relations canonically in ascending `EntityId::index()` order.
- Because `InSector` is a fragmenting relation, entities are partitioned into sector-specific archetype chunks. Iterating a sector still depends on its matching chunks and entities.
- `unloadSector(world, coord, destroyEntities)` cleanly unloads a sector and optionally destroys its entities.

## Persistence, Async Streaming & Network Replication (`CyOrbe::CyKive`)

The opt-in `CyOrbe::CyKive` target links `CyOrbe::Core` with `CyKive::CyKive` while keeping `CyOrbe::Core` and `CyOrbe::CAbi` strictly zero-dependency:

- **[WorldSerializer.h](../include/cyorbe/persistence/WorldSerializer.h)**:
  - Binary `.cykive` and deterministic human-readable JSON save/load.
  - Built-in `cykive::TypeSchema` specializations for `Double3`, `Quat`, `LocalTransform`, `WorldTransform`, `SectorCoord`, `SectorInfo`, `PersistentId`, `EntityRef`, and `NetworkId`.
  - Automatic bidirectional `EntityRemapContext` resolution for `EntityRef` fields and `ChildOf` / `InstanceOf` / `InSector` / `InLocalGrid` relations (including cross-sector references).
  - Registered schema migrations (`v1 -> v2 -> ...`) on both `.cykive` and JSON via `CyKive::MigrationRegistry`.
- **[PrefabAsset.h](../include/cyorbe/persistence/PrefabAsset.h)**:
  - Binary `.cykive` Prefab asset save/load.
  - Field-level instance override patches via `CyKive::DeltaCodec` (`saveInstanceOverrides`, `instantiateWithOverrides`) so non-overridden fields inherit future Prefab upgrades automatically.
- **[SectorStreamer.h](../include/cyorbe/persistence/SectorStreamer.h)**:
  - Pluggable `ISectorStorageBackend` (`DiskSectorStorage` and `MemorySectorStorage`).
  - Asynchronous background deserialization into isolated staging worlds, followed by archetype cloning (`World::cloneEntityFrom`) into the live `World` at a synchronization point. Merge latency depends on the data and hardware; historical measurements are not a latency guarantee.
- **[Replication.h](../include/cyorbe/persistence/Replication.h)**:
  - `NetworkReplicator`: bit-packed Delta-Snapshots (`CyKive::BitWriter` / `BitReader` + `CyKive::DeltaCodec`) for `ReplicatedTag` entities. The host supplies transport and coordinates delivery with the sender's advancing baseline; compression depends on changed data.
  - `RollbackBuffer`: bounded capture/restore for `RollbackStateTag` entities and registered rollback components. Re-simulation also requires identical inputs and deterministic application systems; external state is managed by the host.
