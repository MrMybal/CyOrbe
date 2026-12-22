# Relations, LWC Hierarchies & Prefabs

## First-Class Relations

CyOrbe provides four built-in relations backed by `RelationStore`:

| Relation | Exclusive | `OnDeleteTarget` | Fragmenting | Purpose |
| --- | --- | --- | --- | --- |
| `ChildOf` | Yes | `Cascade` | No | Deep parent/child hierarchies without archetype fragmentation |
| `InstanceOf` | Yes | `Remove` | No | Prefab instantiation and change propagation |
| `InSector` | Yes | `Remove` | Yes | Partitions chunks directly by sector (`cyskalyr::SectorCoord`, i64 x 3) |
| `InLocalGrid` | Yes | `Remove` | Yes | Associates entities with a moving local physics grid (`Cyphys`) |

Custom relations can be registered via `world.registerRelation(stableRelationId("game.Targets"), policy)`.

## LWC Topological Hierarchy Propagation

`Hierarchy` maintains depth-sorted buckets (`levels_[0..maxDepth]`) ordered canonically by `EntityId::index()`:

- Level 0 (roots): `LocalTransform` -> `WorldTransform`.
- Level `d` (`d >= 1`): composes parent `WorldTransform` (`d-1`, finalized & read-only) with child `LocalTransform` in f64: `WorldTransform{parentWorld * local}` (`cyskalyr::DTransform`, the local transform applied first). A non-uniform parent scale with a rotated child would need shear, which a transform cannot hold.
- Each level executes in parallel on `IJobSystem` with zero data races and bit-identical results across thread counts.
- A `WorldTransform` is written, and its chunk column marked as modified, only when its bits change: `Changed<WorldTransform>` sees only what moved. The level pass notes which nodes changed and marks their columns afterwards on the calling thread.

## Prefabs & Overrides

- `world.createPrefab()` creates an entity marked with `EntityFlag::IsPrefab` and `PrefabTag`.
- A `ChildOf` that would make an entity its own ancestor is refused (`addRelation` returns false, nothing changes): detach the child before exchanging it with its parent. A loaded document loses such a relation only, reported in `WorldLoadOptions::refusedRelations`.
- `world.instantiatePrefab(prefab)` clones components/tags and recursively instantiates `ChildOf` sub-hierarchies while attaching `InstanceOf`. A `PersistentId` is never copied (it is who the prefab is): an instance of a prefab that has one receives its own, `0`, which the host or the next save replaces by a new id.
- Mutating a component on an instance marks that `ComponentId` as locally overridden (`world.isOverridden<T>(instance)`).
- Updating a Prefab component propagates automatically to all live instances that have **not** overridden that component. `world.revertOverride<T>(instance)` restores inheritance from the Prefab.
