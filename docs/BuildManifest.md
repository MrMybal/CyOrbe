# Build manifest

What a project that compiles CyOrbe's sources with its own build system (Cyngine does) must know.
`CMakeLists.txt` and `cmake/CyOrbeTracing.cmake` are the reference; this file says the same thing in
words and must be kept in step with them.

## Sources

C++20. Public include directory: `include/`; private: `src/` (for `src/diagnostics/Trace.h` and `src/schedule/ObserverHold.h`). No file
is generated. Three static libraries:

### CyOrbe::Core

```text
src/core/Version.cpp           library version
src/core/Entity.cpp            entity pool (index + generation)
src/core/Component.cpp         component registry, TypeInfo
src/core/JobSystem.cpp         IJobSystem, InlineJobSystem, WorkStealingJobSystem
src/storage/Chunk.cpp          16 KiB chunks and their pool
src/storage/Archetype.cpp      archetypes, columns, change ticks
src/storage/Relations.cpp      relation store (ChildOf, InstanceOf, InSector, InLocalGrid, custom)
src/query/QueryCache.cpp       archetype matching cache
src/query/Hierarchy.cpp        hierarchy levels, transform propagation
src/schedule/Observer.cpp      OnAdd / OnSet / OnRemove observers
src/schedule/CommandBuffer.cpp deferred structural commands
src/schedule/Scheduler.cpp     systems, stages, phases
src/world/Prefab.cpp           prefabs and overrides
src/world/SectorManager.cpp    large-world sectors
src/world/World.cpp            the world
```

### CyOrbe::CyKive (persistence; needs CyKive with its CySkalyr adapter)

```text
src/persistence/WorldSerializer.cpp  binary (.cykive) and JSON world documents, migrations
src/persistence/PrefabAsset.cpp      prefab assets and override patches
src/persistence/SectorStreamer.cpp   sector files, background loading
src/persistence/Replication.cpp      replication packets, rollback
```

### CyOrbe::CAbi (pure C interface; not used by Cyngine)

```text
src/c_api/cyorbe_c.cpp               include/cyorbe/c_api/cyorbe_c.h (C99/C11)
```

No file has options of its own: no SIMD kernel, no file compiled as C (the C test,
`tests/CAbiRegression.c`, is a test only).

## Definitions

| Definition | Where | Value |
|---|---|---|
| `CYORBE_TRACE_ENABLED` | CyOrbe's sources (private) | When not defined: follows `CYINSIGHTLIB_ENABLED`, else 0 (`src/diagnostics/Trace.h`). Set to 1, CyOrbe includes `<CyInsightLib/Macros.hpp>` and must be linked with the shared CyInsightLib runtime. The CMake option `CYORBE_TRACE` defines it. |
| `CYORBE_FORMAT_DATA_DIR` | `tests/FormatBytesRegression.cpp` only | Directory of the reference bytes (`tests/data/format-v2`). |

No `CYORBE_HAS_…` definition: CyOrbe::Core needs no platform choice.

## Compiler options

Nothing beyond the module's options. Under Clang (and clang-cl) CyOrbe is compiled with
`-ffp-contract=off -fno-fast-math` and never `/fp:precise` next to them (Clang 23 rejects the pair);
CySkalyr's package also propagates `-ffp-contract=off` to GCC and Clang users. Under MSVC (`cl.exe`)
`/fp:precise`. CyOrbe adds `-Wno-c2y-extensions` when the compiler knows it: CyInsightLib's trace
macros use `__COUNTER__`.

`CYORBE_CYNGINE_STRICT=ON` reproduces Cyngine's options (Clang only: `/W4 /WX /utf-8 /EHsc /Zi`,
`/MD`, `_ITERATOR_DEBUG_LEVEL=0` with clang-cl; `-Wall -Wextra -Wpedantic -Werror -g
-fno-omit-frame-pointer`, `-fuse-ld=lld`, libstdc++ linked statically with clang++), and
`CYORBE_CYNGINE_TIER=Debug|Development|Test|Shipping` its four tiers (optimisation, `NDEBUG`,
`CYNGINE_BUILD_<TIER>`, `CYNGINE_ASSERTS`, ThinLTO in Shipping). `scripts/validate_cyngine.py` runs
the four tiers with the engine's Clang 23.1.7, CMake and Ninja; with `--cyinsight-source <checkout of
CyInsightLib v0.1.1>` it turns `CYORBE_TRACE` on in Debug, Development and Test, as the engine does.

## Shader programs

None.

## System libraries

| Platform | Library |
|---|---|
| Linux, macOS | `pthread` (CMake `Threads::Threads`, for `WorkStealingJobSystem` and the sector loader) |
| Windows, Android | none |

## Dependencies

CyOrbe is validated against the latest commit of each dependency (`scripts/deps.py` builds them from
it); the minimum versions are those commits' versions.

| Library | Version required | Revision validated | Needed by |
|---|---|---|---|
| CySokl | 0.5.0 (`find_package(CySokl 0.5.0)`) | `b88303472da2a3a6e86ddce0ceeb528a15d5553a` (0.5.0) | Core |
| CySkalyr | 0.12.1 (`find_package(CySkalyr 0.12.1)`) | `b4b8621e21ef0fc85f94156796307039491a6b0b` (0.12.1) | Core |
| CyKive | 0.6.0 with `CYKIVE_WITH_CYSKALYR=ON` (`find_package(CyKive 0.6.0)`) | `e0543b77a3b23e460168c22264fe17bc267e7062` (0.5.0) | CyOrbe::CyKive |
| CyInsightLib | 0.1.1 (`find_package(CyInsightLib 0.1.1)`) | `bc844721f2c1be0d037cc506be4f7d0d921329a4` (tag `v0.1.1`) | only when `CYORBE_TRACE_ENABLED` is 1, as one shared runtime for the process |

## Grouping sources (unity build)

Not verified: compile the sources file by file.

## Threads, allocations, process

- Every parallel loop goes through `IJobSystem`, which the host provides (`Scheduler::run`,
  `World::propagateTransforms`, `QueryBuilder::parallelEachChunk`). CyOrbe creates no thread for
  them; `WorkStealingJobSystem` (worker threads) exists only when the host constructs it (the C
  interface does when asked for more than one worker).
- `SectorStreamer`: with `setBackgroundRunner`, a sector load is handed to the host as a task and
  CyOrbe creates no thread; without a runner, each load runs on a thread of CyOrbe's own
  (`std::async`), joined by `waitAll()` and the destructor.
- No function-local static or `thread_local` keeps an allocation: the type descriptions of the
  deferred commands are held by each `ThreadCommandBuffer`, and the value written by `add<T>()` on
  a dead entity goes to a slot of the world. The only `thread_local` is the worker index of
  `WorkStealingJobSystem` (an integer). `tests/ShutdownAllocationRegression.cpp` counts the heap
  blocks left once every world, scheduler and job system is gone: none.
- CyOrbe::CyKive uses CyKive, which keeps a few allocations until thread or process exit (see
  CyKive's own `docs/BuildManifest.md`).
- Nothing runs before `main` that allocates.
- No process is started, nothing is downloaded at run time (the trace option fetches CyInsightLib
  at configuration only when no package is found, and never with
  `FETCHCONTENT_FULLY_DISCONNECTED=ON`).

## Tests

| Test | Source |
|---|---|
| `CyOrbe.TracingRegression` | `tests/TracingRegression.cpp` |
| `CyOrbe.Contracts` | `tests/Contracts.cpp` |
| `CyOrbe.ArchetypeQueryRegression` | `tests/ArchetypeQueryRegression.cpp` |
| `CyOrbe.RelationsPrefabRegression` | `tests/RelationsPrefabRegression.cpp` |
| `CyOrbe.SchedulerDeterminismRegression` | `tests/SchedulerDeterminismRegression.cpp` |
| `CyOrbe.CySkalyrLink` | `tests/CySkalyrLink.cpp` |
| `CyOrbe.ShutdownAllocationRegression` | `tests/ShutdownAllocationRegression.cpp` (replaces the global `operator new`) |
| `CyOrbe.TagColumnAccess` | `tests/TagColumnAccess.cpp` (`With<Tag>`: the control) |
| `CyOrbe.TagColumnReadRejected`, `CyOrbe.TagColumnWriteRejected` | `tests/TagColumnAccess.cpp` with `CYORBE_EXPECT_TAG_READ` / `CYORBE_EXPECT_TAG_WRITE`: targets left out of the build; the test builds them and passes only if the build stops on the `static_assert` of `cyorbe/query/Query.h`. Not a source of the library: an engine that ports the suites can leave these two out |
| `CyOrbe.CAbiRegression` | `tests/CAbiRegression.c` (with CyOrbe::CAbi) |
| `CyOrbe.CyKivePersistenceRegression` | `tests/CyKivePersistenceRegression.cpp` (with CyOrbe::CyKive) |
| `CyOrbe.FormatVersionRegression` | `tests/FormatVersionRegression.cpp` (with CyOrbe::CyKive) |
| `CyOrbe.FormatBytesRegression` | `tests/FormatBytesRegression.cpp` (with CyOrbe::CyKive; reference bytes in `tests/data/format-v2`) |
