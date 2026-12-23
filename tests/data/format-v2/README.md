# Reference bytes of the CyOrbe formats, version 2

Compared byte for byte by `CyOrbe.FormatBytesRegression` (`tests/FormatBytesRegression.cpp`), which
builds one fixed scene and writes it in every CyOrbe format. Never re-record these files without an
explicit decision: a difference means that a format changed.

| File | Format | Produced through |
| --- | --- | --- |
| `world.cykive` | world document, binary (`kWorldFormatVersion` 2) | `WorldSerializer::saveBinary` |
| `world.json` | world document, JSON | `WorldSerializer::saveJson` |
| `prefab.cykive` | prefab asset (a world document) | `PrefabAsset::savePrefabBinary` |
| `overrides.bin` | prefab override patch (`kPrefabOverridePatchVersion` 2) | `PrefabAsset::saveInstanceOverrides` (CyKive `DeltaCodec`) |
| `replication-full.bin` | replication packet (`kReplicationProtocolVersion` 2), full | `NetworkReplicator::buildDeltaSnapshot` (CyKive `BitStream` + `DeltaCodec`) |
| `replication-delta.bin` | replication packet, delta | same |

## Provenance

Recorded on 2026-11-30 with:

| Library | Version | Commit |
| --- | --- | --- |
| **CyKive** | **0.3.0**, with its CySkalyr adapter (`CyKive::CySkalyr`, `cykive/reflect/CySkalyrAdapters.h`) | `961880d` |
| CySkalyr | 0.7.0 (0.6.0 and 0.8.0 give the same bytes) | `f8c373b` |
| CySokl | 0.2.0 | `6893421` |

CyOrbe requires CyKive 0.3 or later: the delta encoding of CyKive 0.1 gave other bytes for the
three delta-coded files (`overrides.bin` 164 bytes, `replication-full.bin` 1239, `replication-delta.bin`
349, recorded before `CyOrbe::CyKive` was frozen); the three other files are identical. The schemas of
`cyskalyr::DVec3`, `DQuat` and `SectorCoord` come from CyKive's adapter (`CySkalyr.DVec3`,
`CySkalyr.DQuat`, `CySkalyr.SectorCoord`, version 1).

Verified identical on: Windows x64 (MSVC 19.40: `release`, `asan`, `shared`), Linux x64 (GCC 13.3 and
Clang 18.1, static; GCC shared) and Android arm64-v8a (NDK 27.2, Meta Quest 3, Android 14), with CySkalyr 0.7.0, again with 0.8.0
(`a54eb5f`), and with CySkalyr 0.10.0 (`cb58923`) and CyKive 0.4.0 (`050b05a`).

CyOrbe 0.3.0 — CySokl 0.3.0 (`db9846e`), CySkalyr 0.11.0 (`b4f0ab1`), CyKive 0.4.0 (`027eb99`) — and
CyOrbe 0.3.1 — CySokl 0.3.1 (`b9a4545`), CySkalyr 0.11.1 (`24ba251`), CyKive 0.4.1 (`a972acb`) — give
the same bytes: Windows x64 (MSVC:
`debug`, `release`, `asan`, `shared`, and `trace` in 0.3.1; clang-cl 23.1.7 in Cyngine's four tiers) and Linux x64 (Clang
23.1.7 in Cyngine's four tiers, WSL). The references were not re-recorded.

CyOrbe 0.3.2 — CySokl 0.3.1 (`a2a6c2d`), CySkalyr 0.12.0 (`a1414a4`), CyKive 0.5.0 (`66360a6`) — gives
the same bytes too, on the same configurations (MSVC `debug`, `release`, `asan`, `shared`, `trace`;
Clang 23.1.7 in Cyngine's four tiers on Windows and Linux). The references were not re-recorded.

CyOrbe 0.4.0 — CySokl 0.4.0 (`13c1011`), CySkalyr 0.12.1 (`87ec6dd`), CyKive 0.5.0 (`e0543b7`) — gives
the same bytes too (MSVC `debug`, `release`, `asan`, `shared`, `trace`; Clang 23.1.7 in Cyngine's four
tiers on Windows and Linux, with and without the trace). The references were not re-recorded.

CyOrbe 0.5.0 — CySokl 0.5.0 (`b883034`), CySkalyr 0.12.1 (`b4b8621`), CyKive 0.6.0 (`f704258`) — gives
the same bytes for `world.cykive`, `world.json` and `prefab.cykive`. The three delta-coded files are now
compared with `../format-0.5`; those here are read back as data of 0.2 to 0.4. The references were not
re-recorded.
