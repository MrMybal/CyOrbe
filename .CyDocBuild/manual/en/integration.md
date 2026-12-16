---
id: integration
title: Integrate an installed package
description: Link exported CMake targets and connect engine services to the world.
section: Integration
parent: cabi
order: 41
revision: 2
---

## CMake consumer {#cmake}

After [installing CyOrbe](doc:build#standalone), use this consumer `CMakeLists.txt` with the quickstart's `main.cpp`:

```cmake
cmake_minimum_required(VERSION 3.24)
project(MySimulation LANGUAGES CXX)
find_package(CyOrbe 0.4 CONFIG REQUIRED)
add_executable(MySimulation main.cpp)
target_link_libraries(MySimulation PRIVATE CyOrbe::Core)
```

Configure with the installed prefix, replacing the illustrative path:

```sh
cmake -S . -B build "-DCMAKE_PREFIX_PATH=/path/to/CyOrbe/build/install;/path/to/CySkalyr/build/install;/path/to/CySokl/build/install"
cmake --build build
```

Choose `CyOrbe::Core` for the world layer, `CyOrbe::CAbi` for a C-facing host, and `CyOrbe::CyKive` for persistence. `CyOrbe::CyOrbe` aggregates enabled modules. The exported package resolves CySkalyr 0.12.1 (and through it CySokl 0.4.0), so their prefixes must be discoverable too, and so must CyKive's for a persistence-enabled installation. Linking `CyOrbe::Core` gives your targets C++20, CySkalyr's headers and, on GCC and Clang, `-ffp-contract=off`.

## Connect host services {#services}

- **Rendering:** observe component additions/removals for resource lifetime and query changed world transforms for uploads.
- **Physics:** schedule fixed-step work, use `InLocalGrid` where appropriate and coordinate external physics state with your rollback policy.
- **Worker pool:** implement `IJobSystem` to use an existing executor. Preserve the interface's completion and synchronization expectations.
- **Persistence:** register the host's schemas and migrations with `PersistenceRegistry` before save/load or replication.

These are integration patterns; CyOrbe does not embed a renderer or physics engine. Keep ownership and threading boundaries explicit. Synchronize structural updates with active world readers.

## Public header map {#headers}

| Include path under `cyorbe/` | Public responsibility |
| --- | --- |
| `CyOrbe.h`, `world/World.h` | Core world façade |
| `query/Query.h`, `query/Hierarchy.h` | Typed traversal and transforms |
| `schedule/Scheduler.h`, `schedule/CommandBuffer.h` | Execution and queued mutations |
| `world/Prefab.h`, `world/SectorManager.h` | In-memory organization |
| `persistence/WorldSerializer.h`, `persistence/PrefabAsset.h` | Optional serialization and prefab patches |
| `persistence/SectorStreamer.h`, `persistence/Replication.h` | Optional streaming, replication and rollback |
| `c_api/cyorbe_c.h` | C/FFI declarations |

## Ship the manual {#manual}

Keep `Documentation.html`, `DocAI.md` and the full `DocData/` tree together in your distribution. Native help actions can open a properly encoded file URL followed by a route such as `#/en/queries/changes` or `#/fr/queries/changes`. Construct the file URL with your platform's path-to-URL API; do not concatenate unescaped filesystem paths. CyOrbe itself has no GUI or F1 binding.
