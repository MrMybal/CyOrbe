---
id: quickstart
title: Créer votre premier monde
description: Créez une entité, ajoutez ses composants et modifiez-les avec une requête typée.
section: Pour commencer
parent: overview
order: 2
sourceRevision: 1
previous: overview
next: entities
---

## Préparer une application {#prepare}

[Compilez et installez CyOrbe](doc:build#standalone), puis créez un exécutable C++20 lié à `CyOrbe::Core` comme indiqué dans le [guide d'intégration](doc:integration#cmake).

## Créer et modifier une entité {#example}

Enregistrez ce code dans `main.cpp` :

```cpp
#include "cyorbe/CyOrbe.h"
#include <cstdio>

struct Position { double x, y, z; };
struct Velocity { double x, y, z; };

int main() {
    cyorbe::World world;
    const auto entity = world.createEntity();
    world.add<Position>(entity, 0.0, 0.0, 0.0);
    world.add<Velocity>(entity, 2.0, 0.0, 0.0);

    world.query<cyorbe::Write<Position>, cyorbe::Read<Velocity>>()
        .each([](Position& p, const Velocity& v) {
            p.x += v.x;
            p.y += v.y;
            p.z += v.z;
        });

    const auto* position = world.get<Position>(entity);
    std::printf("x = %.1f\n", position->x);
}
```

Compilez et lancez l'exécutable. Il affiche `x = 2.0` : la requête sélectionne les entités portant les deux composants, écrit Position et lit Velocity.

## Poursuivre avec les exemples {#examples}

Le dépôt fournit quatre exemples exécutables lorsque `CYORBE_BUILD_EXAMPLES=ON` :

| Exécutable | Sujet |
| --- | --- |
| `CyOrbeExampleBasic` | Parcours par chunks, tags d'exclusion et détection des changements |
| `CyOrbeExampleScheduler` | Systèmes parallèles et propagation des transformations |
| `CyOrbeExamplePrefabs` | Prefabs et gestion des secteurs en mémoire |
| `CyOrbeExampleCAbi` | Composants dynamiques et fonctions de rappel C par chunk |

L'exemple de prefabs utilise Core ; le streaming sur disque appartient au module CyKive optionnel. L'exemple C ABI exige également `CYORBE_BUILD_CABI=ON`.
