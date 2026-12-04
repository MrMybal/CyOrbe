---
id: build
title: Build and install
description: Configure Core, CAbi and optional CyKive targets with CMake.
section: Start here
parent: overview
order: 1
revision: 3
---

## Requirements {#requirements}

Use a C++20 compiler and CMake 3.24 or later. The supplied `debug`, `release`, `asan` and `shared` presets use Ninja and enable tests, examples and measurements. On Windows, use a Visual Studio developer terminal with MSVC available. Python is optional for the helper scripts. The default configuration does not download dependencies. Optional tracing can fetch CyInsightLib.

CyOrbe needs two Cyngine libraries, installed first: **CySokl 0.3.1** (foundation) and **CySkalyr 0.11.1** (maths). Install each with its own `python scripts/build.py --install-prefix build/install` (add `--shared --install-prefix build/install-shared` for the shared variant). Never compile code that uses CyOrbe with `-ffast-math`, `/fp:fast` or `-march=native`.

## Build the library {#standalone}

Run from the repository root:

```sh
cmake --preset release -DCYORBE_ENABLE_CYKIVE=OFF "-DCMAKE_PREFIX_PATH=<abs>/CySkalyr/build/install;<abs>/CySokl/build/install"
cmake --build --preset release
ctest --preset release --output-on-failure
cmake --install build/release --prefix build/install
```

Replace `<abs>` with the absolute path of the folder that holds the CySkalyr and CySokl checkouts. The installed prefix contains public headers, libraries and the CMake package under `lib/cmake/CyOrbe`; that package finds CySkalyr (and CySokl) again through `find_dependency`. The included manual is installed under `share/doc/CyOrbe/Documentation`. See [consumer integration](doc:integration). The default CMake configuration outside the presets leaves tests, measurements and examples disabled.

## Options {#options}

| Setting | Default | Effect |
| --- | --- | --- |
| `CYORBE_TRACE` | `OFF` | Enable [CyInsightLib tracing](doc:tracing) in CyOrbe only |
| `CYORBE_BUILD_CABI` | `ON` | Build the C interface |
| `CYORBE_BUILD_TESTS` | `OFF` | Build regression and contract tests |
| `CYORBE_BUILD_EXAMPLES` | `OFF` | Build example executables |
| `CYORBE_BUILD_MEASUREMENTS` | `OFF` | Build measurements executable |
| `CYORBE_ENABLE_CYKIVE` | `AUTO` | Detect CyKive; `ON` requires it, `OFF` excludes it |
| `CYORBE_SANITIZE_ADDRESS` | `OFF` | AddressSanitizer instrumentation |
| `CYORBE_SANITIZE_UNDEFINED` | `OFF` | UndefinedBehaviorSanitizer on Clang/GCC |
| `CYORBE_CYNGINE_STRICT` | `OFF` | Cyngine's compiler options (Clang only): warnings as errors, no contraction, `/MD` |
| `CYORBE_CYNGINE_TIER` | empty | One of Cyngine's tiers: `Debug`, `Development`, `Test`, `Shipping` (implies `CYORBE_CYNGINE_STRICT`) |

Static or shared CySkalyr is decided by the package found on `CMAKE_PREFIX_PATH` (`build/install` or `build/install-shared`). Use one copy of CySkalyr and CySokl per process: never mix a static and a shared one.

## Enable persistence {#cykive}

`CyOrbe::CyKive` requires **CyKive 0.4.1 or later, built with its CySkalyr adapter** (`CYKIVE_WITH_CYSKALYR=ON`: target `CyKive::CySkalyr`, header `cykive/reflect/CySkalyrAdapters.h`). That header holds the only `cykive::TypeSchema` of the CySkalyr types (`CySkalyr.DVec3`, `CySkalyr.DQuat`, `CySkalyr.SectorCoord`, version 1): CyOrbe never specialises one itself. CMake checks the target and the canonical form by a trial compilation; without them `-DCYORBE_ENABLE_CYKIVE=ON` stops with the reason and `AUTO` warns and builds Core and CAbi only. `CyOrbe.FormatBytesRegression` compares every format with `tests/data/format-v2` (recorded with CyKive 0.3.0, the same bytes on Windows, Linux and Android).

Install CyKive 0.4.1 or later, built with `-DCYKIVE_WITH_CYSKALYR=ON`, first. With the sibling layout used in the examples:

```sh
cmake --preset release -DCYORBE_ENABLE_CYKIVE=ON "-DCMAKE_PREFIX_PATH=<abs>/CySkalyr/build/install;<abs>/CySokl/build/install;../CyKive/build/install"
cmake --build --preset release
ctest --preset release --output-on-failure
cmake --install build/release --prefix build/install
```

`AUTO` can change the available umbrella targets according to the installed packages. Use `ON` or `OFF` explicitly for reproducible target selection.

## Helpers and other targets {#helpers}

`python scripts/build.py --preset release --install --install-prefix build/install` configures, builds and installs, with persistence. On Windows it can load the Visual Studio environment when CMake is absent from `PATH`. `python scripts/validate.py` builds and tests the `debug`, `release`, `asan` and `shared` presets and prints the revision of each dependency it was validated against.

Both scripts build against the **latest commit** of the sibling checkouts `../CySokl`, `../CySkalyr` and `../CyKive` (or `CYSOKL_SOURCE_DIR`, `CYSKALYR_SOURCE_DIR`, `CYKIVE_SOURCE_DIR`): `scripts/deps.py` exports the committed `HEAD` of each (uncommitted work is ignored) and builds the three libraries for the preset (Debug runtime, AddressSanitizer, shared CySokl and CySkalyr), out of their trees, into `build/deps/` of this repository; nothing is written in their checkouts. A preset is rebuilt only when one of the three commits changes. `--cykive-prefix` uses another CyKive installation instead.

`python scripts/validate_cyngine.py` builds and tests CyOrbe as Cyngine compiles it: the engine's Clang 23.1.7, CMake and Ninja, its toolchain file and its four tiers (`--wsl` also runs them on Linux in WSL; `--cyinsight-source` followed by a CyInsightLib v0.1.1 checkout turns the [trace](doc:tracing) on in Debug, Development and Test, as the engine does). The engine must have been prepared on the machine. `docs/BuildManifest.md` lists what a build system other than CMake must know.

`python scripts/build_android.py --ndk /path/to/ndk` provides an Android ARM64 build using the included toolchain, default API level 26, against the `install-android-arm64-v8a` packages of CySkalyr and CySokl (set `ANDROID_NDK_HOME` as well: the toolchain file reads it). This is a cross-compilation path; validate the resulting library in your Android application. Windows x64/MSVC is the locally exercised configuration; do not assume a platform has been validated just because CMake can generate a build for it.
