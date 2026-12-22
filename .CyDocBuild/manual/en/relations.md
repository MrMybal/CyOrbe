---
id: relations
title: Relations, hierarchies and prefabs
description: Connect entities, propagate transforms and manage inherited component values.
section: World and data
parent: entities
order: 12
revision: 2
---

## Built-in relations {#relations}

| Relation | Exclusive target | Target deletion | Storage partition |
| --- | --- | --- | --- |
| `ChildOf` | Yes | Cascade to children | No |
| `InstanceOf` | Yes | Remove relation | No |
| `InSector` | Yes | Remove relation | Yes |
| `InLocalGrid` | Yes | Remove relation | Yes |

`world.addRelation<cyorbe::ChildOf>(child, parent)` attaches a child to a parent, and returns `false` when that would make an entity its own ancestor. Custom relations use `stableRelationId("game.Targets")` and `world.registerRelation(id, policy)`. Choose `OnDeleteTarget::Cascade`, `Remove` or `Keep` according to your ownership model. A fragmenting relation participates in storage partitioning; a non-fragmenting relation does not create a distinct component layout for each target.

## Transform hierarchy {#transforms}

Add `LocalTransform` and `WorldTransform` to the relevant entities, connect them with `ChildOf`, then call `world.propagateTransforms(&jobSystem)` after local changes. Root transforms initialize world transforms; each later depth computes `WorldTransform{parentWorld * local}` from the parent's completed world transform. Both components are `cyskalyr::DTransform` (f64 `translation`, `rotation`, `scale`), so positions stay precise in large worlds; a transform scales, then rotates, then translates.

```cpp
const auto parent = world.createEntity();
world.add<cyorbe::LocalTransform>(parent, cyskalyr::DTransform::fromTranslation({1000000.0, 0.0, 0.0}));
world.add<cyorbe::WorldTransform>(parent);
const auto child = world.createEntity();
world.add<cyorbe::LocalTransform>(child, cyskalyr::DTransform::fromTranslation({5.0, 2.0, 0.0}));
world.add<cyorbe::WorldTransform>(child);
world.addRelation<cyorbe::ChildOf>(child, parent);
world.propagateTransforms();
```

The child's world translation is `(1000005, 2, 0)` cm with the default identity rotation and scale. `examples/ParallelSchedulerAndHierarchy.cpp` shows propagation in its dedicated scheduler phase.

## Prefab inheritance {#prefabs}

`world.createPrefab()` creates a prefab entity. Attach its components, then call `world.instantiatePrefab(prefab)` to clone the hierarchy and establish `InstanceOf` relations. An instance never inherits the `PersistentId` of its prefab. Changes to prefab components propagate to live instances that have not overridden those components.

Mutating an instance component marks a local component override. Use `world.isOverridden<T>(instance)` to inspect it and `world.revertOverride<T>(instance)` to restore inheritance. Core's in-memory overrides are component-level. Persistent field-level patches use the optional [PrefabAsset support](doc:persistence#prefab-assets).

## In-memory sectors {#sectors}

`SectorManager` maps world positions to `cyskalyr::SectorCoord` values with `cyskalyr::sectorOf` (cubes of 65 536 cm, 655.36 m, by default; lower faces included). `syncEntitySectors(world)` updates `InSector` relations; `unloadSector(world, coord, destroyEntities)` removes a sector and optionally its hierarchies (`hierarchiesOfSector`: the entities without a parent filed there, with all their descendants). This Core functionality does not save or load files. See [asynchronous streaming](doc:persistence#streaming) for storage-backed sectors.
