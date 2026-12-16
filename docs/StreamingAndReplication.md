# LWC Sectors, Streaming & Replication

## In-Memory LWC Sectors (`CyOrbe::Core`)

`SectorManager` organizes Large World Coordinates (`cyskalyr::DVec3`, centimetres) into sectors named by `cyskalyr::SectorCoord` (i64 x 3), the definition shared by every Cyngine library (`cyskalyr/lwc/Sectors.h`):

- `worldToSector(pos)` is `cyskalyr::sectorOf(pos, sectorSize)`: `floor(position / size)` per axis, lower faces included; NaN gives 0 and values beyond the i64 range saturate. The default size is `cyskalyr::kDefaultSectorSize`, 65 536 cm (655.36 m): with a power of two every conversion is exact. `sectorOrigin(coord)` is `cyskalyr::sectorOrigin`.
- `syncEntitySectors(world)` updates `InSector` relations canonically in ascending `EntityId::index()` order.
- Because `InSector` is a fragmenting relation, entities are partitioned into sector-specific archetype chunks. Iterating a sector still depends on its matching chunks and entities.
- `hierarchiesOfSector(world, coord)` is what leaves the world with a sector, and what its file holds: the entities filed under `coord` that have no parent, and all their descendants wherever those are filed (a child is filed by its own position). An entity filed under `coord` whose root is filed elsewhere stays with its parent. Sorted by entity index.
- `unloadSector(world, coord, destroyEntities)` unloads a sector. With `destroyEntities`, it destroys `hierarchiesOfSector(coord)` and returns how many entities that was; the entities that stay with a parent of another sector lose their sector until the next sync. Without, the entities only lose their sector. (Before 0.4.0 it destroyed every entity filed under `coord`, and the `ChildOf` cascade took children filed under another, loaded sector with them: they were in no file.)

## Persistence, Async Streaming & Network Replication (`CyOrbe::CyKive`)

> `CyOrbe::CyKive` requires **CyKive 0.5.0 or later, built with its CySkalyr adapter** (`CYKIVE_WITH_CYSKALYR=ON`: target `CyKive::CySkalyr`, header `cykive/reflect/CySkalyrAdapters.h`). That header holds the only `cykive::TypeSchema` of the CySkalyr types (`CySkalyr.DVec3`, `CySkalyr.DQuat`, `CySkalyr.SectorCoord`, version 1): CyOrbe never specialises one itself. CMake checks the target and the canonical form by a trial compilation; without them `-DCYORBE_ENABLE_CYKIVE=ON` stops with the reason and `AUTO` warns and builds Core and CAbi only. `CyOrbe.FormatBytesRegression` compares every format with `tests/data/format-v2` (recorded with CyKive 0.3.0, the same bytes on Windows, Linux and Android).

The opt-in `CyOrbe::CyKive` target links `CyOrbe::Core` with `CyKive::CyKive` (`CyOrbe::Core` and `CyOrbe::CAbi` do not need CyKive):

- **[WorldSerializer.h](../include/cyorbe/persistence/WorldSerializer.h)**:
  - Binary `.cykive` and deterministic human-readable JSON save/load.
  - Built-in `cykive::TypeSchema` specializations for `LocalTransform`, `WorldTransform` (schema version 2, field `translation`), `SectorInfo`, `PersistentId`, `EntityRef`, and `NetworkId`. The schemas of `cyskalyr::DVec3`, `DQuat` and `SectorCoord` they contain come from CyKive's CySkalyr adapter (target `CyKive::CySkalyr`, header `cykive/reflect/CySkalyrAdapters.h`: `CySkalyr.DVec3`, `CySkalyr.DQuat`, `CySkalyr.SectorCoord`), included by `cyorbe/persistence/WorldSerializer.h`; CyOrbe never specialises a schema of a `cyskalyr::` type.
  - Documents carry `formatVersion` = `kWorldFormatVersion` (2). Any other version, including the version 1 of CyOrbe 0.1, is refused with `StatusCode::Unsupported`; there is no compatibility reader. Prefab assets and sector files are world documents.
  - Automatic bidirectional `EntityRemapContext` resolution for `EntityRef` fields and `ChildOf` / `InstanceOf` / `InSector` / `InLocalGrid` relations (including cross-sector references).
  - Registered schema migrations (`v1 -> v2 -> ...`) on both `.cykive` and JSON via `CyKive::MigrationRegistry`.
- **[PrefabAsset.h](../include/cyorbe/persistence/PrefabAsset.h)**:
  - Binary `.cykive` Prefab asset save/load. The loaded root is the one loaded entity whose parent was not loaded with it; with none or several, the loaded entities are destroyed and `StatusCode::NotFound` is returned.
  - Field-level instance override patches via `CyKive::DeltaCodec` (`saveInstanceOverrides`, `instantiateWithOverrides`) so non-overridden fields inherit future Prefab upgrades automatically. Patches carry `kPrefabOverridePatchVersion` (2); other versions are refused.
- **[SectorStreamer.h](../include/cyorbe/persistence/SectorStreamer.h)**:
  - Pluggable `ISectorStorageBackend` (`DiskSectorStorage` and `MemorySectorStorage`).
  - Asynchronous background deserialization into isolated staging worlds, followed by archetype cloning (`World::cloneEntityFrom`) into the live `World` at a synchronization point. Merge latency depends on the data and hardware; historical measurements are not a latency guarantee.
  - `saveSector` writes `SectorManager::hierarchiesOfSector(coord)`, handed to the serializer as a list (`WorldSaveOptions::entities`): a sector of fifty entities no longer costs a walk through every slot of the world. `DiskSectorStorage` writes `<file>.tmp`, checks the stream once it is closed, then renames it over the sector file: an interrupted write leaves the last good sector in place.
  - `mergeReadySectors` merges every ready sector even when one of them cannot be (a missing or damaged file) and returns the error of the first that failed once the others are in the world. The `EntityRef` fields of the batch are resolved once the whole batch is merged: with the caller's `EntityRemapContext`, to any entity it knows; without one, to the entities of the batch, and a reference that leaves it is left null with its persistent id. `hasReadySector()` tells whether a load waits for the merge.
- **[Replication.h](../include/cyorbe/persistence/Replication.h)**:
  - `NetworkReplicator`: bit-packed Delta-Snapshots (`CyKive::BitWriter` / `BitReader` + `CyKive::DeltaCodec`) for `ReplicatedTag` entities. Every packet starts with `kReplicationPacketMagic` (32 bits) and `kReplicationProtocolVersion` (16 bits, version 2); packets without that header (CyOrbe 0.1) or of another version are refused, so server and clients must run the same protocol version. The host supplies transport and coordinates delivery with the sender's advancing baseline; compression depends on changed data.
  - `RollbackBuffer`: bounded capture/restore for `RollbackStateTag` entities and registered rollback components. Re-simulation also requires identical inputs and deterministic application systems; external state is managed by the host.
