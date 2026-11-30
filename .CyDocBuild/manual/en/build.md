---
id: build
title: Build and install
description: Configure Core, CAbi and optional CyKive targets with CMake.
section: Start here
parent: overview
order: 1
revision: 2
---

## Requirements {#requirements}

Use a C++20 compiler and CMake 3.24 or later. The supplied `debug`, `release`, `asan` and `shared` presets use Ninja and enable tests, examples and measurements. On Windows, use a Visual Studio developer terminal with MSVC available. Python is optional for the helper scripts. CMake configuration does not download dependencies.

CyOrbe needs two Cyngine libraries, installed first: **CySokl 0.2** (foundation) and **CySkalyr 0.6** (maths). Install each with its own `python scripts/build.py --install-prefix build/install` (add `--shared --install-prefix build/install-shared` for the shared variant). Never compile code that uses CyOrbe with `-ffast-math`, `/fp:fast` or `-march=native`.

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
| `CYORBE_BUILD_CABI` | `ON` | Build the C interface |
| `CYORBE_BUILD_TESTS` | `OFF` | Build regression and contract tests |
| `CYORBE_BUILD_EXAMPLES` | `OFF` | Build example executables |
| `CYORBE_BUILD_MEASUREMENTS` | `OFF` | Build measurements executable |
| `CYORBE_ENABLE_CYKIVE` | `AUTO` | Detect CyKive; `ON` requires it, `OFF` excludes it |
| `CYORBE_SANITIZE_ADDRESS` | `OFF` | AddressSanitizer instrumentation |
| `CYORBE_SANITIZE_UNDEFINED` | `OFF` | UndefinedBehaviorSanitizer on Clang/GCC |

Static or shared CySkalyr is decided by the package found on `CMAKE_PREFIX_PATH` (`build/install` or `build/install-shared`). Use one copy of CySkalyr and CySokl per process: never mix a static and a shared one.

## Enable persistence {#cykive}

**`CyOrbe::CyKive` is frozen** until CyKive ships its CySkalyr adapter: the `cykive::TypeSchema` of `cyskalyr::DVec3` (`"CySkalyr.DVec3"`: 1 x, 2 y, 3 z), `cyskalyr::DQuat` (`"CySkalyr.DQuat"`: 1 x, 2 y, 3 z, 4 w, `w` = 1.0 by default) and `cyskalyr::SectorCoord` (`"CySkalyr.SectorCoord"`: 1 x, 2 y, 3 z), all version 1, shared by every Cyngine library. Its sources stay in the repository and are not compiled. CMake lifts the freeze by itself once the installed CyKive exports the target `CyKive::CySkalyr` (CyKive built with `CYKIVE_WITH_CYSKALYR`, header `cykive/reflect/CySkalyrAdapters.h`) and a trial compilation confirms the canonical form; `CyOrbe.FormatBytesRegression` then compares every format with the bytes recorded before the freeze (`tests/data/format-v2`). Until then `-DCYORBE_ENABLE_CYKIVE=ON` stops with that explanation, and `AUTO` builds Core and CAbi only.

Once the adapter is available, install a compatible CyKive package first. With the sibling layout used in the examples:

```sh
cmake --preset release -DCYORBE_ENABLE_CYKIVE=ON "-DCMAKE_PREFIX_PATH=<abs>/CySkalyr/build/install;<abs>/CySokl/build/install;../CyKive/build/install"
cmake --build --preset release
ctest --preset release --output-on-failure
cmake --install build/release --prefix build/install
```

`AUTO` can change the available umbrella targets according to the installed packages. Use `ON` or `OFF` explicitly for reproducible target selection.

## Helpers and other targets {#helpers}

`python scripts/build.py --preset release --install --install-prefix build/install` configures, builds and installs. It passes the CySkalyr and CySokl packages of the sibling checkouts (`../CySkalyr`, `../CySokl`) for the chosen preset; `--cykive-prefix` enables persistence (frozen for now, see [above](doc:build#cykive)). On Windows it can load the Visual Studio environment when CMake is absent from `PATH`. `python scripts/validate.py` builds and tests the `debug`, `release`, `asan` and `shared` presets.

The installed CySkalyr and CySokl packages contain the Release configuration only. MSVC's Debug runtime cannot link them, and AddressSanitizer wants instrumented libraries: for the `debug` and `asan` presets, `scripts/deps.py` builds both from the committed `HEAD` of the sibling checkouts (uncommitted work is ignored), out of their trees, into `build/deps/` of this repository (nothing is written in their checkouts).

`python scripts/build_android.py --ndk /path/to/ndk` provides an Android ARM64 build using the included toolchain, default API level 26, against the `install-android-arm64-v8a` packages of CySkalyr and CySokl (set `ANDROID_NDK_HOME` as well: the toolchain file reads it). This is a cross-compilation path; validate the resulting library in your Android application. Windows x64/MSVC is the locally exercised configuration; do not assume a platform has been validated just because CMake can generate a build for it.
