# CyOrbe — historique des versions

[English](VERSION.md) · [README](README.fr.md)

La version est définie dans `include/cyorbe/core/Version.h`, `src/core/Version.cpp` et `CMakeLists.txt`. Tant que la version majeure vaut 0, chaque version mineure peut changer l'API, l'ABI et les formats de données.

## 0.5.0 — corrections de l'audit du 2026-12-22 ; CySokl 0.5.0, CyKive 0.6.0

Construite et validée contre le dernier commit de chaque dépendance : **CySokl 0.5.0** (`065c09a`), **CySkalyr 0.12.1** (`b4b8621`), **CyKive 0.6.0** (`1074dc8`). `find_package` et le paquet installé demandent maintenant eux-mêmes CySokl 0.5.0 (CySkalyr 0.12.1 ne demande que la 0.4.0), et CyKive 0.6.0.

**Octets qui changent** avec CyKive 0.6.0 : le correctif de prefab et les paquets de réplication (autre en-tête de delta ; les surcharges portent des valeurs absolues, une instance garde donc sa valeur sur un prefab qui a changé depuis). Les correctifs enregistrés par CyOrbe 0.2 à 0.4 se lisent toujours. Les documents de monde, leur JSON et les prefabs gardent les octets de `tests/data/format-v2`, qui n'a pas été réenregistré ; les trois références codées en delta sont maintenant dans `tests/data/format-0.5`.

### Changements

- **Scripts de construction : les paquets liés sont ceux qui viennent d'être construits.** CMake garde le dossier de chaque paquet dans le cache d'un dossier de construction et y regarde d'abord : `build/release`, configuré une fois avec le préfixe de `../CySokl`, liait CySokl 0.4.0 sous les en-têtes de la 0.5.0. `scripts/build.py` et `scripts/validate.py` oublient ces entrées à chaque configuration.
- **B1. `World::add` lit ses arguments avant de déplacer l'entité** (`World.h`, `World.cpp`). `world.add<Health>(a, world.get<Bar>(a)->value)` donnait à `a` la valeur d'une autre entité : l'entité quittait sa rangée, que la dernière du bloc reprenait, et l'argument n'était lu qu'ensuite. Le composant est maintenant construit d'abord, puis déplacé dans sa case. `addRaw` (tampons de commandes, prefabs, ABI C) copie aussi sa valeur initiale avant le déplacement, et accepte l'adresse du composant qu'il remplace. Les pointeurs et références vers les blocs restent périmés après `add` : seuls les arguments de l'appel sont protégés.
- **B2. Un observateur peut modifier l'entité dont on lui parle** (`Observer.cpp`, `World.cpp`). Un `onAdd<T>` qui ajoutait un autre composant déplaçait l'entité ; les rappels suivants, `OnSet` et l'appelant de `add` gardaient l'ancienne adresse et écrivaient dans une rangée libérée ou dans une autre entité. Le composant est retrouvé avant chaque rappel et avant le retour de `add` / `addRaw`. Un rappel n'est plus appelé pour un composant qu'un rappel précédent a retiré ; `add` rend alors une case du monde qui n'appartient à aucune entité, `addRaw` rend `nullptr`. Les observateurs différés et `OnRemove` suivent la même règle. API : `ObserverRegistry::trigger` dit si un rappel a été appelé.
- **B3. Un système qui lit `Changed<T>` depuis son dernier passage n'oublie plus d'écritures** (`Scheduler.cpp`). Le tick du monde n'avançait qu'une fois par `Scheduler::run` ; une écriture faite après le lecteur au même tick (phase suivante, commandes différées, observateur, hôte entre deux passages) n'était jamais vue. Le tick avance maintenant aussi après chaque étage qui a des systèmes, avant de rejouer ses commandes. Les marques des systèmes repartent de 0 quand le monde est vidé ou chargé, quand son tick recule, ou quand l'ordonnanceur passe sur un autre monde : elles étaient en avance sur le nouveau contenu, qui restait invisible. API : `World::contentId()`. **Résultats :** `World::currentTick()` croît plus vite que le nombre de passages, donc le `worldTick` écrit dans une sauvegarde change ; `stateHash64` ne le contient pas et reste identique.
- **B4. `RollbackBuffer::restoreTick` remet l'état capturé, ou dit qu'il ne peut pas** (`Replication.cpp`). Une entité capturée puis détruite était sautée, une entité rattachée à une autre née après la capture était détruite avec elle, et la réponse était un succès. Les entités détruites sont maintenant recréées sous leur identifiant ; les liens plus récents que la capture sont retirés avant de détruire les nouvelles entités ; les drapeaux, toutes les relations (`ChildOf` seulement auparavant) et la liste des composants personnalisés d'une instance de prefab font partie de l'état. Quand l'état ne peut pas être remis (la place ou le parent d'une entité capturée appartient à une entité hors du retour arrière), la restauration rend `InvalidState` et laisse le monde tel quel ; elle rendait un succès. `captureTick` rend `Unsupported` pour un composant à restaurer que son codec ne sait pas copier. API : `EntityPool::createAt`, `World::restoreEntity`, `PrefabManager::overriddenComponents` / `setOverriddenComponents` ; `EntityPool::destroy` n'est plus `noexcept`.
- **B5. Les relations qui sortent de leur secteur survivent à un déchargement puis un rechargement** (`SectorStreamer.cpp`, `WorldSerializer.cpp`). La fusion ne recopiait que les relations dont la cible est dans le même fichier : toute instance de prefab perdait `InstanceOf` à son premier rechargement, et une relation vers une entité d'un autre secteur était perdue, sans erreur ; la sauvegarde suivante rendait la perte définitive. Elles sont maintenant faites avec l'entité que désigne l'`EntityRemapContext` ou un `PersistentId`, attendent dans `SectorStreamer::pendingRelations()` tant qu'elle n'est pas chargée, et sont sauvées avec leur source en attendant. Une relation d'une entité qui reste vers une entité qui part avec son secteur est refaite à son retour. **Comportement :** `saveSector` (et `unloadSector` avec sauvegarde) rend `InvalidState` et ne change rien quand la cible d'une telle relation n'a pas de `PersistentId` et qu'aucune table n'est donnée. API : `UnresolvedRelation`, `UnsavedRelation`, `WorldSaveOptions::unresolvedRelations` / `unsavedRelations`, `WorldLoadOptions::unresolvedRelations`. **Fichiers :** même format ; avec une table, les relations vers des entités hors du document sont maintenant écrites. Les relations perdues par des sauvegardes antérieures ne sont pas dans les fichiers : sauver à nouveau depuis la source.
- **B6. Les références d'un secteur ne désignent plus par accident une entité d'un autre fichier** (`SectorStreamer.cpp`, `WorldSerializer.cpp`). Sans table, les entités qui n'ont pas de `PersistentId` sont numérotées à partir de 1 dans chaque fichier ; fusionnés ensemble, deux secteurs partageaient ces numéros et une `EntityRef` du premier désignait une entité du second. Les identifiants d'un fichier sont maintenant cherchés d'abord dans ce fichier ; seul un `PersistentId`, ou un identifiant de la table de l'appelant, désigne une entité d'un autre. Trouvé à côté : l'identifiant écrit sans table pour une entité hors du document était soit un numéro qui ne veut rien dire, soit un `PersistentId` qu'une entité du document avait reçu comme numéro automatique. Le premier vaut maintenant 0 (la référence est nulle), les numéros automatiques évitent le second. Une fusion ne retire plus un identifiant de la table de l'appelant à une entité vivante. API : `EntityRemapContext::setFallback`, `stopAssigningIds`, `reserveId`.
- **B8. Ce qui est personnalisé sur une instance de prefab survit à une sauvegarde** (`WorldSerializer.cpp`, `SectorStreamer.cpp`). La liste des composants personnalisés n'était jamais écrite, et les valeurs étaient chargées avant le lien vers le prefab : après un chargement, le premier changement du prefab remplaçait toutes les valeurs posées sur ses instances. La liste est sauvée avec l'entité, dans les deux formats et à travers les secteurs (composants retirés compris). La résolution des champs `EntityRef` ne les marque plus non plus comme personnalisés. **Fichiers :** `formatVersion` reste à 2 ; une instance qui a des composants personnalisés porte un enregistrement de plus (`cyorbe.PrefabOverrides` en `.cykive`, `prefabOverrides` en JSON), que les versions précédentes sautent ; tout autre document garde ses octets. Les scènes déjà sauvées n'ont pas de liste : les sauver à nouveau depuis la scène en cours ou la source, sinon le prochain changement d'un prefab remplace les valeurs de leurs instances.
- **B9. Un composant déplaçable mais non copiable n'est jamais laissé sans valeur** (`Component.h`, `World.cpp`, `Prefab.cpp`, `CommandBuffer.cpp`). `instantiatePrefab`, `cloneEntityFrom`, `addRaw` et les commandes différées réservaient la case, ne la construisaient pas, et son destructeur passait plus tard sur des octets quelconques. Une instance et une copie reçoivent maintenant la valeur par défaut d'un tel composant (ou s'en passent si son type n'en a pas), `addRaw` le refuse et laisse l'entité telle quelle, et une commande déplace dans le monde la valeur qu'elle possède : `ThreadCommandBuffer::addComponent` fonctionne avec ces types, et ne copie plus les autres. API : `World::addRawMoved`, `TypeInfo::canCopy` / `canConstructDefault`.
- **B10. Deux types qui partagent un nom de composant ne sont jamais mélangés** (`Component.h`, `Component.cpp`, `CommandBuffer.h`, `World.h`). Le compilateur donne le même nom aux types d'espaces de noms anonymes dans chaque fichier source : `Data{float}` d'un fichier et `Data{double[8]}` d'un autre étaient un seul composant, et le second écrivait 64 octets dans des colonnes de 4. Enregistrer le second type dans un monde arrête maintenant le programme avec un message qui nomme les deux (`CY_PANIC`), quel que soit le chemin : `add`, commande différée, copie, chargement. Lire n'arrête rien : `has`, `get` et les requêtes répondent que l'entité n'a pas l'autre type. Le remède est un nom à lui, `ComponentTraits<T>::kCustomName`. **À vérifier dans votre code :** un programme qui a une telle paire s'arrête maintenant là où il corrompait sa mémoire. La même garde vaut pour les composants sauvés sous un même nom (`PersistenceRegistry::registerCodec`). En C, `cyorbe_component_register` renvoie `CYORBE_COMPONENT_NULL` pour un nom connu avec une autre taille. Corrigé aussi : les cases que `add<T>` renvoie pour une entité qui n'est pas vivante pouvaient être partagées par deux types sous `/GL` + `/OPT:ICF`. API : `TypeInfo::cppType`, `ComponentRegistry::accepts`.
- **B11. Un type de composant a un seul nom** (`Component.h`, `World.h`). `registerComponent<T>("nom")` donnait au type un autre identifiant dans le monde que celui des commandes différées, de l'ordonnanceur et des sauvegardes : `setComponent<T>` par une commande écrivait un second composant, caché. **API :** le paramètre disparaît de `World::registerComponent`, `ComponentRegistry::registerComponent` et `TypeInfo::make` ; du code qui donnait un nom ne compile plus, et le donne avec `ComponentTraits<T>::kCustomName`.

## 0.4.0 — huit défauts trouvés par Cyngine ; CySokl 0.4.0, CySkalyr 0.12.1

Construite et validée contre le dernier commit de chaque dépendance : **CySokl 0.4.0** (`19bd887`), **CySkalyr 0.12.1** (`87ec6dd`), **CyKive 0.5.0** (`e0543b7`) et, pour le suivi optionnel, **CyInsightLib 0.1.1** (`bc84472`, étiquette `v0.1.1`). Les octets des six formats de `tests/data/format-v2` ne changent pas (les références n'ont pas été réenregistrées).

### Corrections (signalées par Cyngine, deuxième envoi du 2026-12-13)

- **Une poignée périmée ne retire plus de relation** (`src/storage/Relations.cpp`, `src/world/World.cpp`). Les relations comparaient les cibles par leur indice seul : retirer une relation par la poignée d'une entité détruite retirait celle de l'entité qui avait repris la case. Le stockage compare l'identité entière (indice et génération), et `World::removeRelation` refuse une source ou une cible qui n'est pas vivante.
- **`Read<Étiquette>` et `Write<Étiquette>` ne compilent plus** (`include/cyorbe/query/Query.h`). Une étiquette n'a pas de colonne : la requête en cherchait une, n'en trouvait pas et indexait le bloc avec `UINT32_MAX`. Un `static_assert` dit de filtrer avec `With<Étiquette>`.
- **La propagation ne marque que ce qui a bougé** (`src/query/Hierarchy.cpp`). Chaque bloc de `WorldTransform` était marqué modifié à chaque pas, et `Changed<WorldTransform>` voyait tout le monde bouger ; dans la passe par niveaux, deux fils sur deux rangées d'un même bloc écrivaient le même mot de tick en même temps. Une transformation monde n'est plus écrite et marquée que si ses bits changent ; les fils notent un octet par nœud, et les colonnes sont marquées ensuite sur le fil appelant. Les valeurs sont celles de la 0.3.2.
- **Un secteur part avec ses hiérarchies** (`SectorManager::hierarchiesOfSector`, nouveau). Décharger un secteur détruisait une à une les entités qui y étaient classées : les enfants de ses hiérarchies classés dans un autre secteur chargé partaient avec elles (cascade `ChildOf`) sans être dans aucun fichier. Ce que contient le fichier d'un secteur et ce que détruit `unloadSector` sont maintenant la même chose : les entités classées dans le secteur qui n'ont pas de parent, et tous leurs descendants. Une entité classée là dont la racine est ailleurs reste avec son parent et perd son secteur jusqu'à la synchronisation suivante. **Cela change le contenu d'un fichier de secteur** quand une hiérarchie traverse des secteurs.
- **Sauver un secteur ne parcourt plus tout le monde** (`WorldSaveOptions::entities`, `EntityRemapContext::boundEntities()`, nouveaux). L'appelant peut donner la liste des entités à sauver ; les octets sont ceux que donne le même filtre.
- **Chargement des secteurs** (`src/persistence/SectorStreamer.cpp`) : le fichier d'un secteur est écrit dans `<fichier>.tmp`, contrôlé une fois fermé, puis renommé à sa place (une écriture interrompue laissait un secteur partiel) ; tous les secteurs prêts d'un lot sont fusionnés même si l'un échoue, et la première erreur est rendue à la fin (les autres étaient abandonnés, leurs demandes perdues) ; les champs `EntityRef` sont résolus une fois tout le lot fusionné, avec une table propre au lot quand l'appelant n'en donne pas (sans table, ils gardaient l'indice du monde intermédiaire, qui désigne une autre entité ou aucune) ; nouveau `hasReadySector()`.
- **La racine d'un prefab chargé est trouvée par ce qu'elle est** (`src/persistence/PrefabAsset.cpp`) : la seule entité chargée dont le parent ne l'a pas été avec elle. C'était l'entité d'identifiant persistant 1 : un prefab dont la racine portait un autre identifiant était refusé, et ses entités laissées dans le monde. Sans racine ou avec plusieurs, les entités chargées sont détruites et `NotFound` est rendu.
- **Une instance n'hérite jamais de la `PersistentId` de son prefab** (`src/world/Prefab.cpp`) : deux entités étaient sauvées sous le même identifiant. L'instance d'un prefab qui en a une reçoit la sienne, `0`, que l'hôte ou la sauvegarde suivante remplace. `CyOrbe::Core` désigne le composant par `kPersistentIdComponentId` (`cyorbe/world/Prefab.h`), vérifié contre `PersistentId` dans `cyorbe/persistence/WorldSerializer.h`.

### Construction

- `find_package(CySkalyr 0.12.1)`, qui amène CySokl 0.4.0 ; le paquet installé demande les mêmes par `find_dependency`, et `scripts/deps.py` et `CyOrbe.CySkalyrLink` vérifient les deux, numéro de correctif compris. CySkalyr 0.12.1 a les sources de la 0.12.0 ; la bibliothèque partagée de CySokl passe au SOVERSION 0.4 : un hôte qui lie le CySokl partagé livre son runtime 0.4 avec CyOrbe.
- Nouveaux tests : `CyOrbe.TagColumnAccess` (témoin) et `CyOrbe.TagColumnReadRejected` / `CyOrbe.TagColumnWriteRejected` (la construction doit s'arrêter sur le `static_assert`) ; nouveaux cas dans `CyOrbe.RelationsPrefabRegression` (poignées périmées, marquage) et `CyOrbe.CyKivePersistenceRegression` (hiérarchies des secteurs, lots et références, fichier atomique, racine et identifiants des prefabs, `WorldSaveOptions::entities`).
- Inchangés volontairement : sans exécuteur, le chargement d'un secteur tourne toujours sur un fil de CyOrbe (la copie de Cyngine le fait sur le fil appelant) ; `World::clear()` remet toujours les générations à 1.

## 0.3.2 — CySkalyr 0.12.0 et CyKive 0.5.0

Construite et validée contre le dernier commit de chaque dépendance : **CySkalyr 0.12.0** (`a1414a4`), **CySokl 0.3.1** (`a2a6c2d`), **CyKive 0.5.0** (`66360a6`) et, pour le suivi optionnel, **CyInsightLib 0.1.1** (`bc84472`, étiquette `v0.1.1`). Le commit de CySokl porte les mêmes sources que `b9a4545`, validé avec la 0.3.1 (son historique a été réécrit). Aucune interface ni aucun résultat ne change : les octets des six formats de `tests/data/format-v2` et les empreintes de déterminisme sont ceux de la 0.3.1.

- Les exigences les suivent : `find_package(CySkalyr 0.12.0)` et, pour `CyOrbe::CyKive`, `find_package(CyKive 0.5.0)` ; le paquet installé demande les mêmes versions par `find_dependency`. CySkalyr 0.12.0 donne les bits de la 0.11 et ajoute des types (`Vec3A`, `Vec3Wide`, `Mat3Wide`) que CyOrbe n'utilise pas encore ; le SOVERSION de sa bibliothèque partagée vaut maintenant 0.12, un hôte qui lie le CySkalyr partagé livre son runtime 0.12 avec CyOrbe.
- CyKive 0.5.0 ajoute le schéma `CySkalyr.Vec3A` à son adaptateur CySkalyr et garde les octets des 43 autres ; CyOrbe ne stocke aucun `Vec3A`, ses formats ne changent donc pas.
- Les préfixes officiels `build/install` (Windows x64, release) et `build/install/android-arm64` ont été réinstallés par la mise en place vérifiée, à côté des préfixes de CySkalyr 0.12.0 et CyKive 0.5.0.

## 0.3.1 — CySokl 0.3.1, CySkalyr 0.11.1, CyKive 0.4.1 et CyInsightLib 0.1.1

Construite et validée contre le dernier commit de chaque dépendance : **CySokl 0.3.1** (`b9a4545`), **CySkalyr 0.11.1** (`24ba251`), **CyKive 0.4.1** (`a972acb`) et, pour le suivi optionnel, **CyInsightLib 0.1.1** (`bc84472`, étiquette `v0.1.1`). Aucune interface ni aucun résultat ne change : les octets des six formats de `tests/data/format-v2` et les empreintes de déterminisme sont ceux de la 0.3.0.

- Les exigences les suivent : `find_package(CySkalyr 0.11.1)` (qui amène CySokl 0.3.1), `find_package(CyKive 0.4.1)` pour `CyOrbe::CyKive`, et `find_package(CyInsightLib 0.1.1)` avec `CYORBE_TRACE=ON` ; le paquet installé demande les mêmes versions par `find_dependency`. `scripts/deps.py` et les tests comparent aussi le numéro de correctif.
- Le suivi récupère CyInsightLib depuis son dépôt public à `bc844721f2c1be0d037cc506be4f7d0d921329a4` (v0.1.1, qui ajoute fonctions de script, portées explicites et pistes de coroutines ; l'instrumentation de CyOrbe l'utilise sans changement).
- Correction : sous Windows, les runtimes partagés (CySokl et CySkalyr en variante partagée, runtime de suivi) sont copiés une seule fois à côté des exécutables, par une seule cible. Une copie par exécutable laissait des liens parallèles écrire la même DLL en même temps, et `CyOrbeShutdownAllocationTests` n'avait pas sa copie (il ne fonctionnait que parce que les autres exécutables avaient déjà copié les DLL).
- `scripts/validate_cyngine.py --cyinsight-source <checkout de CyInsightLib>` passe les paliers Debug, Development et Test avec `CYORBE_TRACE=ON`, comme le moteur.
- Les préfixes officiels `build/install` (Windows x64, release) et `build/install/android-arm64` ont été réinstallés par la mise en place vérifiée.

## 0.3.0 — validée contre les derniers CySokl, CySkalyr et CyKive ; trois défauts trouvés par Cyngine

Construite et validée contre le dernier commit de chaque dépendance : **CySokl 0.3.0** (`db9846e`), **CySkalyr 0.11.0** (`b4f0ab1`) et **CyKive 0.4.0** (`027eb99`). Les exigences les suivent : `find_package(CySkalyr 0.11)` (qui amène CySokl 0.3) et, pour `CyOrbe::CyKive`, `find_package(CyKive 0.4)` avec son adaptateur CySkalyr. Les octets des six formats de `tests/data/format-v2` et les empreintes de déterminisme ne changent pas.

### Corrections

- **Les racines nées après le dernier changement d'une arête `ChildOf` reçoivent leur transformation monde** (`src/query/Hierarchy.cpp`). Les niveaux de la hiérarchie ne sont refaits que lorsqu'une arête `ChildOf` change, et les racines étaient prises au niveau 0 : une racine créée depuis gardait sa `WorldTransform` à l'origine, alors qu'un monde rechargé (niveaux refaits) la plaçait. Les racines sont maintenant trouvées morceau par morceau, à partir des archétypes qui ont les deux transformations. **Un résultat change** : la `WorldTransform` d'une telle racine vaut désormais sa `LocalTransform`, comme pour toute racine.
- **Le pas d'un document de monde est relu** (`WorldSerializer::loadBinary` / `loadJson`, avec `clearWorldBeforeLoad`) : sauver un monde qui vient d'être rechargé redonne les mêmes octets. Nouveau `World::setCurrentTick(tick)`.
- **Aucune allocation n'est gardée jusqu'à la fin du processus.** `ThreadCommandBuffer` gardait la description de chaque type de composant différé (un `TypeInfo` et son nom) dans une variable statique de fonction ; chaque tampon les tient maintenant. `World::add<T>()` sur une entité morte renvoyait un `T` statique de fonction ; la valeur va désormais dans un emplacement du monde, détruit avec lui. Un hôte qui compte sa mémoire en quittant (Cyngine) trouvait 160 octets en 5 blocs.
- **Un identifiant persistant automatique ne prend plus la valeur d'un `PersistentId`.** Une sauvegarde liait les entités dans l'ordre des index : une entité sans `PersistentId` vue avant une entité dont le `PersistentId` était la prochaine valeur libre recevait aussi cette valeur, et une relation vers l'une était relue comme une relation vers l'autre (un `InSector` pointait vers un vaisseau au lieu de son secteur). Les entités qui portent un `PersistentId` sont maintenant liées d'abord. Un document dont les identifiants automatiques ne rencontraient aucun identifiant explicite ne change pas.

### Vitesse (sans changement de résultat)

- `RelationPolicy::unorderedSources` : une source quitte sa cible en temps constant (échange avec la dernière) au lieu d'un parcours de toutes les sources ; activé pour `InSector` et `InLocalGrid`, dont les `sources()` ne sont plus dans un ordre particulier.
- `World::addRelation` : changer la cible d'une relation exclusive qui découpe les archétypes déplace l'entité une fois au lieu de deux.
- `parallelEachChunk` : lots d'environ 1 000 lignes au lieu d'un morceau ; sous 4 096 lignes, tout tourne sur le fil appelant. Les lots ne dépendent que des morceaux, jamais du nombre de fils.
- `Hierarchy::propagateTransforms` : à partir du niveau 1, un nœud et son parent sont atteints par leur emplacement et une table de colonnes par archétype au lieu de quatre recherches par enfant ; parallèle à partir de 1 024 nœuds.

### Ajouts

- `RelationStore::forEachOutgoing(fn)` et `RelationStore::looseEdgeCount()` (arêtes qui ne sont ni `ChildOf` ni `InSector`).
- `SectorManager::rebuild(world)` : retrouve les secteurs d'un monde rechargé.
- `Hierarchy::levelParents(depth)` : le parent de chaque entité d'un niveau, dans le même ordre.
- `SectorStreamer::setBackgroundRunner(runner)` : le chargement d'un secteur est confié à l'hôte comme une tâche et CyOrbe ne crée aucun fil ; sans coureur, le chargement tourne sur un fil de CyOrbe, comme avant.
- `CYORBE_TRACE_ENABLED` suit `CYINSIGHTLIB_ENABLED` quand elle n'est pas définie.

### Construction

- `scripts/deps.py` construit CySokl, CySkalyr **et CyKive** depuis le dernier commit de leurs dépôts pour **tous** les presets (runtime Debug, AddressSanitizer, partagé), dans `build/deps/` ; les paquets installés des dépôts voisins ne servent plus. `build.py` et `validate.py` construisent toujours `CyOrbe::CyKive` (le preset `debug` aussi) ; `validate.py` affiche la révision de chaque dépendance.
- `CYORBE_CYNGINE_STRICT` / `CYORBE_CYNGINE_TIER` reproduisent les options de compilation de Cyngine et ses quatre paliers ; `scripts/validate_cyngine.py` les passe avec le Clang 23.1.7 du moteur sous Windows et dans WSL. Avec clang-cl, CyOrbe ne passe plus `/fp:precise` à côté de `-ffp-contract=off` (Clang 23 refuse la paire). `docs/BuildManifest.md` dit ce qu'un système de construction autre que CMake doit savoir.
- Nouvelle suite `CyOrbe.ShutdownAllocationRegression` : remplace l'`operator new` global, fait tourner mondes, ordonnanceurs, tampons de commandes et systèmes de tâches, et vérifie qu'il ne reste aucun bloc sur le tas.

## 0.2.2 — un préfixe fait uniquement des fichiers du dépôt

- Le préfixe installé ne contient plus `cyorbe/persistence/CyKiveCySkalyrAdapter.h`. Cet en-tête était généré par CMake à partir de `cmake/CyKiveCySkalyrAdapter.h.in`, reste du mécanisme provisoire qui laissait varier le nom de l'en-tête de l'adaptateur de CyKive ; il ne faisait qu'inclure `<cykive/reflect/CySkalyrAdapters.h>`. `cyorbe/persistence/WorldSerializer.h` inclut désormais directement l'en-tête de CyKive. Le code qui incluait `cyorbe/persistence/CyKiveCySkalyrAdapter.h` inclut `<cykive/reflect/CySkalyrAdapters.h>` à la place. Aucun résultat, format ni ABI ne change.
- `scripts/install_prefix.py` installe un préfixe à côté de l'ancien (`build/staging/`), le vérifie, puis remplace le préfixe fichier par fichier et retire les fichiers périmés ; un préfixe imbriqué dans un autre (`build/install/android-arm64`) n'est pas touché. La vérification refuse un préfixe dont un fichier ne vient pas du dépôt : en-têtes et documentation identiques aux fichiers suivis par git sous `include/cyorbe/` et `Documentation/` (sans qu'il en manque un), fichiers de paquet générés à partir de `cmake/CyOrbeConfig.cmake.in` avec la version de `CMakeLists.txt`, et seulement les bibliothèques nommées par les cibles exportées. `validate.py --install-release` et `build_android.py` installent par lui.

## 0.2.1 — validée avec CySkalyr 0.10.0 et CyKive 0.4.0

Reconstruite et validée avec **CySkalyr 0.10.0** (`cb58923`) et **CyKive 0.4.0** (`050b05a`). Aucun résultat ne change : ni l'API, ni l'ABI, ni les formats de données, les mêmes octets pour les six formats de `tests/data/format-v2` et les mêmes empreintes que la 0.2.0, sous Windows x64 (`debug`, `release`, `asan`, `shared`), Linux x64 (GCC 13.3 et Clang 18.1, statique et partagé, via WSL) et Android arm64-v8a (Meta Quest 3). Les deux fonctions qui changent dans CySkalyr 0.10.0, `transformed(WorldRigidTransform, Aabb)` et `transformPoint(WorldRigidTransform, DVec3)`, ne sont pas utilisées par CyOrbe. Les exigences ne changent pas : CySkalyr 0.6 ou ultérieur et, pour `CyOrbe::CyKive`, CyKive 0.3 ou ultérieur avec son adaptateur CySkalyr (l'adaptateur de CyKive 0.4 demande lui-même CySkalyr 0.9).

## 0.2.0 — CySkalyr, les maths communes de Cyngine

CyOrbe s'appuie désormais sur **CySkalyr 0.6** (maths) et **CySokl 0.2** (socle) : mêmes types, mêmes conventions et mêmes résultats, au bit près, que les autres bibliothèques Cyngine. Cette version casse l'API et les formats de données de la 0.1.0.

### Conventions

- Un seul repère pour tout Cyngine : **+X avant, +Y droite, +Z haut, main gauche, 1 unité = 1 cm** (celui d'Unreal). Positions, tailles de secteurs et vitesses sont en centimètres.
- Quaternions `(x, y, z, w)`, produit de Hamilton, `a * b` applique `b` d'abord ; `monde = parent * local` ; une transformation applique l'échelle, puis la rotation, puis la translation.
- Les transformations de monde sont en f64 (`cyskalyr::DTransform`). Chaque résultat est le même sur toutes les machines : ni fast-math ni contraction FMA (`CySkalyr::CySkalyr` transmet `-ffp-contract=off` à GCC et Clang).

### Changements d'API

- Supprimés, sans alias : `cyorbe::Double3` (utiliser `cyskalyr::DVec3`), `cyorbe::Quat` (`cyskalyr::DQuat`), `cyorbe::SectorCoord` (`cyskalyr::SectorCoord`), `quatMul` (`a * b`), `quatRotate` (`cyskalyr::rotate`) et `composeTransform` (`WorldTransform{parent * local}`).
- `LocalTransform` et `WorldTransform` dérivent de `cyskalyr::DTransform` : champs `translation` (anciennement `position`), `rotation`, `scale` ; constructeurs `(translation, rotation, échelle = un)` et, explicitement, depuis un `DTransform` (`DTransform::fromTranslation(p)` pour une position seule). Leurs noms de composants, donc leurs `ComponentId`, ne changent pas. Leur disposition en mémoire change : les valeurs de `World::stateHash64()` diffèrent de la 0.1.0.
- Les secteurs suivent `cyskalyr/lwc/Sectors.h` : `SectorManager::worldToSector(DVec3)` est `cyskalyr::sectorOf` et rend un `cyskalyr::SectorCoord` ; `sectorOrigin` rend un `DVec3`. **La taille de secteur par défaut est de 65 536 cm (655,36 m)** au lieu de 1024. Une position NaN, infinie ou au-delà de 2^63 secteurs donne désormais une coordonnée définie (0 pour NaN, saturée sinon).
- `SectorInfo::coord`, `SectorStreamer` et les stockages de secteurs utilisent `cyskalyr::SectorCoord`.
- L'ABI C ne change pas, à part ses numéros de version.

### Formats de données (les anciennes versions sont refusées, pas converties)

- Documents de monde (`.cykive` et JSON, donc aussi les prefabs et les fichiers de secteurs) : `kWorldFormatVersion` = 2 ; schémas `LocalTransform` et `WorldTransform` en version 2, champ JSON `translation` ; les types CySkalyr utilisent les schémas canoniques `CySkalyr.DVec3`, `CySkalyr.DQuat` et `CySkalyr.SectorCoord` (version 1).
- Correctifs de surcharges d'instances de prefab : `kPrefabOverridePatchVersion` = 2.
- Paquets de réplication : un en-tête de 48 bits (`kReplicationPacketMagic`, `kReplicationProtocolVersion` = 2), soit 6 octets de plus par paquet.
- Les données de CyOrbe 0.1 sont refusées avec `StatusCode::Unsupported` et un message qui nomme la version : exportez-les à nouveau avec la 0.2. Le serveur et les clients doivent utiliser la même version de protocole.

### Résultats qui changent

- Les rotations des transformations de monde propagées : ordre des opérations de CySkalyr, au plus quelques unités du dernier chiffre (5,6e-16 mesuré). Positions et échelles inchangées.
- L'appartenance aux secteurs avec la taille par défaut, et `World::stateHash64()` (disposition des composants).
- Les patchs de préfabriqués et les paquets de réplication sont plus petits, grâce au codage delta de CyKive 0.3 : pour la scène de `CyOrbeMeasurements`, 4 309 octets pour un paquet complet et 124 pour un delta, contre 6 201 et 165 en 0.1.0.

### Compilation

- `find_package(CySkalyr 0.6 CONFIG REQUIRED)` (validé avec la 0.6.0, la 0.7.0 et la 0.8.0, qui donnent les mêmes résultats) ; `CyOrbe::Core` lie `CySkalyr::CySkalyr` publiquement et le paquet appelle `find_dependency(CySkalyr 0.6)`. `CyOrbe::CyKive` exige `CyKive 0.3` (`find_dependency(CyKive 0.3)`).
- Nouveau preset `shared` (CySkalyr et CySokl partagés). Les presets `debug` et `asan` construisent CySokl et CySkalyr à partir de leur `HEAD` commité, hors de leurs arbres, dans `build/deps/` (`scripts/deps.py`), car les paquets installés ne contiennent que la configuration Release. Avec MSVC, toute compilation ASan désactive les annotations des conteneurs de la STL, avec ou sans CyKive.
- Nouveaux tests : `CyOrbe.CySkalyrLink` (versions liées, environnement flottant strict), `CyOrbe.FormatVersionRegression` et `CyOrbe.FormatBytesRegression` (les octets de chaque format comparés à `tests/data/format-v2`).

### Limites

- Celles de la 0.1.0 ci-dessous, sauf pour les plateformes. Validé sous Windows x64 (MSVC 19.40 : `debug`, `release`, `asan`, `shared`), Linux x64 (GCC 13.3 et Clang 18.1, statique et partagé, via WSL) et Android arm64-v8a (NDK 27.2 : les tests tournent sur un Meta Quest 3). macOS n'a jamais été compilé.
- `CyOrbe::CyKive` exige **CyKive 0.3 ou ultérieur, construit avec son adaptateur CySkalyr** (`CYKIVE_WITH_CYSKALYR=ON` : cible `CyKive::CySkalyr`, en-tête `cykive/reflect/CySkalyrAdapters.h`). Cet en-tête contient les seuls `cykive::TypeSchema` des types CySkalyr (`CySkalyr.DVec3`, `CySkalyr.DQuat`, `CySkalyr.SectorCoord`, version 1) : CyOrbe n'en spécialise jamais lui-même. CMake vérifie la cible et la forme canonique par une compilation d'essai ; sans elles, `-DCYORBE_ENABLE_CYKIVE=ON` s'arrête en donnant la raison et `AUTO` avertit et ne construit que Core et CAbi. `CyOrbe.FormatBytesRegression` compare chaque format à `tests/data/format-v2` (enregistré avec CyKive 0.3.0, mêmes octets sous Windows, Linux et Android).

## 0.1.0

### Distribution

La version `0.1.0` est celle des sources, déclarée par CMake et par l'API publique de version. Le projet ne déclare pas de stade de maturité. Compilez avec C++20 et CMake 3.24+ ; les presets fournis utilisent Ninja. Le lecteur de documentation utilise CyDoc **0.2.0**, indépendamment de la version de CyOrbe.

### Fonctionnalités incluses

- Entités générationnelles, archétypes, chunks SoA alignés, requêtes typées et détection des changements.
- Relations, hiérarchies de transformations en double précision, prefabs, surcharges d'instances et observateurs.
- Ordonnancement parallèle avec déclaration des accès aux composants et ordre déterministe des commandes.
- ABI destinée au C99/C11 pour les bindings FFI fournis par les applications.
- Persistance CyKive optionnelle, migrations de schéma, correctifs de prefabs, streaming de secteurs, réplication et rollback.
- Manuel HTML hors ligne en anglais et en français, accompagné des deux README.

### Limites et problèmes connus

- La configuration exercée localement est Windows x64 avec MSVC. Android ARM64 dispose d'un script de compilation ; la compatibilité à l'exécution nécessite une validation distincte sur la cible.
- La persistance nécessite un paquet CyKive installé et compatible. Core et CAbi n'en dépendent pas.
- `Changed<T>` sélectionne des chunks entiers plutôt que les seules entités modifiées.
- Les changements structurels peuvent invalider les adresses de composants ; différez-les pendant les parcours parallèles. Le déterminisme dépend de déclarations d'accès correctes, de clés de commande canoniques et de systèmes applicatifs déterministes. Il ne garantit pas l'identité des calculs flottants entre plateformes.
- La réplication fournit le codage et l'application des instantanés ; l'hôte gère le transport, la livraison des paquets et les états de référence.
- Les performances dépendent du matériel, de la charge et de la compilation. Les temps d'exemple ne garantissent pas une latence.

Ces notes ne contiennent pas de liste distincte de bugs confirmés. Signalez les problèmes reproductibles dans le [suivi des problèmes](https://github.com/MrMybal/CyOrbe/issues).
