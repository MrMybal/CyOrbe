# Parallel Scheduler & Determinism

## Execution Phases

Systems are assigned to one of six ordered phases:

1. `Phase::PreUpdate`
2. `Phase::FixedPhysics`
3. `Phase::Update`
4. `Phase::TransformPropagate`
5. `Phase::PostUpdate`
6. `Phase::RenderExtract`

## Automatic Read/Write Conflict DAG

Each system declares `read<T>()`, `write<T>()`, or `exclusive()` accesses. `Scheduler::compile()` partitions systems within each phase into topological stages:

- Systems with disjoint writes (including shared `Read<T>` + `Read<T>`) are placed in the **same parallel stage** and dispatched concurrently via `IJobSystem::executeBatch`.
- Systems with Read/Write or Write/Write conflicts are serialized across consecutive stages while preserving deterministic registration order.
- `QueryCache` uses `std::shared_mutex` to protect its cache. Component access and callback captures must still obey the declared system access and application synchronization rules.

## Reactive Systems

`ctx.lastRunTick` is the world tick of the previous run of the system. `.sinceTick(ctx.lastRunTick)` with `Changed<T>` gives everything written since, once, wherever it was written: another stage or phase, a deferred command, an observer, the host between two runs. For that, the world tick advances at the start of `Scheduler::run` and after every stage, before the playback of its commands: it is not a count of frames. The number of ticks per run depends on the stages only, never on the number of workers.

After `World::clear()`, a load, or a run on another world, `lastRunTick` starts again from 0 (`World::contentId()` tells the contents apart). A system must declare what it reads: in the same parallel stage as an undeclared writer, it shares its tick.

## Deterministic Thread-Local CommandBuffers

During parallel jobs, structural mutations (`createEntity`, `destroyEntity`, `addComponent`, `setComponent`, `removeComponent`, `addRelation`, `removeRelation`) are recorded into per-worker `ThreadCommandBuffer` instances backed by fixed-address 16 KB linear arena blocks:

- Every command is tagged with `CommandSortKey { systemOrderId, chunkIndex, rowIndex, sequenceIndex }`.
- At stage sync points, `CommandBufferSet::playback(world)` merges all worker buffers by stably sorting strictly on `CommandSortKey` (never OS thread ID or timing).
- Deferred entity handles (`DeferredEntity`) resolve in canonical order. Equivalent inputs, unambiguous logical sort keys and deterministic application systems are required for matching entity assignments and state across worker counts.
- CyOrbe's own maths (transform propagation, sectors) go through CySkalyr, whose results are specified bit for bit: the same inputs give the same bits on every compiler, operating system and CPU. The build avoids `/fp:fast` and `-ffast-math`, and `CySkalyr::CySkalyr` propagates `-ffp-contract=off` to GCC and Clang; the `CyOrbe.CySkalyrLink` test checks `cyskalyr::floatEnvironmentIsStrict()`. Application systems keep that property only if they use CySkalyr's functions (not `<cmath>`) and the same compiler rules. Validate replay behavior with the application's actual components and inputs.
