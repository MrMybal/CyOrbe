# Reference bytes of the delta-coded formats, CyOrbe 0.5

Compared byte for byte by `CyOrbe.FormatBytesRegression`, for the fixed scene that also gives
`../format-v2`. Never re-record these files without an explicit decision: a difference means that a
format changed.

| File | Format | Produced through |
| --- | --- | --- |
| `overrides.bin` | prefab override patch (`kPrefabOverridePatchVersion` 2) | `PrefabAsset::saveInstanceOverrides` (CyKive `DeltaCodec`, absolute values) |
| `replication-full.bin` | replication packet, full | `NetworkReplicator::buildDeltaSnapshot` (CyKive `BitStream` + `DeltaCodec`) |
| `replication-delta.bin` | replication packet, delta | same |

## Why they are not those of `format-v2`

CyKive 0.6.0 gives every delta another 32-bit header (a fingerprint of the whole shape of the type),
and the deltas of `encodeDelta`, which the patch uses, hold absolute values: an override keeps its
value on a prefab that changed since. The files of `format-v2` were not re-recorded. They are what
CyOrbe 0.2 to 0.4 wrote, and the test reads them back. The world document, its JSON and the prefab
asset hold no delta: their references are still those of `format-v2`.

## Provenance

Recorded on 2026-12-22, Windows x64 (MSVC, `release`), with CyKive 0.6.0 (`f704258`), CySkalyr 0.12.1
(`b4b8621`) and CySokl 0.5.0 (`b883034`).
