---
id: troubleshooting
title: Troubleshooting
description: Diagnose missing packages, unexpected query results and inconsistent state.
section: Reference
order: 50
revision: 2
---

## CMake cannot find CyOrbe or CyKive {#packages}

Point `CMAKE_PREFIX_PATH` to an installation prefix, not a source folder or library file. Confirm that it contains `lib/cmake/CyOrbe/CyOrbeConfig.cmake`. Include the CySkalyr and CySokl prefixes as well (and CyKive's for a persistence-enabled installation), using a quoted semicolon-separated list. A message about `CySkalyr` or `CySokl` means one of those prefixes is missing or too old (CySkalyr 0.11.1 and CySokl 0.3.1 are required). If persistence is not required, configure CyOrbe with `CYORBE_ENABLE_CYKIVE=OFF` and install that build.

Success means `find_package` resolves the exported targets and the consumer links without manually listing their implementation libraries.

## The compiler or Ninja is unavailable {#toolchain}

Use a Visual Studio developer terminal on Windows. Verify that CMake, Ninja and the compiler are available in that terminal. The Python build helper can load MSVC's environment when CMake is not on `PATH`. Use a compiler supporting C++20; the supplied presets require Ninja.

## Changed queries return too many entities {#changed}

`Changed<T>` works at chunk granularity. A write to one entity marks its column in that chunk, and the query can visit other entities in the chunk. Save the consumer tick, advance before subsequent writes and use `.sinceTick(savedTick)`. Check that read-only paths use `Read<T>` or const access rather than `getMut<T>`.

## A component pointer or handle stops working {#lifetime}

Check `isAlive(entity)` and whether `get<T>` returns a non-null pointer. Adding/removing components, destroying entities and row compaction can invalidate component addresses. Reacquire the pointer after structural changes; queue those changes while parallel readers are active.

## State differs between worker counts {#state}

Check declared system access, shared callback captures, deterministic inputs and command keys. Logical `(systemOrderId, chunkIndex, rowIndex, sequenceIndex)` keys must not depend on worker completion. Avoid timing-dependent reductions or external side effects. Compare equivalent world states at the same simulation tick; a state hash alone does not cover external systems.

## Loaded data or network updates are incomplete {#data}

Verify that all required components and tags have codecs/schemas registered, migrations are present and every returned `Status` or `Expected` is checked. Keep remapping contexts consistent for related sectors. For replication, coordinate packet delivery and the sender's advancing baseline; an undelivered delta cannot be repaired by assuming the receiver applied it.

## Report a reproducible problem {#report}

Use the [issue tracker](https://github.com/MrMybal/CyOrbe/issues). Include the version, platform, compiler, relevant CMake options and a minimal example with synthetic data. State the expected and actual behavior and the exact failure message.
