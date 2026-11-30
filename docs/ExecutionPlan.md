# CyOrbe — Plan d'Architecture & Spécification Complète

> **Document de référence & brief d'implémentation** destiné à guider le développement complet de **CyOrbe** (Entity Component System & gestionnaire de Monde de **Cyngine**), aligné sur les standards d'ingénierie de **`CyDSP`**, **`CyKive`**, **`Cyprisme`**, **`Cyveyl`** et **`Cyphys`**.
>
> **Parallélisme & Séquencement** : Les **Jalons 0 à 3** (`CyOrbe::Core` + `CyOrbe::CAbi`) sont **100 % autonomes (zéro dépendance)** et peuvent démarrer **immédiatement** en parallèle de **`CyKive`**. Seul le **Jalon 4** (`CyOrbe::CyKive`) nécessite **`CyKive::CyKive`** installé.

---

## 1. Vision & Positionnement dans l'écosystème Cyngine

> Plan d'exécution historique de CyOrbe 0.1.0. Depuis la 0.2.0, les types mathématiques (`Double3`, `Quat`, `SectorCoord`) sont ceux de CySkalyr : voir [VERSION.fr.md](../VERSION.fr.md).

**CyOrbe** est un moteur **ECS (Entity Component System) C++20 standalone (licence MIT)** orienté données, conçu pour orchestrer des **millions d'entités**, des **mondes géants streamés par secteurs LWC** et l'intégration propre de tous les piliers de **Cyngine** :

* **Colonne vertébrale découplée** :
  ```text
                             CyOrbe::Core (0 dépendance)
                            /      |       |       |    \
                     CyOrbe::CyKive |     Cyveyl  Cyphys  CyDSP / CyGameSDK
                  (Saves, Prefabs,  |    (Sync    (Sync   (Audio 3D, UI,
                   Secteurs, Réseau)|     GPU)    corps)   Inspecteur, MCP)
  ```
* `CyOrbe::Core` ne dépend **ni** de `Cyprisme`, **ni** de `Cyveyl`, **ni** de `Cyphys`, **ni** de `CyDSP`, **ni** même de `CyKive`. Chaque moteur enregistre simplement ses composants et systèmes dans un `cyorbe::World`.

---

## 2. Standards d'ingénierie (alignés sur `CyDSP` & `CyKive`)

* **Langage & Build** : CMake **3.24+**, **C++20**, bibliothèques statiques portables exportées via `find_package(CyOrbe CONFIG REQUIRED)`.
* **Plateformes cibles** : Windows x64, Linux x64, macOS (ARM64/x64), Android ARM64.
* **Zéro dépendance externe** dans `CyOrbe::Core` et `CyOrbe::CAbi` (zéro téléchargement réseau au configure CMake).
* **Déterminisme** :
  * L'exécution parallèle du Scheduler + fusion des `CommandBuffer` par thread produit un état **strictement déterministe** indépendant du nombre de threads.
  * **Interdiction** de `-ffast-math` / `/fp:fast` et de `-march=native` global.
* **Zéro allocation sur la boucle de mise à jour** : pools de chunks de 16 KB réutilisés, `CommandBuffer` sur allocateurs linéaires par thread.
* **Validation opt-in** : `CYORBE_BUILD_TESTS`, `CYORBE_BUILD_MEASUREMENTS`, `CYORBE_SANITIZE_ADDRESS` (OFF par défaut).
* **Licence** : MIT, Copyright © 2026 MrMybal CyberAlien.

---

## 3. Architecture des Cibles CMake & Arborescence

### 3.1 Cibles exportées
| Cible CMake | Rôle | Dépendances |
| --- | --- | --- |
| `CyOrbe::Core` | Entités générationnelles, Archetypes + Chunks SoA 16 KB, Queries + Change Detection, Relations (`ChildOf`/`InstanceOf`/`InSector`), Observers, Prefabs mémoire, Scheduler DAG parallèle déterministe, Command Buffers. | Aucune (STL C++20) |
| `CyOrbe::CAbi` *(opt-in, ON par défaut)* | Interface C pure stable (`cyorbe_c.h`) pour bindings C# / Lua / Zig / Python. | `CyOrbe::Core` |
| `CyOrbe::CyKive` *(opt-in, auto-activé si `CyKive` trouvé)* | Sérialisation de mondes/scènes (`.cykive` & JSON), Versioning/Migrations de composants, Prefabs + Overrides via `DeltaCodec`, Streaming de secteurs LWC sur disque, Snapshots Delta Réseau & Rollback. | `CyOrbe::Core`, `CyKive::CyKive` |
| `CyOrbe::CyOrbe` | Cible complète regroupant `Core` + `CAbi` (+ `CyKive` si activé). | — |

### 3.2 Arborescence du dépôt
```text
CyOrbe/
├── CMakeLists.txt
├── CMakePresets.json
├── LICENSE
├── README.md
├── README.fr.md
├── VERSION.md
├── .clang-format
├── .gitignore
├── cmake/
│   ├── CyOrbeConfig.cmake.in
│   └── toolchains/
├── docs/
│   ├── Architecture.md
│   ├── ArchetypesAndChunks.md         # Layout 16 KB SoA aligné 64B, transitions O(1)
│   ├── RelationsAndPrefabs.md         # ChildOf, InstanceOf, InSector, overrides
│   ├── SchedulerAndDeterminism.md     # DAG Read/Write, CommandBuffers triés
│   ├── StreamingAndReplication.md     # Secteurs LWC, Snapshots Delta, Rollback via CyKive
│   ├── CAbiGuide.md
│   ├── ConsumerHandoff.md
│   └── Validation.md
├── include/
│   └── cyorbe/
│       ├── CyOrbe.h                   # Umbrella header
│       ├── core/
│       │   ├── Entity.h               # EntityId (64-bit: 32 idx + 20 gen + 12 flags), EntityPool
│       │   ├── Component.h            # ComponentId, TypeInfo (size, align, move/dtor), Tags
│       │   ├── Hash.h                 # Hash 64-bit déterministe (noms de composants stables)
│       │   ├── JobSystem.h            # Interface IJobSystem + WorkStealingJobSystem par défaut
│       │   ├── Status.h
│       │   └── Version.h
│       ├── storage/
│       │   ├── Chunk.h                # Chunks 16 KB alignés 64B, colonnes SoA, VersionTicks
│       │   ├── Archetype.h            # Signature triée, graphe d'arêtes add/remove O(1)
│       │   ├── EntityIndex.h          # Mapping EntityId -> (Archetype*, chunkIdx, rowIdx)
│       │   └── Relations.h            # Pair(Relation, Target), ChildOf, InstanceOf, InSector
│       ├── query/
│       │   ├── Query.h                # Query<Read<A>, Write<B>, With<T>, Without<U>, Changed<A>>
│       │   ├── QueryCache.h           # Cache incrémental d'archétypes correspondants
│       │   └── Hierarchy.h            # Itération topologique par profondeur (transforms LWC)
│       ├── schedule/
│       │   ├── CommandBuffer.h        # CommandBuffer lock-free par thread + fusion déterministe
│       │   ├── Observer.h             # OnAdd<T>, OnRemove<T>, OnSet<T> (sync Cyveyl/Cyphys)
│       │   ├── Phase.h                # PreUpdate, FixedPhysics, Update, Transform, RenderExtract
│       │   └── Scheduler.h            # Construction DAG Read/Write + exécution parallèle
│       ├── world/
│       │   ├── Prefab.h               # Création, instanciation (InstanceOf), overrides locaux
│       │   ├── SectorManager.h        # Gestion spatiale des secteurs LWC (int64x3)
│       │   └── World.h                # Façade principale + stateHash64()
│       ├── persistence/               # Cible CyOrbe::CyKive
│       │   ├── WorldSerializer.h      # Save/Load binaire (.cykive) & JSON + remapping EntityRef
│       │   ├── PrefabAsset.h          # Prefabs persistés avec overrides via CyKive::DeltaCodec
│       │   ├── SectorStreamer.h       # Chargement/déchargement asynchrone de secteurs LWC
│       │   └── Replication.h          # Delta-Snapshots réseau (BitStream) & World Rollback
│       └── c_api/
│           └── cyorbe_c.h             # ABI C pure stable (scripting C#/Lua/Zig/Python)
├── src/
│   ├── core/
│   ├── storage/
│   ├── query/
│   ├── schedule/
│   ├── world/
│   ├── persistence/
│   └── c_api/
├── examples/
│   ├── BasicArchetypeAndQueries.cpp
│   ├── ParallelSchedulerAndHierarchy.cpp
│   ├── PrefabsAndSectorStreaming.cpp
│   └── CAbiScriptingHost.cpp
├── tests/
│   ├── Contracts.cpp                  # Tailles EntityId/Chunk, alignement 64B, C ABI
│   ├── ArchetypeQueryRegression.cpp   # 1M entités, transitions, tags, Change Detection
│   ├── RelationsPrefabRegression.cpp  # ChildOf profond, InstanceOf overrides, Observers
│   ├── SchedulerDeterminismRegression.cpp # DAG sans race (TSAN/ASAN), 1 thread == N threads
│   ├── CyKivePersistenceRegression.cpp# Save/Load .cykive & JSON, migrations, secteurs, rollback
│   ├── CAbiRegression.cpp             # Tests purs C99/C11 compilés contre cyorbe_c.h
│   └── Measurements.cpp               # Benchmarks 1M entités, transitions, propagation, delta
├── scripts/
│   ├── build.py
│   ├── validate.py
│   └── build_android.py
└── third_party/
    └── manifest.json                  # Vide par défaut (zéro dépendance cœur)
```

---

## 4. Spécifications Techniques Clés

### 4.1 Entités, Archetypes & Chunks SoA (16 KB alignés 64 octets)
* **`EntityId` (64 bits)** :
  * `32 bits` index (jusqu'à 4 milliards d'entités adressables)
  * `20 bits` génération (anti-ABA / détection instantanée d'entités détruites)
  * `12 bits` flags rapides (`IsPrefab`, `IsPair`, `IsDisabled`, `Reserved`)
* **Layout Mémoire SoA dans des Chunks de 16 KB** :
  * Chaque colonne de composant dans un `Chunk` est alignée sur **64 octets** → compatible direct avec le traitement vectoriel **AVX2 / AVX-512 / NEON** et parfaitement adapté à la copie en masse vers `Cyveyl` (buffers d'instances) ou `Cyphys`.
  * Destruction en O(1) via *swap-with-last* dans le dernier chunk de l'archétype + mise à jour immédiate de `EntityIndex`.
  * **Tags zéro-octet** : n'occupent aucune colonne mémoire dans le chunk, uniquement présents dans la signature de l'archétype.

### 4.2 Relations de Première Classe & Hiérarchies LWC
* Encodage `Pair(RelationId, TargetEntity)` inspiré de Flecs :
  * **`ChildOf(parent)`** : hiérarchie parent/enfant sans limite de profondeur. `Hierarchy` maintient automatiquement un niveau de profondeur (`Depth`) permettant de propager les `WorldTransform` (`double3` LWC) **en parallèle niveau par niveau** (toutes les racines en parallèle → tous les enfants de profondeur 1 en parallèle → etc.).
  * **`InstanceOf(prefab)`** : une instance hérite des composants non surchargés du Prefab, et tout ajout/modification locale crée un override propre.
  * **`InSector(sectorEntity)`** / **`InLocalGrid(shipEntity)`** : associe chaque entité à un secteur LWC (streaming) ou à un repère mobile `Cyphys::LocalPhysicsGrid`.
  * Support de la suppression en cascade (`OnDeleteTarget::Cascade` pour `ChildOf`, `Remove` ou `Keep` configurable par relation).

### 4.3 Queries & Change Detection par Chunk
* API C++20 ergonomique :
  ```cpp
  world.query<Read<LocalTransform>, Write<WorldTransform>, Changed<LocalTransform>>()
       .without<Disabled>()
       .eachChunk([](ChunkView& chunk, const LocalTransform* local, WorldTransform* worldT) {
           // Boucle contiguë SIMD-friendly sur chunk.count() entités !
       });
  ```
* Chaque colonne d'un chunk conserve son `uint64_t lastModifiedTick`. Un système comparant `lastModifiedTick > system.lastRunTick` saute instantanément tous les chunks statiques sans jamais lire leurs données (critique pour éviter de re-uploader des millions d'objets statiques vers **`Cyveyl`**).

### 4.4 Scheduler Parallèle Déterministe & Observers
* **DAG Automatique** : chaque système déclare ses accès `Read<T>` / `Write<T>` et sa `Phase` (`PreUpdate`, `FixedPhysics`, `Update`, `TransformPropagate`, `PostUpdate`, `RenderExtract`). Deux systèmes sans conflit d'écriture tournent automatiquement en parallèle sur `IJobSystem`.
* **Command Buffers Déterministes** : pendant un job parallèle, les mutations structurelles (`create`, `destroy`, `add`, `remove`) sont enregistrées dans un `CommandBuffer` local au thread, étiquetées par `(systemOrderId, chunkIndex, rowIndex)`, puis fusionnées dans un **ordre canonique fixe** en fin de phase → garantit un résultat **strictement identique** entre 1 thread et N threads.
* **Observers (`OnAdd<T>`, `OnRemove<T>`, `OnSet<T>`)** : déclenchés proprement aux points de synchronisation — idéal pour que `Cyveyl` crée/libère un handle d'instance GPU ou que `Cyphys` crée/détruise un `BodyId` automatiquement dès qu'une entité reçoit un composant `MeshComponent` ou `RigidBodyComponent`.

### 4.5 Persistance, Streaming de Secteurs & Réplication (`CyOrbe::CyKive`)
Connecté directement à **`CyKive::CyKive`** (zéro code de sérialisation dupliqué) :
* **Sauvegarde / Chargement de Monde & Scènes (`.cykive` & JSON)** :
  * Chaque composant enregistré via `cykive::TypeSchema<T>` bénéficie automatiquement du **versioning éternel** (ajout/suppression de champs, migrations `v1 → v2 → v3`) et de l'introspection **`CyUI` / `CyGameSDK` / `CyMCPSDK`**.
  * **Remapping automatique des `EntityId`** : les références entre entités (`EntityRef`, `ChildOf`, `InstanceOf`) sont traduites en IDs locaux/UUID stables à l'écriture et résolues proprement au rechargement (y compris entre deux secteurs différents).
* **Prefabs + Overrides via `CyKive::DeltaCodec`** : un fichier de scène n'enregistre que le delta des champs modifiés par rapport au Prefab source.
* **Streaming de Secteurs LWC (`SectorStreamer`)** : chargement en tâche de fond d'un secteur `(sx, sy, sz)` dans un `StagingWorld` isolé, puis fusion rapide (`merge`) dans le `World` actif en < 1 ms sans freeze.
* **Réplication Réseau & Rollback (`Replication.h`)** :
  * Génère des **Delta-Snapshots** bit-packés (`CyKive::BitStream` + `DeltaCodec`) pour les entités portant le tag `Replicated`.
  * **World Rollback** : capture/restauration rapide de l'état des composants marqués `RollbackState` pour le netcode prédictif en tandem avec **`Cyphys`**.

### 4.6 API C ABI (`cyorbe_c.h`)
* Permet d'enregistrer des composants dynamiques (par nom, taille, alignement), créer/détruire des entités, exécuter des requêtes par chunk et enregistrer des callbacks de systèmes depuis **C#, Lua, Zig ou Python**.

---

## 5. Feuille de Route par Jalons (Exécution Séquentielle)

Chaque jalon doit compiler sans warnings critiques (`/W4` / `-Wall -Wextra`) et passer tous ses tests avant d'entamer le suivant.

### Jalon 0 — Socle Projet, CMake, `EntityPool` & `JobSystem`
* [ ] Initialiser le dépôt (`LICENSE` MIT © 2026 MrMybal CyberAlien, `CMakeLists.txt`, `CMakePresets.json`, export `CyOrbeConfig.cmake`).
* [ ] Implémenter `core/Version.h`, `core/Status.h`, `core/Hash.h`, `core/Entity.h` (64-bit générationnel + recyclage O(1)), `core/Component.h` (`ComponentId` stable + `TypeInfo` move/dtor), `core/JobSystem.h`.
* **Validation** : `Contracts.cpp` (tailles, recyclage d'entités, détection de handles périmés, stabilité des `ComponentId`).

### Jalon 1 — Archetypes, Chunks SoA 16 KB, Queries & Change Detection
* [ ] Implémenter `storage/Chunk.h` (16 KB alignés 64B, colonnes SoA, `VersionTicks`), `storage/Archetype.h` (graphe de transitions O(1), tags zéro-octet), `storage/EntityIndex.h`.
* [ ] Implémenter `query/Query.h` & `query/QueryCache.h` (`Read`, `Write`, `With`, `Without`, `Changed`, `each`, `eachChunk`) et `world/World.h`.
* **Validation** : `ArchetypeQueryRegression.cpp` (création/destruction/transitions sur 1M d'entités, composants non-trivials avec `std::string`/`std::vector` sans fuite sous ASan, validation stricte de `Changed<T>`).

### Jalon 2 — Relations, Propagation Hiérarchique LWC, Prefabs Mémoire & Observers
* [ ] Implémenter `storage/Relations.h` (`Pair(Relation, Target)`, `ChildOf`, `InstanceOf`, `InSector`, `InLocalGrid`, politiques de suppression en cascade).
* [ ] Implémenter `query/Hierarchy.h` (tri topologique par profondeur pour propagation parallèle de transforms LWC `double3`).
* [ ] Implémenter `world/Prefab.h` (instanciation + overrides) et `schedule/Observer.h` (`OnAdd`, `OnRemove`, `OnSet`).
* **Validation** : `RelationsPrefabRegression.cpp` (hiérarchies de 10 niveaux, suppression en cascade, Prefab modifié propagé aux instances non surchargées, déclenchement exact des Observers).

### Jalon 3 — Scheduler Parallèle Déterministe, Command Buffers & C ABI
* [ ] Implémenter `schedule/CommandBuffer.h` (lock-free par thread + tri canonique à la fusion), `schedule/Phase.h`, `schedule/Scheduler.h` (DAG automatique `Read`/`Write` + détection d'accès concurrents).
* [ ] Implémenter `c_api/cyorbe_c.h` (`CyOrbe::CAbi`) et `world/SectorManager.h` (gestion en mémoire des secteurs LWC).
* **Validation** : `SchedulerDeterminismRegression.cpp` (**état final strictement identique entre 1 thread et N threads**, zéro data race sous ASan/TSan) + `CAbiRegression.cpp` (compilé en C pur).

### Jalon 4 — Intégration **`CyKive`** (`CyOrbe::CyKive` : Persistance, Secteurs & Réseau)
* *(Prérequis : `CyKive` Jalon 5+ installé.)*
* [ ] Brancher `find_package(CyKive CONFIG REQUIRED)` dans la cible optionnelle `CyOrbe::CyKive`.
* [ ] Implémenter `persistence/WorldSerializer.h` (save/load `.cykive` & JSON avec remapping `EntityRef` et migrations automatiques de vieux composants via `CyKive::MigrationRegistry`).
* [ ] Implémenter `persistence/PrefabAsset.h` (overrides via `CyKive::DeltaCodec`), `persistence/SectorStreamer.h` (chargement asynchrone dans `StagingWorld` + `merge` rapide), et `persistence/Replication.h` (Delta-Snapshots réseau BitStream + World Rollback).
* **Validation** : `CyKivePersistenceRegression.cpp` (round-trip scène complète `.cykive` & JSON, chargement d'une scène avec un composant en v1 migré vers v2, Prefab + overrides, chargement/déchargement de secteurs LWC, rollback déterministe).

### Jalon 5 — Benchmarks, Scripts Multiplateformes & Handoff **Cyngine**
* [ ] Implémenter `tests/Measurements.cpp` (itération 1M entités en ms, débit transitions d'archétypes, propagation hiérarchique 100k nœuds, temps de merge secteur, taille delta réseau).
* [ ] Créer `scripts/build.py`, `scripts/validate.py`, `scripts/build_android.py`, les 4 exemples dans `examples/` et `docs/ConsumerHandoff.md` (prêt pour **`Cyngine`** / **`CyGameSDK`**).

---

## 6. Consignes Opérationnelles pour l'Agent d'Implémentation

1. **Isolation stricte** : `CyOrbe::Core` ne doit jamais inclure de header `CyKive`, `Cyprisme`, `Cyveyl`, `Cyphys` ou graphique. Toute intégration `CyKive` vit exclusivement dans `CyOrbe::CyKive`.
2. **Sécurité des types non-trivials** : les déplacements de composants dans les chunks 16 KB doivent respecter scrupuleusement les constructeurs de déplacement et destructeurs (`std::construct_at` / `std::destroy_at`) — validé sous ASan/UBSan.
3. **Déterminisme prouvé dès le Jalon 3** : aucun ordre de fusion de `CommandBuffer` ne doit dépendre de l'ID de thread OS ou du timing d'ordonnancement.
4. **Avancer jalon par jalon** : compiler sans warnings critiques et passer 100 % des tests du jalon `N` avant d'ouvrir le jalon `N+1`.
