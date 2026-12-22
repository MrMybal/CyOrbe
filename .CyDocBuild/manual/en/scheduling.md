---
id: scheduling
title: Systems, commands and observers
description: Declare access conflicts and synchronize structural changes deterministically.
section: Execution
order: 20
revision: 2
---

## Register systems {#systems}

`Scheduler::addSystem(name, phase)` returns a builder supporting `read<T>()`, `write<T>()`, `exclusive()` and `run(callback)`. The callback receives `SystemContext`, including the world, job system and delta time. Declare every component access; the scheduler cannot infer accesses hidden in application code.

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

Within a phase, disjoint accesses can run in the same parallel stage. Read/write and write/write conflicts create ordering dependencies. `InlineJobSystem` provides a serial executor; `IJobSystem` is the integration point for an existing worker pool.

## Ordered phases {#phases}

The phase order is `PreUpdate`, `FixedPhysics`, `Update`, `TransformPropagate`, `PostUpdate`, then `RenderExtract`. Place transform propagation after the systems that modify local transforms. Fixed-step timing and repeated physics updates remain application responsibilities.

## Reactive systems {#reactive}

A system that only handles what changed passes `ctx.lastRunTick` to its query:

```cpp
ctx.world.query<cyorbe::Read<cyorbe::WorldTransform>, cyorbe::Changed<cyorbe::WorldTransform>>()
    .sinceTick(ctx.lastRunTick)
    .each([](const cyorbe::WorldTransform& t) { /* upload */ });
```

It receives every write made since its previous run, once: by another stage or phase, by a deferred command, by an observer, or by the host between two runs. The world tick advances at the start of `Scheduler::run` and after each stage; it does not count frames. After `World::clear()` or a load, `lastRunTick` starts again from 0.

## Deferred structural commands {#commands}

Use a worker's `ThreadCommandBuffer` to record entity creation/destruction, component changes and relation changes during parallel work. `CommandBufferSet::playback(world)` applies queued commands at synchronization points. A `DeferredEntity` identifies a queued creation until playback resolves it.

Each command carries `CommandSortKey { systemOrderId, chunkIndex, rowIndex, sequenceIndex }`. Assign keys from logical work order, with an unambiguous sequence for commands on the same row. Do not use thread IDs, completion order or wall-clock time as sort keys.

## Determinism boundaries {#determinism}

Canonical ordering makes deferred operations independent of worker completion order. Your system algorithms, access declarations, random inputs and reduction order must also be deterministic. The project's compiler flags avoid fast floating-point modes; that does not establish identical floating-point results across different architectures or compilers. Use `World::stateHash64()` to compare the state relevant to your replay scenario.

## Observers {#observers}

`world.onAdd<T>`, `world.onRemove<T>` and `world.onSet<T>` register callbacks for component events. Immediate mode runs with the triggering operation; deferred mode flushes at a synchronization point. A callback may add or remove components of the entity it receives: the callbacks that follow and the reference returned by `add` name the component where it is by then, and a callback is not called for a component an earlier one removed. References the callback itself holds are stale after such an edit. Keep observer side effects compatible with the host's threading and ordering rules.
