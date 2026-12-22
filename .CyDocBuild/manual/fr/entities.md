---
id: entities
title: Entités, composants et stockage
description: Gérez les identifiants d'entités et le cycle de vie des composants dans les archétypes alignés.
section: Monde et données
order: 10
sourceRevision: 2
---

## Cycle de vie des entités {#lifetime}

Incluez `cyorbe/CyOrbe.h` pour accéder à Core. `World::createEntity()` renvoie un `EntityId` ; `destroyEntity()` le supprime et `isAlive()` vérifie qu'il désigne encore une entité vivante. Un identifiant contient 32 bits d'index, 20 bits de génération et 12 bits de drapeaux. Le recyclage d'un emplacement incrémente sa génération pour rejeter les anciens identifiants ; ne conservez pas un identifiant détruit comme identité persistante.

## Opérations sur les composants {#components}

| Opération | Rôle |
| --- | --- |
| `world.add<T>(entity, args...)` | Construit ou associe un composant typé |
| `world.get<T>(entity)` | Lit un composant, en vérifiant si le résultat est nul |
| `world.getMut<T>(entity)` | Fournit un accès mutable et marque son chunk comme modifié |
| `world.set<T>(entity, value)` | Affecte une valeur via l'API du monde |
| `world.remove<T>(entity)` | Retire le composant |

Les types de composants vides servent de tags : ils participent aux filtres sans colonne de données. Les composants non triviaux utilisent les opérations de construction et destruction pendant les déplacements du stockage. Un type déplaçable mais non copiable a sa valeur par défaut sur les instances de prefab et les clones. Deux types C++ ne peuvent pas partager un nom dans un monde : le second enregistrement arrête le programme. Un type se renomme avec `ComponentTraits<T>::kCustomName`. Gardez les noms et identifiants de composants stables lorsqu'ils participent aux contrats de persistance ou d'intégration.

## Archétypes et chunks {#storage}

Un archétype regroupe une signature triée de composants. L'ajout ou le retrait d'un composant peut déplacer l'entité vers un autre archétype. Les chunks utilisent des blocs de 16 384 octets alignés sur 64 octets ; chaque colonne de composants commence également sur une frontière de 64 octets. Cet alignement concerne la colonne et ne garantit pas que chaque élément soit individuellement aligné sur 64 octets.

Le retrait d'une ligne peut combler son emplacement avec une autre ligne. Les changements structurels invalident donc les hypothèses sur les adresses, les lignes et l'ordre de parcours. Récupérez de nouveau les pointeurs de composants après ces changements et utilisez les [commandes différées](doc:scheduling#commands) pendant les traitements parallèles.

## Points d'entrée publics {#api}

Les en-têtes concernés sont `core/Entity.h`, `core/Component.h`, `storage/Chunk.h`, `storage/Archetype.h` et `world/World.h` sous `include/cyorbe/`. Utilisez la façade du monde pour les opérations courantes ; l'accès direct au stockage exige de respecter ses règles de cycle de vie et de synchronisation.
