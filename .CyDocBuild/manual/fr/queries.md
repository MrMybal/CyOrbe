---
id: queries
title: Requêtes et suivi des changements
description: Sélectionnez les colonnes de composants et traitez les chunks modifiés.
section: Monde et données
parent: entities
order: 11
sourceRevision: 2
---

## Déclarer les accès {#access}

`world.query<Read<A>, Write<B>>()` sélectionne les entités portant les deux composants. La fonction de rappel reçoit A en lecture seule et B en accès mutable. `With<T>` et `Without<T>` filtrent la présence ; une étiquette (type vide) n'a pas de données : filtrez-la avec `With<Tag>` (`Read<Tag>` et `Write<Tag>` ne compilent pas) ; `.without<Tag>()` ajoute une exclusion. Utilisez `each()` pour les lignes, `eachChunk()` pour les tableaux contigus ou `parallelEachChunk(jobSystem, callback)` pour répartir les chunks via un `IJobSystem`.

```cpp
world.query<cyorbe::Write<cyorbe::LocalTransform>, cyorbe::Read<Velocity>>()
    .without<StaticTag>()
    .eachChunk([](cyorbe::ChunkView& chunk,
                  cyorbe::LocalTransform* transforms,
                  const Velocity* velocities) {
        for (uint32_t i = 0; i < chunk.count(); ++i)
            transforms[i].translation.x += velocities[i].x;
    });
```

Ce fragment utilise les types `Velocity` (un `cyskalyr::DVec3`) et `StaticTag` vide de `examples/BasicArchetypeAndQueries.cpp`. Accédez uniquement aux `chunk.count()` premières entrées. Les pointeurs de tableaux sont valables pour cet état du stockage ; ne les conservez pas après un changement structurel.

## Suivre les changements par tick {#changes}

Conservez `world.currentTick()`, avancez le tick du monde avant la mise à jour suivante, puis fournissez la valeur conservée à `.sinceTick(lastTick)` :

```cpp
const auto lastTick = world.currentTick();
world.advanceTick();
// Appliquez ici les ecritures de cette image.
const auto count = world.query<cyorbe::Read<cyorbe::LocalTransform>,
                               cyorbe::Changed<cyorbe::LocalTransform>>()
    .sinceTick(lastTick).count();
```

`Write<T>`, `getMut<T>`, `set<T>` et les ajouts marquent la colonne concernée. `Read<T>` et les accès constants ne la marquent pas. La propagation des transformations ne marque une colonne `WorldTransform` que là où une valeur a changé. `Changed<T>` sélectionne un chunk entier si sa colonne a changé : `count` peut donc inclure des entités intactes du même chunk. Gardez des ticks distincts pour les consommateurs indépendants, comme les transferts ou les étapes de traitement.

## Fonctions de rappel parallèles {#parallel}

Considérez les captures comme un état partagé. Évitez les incréments et modifications de conteneurs non synchronisés entre rappels concurrents. Déclarez les mêmes accès aux composants dans l'[ordonnanceur](doc:scheduling#systems) et enregistrez les changements structurels au lieu de modifier le monde pendant un parcours parallèle actif.
