---
id: build
title: Build and install
description: Configure Core, CAbi and optional CyKive targets with CMake.
section: Start here
parent: overview
order: 1
revision: 1
---

## Requirements {#requirements}

Use a C++20 compiler and CMake 3.24 or later. The supplied `debug`, `release` and `asan` presets use Ninja and enable tests, examples and measurements. On Windows, use a Visual Studio developer terminal with MSVC available. Python is optional for the helper scripts. CMake configuration does not download dependencies.

## Build the standalone library {#standalone}

Run from the repository root:

```sh
cmake --preset release -DCYORBE_ENABLE_CYKIVE=OFF
cmake --build --preset release
ctest --preset release --output-on-failure
cmake --install build/release --prefix build/install
```

The installed prefix contains public headers, libraries and the CMake package under `lib/cmake/CyOrbe`. The included manual is installed under `share/doc/CyOrbe/Documentation`. See [consumer integration](doc:integration). The default CMake configuration outside the presets leaves tests, measurements and examples disabled.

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

## Enable persistence {#cykive}

Install a compatible CyKive package first. With the sibling layout used in the examples:

```sh
cmake --preset release -DCYORBE_ENABLE_CYKIVE=ON -DCMAKE_PREFIX_PATH=../CyKive/build/install
cmake --build --preset release
ctest --preset release --output-on-failure
cmake --install build/release --prefix build/install
```

`AUTO` can change the available umbrella targets according to the installed packages. Use `ON` or `OFF` explicitly for reproducible target selection.

## Helpers and other targets {#helpers}

`python scripts/build.py --preset release --install --install-prefix build/install` configures, builds and installs. `--cykive-prefix` enables persistence. On Windows it can load the Visual Studio environment when CMake is absent from `PATH`.

`python scripts/build_android.py --ndk /path/to/ndk` provides an Android ARM64 build using the included toolchain, default API level 26. This is a cross-compilation path; validate the resulting library in your Android application. Windows x64/MSVC is the locally exercised configuration; do not assume a platform has been validated just because CMake can generate a build for it.
