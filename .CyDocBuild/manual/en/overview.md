---
id: overview
title: CyOrbe manual
description: Choose a starting point for the C++20 entity and world library.
section: Start here
order: 0
revision: 3
next: quickstart
---

## A world built from components {#introduction}

CyOrbe 0.3.2 is a C++20 Entity Component System and world manager built on CySkalyr, the maths library shared by every Cyngine library. Its frame is Cyngine's: +X forward, +Y right, +Z up, left-handed, 1 unit = 1 cm; world transforms are f64 and give the same bits on every machine. Use it to store simulation state, process matching components, organize hierarchies and coordinate systems in an engine or application. It is a library, so your host application supplies its user interface, rendering, physics and networking transport.

Entities identify objects; components contain their data. Entities with the same component signature share an archetype, whose chunks store component columns contiguously. Queries select those columns, and the scheduler coordinates declared read/write access.

## Choose your task {#tasks}

- [Build the library](doc:build) and [create your first world](doc:quickstart).
- Understand [entity and component lifetime](doc:entities) and [queries and change tracking](doc:queries).
- Organize [relations, hierarchies and prefabs](doc:relations).
- Run [systems, deferred commands and observers](doc:scheduling).
- Capture [CyOrbe timings and metrics](doc:tracing) in the host application with CyInsightLib.
- Add [persistence, streaming and replication](doc:persistence) with the optional CyKive module.
- Integrate [the C interface](doc:cabi) or [an installed CMake package](doc:integration).
- Resolve [common problems](doc:troubleshooting) and review [licenses](doc:licenses).

## Select a target {#targets}

| Target | Purpose | Dependency |
| --- | --- | --- |
| `CyOrbe::Core` | Entities, storage, queries, hierarchy, scheduler and in-memory sectors | C++ standard library, CySkalyr 0.12.0 and CySokl 0.3.1 |
| `CyOrbe::CAbi` | C-facing interface for application-provided bindings | Core |
| `CyOrbe::CyKive` | Persistence, streaming, snapshots and rollback | Core and CyKive 0.5.0+ with its CySkalyr adapter |
| `CyOrbe::CyOrbe` | Umbrella target | All targets enabled in the build |

## Use this manual {#navigation}

Open `Documentation.html` with its complete `DocData/` directory alongside it. Choose English or French, navigate the topic tree or use search (`Ctrl+K`). Page links include their locale and stable page ID in the URL fragment. The reader is generated with CyDoc 0.2.0; reading needs neither Node.js nor a server.
