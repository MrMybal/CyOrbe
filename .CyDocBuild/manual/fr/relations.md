---
id: relations
title: Relations, hiérarchies et prefabs
description: Reliez les entités, propagez les transformations et gérez les valeurs héritées.
section: Monde et données
parent: entities
order: 12
sourceRevision: 3
---

## Relations natives {#relations}

| Relation | Cible exclusive | Suppression de la cible | Partition du stockage |
| --- | --- | --- | --- |
| `ChildOf` | Oui | Suppression en cascade des enfants | Non |
| `InstanceOf` | Oui | Retrait de la relation | Non |
| `InSector` | Oui | Retrait de la relation | Oui |
| `InLocalGrid` | Oui | Retrait de la relation | Oui |

`world.addRelation<cyorbe::ChildOf>(child, parent)` rattache un enfant à son parent, et rend `false` si une entité devenait ainsi son propre ancêtre. Les relations personnalisées utilisent `stableRelationId("game.Targets")` et `world.registerRelation(id, policy)`. Choisissez `OnDeleteTarget::Cascade`, `Remove` ou `Keep` selon votre modèle de propriété. Une relation fragmentante participe au partitionnement du stockage ; une relation non fragmentante ne crée pas une disposition distincte de composants pour chaque cible.

## Hiérarchie des transformations {#transforms}

Ajoutez `LocalTransform` et `WorldTransform` aux entités concernées, reliez-les par `ChildOf`, puis appelez `world.propagateTransforms(&jobSystem)` après les modifications locales. Les racines initialisent les transformations mondiales ; chaque profondeur suivante calcule `WorldTransform{parentWorld * local}` à partir de la transformation du parent déjà calculée. Les deux composants sont des `cyskalyr::DTransform` (`translation`, `rotation`, `scale` en f64), ce qui garde les positions précises dans les grands mondes ; une transformation applique l'échelle, puis la rotation, puis la translation.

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

La translation mondiale de l'enfant vaut `(1000005, 2, 0)` cm avec la rotation et l'échelle d'identité par défaut. `examples/ParallelSchedulerAndHierarchy.cpp` montre la propagation dans sa phase dédiée de l'ordonnanceur.

## Héritage des prefabs {#prefabs}

`world.createPrefab()` crée une entité prefab. Associez ses composants, puis appelez `world.instantiatePrefab(prefab)` pour cloner sa hiérarchie et établir les relations `InstanceOf`. Une instance n'hérite jamais de la `PersistentId` de son prefab. Les changements des composants du prefab se propagent aux instances vivantes qui n'ont pas surchargé ces composants.

Modifier un composant d'instance marque une surcharge locale du composant. Utilisez `world.isOverridden<T>(instance)` pour l'inspecter et `world.revertOverride<T>(instance)` pour rétablir l'héritage. Les surcharges en mémoire de Core portent sur le composant entier. Les correctifs persistants par champ utilisent la [gestion PrefabAsset](doc:persistence#prefab-assets) optionnelle.

## Secteurs en mémoire {#sectors}

`SectorManager` convertit les positions mondiales en `cyskalyr::SectorCoord` avec `cyskalyr::sectorOf` (cubes de 65 536 cm, soit 655,36 m, par défaut ; faces inférieures incluses). `syncEntitySectors(world)` actualise les relations `InSector` ; `unloadSector(world, coord, destroyEntities)` retire un secteur et éventuellement ses hiérarchies (`hierarchiesOfSector` : les entités sans parent qui y sont classées, avec tous leurs descendants). Cette fonction de Core ne lit ni n'écrit de fichiers. Consultez le [streaming asynchrone](doc:persistence#streaming) pour les secteurs associés à un stockage.
