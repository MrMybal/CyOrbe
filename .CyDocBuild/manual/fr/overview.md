---
id: overview
title: Manuel de CyOrbe
description: Choisissez un point de départ pour la bibliothèque C++20 d'entités et de monde.
section: Pour commencer
order: 0
sourceRevision: 3
next: quickstart
---

## Un monde composé de composants {#introduction}

CyOrbe 0.3.2 est un ECS (Entity Component System) et gestionnaire de monde C++20 construit sur CySkalyr, la bibliothèque de maths commune à toutes les bibliothèques Cyngine. Son repère est celui de Cyngine : +X avant, +Y droite, +Z haut, main gauche, 1 unité = 1 cm ; les transformations de monde sont en f64 et donnent les mêmes bits sur toutes les machines. Il permet de stocker l'état d'une simulation, de traiter les composants correspondants, d'organiser les hiérarchies et de coordonner les systèmes d'un moteur ou d'une application. C'est une bibliothèque : l'application hôte fournit son interface, son rendu, sa physique et son transport réseau.

Les entités identifient les objets ; les composants contiennent leurs données. Les entités ayant la même signature de composants partagent un archétype, dont les chunks stockent les colonnes de composants de façon contiguë. Les requêtes sélectionnent ces colonnes et l'ordonnanceur coordonne les accès en lecture et écriture déclarés.

## Choisir une tâche {#tasks}

- [Compiler la bibliothèque](doc:build) et [créer votre premier monde](doc:quickstart).
- Comprendre le [cycle de vie des entités et composants](doc:entities) et les [requêtes et le suivi des changements](doc:queries).
- Organiser les [relations, hiérarchies et prefabs](doc:relations).
- Exécuter les [systèmes, commandes différées et observateurs](doc:scheduling).
- Capturez les [durées et métriques de CyOrbe](doc:tracing) dans l’application hôte avec CyInsightLib.
- Ajouter la [persistance, le streaming et la réplication](doc:persistence) avec le module CyKive optionnel.
- Intégrer l'[interface C](doc:cabi) ou un [paquet CMake installé](doc:integration).
- Résoudre les [problèmes courants](doc:troubleshooting) et consulter les [licences](doc:licenses).

## Choisir une cible {#targets}

| Cible | Rôle | Dépendance |
| --- | --- | --- |
| `CyOrbe::Core` | Entités, stockage, requêtes, hiérarchie, ordonnanceur et secteurs en mémoire | Bibliothèque standard C++, CySkalyr 0.12.0 et CySokl 0.3.1 |
| `CyOrbe::CAbi` | Interface C pour les bindings fournis par l'application | Core |
| `CyOrbe::CyKive` | Persistance, streaming, instantanés et rollback | Core et CyKive 0.5.0+ avec son adaptateur CySkalyr |
| `CyOrbe::CyOrbe` | Cible regroupant les modules | Toutes les cibles activées à la compilation |

## Utiliser ce manuel {#navigation}

Ouvrez `Documentation.html` en conservant son dossier `DocData/` complet à côté. Choisissez l'anglais ou le français, parcourez l'arbre des sujets ou utilisez la recherche (`Ctrl+K`). Les liens de page contiennent la langue et un identifiant stable dans le fragment de l'URL. Le lecteur est généré avec CyDoc 0.2.0 ; la lecture ne nécessite ni Node.js ni serveur.
