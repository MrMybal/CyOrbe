# CyOrbe 0.1.0

[Français](VERSION.fr.md) · [README](README.md)

## Distribution

Version `0.1.0` is the source version declared by CMake and the public version API. The project does not declare a maturity stage. Build from source with C++20 and CMake 3.24+; the supplied presets use Ninja. The documentation reader uses CyDoc **0.2.0**, independently of the CyOrbe version.

## Included functionality

- Generational entities, archetypes, aligned SoA chunks, typed queries and change detection.
- Relations, double-precision transform hierarchies, prefabs, instance overrides and observers.
- Parallel scheduling with declared component access and deterministic command ordering.
- C99/C11-facing ABI for application-provided FFI bindings.
- Optional CyKive persistence, schema migrations, prefab patches, sector streaming, replication and rollback.
- English and French offline HTML manual and matching README editions.

## Limitations and known issues

- The locally exercised configuration is Windows x64 with MSVC. Android ARM64 has a build helper; target runtime compatibility needs separate validation.
- Persistence requires an installed, compatible CyKive package. Core and CAbi do not require it.
- `Changed<T>` selects whole chunks rather than individual changed entities.
- Structural mutation can invalidate component addresses; defer it during parallel iteration. Determinism depends on correct access declarations, canonical command keys and deterministic application systems. It is not a cross-platform floating-point guarantee.
- Replication provides snapshot encoding/application; the host supplies transport, packet delivery and baseline management.
- Performance depends on hardware, workload and build settings. Example timings are not latency guarantees.

There is no separate confirmed-bug list in these notes. Report reproducible problems through the [issue tracker](https://github.com/MrMybal/CyOrbe/issues).
