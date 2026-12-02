---
id: tracing
title: Déboguer et profiler avec CyInsightLib
description: Capturez les durées et métriques de CyOrbe dans la session de suivi partagée de l'application.
section: Exécution
parent: scheduling
order: 21
sourceRevision: 1
---

## Activer l'instrumentation {#build}

Définissez `CYORBE_TRACE=ON` ou utilisez le preset `trace`. Il instrumente l'implémentation de CyOrbe, notamment Core, CAbi et le module CyOrbe::CyKive optionnel. Il n'active pas le suivi dans CySkalyr, CySokl ou CyKive lui-même. Les en-têtes publics C/C++ gardent leurs interfaces et n'exigent pas les en-têtes du SDK de suivi.

```sh
python scripts/build.py --preset trace --cykive-prefix ../CyKive/build/install
ctest --preset trace --output-on-failure
```

Le fournisseur réutilise d'abord la cible `CyInsightLib::CyInsightLib` de l'application parente, puis cherche un paquet CyInsightLib 0.1.0 installé. Sinon, il récupère le dépôt Git privé officiel à la révision `fc67532b4e4d4a848820e537b594ccb003ef3895`, conformément au [guide d'intégration CyInsightLib](https://github.com/MrMybal/CyInsightLib/blob/main/docs/Integration.md). Utilisez votre gestionnaire d'identifiants Git ; les identifiants n'ont leur place ni dans les fichiers CMake ni dans les URL. Le runtime récupéré est partagé et ses options restent limitées à cette dépendance.

Pour configurer hors ligne, fournissez un paquet installé compatible dans `CMAKE_PREFIX_PATH` ou faites pointer `FETCHCONTENT_SOURCE_DIR_CYINSIGHTLIB` vers une copie de la révision figée. La compilation normale avec `CYORBE_TRACE=OFF` ne télécharge ni ne lie CyInsightLib et n'évalue pas les arguments du suivi. Le suivi est indépendant de l'optimisation et ne modifie pas l'état de la simulation.

## Laisser l'hôte posséder la session {#session}

CyOrbe ne crée jamais de session, ne démarre pas de collecteur et n'ouvre pas de fichier de capture. Votre exécutable lie le même runtime partagé et contrôle son cycle de vie :

```cpp
#include <CyInsightLib/CyInsight.hpp>

cyi::Session session;
cyi::Config config;
config.file = "capture.cytrace";
std::string error;
const bool tracing = session.Start(config, error);
// Executez l'application meme si le suivi n'a pas pu demarrer.
// L'hote encadre les images avec CYI_FRAME_BEGIN(id) / CYI_FRAME_END().
// Fermez les portees et rejoignez les producteurs avant session.Stop().
```

Utilisez `examples/TraceCapture.cpp` dans le dépôt comme exemple exécutable complet. Avec le preset `trace`, lancez `build/trace/CyOrbeExampleTrace` (sous Windows, `build\trace\CyOrbeExampleTrace.exe`) et fournissez éventuellement un nom de capture. Par défaut, le fichier s'appelle `cyorbe.cytrace` dans le dossier courant. Ouvrez-le dans CyInsight. Un `config.file` vide active uniquement la collecte en direct.

L'exemple fonctionne aussi lorsque le suivi est désactivé : il réalise la même simulation sans session ni capture. Un échec de démarrage du suivi est signalé, puis la simulation continue. L'hôte choisit les identifiants d'images ; l'ordonnanceur de CyOrbe ne prend pas le contrôle des images de l'application.

## Lire les mesures {#measurements}

Les portées `CyOrbe.*` couvrent la compilation de l'ordonnanceur, les phases et l'exécution des systèmes ; les tâches et leur répartition ; l'application des commandes ; la sélection des archétypes ; la propagation hiérarchique ; les prefabs ; la synchronisation des secteurs ; la persistance ; le streaming ; la réplication et le rollback. Elles mesurent un temps écoulé inclusif et se placent aux frontières des opérations, plutôt que sur chaque accès à une entité ou un composant.

L'exécution d'un système utilise un nom de portée constant ; les logs de niveau Debug de `CyOrbe.System` copient le nom enregistré du système. Les observations numériques comprennent les nombres d'entités, systèmes, workers, commandes et tâches, les indices de phase et de système, les niveaux hiérarchiques, les entités fusionnées et les octets reçus d'un paquet de réplication. Une valeur décrit la dernière observation et ne constitue pas un cumul entre plusieurs mondes.

L'hôte peut appeler `session.Read()` hors des traitements mesurés pour obtenir les portées collectées, métriques et informations de perte. Avec `background_thread=false`, il doit appeler `Pump()` explicitement. Dimensionnez `max_threads`, `events_per_thread` et l'historique pour la charge ; vérifiez les événements perdus ou trop grands et les erreurs du collecteur avant d'interpréter les durées. Le suivi ajoute un coût de mesure.

## Partager et déployer un seul runtime {#deployment}

Utilisez un seul runtime partagé CyInsightLib compatible par processus. Fournissez-le dans la racine de l'application avant `add_subdirectory(CyOrbe)` et liez cette même cible à l'exécutable. CyOrbe applique les paramètres de suivi uniquement à ses propres cibles. Le compilateur, l'architecture, la bibliothèque standard et les paramètres d'exécution C/C++ doivent correspondre à ceux du paquet de suivi.

Un paquet CyOrbe instrumenté installé séparément appelle `find_dependency(CyInsightLib 0.1.0 CONFIG)` et rétablit le lien des bibliothèques statiques vers ce runtime. Installez CyInsightLib séparément ; une compilation récupérée par Git n'intègre pas de SDK privé au préfixe CyOrbe. Fournissez les deux installations dans `CMAKE_PREFIX_PATH`, ainsi que les préfixes habituels de CySkalyr/CySokl et éventuellement CyKive.

Les exemples et tests de CyOrbe copient les DLL nécessaires à côté de leurs exécutables sous Windows. L'application consommatrice doit déployer une seule `CyInsightLib.dll` ou résoudre la même `.so`/`.dylib` via les chemins de chargement de sa plateforme. Arrêtez le suivi et rejoignez les producteurs avant de décharger un module possédant les descriptions d'instrumentation. Ne gérez pas les sessions depuis `DllMain` ni les destructeurs statiques de DLL.
