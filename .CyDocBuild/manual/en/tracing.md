---
id: tracing
title: Debug and profile with CyInsightLib
description: Capture CyOrbe timings and metrics in the application's shared tracing session.
section: Execution
parent: scheduling
order: 21
revision: 1
---

## Enable instrumentation {#build}

Set `CYORBE_TRACE=ON`, or use the `trace` preset. It instruments CyOrbe's implementation, including Core, CAbi and the optional CyOrbe::CyKive module. It does not enable tracing in CySkalyr, CySokl or CyKive itself. The public C/C++ headers keep the same interfaces and require no tracing SDK includes.

```sh
python scripts/build.py --preset trace --cykive-prefix ../CyKive/build/install
ctest --preset trace --output-on-failure
```

The provider first reuses a parent application's `CyInsightLib::CyInsightLib` target, then looks for an installed CyInsightLib 0.1.0 package. Otherwise it fetches the official private Git repository at revision `fc67532b4e4d4a848820e537b594ccb003ef3895`, matching the [CyInsightLib integration guide](https://github.com/MrMybal/CyInsightLib/blob/main/docs/Integration.md). Use your Git credential manager; credentials do not belong in CMake files or URLs. A fetched runtime is shared and its options are scoped to that dependency.

For offline configuration, supply a compatible installed package in `CMAKE_PREFIX_PATH`, or point `FETCHCONTENT_SOURCE_DIR_CYINSIGHTLIB` to a checkout of the pinned revision. The normal `CYORBE_TRACE=OFF` build neither downloads nor links CyInsightLib, and tracing arguments are not evaluated. Tracing is independent of optimization and does not change the simulation's state.

## Let the host own the session {#session}

CyOrbe never creates a session, starts a collector or opens a capture file. Your executable links the same shared runtime and controls its lifetime:

```cpp
#include <CyInsightLib/CyInsight.hpp>

cyi::Session session;
cyi::Config config;
config.file = "capture.cytrace";
std::string error;
const bool tracing = session.Start(config, error);
// Run your application even if tracing could not start.
// The host brackets frames with CYI_FRAME_BEGIN(id) / CYI_FRAME_END().
// Close scopes and join producers before session.Stop().
```

Use the complete `examples/TraceCapture.cpp` in the repository as an executable example. With the `trace` preset, run `build/trace/CyOrbeExampleTrace` (on Windows, `build\trace\CyOrbeExampleTrace.exe`) and pass an optional capture filename. The default is `cyorbe.cytrace` in the current directory. Open the file in CyInsight. An empty `config.file` enables live-only collection.

The example also runs with tracing disabled: it performs the same simulation without a session or capture. Session startup failure is reported while the simulation continues. The host chooses frame IDs; CyOrbe's scheduler does not overwrite the application's frame ownership.

## Read the measurements {#measurements}

The `CyOrbe.*` scopes cover scheduler compilation, phases and system execution; worker tasks and dispatch; command playback; query matching; hierarchy propagation; prefab instantiation; sector synchronization; persistence; streaming; replication and rollback. Scopes measure inclusive elapsed time. They are placed at operation boundaries rather than on every entity or component access.

System execution uses a constant scope name, while `CyOrbe.System` debug logs copy the registered system's name. Numeric observations include entity, system, worker, command and task counts, phase/system indices, hierarchy levels, merged entities and received replication packet bytes. Values describe the most recent observation and are not an aggregate across multiple worlds.

The host can call `session.Read()` outside measured work to retrieve collected scopes, metrics and loss information. With `background_thread=false`, it must call `Pump()` explicitly. Size `max_threads`, `events_per_thread` and history limits for the workload; inspect dropped/oversized events and collector errors before drawing timing conclusions. Tracing adds measurement overhead.

## Share and deploy one runtime {#deployment}

Use one compatible shared CyInsightLib runtime per process. Provide it in the application's root before `add_subdirectory(CyOrbe)`, and link that same target into the executable. CyOrbe only applies tracing settings to its own targets. Compiler, architecture, standard library and C/C++ runtime settings must match the runtime package.

A separately installed trace-enabled CyOrbe package calls `find_dependency(CyInsightLib 0.1.0 CONFIG)` and restores the static libraries' link to that runtime. Install CyInsightLib separately; a fetched build does not embed a private SDK in the CyOrbe prefix. Set `CMAKE_PREFIX_PATH` to both installations, alongside the normal CySkalyr/CySokl and optional CyKive prefixes.

CyOrbe's examples/tests copy dependent DLLs beside their executables on Windows. The consuming application must deploy one `CyInsightLib.dll`, or resolve the same `.so`/`.dylib` through its platform's loader paths. Stop tracing and join producers before unloading a module that owns instrumentation descriptions. Do not manage sessions from `DllMain` or static DLL destructors.
