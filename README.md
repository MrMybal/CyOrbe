<table width="100%">
  <tr>
    <td width="300" align="left" valign="top">
      <a href="Documentation/Documentation.html#/en/overview">Manual</a><br>
      <a href="https://github.com/MrMybal/CyOrbe">Repository</a><br><br>
      <sub>README</sub><br>
      <a href="README.md">English</a> · <a href="README.fr.md">Français</a>
    </td>
    <td width="400" align="center" valign="middle"><strong>CyOrbe</strong></td>
    <td width="300" align="right" valign="top">
      <p><sub>Library license</sub><br><a href="LICENSE"><strong>MIT</strong></a></p>
      <p><sub>Version</sub><br><a href="VERSION.md"><strong>0.3.1</strong></a><br><strong>Source distribution</strong></p>
    </td>
  </tr>
</table>

<h1 align="center">CyOrbe</h1>

A C++20 Entity Component System and world manager for engine, simulation and tooling developers. CyOrbe provides data-oriented storage, typed queries, hierarchies, prefabs and a parallel scheduler as the world layer of Cyngine, on top of CySkalyr, the shared maths library of Cyngine.

> **0.3.1 · Source distribution**
>
> Build the library from source. Read the [version notes and limitations](VERSION.md) before integrating it.

## About CyOrbe

Create entities, attach ordinary C++ components and process matching data in contiguous chunks. Group systems into ordered phases, declare their access to components and defer structural changes to synchronization points. A pure C interface supports FFI hosts; language bindings are supplied by the consuming application.

`CyOrbe::Core` and `CyOrbe::CAbi` depend on two Cyngine libraries: **CySkalyr 0.11.1** (maths: vectors, quaternions, transforms, sectors) and **CySokl 0.3.1** (foundation), and on nothing else outside the C++ standard library. The optional `CyOrbe::CyKive` target adds persistence, sector streaming, delta snapshots and rollback using CyKive.

Conventions are those of every Cyngine library: **+X forward, +Y right, +Z up, left-handed, 1 unit = 1 cm**. World transforms are `cyskalyr::DTransform` (f64), and every result is the same bits on every machine.

## Features

- **Entities and storage:** 64-bit generational handles, 16 KiB SoA chunks, 64-byte column alignment, zero-byte tags and component lifetime handling for non-trivial C++ types.
- **Queries:** `Read<T>`, `Write<T>`, inclusion/exclusion filters, chunk iteration, parallel chunk iteration and chunk-level `Changed<T>` filters.
- **World structure:** built-in relations, f64 transforms (`cyskalyr::DTransform`), hierarchical prefabs, instance overrides, observers and in-memory sectors (`cyskalyr::SectorCoord`, cubes of 655.36 m by default).
- **Scheduling:** six ordered phases, declared read/write conflicts and canonical command-buffer playback.
- **Optional persistence:** binary `.cykive` and JSON serialization (format version 2), registered schema migrations, prefab patches, asynchronous sector loading, delta snapshots and rollback history. Data of CyOrbe 0.1 is refused with a clear message. Requires CyKive 0.4.1 or later with its CySkalyr adapter.
- **Manual:** English and French documentation generated with CyDoc **0.2.0**, readable from local files.

---

## Installation

CyOrbe is a library built from source. Use a C++20 compiler, CMake **3.24+**, and Ninja for the supplied presets. Windows x64/MSVC is the locally exercised configuration. An Android ARM64 build helper is provided; other targets require their own validation.

1. Install CySokl 0.3.1 and CySkalyr 0.11.1 (each with its own `scripts/build.py --install-prefix build/install`).
2. Clone this repository using the commands below, then build and install the targets required by your application.
3. Use `find_package(CyOrbe 0.3 CONFIG REQUIRED)` and link `CyOrbe::Core`, `CyOrbe::CAbi`, or the optional `CyOrbe::CyKive`. The package finds CySkalyr (and through it CySokl) itself.

Open `Documentation/Documentation.html` from the downloaded checkout for the [English manual](Documentation/Documentation.html#/en/overview). Keep the entire `Documentation/` folder together. GitHub's source viewer does not execute the HTML reader.

## Source, build and required libraries

```sh
git clone https://github.com/MrMybal/CyOrbe.git
cd CyOrbe
cmake --preset release -DCYORBE_ENABLE_CYKIVE=OFF \n      "-DCMAKE_PREFIX_PATH=<abs>/CySkalyr/build/install;<abs>/CySokl/build/install"
cmake --build --preset release
ctest --preset release --output-on-failure
cmake --install build/release --prefix build/install
```

On Windows, run CMake in a Visual Studio developer terminal. The Python helpers initialize the MSVC environment when CMake is absent from `PATH`, and pick the CySkalyr and CySokl packages of the sibling checkouts (`../CySkalyr`, `../CySokl`) for each preset:

```sh
python scripts/build.py --preset release --install --install-prefix build/install
python scripts/validate.py   # debug, release, asan, shared, against the latest CySokl, CySkalyr, CyKive
```

The `shared` preset links the shared CySkalyr and CySokl. The installed packages of CySkalyr and CySokl are Release only: for the `debug` and `asan` presets, `scripts/deps.py` builds both from their committed `HEAD` (exported with `git archive`, uncommitted work is ignored), out of their trees, into `build/deps/` (nothing is written in their checkouts). One process must use a single copy of CySkalyr and CySokl: never mix a static and a shared one.

To enable persistence, install [CyKive](https://github.com/MrMybal/CyKive) 0.4.1 or later with `-DCYKIVE_WITH_CYSKALYR=ON`, then configure with `-DCYORBE_ENABLE_CYKIVE=ON` and add `../CyKive/build/install` to `CMAKE_PREFIX_PATH`. `CyOrbe::CyKive` requires **CyKive 0.4.1 or later, built with its CySkalyr adapter** (`CYKIVE_WITH_CYSKALYR=ON`: target `CyKive::CySkalyr`, header `cykive/reflect/CySkalyrAdapters.h`). That header holds the only `cykive::TypeSchema` of the CySkalyr types (`CySkalyr.DVec3`, `CySkalyr.DQuat`, `CySkalyr.SectorCoord`, version 1): CyOrbe never specialises one itself. CMake checks the target and the canonical form by a trial compilation; without them `-DCYORBE_ENABLE_CYKIVE=ON` stops with the reason and `AUTO` warns and builds Core and CAbi only. `CyOrbe.FormatBytesRegression` compares every format with `tests/data/format-v2` (recorded with CyKive 0.3.0, the same bytes on Windows, Linux and Android). The default CMake configuration downloads no dependencies; optional tracing can fetch CyInsightLib. Python is only needed for the helper scripts; Node.js 22+ and CyDoc 0.2.0 are only needed to regenerate the manual.

```cmake
find_package(CyOrbe 0.3 CONFIG REQUIRED)   # finds CySkalyr 0.11.1 and CySokl 0.3.1
target_link_libraries(MyApp PRIVATE CyOrbe::Core)
```

Pass the installed CyOrbe, CySkalyr and CySokl prefixes through `CMAKE_PREFIX_PATH`. Do not compile code that uses CyOrbe with `-ffast-math`, `/fp:fast` or `-march=native`: `CySkalyr::CySkalyr` propagates `-ffp-contract=off` to GCC and Clang so that results stay identical on every machine. See the manual for [build options](Documentation/Documentation.html#/en/build) and [consumer integration](Documentation/Documentation.html#/en/integration).

## Optional CyInsightLib tracing

`python scripts/build.py --preset trace` instruments CyOrbe only. The application owns the session and shares one CyInsightLib runtime across its modules. Run `build/trace/CyOrbeExampleTrace` (Windows: `build\trace\CyOrbeExampleTrace.exe`) to write a capture. The default `CYORBE_TRACE=OFF` build has no SDK/runtime dependency. See the [tracing guide](Documentation/Documentation.html#/en/tracing).

---

## License

CyOrbe uses the [MIT license](LICENSE). Copyright © 2026 MrMybal CyberAlien.

| Library · source | License · terms | Use / scope |
| --- | --- | --- |
| CySkalyr 0.11.1 | MIT | Maths (vectors, quaternions, transforms, sectors); required by Core and CAbi. |
| CySokl 0.3.1 | MIT | Foundation library used by CySkalyr; required by Core and CAbi. |
| [CyKive](https://github.com/MrMybal/CyKive) | [MIT](https://github.com/MrMybal/CyKive/blob/main/LICENSE) | Optional persistence target; not required by Core or CAbi. |
| [CyInsightLib 0.1.1](https://github.com/MrMybal/CyInsightLib) | [MIT](Documentation/DocData/assets/licenses/CyInsightLib-LICENSE.txt) | Optional shared tracing runtime; only with `CYORBE_TRACE=ON`. |
| [CyDoc 0.2.0](https://github.com/MrMybal/CyDoc) | [MIT](Documentation/DocData/assets/licenses/CyDoc-LICENSE.txt) | Generated documentation reader and generation tooling; separate from the ECS runtime. |
| [marked](https://github.com/markedjs/marked) | [MIT](Documentation/DocData/assets/licenses/marked-LICENSE.txt) | Markdown compilation while generating the manual. |
| [PrismJS](https://github.com/PrismJS/prism) | [MIT](Documentation/DocData/assets/licenses/PrismJS-LICENSE.txt) | Code highlighting while generating the manual. |
| [esbuild](https://github.com/evanw/esbuild) | [MIT](Documentation/DocData/assets/licenses/esbuild-LICENSE.txt) | Documentation bundle generation. |

This table indexes the components; retain their full notices when distributing them. No optional media engine is included in this text-only manual.

## References and links

- [English manual](Documentation/Documentation.html#/en/overview) · [French manual](Documentation/Documentation.html#/fr/overview).
- [Examples](examples/) · [Public headers](include/cyorbe/) · [Technical notes](docs/).
- [Repository](https://github.com/MrMybal/CyOrbe) · [Issue tracker](https://github.com/MrMybal/CyOrbe/issues).
