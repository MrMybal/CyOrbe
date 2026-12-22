---
id: scheduling
title: Systèmes, commandes et observateurs
description: Déclarez les conflits d'accès et synchronisez les changements structurels de façon déterministe.
section: Exécution
order: 20
sourceRevision: 2
---

## Enregistrer les systèmes {#systems}

`Scheduler::addSystem(name, phase)` renvoie un objet de configuration proposant `read<T>()`, `write<T>()`, `exclusive()` et `run(callback)`. Le rappel reçoit `SystemContext`, qui contient notamment le monde, le système de tâches et le pas de temps. Déclarez chaque accès aux composants ; l'ordonnanceur ne peut pas déduire les accès cachés dans le code applicatif.

```cpp
cyorbe::Scheduler scheduler;
scheduler.addSystem("Move", cyorbe::Phase::Update)
    .write<cyorbe::LocalTransform>()
    .run([](cyorbe::SystemContext& ctx) {
        ctx.world.query<cyorbe::Write<cyorbe::LocalTransform>>()
            .each([&](cyorbe::LocalTransform& t) {
                t.translation.x += ctx.deltaTime; // 1 cm per second
            });
    });
cyorbe::WorkStealingJobSystem jobs(4u);
scheduler.run(world, jobs, 0.016);
```

Dans une phase, les accès disjoints peuvent partager une étape parallèle. Les conflits lecture/écriture et écriture/écriture créent des dépendances d'ordre. `InlineJobSystem` fournit une exécution séquentielle ; `IJobSystem` permet de raccorder un pool de tâches existant.

## Ordre des phases {#phases}

Les phases s'exécutent dans l'ordre `PreUpdate`, `FixedPhysics`, `Update`, `TransformPropagate`, `PostUpdate`, puis `RenderExtract`. Placez la propagation des transformations après les systèmes modifiant les transformations locales. L'application reste responsable du pas fixe et de la répétition des mises à jour physiques.

## Systèmes réactifs {#reactive}

Un système qui ne traite que ce qui a changé donne `ctx.lastRunTick` à sa requête :

```cpp
ctx.world.query<cyorbe::Read<cyorbe::WorldTransform>, cyorbe::Changed<cyorbe::WorldTransform>>()
    .sinceTick(ctx.lastRunTick)
    .each([](const cyorbe::WorldTransform& t) { /* envoi */ });
```

Il reçoit une fois chaque écriture faite depuis son passage précédent : par un autre étage ou une autre phase, par une commande différée, par un observateur, ou par l'hôte entre deux passages. Le tick du monde avance au début de `Scheduler::run` et après chaque étage ; il ne compte pas les images. Après `World::clear()` ou un chargement, `lastRunTick` repart de 0.

## Commandes structurelles différées {#commands}

Utilisez le `ThreadCommandBuffer` d'un worker pour enregistrer créations et suppressions d'entités, changements de composants et modifications de relations pendant le travail parallèle. `CommandBufferSet::playback(world)` applique les commandes aux points de synchronisation. Un `DeferredEntity` désigne une création différée jusqu'à sa résolution lors de l'application.

Chaque commande porte une `CommandSortKey { systemOrderId, chunkIndex, rowIndex, sequenceIndex }`. Déduisez les clés de l'ordre logique du travail, avec une séquence sans ambiguïté pour les commandes d'une même ligne. N'utilisez ni les identifiants de threads, ni l'ordre d'achèvement, ni l'horloge comme clés de tri.

## Limites du déterminisme {#determinism}

L'ordre canonique rend les opérations différées indépendantes de l'ordre d'achèvement des workers. Les algorithmes, déclarations d'accès, entrées aléatoires et ordres de réduction doivent également être déterministes. Les options du projet évitent les modes flottants rapides ; elles n'établissent pas l'identité des résultats entre architectures ou compilateurs. Utilisez `World::stateHash64()` pour comparer l'état pertinent pour votre scénario de rejeu.

## Observateurs {#observers}

`world.onAdd<T>`, `world.onRemove<T>` et `world.onSet<T>` enregistrent des rappels pour les événements des composants. Le mode immédiat s'exécute avec l'opération déclenchante ; le mode différé se vide à un point de synchronisation. Un rappel peut ajouter ou retirer des composants sur l'entité qu'il reçoit : les rappels suivants et la référence rendue par `add` désignent le composant là où il se trouve alors, et un rappel n'est pas appelé pour un composant qu'un rappel précédent a retiré. Les références que le rappel détient lui-même sont périmées après une telle modification. Gardez leurs effets compatibles avec les règles de concurrence et d'ordre de l'hôte.
