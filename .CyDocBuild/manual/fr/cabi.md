---
id: cabi
title: Utiliser l'interface C
description: Enregistrez les composants dynamiques et exposez CyOrbe à un hôte FFI.
section: Intégration
order: 40
sourceRevision: 2
---

## Compiler et lier {#link}

Activez `CYORBE_BUILD_CABI` et liez `CyOrbe::CAbi`. Incluez `cyorbe/c_api/cyorbe_c.h` depuis du C99/C11 ou un générateur de déclarations FFI. L'en-tête public est destiné au C ; l'implémentation est en C++20 et les consommateurs statiques nécessitent son environnement d'exécution. Dans un projet CMake ne contenant que des sources C, utilisez au besoin l'éditeur de liens C++.

## Exemple C minimal {#example}

```c
#include "cyorbe/c_api/cyorbe_c.h"

typedef struct Position { double x, y, z; } Position;

int main(void) {
    CyOrbeWorld* world = cyorbe_world_create();
    if (!world) return 1;
    CyOrbeComponentId position = cyorbe_component_register(
        world, "game.Position", sizeof(Position), 8);
    CyOrbeEntityId entity = cyorbe_entity_create(world);
    Position value = { 1.0, 2.0, 3.0 };
    cyorbe_component_add(world, entity, position, &value);
    cyorbe_world_destroy(world);
    return 0;
}
```

Cet exemple utilise une structure POD de trois doubles alignée sur huit octets. Employez la taille et l'alignement réels de votre propre disposition ABI. Enregistrez une taille nulle pour un tag. Un nom déjà connu avec une autre taille donne `CYORBE_COMPONENT_NULL`.

## Identifiants et rappels {#handles}

`CyOrbeWorld*` et `CyOrbeScheduler*` sont des pointeurs opaques. Les identifiants d'entités et de composants sont sur 64 bits ; ceux des relations sur 32 bits. Respectez exactement les largeurs, la disposition des structures et les conventions de rappel dans le langage hôte. Gardez les fonctions de rappel et leurs données utilisateur vivantes tant qu'elles restent enregistrées ou utilisées.

`cyorbe_query_each_chunk()` transmet un `CyOrbeChunkView` au rappel. Ses tableaux de colonnes commencent sur des frontières de 64 octets. Respectez `entity_count` ; les pointeurs sont empruntés et ne doivent pas survivre au parcours ou à l'état du stockage. Décrivez les colonnes requises, les accès en lecture et écriture, les inclusions, exclusions et filtres par tick via `CyOrbeQueryDesc`.

## Intégration de langage {#ffi}

C#, Lua, Zig, Python et d'autres langages peuvent se lier à cette interface, mais aucun wrapper propre à ces langages n'est fourni ici. Choisissez entre l'intégration statique dans un hôte et votre propre wrapper FFI partagé. `examples/CAbiScriptingHost.cpp` montre les rappels par chunk ; l'en-tête C public fait référence pour les signatures et la disposition des données.
