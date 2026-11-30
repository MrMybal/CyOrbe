---
id: persistence
title: Persistance, streaming et réplication
description: Enregistrez les données persistantes, chargez les secteurs et gérez les instantanés avec CyKive.
section: Modules optionnels
order: 30
sourceRevision: 2
---

## Activer le module {#setup}

**`CyOrbe::CyKive` est gelé** jusqu'à ce que CyKive fournisse son adaptateur CySkalyr : les `cykive::TypeSchema` de `cyskalyr::DVec3` (`"CySkalyr.DVec3"` : 1 x, 2 y, 3 z), `cyskalyr::DQuat` (`"CySkalyr.DQuat"` : 1 x, 2 y, 3 z, 4 w, `w` = 1,0 par défaut) et `cyskalyr::SectorCoord` (`"CySkalyr.SectorCoord"` : 1 x, 2 y, 3 z), tous en version 1, communs à toutes les bibliothèques Cyngine. Ses sources restent dans le dépôt sans être compilées. CMake lève le gel tout seul dès que le CyKive installé exporte la cible `CyKive::CySkalyr` (CyKive construit avec `CYKIVE_WITH_CYSKALYR`, en-tête `cykive/reflect/CySkalyrAdapters.h`) et qu'une compilation d'essai confirme la forme canonique ; `CyOrbe.FormatBytesRegression` compare alors chaque format aux octets enregistrés avant le gel (`tests/data/format-v2`). D'ici là, `-DCYORBE_ENABLE_CYKIVE=ON` s'arrête avec cette explication, et `AUTO` ne construit que Core et CAbi.

Compilez avec un paquet CyKive installé et `CYORBE_ENABLE_CYKIVE=ON`, puis liez `CyOrbe::CyKive`. Incluez les en-têtes publics nécessaires sous `cyorbe/persistence/`. Core et l'interface C restent utilisables sans ce module. Consultez la [configuration de compilation](doc:build#cykive).

## Enregistrer et sauvegarder les données {#serialization}

Créez un `PersistenceRegistry` et enregistrez les types de composants à sérialiser avec leurs descriptions `cykive::TypeSchema<T>`. Enregistrez les tags séparément. Gardez le registre vivant tant que les sérialiseurs et autres objets le référencent. Les identifiants stables des champs et les versions de schéma font partie du format ; enregistrez les migrations des anciennes données de vos propres composants via `registry.migrations()`. Les documents de monde portent `kWorldFormatVersion` (2 depuis CyOrbe 0.2), les correctifs de surcharges de prefab `kPrefabOverridePatchVersion` (2) et les paquets de réplication un en-tête avec `kReplicationProtocolVersion` (2). Toute autre version, y compris les données de CyOrbe 0.1, est refusée avec `StatusCode::Unsupported` et un message qui la nomme : exportez de nouveau ces données.

`WorldSerializer` fournit les opérations publiques suivantes :

| Opération | Entrée / résultat |
| --- | --- |
| `saveBinary(world, options, remap)` | `Expected<std::vector<uint8_t>>` contenant les octets `.cykive` |
| `loadBinary(bytes, world, options, remap)` | `Status` |
| `saveJson(world, options, remap)` | `Expected<std::string>` |
| `loadJson(text, world, options, remap)` | `Status` |

Vérifiez chaque statut ou résultat avant d'utiliser sa valeur. `WorldLoadOptions::clearWorldBeforeLoad` vaut `true` par défaut. Configurez les limites de chargement pour vos données. `EntityRef` et les relations natives utilisent `EntityRemapContext` pour résoudre les identités sérialisées vers les identifiants d'exécution ; les identifiants transitoires bruts ne sont pas des références portables.

## Ressources de prefabs {#prefab-assets}

La gestion `PrefabAsset` sauvegarde et charge les ressources de prefabs. `saveInstanceOverrides` et `instantiateWithOverrides` utilisent les correctifs différentiels de CyKive pour les surcharges persistantes par champ. Les champs non surchargés peuvent hériter des valeurs d'un prefab mis à jour. Enregistrez les schémas correspondants à la sauvegarde comme au chargement.

## Charger les secteurs de façon asynchrone {#streaming}

Construisez `SectorStreamer` avec un registre et un `ISectorStorageBackend`. `DiskSectorStorage` utilise des fichiers ; `MemorySectorStorage` conserve les blocs en mémoire. Gardez les deux dépendances vivantes pendant l'activité du streamer.

1. Utilisez `saveSector` pour les entités affectées au secteur.
2. Appelez `requestLoadSector(coord)` pour désérialiser dans un monde intermédiaire isolé.
3. Interrogez `isSectorReady`, ou utilisez `waitAll()` lorsqu'un blocage convient.
4. Appelez `mergeReadySectors(targetWorld, sectors, remap)` à un point sûr sur le thread propriétaire du monde et vérifiez le résultat.

Utilisez un contexte de remappage partagé pour résoudre ensemble les références entre secteurs. Le coût de fusion dépend de la charge et du matériel ; l'analyse asynchrone ne supprime pas le coût d'insertion dans le monde actif.

## Réplication et rollback {#replication}

`NetworkReplicator::buildDeltaSnapshot` encode les entités portant `ReplicatedTag` par rapport à un `ReplicationBaseline` et avance cet état de référence. `applyDeltaSnapshot` actualise un monde client et son `ReplicationClientState`. L'hôte doit coordonner les états de référence avec la livraison et les accusés de réception ; cette API ne fournit pas de transport réseau.

`RollbackBuffer` capture les composants de rollback enregistrés sur les entités portant `RollbackStateTag`. Utilisez `captureTick`, `hasTick` et `restoreTick` pour gérer un historique borné. Une nouvelle simulation déterministe exige aussi les mêmes entrées et des systèmes applicatifs déterministes. Le tampon ne restaure ni les moteurs physiques externes, ni les fichiers, ni les états situés hors des données enregistrées du monde.
