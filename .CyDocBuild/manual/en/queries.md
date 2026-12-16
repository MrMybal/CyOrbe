---
id: queries
title: Queries and change tracking
description: Select component columns and process changed chunks.
section: World and data
parent: entities
order: 11
revision: 2
---

## Declare access {#access}

`world.query<Read<A>, Write<B>>()` selects entities with both components. The callback receives read-only A and mutable B data. `With<T>` and `Without<T>` constrain membership; a tag (empty type) has no data, so filter on it with `With<Tag>` (`Read<Tag>` and `Write<Tag>` do not compile); `.without<Tag>()` adds an exclusion. Use `each()` for rows, `eachChunk()` for contiguous arrays, or `parallelEachChunk(jobSystem, callback)` to dispatch chunks through an `IJobSystem`.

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

This fragment uses the `Velocity` (a `cyskalyr::DVec3`) and empty `StaticTag` types from `examples/BasicArchetypeAndQueries.cpp`. Only access the first `chunk.count()` entries. Component array pointers are valid for that storage state; do not keep them across structural mutations.

## Track changes by tick {#changes}

Save `world.currentTick()`, advance the world tick before the next update, then pass the saved value to `.sinceTick(lastTick)`:

```cpp
const auto lastTick = world.currentTick();
world.advanceTick();
// Apply this frame's writes here.
const auto count = world.query<cyorbe::Read<cyorbe::LocalTransform>,
                               cyorbe::Changed<cyorbe::LocalTransform>>()
    .sinceTick(lastTick).count();
```

`Write<T>`, `getMut<T>`, `set<T>` and additions stamp the relevant column. `Read<T>` and const access do not. Transform propagation stamps a `WorldTransform` column only where a value changed. `Changed<T>` selects a whole chunk if its column changed, so `count` may include untouched entities in the same chunk. Keep separate consumer ticks for independent uploads or processing stages.

## Parallel callbacks {#parallel}

Treat callback captures as shared state. Avoid unsynchronized increments or container writes from concurrent callbacks. Declare the same component accesses in the [scheduler](doc:scheduling#systems), and record structural changes rather than mutating the world during an active parallel traversal.
