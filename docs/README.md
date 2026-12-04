# Technical notes

The complete current user manual is [Documentation/Documentation.html](../Documentation/Documentation.html#/en/overview), with a [French edition](../Documentation/Documentation.html#/fr/overview). Download or clone the repository and open that file locally, keeping its `DocData/` directory alongside it.

This folder retains implementation-oriented notes and the original architecture specification. `ExecutionPlan.md` describes the design brief and intended targets, rather than a platform support guarantee. `Validation.md` records historical measurements from a particular machine and workload; they are not performance guarantees.

- [Architecture](Architecture.md)
- [Archetypes and chunks](ArchetypesAndChunks.md)
- [Relations and prefabs](RelationsAndPrefabs.md)
- [Scheduler and determinism](SchedulerAndDeterminism.md)
- [Streaming and replication](StreamingAndReplication.md)
- [C ABI](CAbiGuide.md)
- [Consumer integration](ConsumerHandoff.md)
- [Build manifest](BuildManifest.md): what a build system other than CMake (Cyngine) must know
