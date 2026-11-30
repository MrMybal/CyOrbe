# LWC Sectors, Streaming & Replication

## In-Memory LWC Sectors (`CyOrbe::Core`)

`SectorManager` organizes Large World Coordinates (`cyskalyr::DVec3`, centimetres) into sectors named by `cyskalyr::SectorCoord` (i64 x 3), the definition shared by every Cyngine library (`cyskalyr/lwc/Sectors.h`):

- `worldToSector(pos)` is `cyskalyr::sectorOf(pos, sectorSize)`: `floor(position / size)` per axis, lower faces included; NaN gives 0 and values beyond the i64 range saturate. The default size is `cyskalyr::kDefaultSectorSize`, 65 536 cm (655.36 m): with a power of two every conversion is exact. `sectorOrigin(coord)` is `cyskalyr::sectorOrigin`.
- `syncEntitySectors(world)` updates `InSector` relations canonically in ascending `EntityId::index()` order.
- Because `InSector` is a fragmenting relation, entities are partitioned into sector-specific archetype chunks. Iterating a sector still depends on its matching chunks and entities.
- `unloadSector(world, coord, destroyEntities)` cleanly unloads a sector and optionally destroys its entities.

## Persistence, Async Streaming & Network Replication (`CyOrbe::CyKive`)

> **`CyOrbe::CyKive` is frozen** until CyKive ships its CySkalyr adapter: the `cykive::TypeSchema` of `cyskalyr::DVec3` (`"CySkalyr.DVec3"`: 1 x, 2 y, 3 z), `cyskalyr::DQuat` (`"CySkalyr.DQuat"`: 1 x, 2 y, 3 z, 4 w, `w` = 1.0 by default) and `cyskalyr::SectorCoord` (`"CySkalyr.SectorCoord"`: 1 x, 2 y, 3 z), all version 1, shared by every Cyngine library. Its sources stay in the repository and are not compiled. CMake lifts the freeze by itself once the installed CyKive exports the target `CyKive::CySkalyr` (CyKive built with `CYKIVE_WITH_CYSKALYR`, header `cykive/reflect/CySkalyrAdapters.h`) and a trial compilation confirms the canonical form; `CyOrbe.FormatBytesRegression` then compares every format with the bytes recorded before the freeze (`tests/data/format-v2`). Until then `-DCYORBE_ENABLE_CYKIVE=ON` stops with that explanation, and `AUTO` builds Core and CAbi only.

The opt-in `CyOrbe::CyKive` target links `CyOrbe::Core` with `CyKive::CyKive` (`CyOrbe::Core` and `CyOrbe::CAbi` do not need CyKive):

- **[WorldSerializer.h](../include/cyorbe/persistence/WorldSerializer.h)**:
  - Binary `.cykive` and deterministic human-readable JSON save/load.
  - Built-in `cykive::TypeSchema` specializations for `LocalTransform`, `WorldTransform` (schema version 2, field `translation`), `SectorInfo`, `PersistentId`, `EntityRef`, and `NetworkId`. The schemas of `cyskalyr::DVec3`, `DQuat` and `SectorCoord` they contain come from CyKive's CySkalyr adapter (target `CyKive::CySkalyr`, header `cykive/reflect/CySkalyrAdapters.h`: `CySkalyr.DVec3`, `CySkalyr.DQuat`, `CySkalyr.SectorCoord`), included through the generated `cyorbe/persistence/CyKiveCySkalyrAdapter.h`; CyOrbe never specialises a schema of a `cyskalyr::` type.
  - Documents carry `formatVersion` = `kWorldFormatVersion` (2). Any other version, including the version 1 of CyOrbe 0.1, is refused with `StatusCode::Unsupported`; there is no compatibility reader. Prefab assets and sector files are world documents.
  - Automatic bidirectional `EntityRemapContext` resolution for `EntityRef` fields and `ChildOf` / `InstanceOf` / `InSector` / `InLocalGrid` relations (including cross-sector references).
  - Registered schema migrations (`v1 -> v2 -> ...`) on both `.cykive` and JSON via `CyKive::MigrationRegistry`.
- **[PrefabAsset.h](../include/cyorbe/persistence/PrefabAsset.h)**:
  - Binary `.cykive` Prefab asset save/load.
  - Field-level instance override patches via `CyKive::DeltaCodec` (`saveInstanceOverrides`, `instantiateWithOverrides`) so non-overridden fields inherit future Prefab upgrades automatically. Patches carry `kPrefabOverridePatchVersion` (2); other versions are refused.
- **[SectorStreamer.h](../include/cyorbe/persistence/SectorStreamer.h)**:
  - Pluggable `ISectorStorageBackend` (`DiskSectorStorage` and `MemorySectorStorage`).
  - Asynchronous background deserialization into isolated staging worlds, followed by archetype cloning (`World::cloneEntityFrom`) into the live `World` at a synchronization point. Merge latency depends on the data and hardware; historical measurements are not a latency guarantee.
- **[Replication.h](../include/cyorbe/persistence/Replication.h)**:
  - `NetworkReplicator`: bit-packed Delta-Snapshots (`CyKive::BitWriter` / `BitReader` + `CyKive::DeltaCodec`) for `ReplicatedTag` entities. Every packet starts with `kReplicationPacketMagic` (32 bits) and `kReplicationProtocolVersion` (16 bits, version 2); packets without that header (CyOrbe 0.1) or of another version are refused, so server and clients must run the same protocol version. The host supplies transport and coordinates delivery with the sender's advancing baseline; compression depends on changed data.
  - `RollbackBuffer`: bounded capture/restore for `RollbackStateTag` entities and registered rollback components. Re-simulation also requires identical inputs and deterministic application systems; external state is managed by the host.
