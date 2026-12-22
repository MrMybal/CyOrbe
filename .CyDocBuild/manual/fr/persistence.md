---
id: persistence
title: Persistance, streaming et réplication
description: Enregistrez les données persistantes, chargez les secteurs et gérez les instantanés avec CyKive.
section: Modules optionnels
order: 30
sourceRevision: 2
---

## Activer le module {#setup}

`CyOrbe::CyKive` exige **CyKive 0.5.0 ou ultérieur, construit avec son adaptateur CySkalyr** (`CYKIVE_WITH_CYSKALYR=ON` : cible `CyKive::CySkalyr`, en-tête `cykive/reflect/CySkalyrAdapters.h`). Cet en-tête contient les seuls `cykive::TypeSchema` des types CySkalyr (`CySkalyr.DVec3`, `CySkalyr.DQuat`, `CySkalyr.SectorCoord`, version 1) : CyOrbe n'en spécialise jamais lui-même. CMake vérifie la cible et la forme canonique par une compilation d'essai ; sans elles, `-DCYORBE_ENABLE_CYKIVE=ON` s'arrête en donnant la raison et `AUTO` avertit et ne construit que Core et CAbi. `CyOrbe.FormatBytesRegression` compare chaque format à `tests/data/format-v2` (enregistré avec CyKive 0.3.0, mêmes octets sous Windows, Linux et Android).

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

La gestion `PrefabAsset` sauvegarde et charge les ressources de prefabs ; la racine chargée est l'entité dont le parent n'a pas été chargé avec elle. `saveInstanceOverrides` et `instantiateWithOverrides` utilisent les correctifs différentiels de CyKive pour les surcharges persistantes par champ. Les champs non surchargés peuvent hériter des valeurs d'un prefab mis à jour. Enregistrez les schémas correspondants à la sauvegarde comme au chargement.

## Charger les secteurs de façon asynchrone {#streaming}

Construisez `SectorStreamer` avec un registre et un `ISectorStorageBackend`. `DiskSectorStorage` utilise des fichiers ; `MemorySectorStorage` conserve les blocs en mémoire. Gardez les deux dépendances vivantes pendant l'activité du streamer.

1. Utilisez `saveSector` pour écrire un secteur : ses entités racines et tous leurs descendants, où qu'ils soient classés. Un fichier sur disque est remplacé en une fois.
2. Appelez `requestLoadSector(coord)` pour désérialiser dans un monde intermédiaire isolé.
3. Interrogez `isSectorReady`, ou utilisez `waitAll()` lorsqu'un blocage convient.
4. Appelez `mergeReadySectors(targetWorld, sectors, remap)` à un point sûr sur le thread propriétaire du monde et vérifiez le résultat. Tous les secteurs prêts sont fusionnés ; une erreur désigne le premier secteur en échec.

Les relations qui sortent d'un secteur, comme le lien d'une instance vers son prefab, ont besoin d'un nom pour leur cible : un composant `PersistentId`, ou un contexte de correspondance conservé pendant toute la session. Sans l'un ni l'autre, `saveSector` rend une erreur et n'écrit rien. Une relation dont la cible n'est pas encore chargée attend dans `pendingRelations()`.

Les références entre entités d'un même lot fusionné se résolvent seules ; passez un contexte de remappage partagé, où les entités vivantes sont liées, quand des références sortent du lot. Le coût de fusion dépend de la charge et du matériel ; l'analyse asynchrone ne supprime pas le coût d'insertion dans le monde actif.

## Réplication et rollback {#replication}

`NetworkReplicator::buildDeltaSnapshot` encode les entités portant `ReplicatedTag` par rapport à un `ReplicationBaseline` et avance cet état de référence. `applyDeltaSnapshot` actualise un monde client et son `ReplicationClientState`. L'hôte doit coordonner les états de référence avec la livraison et les accusés de réception ; cette API ne fournit pas de transport réseau.

`RollbackBuffer` capture les composants de rollback enregistrés sur les entités portant `RollbackStateTag`. Utilisez `captureTick`, `hasTick` et `restoreTick` pour gérer un historique borné. Une restauration rend les entités qui existaient, sous les mêmes identifiants, avec leurs drapeaux, leurs relations et leurs composants de rollback ; elle rend une erreur et ne change rien quand ce n'est pas possible, par exemple quand le parent d'une entité capturée ne portait pas `RollbackStateTag` et a été détruit. Les composants non enregistrés pour le rollback ne sont pas rendus à une entité qui avait été détruite. Une nouvelle simulation déterministe exige aussi les mêmes entrées et des systèmes applicatifs déterministes. Le tampon ne restaure ni les moteurs physiques externes, ni les fichiers, ni les états situés hors des données enregistrées du monde.
