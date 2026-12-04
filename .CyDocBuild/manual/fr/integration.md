---
id: integration
title: Intégrer un paquet installé
description: Liez les cibles CMake exportées et raccordez les services du moteur au monde.
section: Intégration
parent: cabi
order: 41
sourceRevision: 2
---

## Application CMake {#cmake}

Après l'[installation de CyOrbe](doc:build#standalone), utilisez ce `CMakeLists.txt` avec le `main.cpp` du démarrage rapide :

```cmake
cmake_minimum_required(VERSION 3.24)
project(MySimulation LANGUAGES CXX)
find_package(CyOrbe 0.3 CONFIG REQUIRED)
add_executable(MySimulation main.cpp)
target_link_libraries(MySimulation PRIVATE CyOrbe::Core)
```

Configurez avec le préfixe installé, en remplaçant le chemin d'exemple :

```sh
cmake -S . -B build "-DCMAKE_PREFIX_PATH=/path/to/CyOrbe/build/install;/path/to/CySkalyr/build/install;/path/to/CySokl/build/install"
cmake --build build
```

Choisissez `CyOrbe::Core` pour la couche monde, `CyOrbe::CAbi` pour un hôte C et `CyOrbe::CyKive` pour la persistance. `CyOrbe::CyOrbe` regroupe les modules activés. Le paquet exporté résout CySkalyr 0.11.1 (et, par lui, CySokl 0.3.1) : leurs préfixes doivent aussi être détectables, de même que celui de CyKive pour une installation avec persistance. Lier `CyOrbe::Core` donne à vos cibles le C++20, les en-têtes de CySkalyr et, avec GCC et Clang, `-ffp-contract=off`.

## Raccorder les services de l'hôte {#services}

- **Rendu** : observez les ajouts et retraits de composants pour le cycle de vie des ressources et interrogez les transformations mondiales modifiées pour les transferts.
- **Physique** : planifiez les traitements à pas fixe, utilisez `InLocalGrid` si nécessaire et coordonnez l'état physique externe avec votre politique de rollback.
- **Pool de tâches** : implémentez `IJobSystem` pour utiliser un exécuteur existant. Respectez les attentes de fin de traitement et de synchronisation de l'interface.
- **Persistance** : enregistrez les schémas et migrations de l'hôte dans `PersistenceRegistry` avant la sauvegarde, le chargement ou la réplication.

Ce sont des modèles d'intégration ; CyOrbe n'intègre ni moteur de rendu ni moteur physique. Définissez clairement la propriété et les limites de concurrence. Synchronisez les modifications structurelles avec les lecteurs actifs du monde.

## Carte des en-têtes publics {#headers}

| Chemin sous `cyorbe/` | Responsabilité publique |
| --- | --- |
| `CyOrbe.h`, `world/World.h` | Façade du monde Core |
| `query/Query.h`, `query/Hierarchy.h` | Parcours typé et transformations |
| `schedule/Scheduler.h`, `schedule/CommandBuffer.h` | Exécution et modifications différées |
| `world/Prefab.h`, `world/SectorManager.h` | Organisation en mémoire |
| `persistence/WorldSerializer.h`, `persistence/PrefabAsset.h` | Sérialisation et correctifs de prefabs optionnels |
| `persistence/SectorStreamer.h`, `persistence/Replication.h` | Streaming, réplication et rollback optionnels |
| `c_api/cyorbe_c.h` | Déclarations C/FFI |

## Distribuer le manuel {#manual}

Conservez `Documentation.html`, `DocAI.md` et tout le dossier `DocData/` ensemble dans votre distribution. Les commandes d'aide natives peuvent ouvrir une URL de fichier correctement encodée suivie d'une route telle que `#/en/queries/changes` ou `#/fr/queries/changes`. Construisez cette URL avec l'API de conversion de chemins de votre plateforme ; ne concaténez pas de chemins non échappés. CyOrbe lui-même n'a ni interface graphique ni raccourci F1.
