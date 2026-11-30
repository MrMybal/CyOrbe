---
id: quickstart
title: Create your first world
description: Create an entity, attach components and update them with a typed query.
section: Start here
parent: overview
order: 2
revision: 2
previous: overview
next: entities
---

## Prepare a consumer {#prepare}

[Build and install CyOrbe](doc:build#standalone), then create a C++20 executable linked to `CyOrbe::Core` as shown in [integration](doc:integration#cmake).

## Create and update an entity {#example}

Save this as `main.cpp`:

```cpp
#include "cyorbe/CyOrbe.h"
#include <cyskalyr/linear/Vec3.h>
#include <cstdio>

// Each component is its own type, built on CySkalyr's f64 vector (centimetres).
struct Position : cyskalyr::DVec3 { using TVec3::TVec3; Position() = default; };
struct Velocity : cyskalyr::DVec3 { using TVec3::TVec3; Velocity() = default; };

int main() {
    cyorbe::World world;
    const auto entity = world.createEntity();
    world.add<Position>(entity, 0.0, 0.0, 0.0);
    world.add<Velocity>(entity, 2.0, 0.0, 0.0);

    world.query<cyorbe::Write<Position>, cyorbe::Read<Velocity>>()
        .each([](Position& p, const Velocity& v) {
            p += v; // cyskalyr::DVec3 arithmetic
        });

    const auto* position = world.get<Position>(entity);
    std::printf("x = %.1f\n", position->x);
}
```

Build and run the executable. It prints `x = 2.0`: the query selects entities carrying both components, writes Position and reads Velocity. Distances are in centimetres, the unit of every Cyngine library.

## Continue with the examples {#examples}

The source repository includes four runnable examples when `CYORBE_BUILD_EXAMPLES=ON`:

| Executable | What to learn |
| --- | --- |
| `CyOrbeExampleBasic` | Chunk iteration, exclusion tags and change detection |
| `CyOrbeExampleScheduler` | Parallel systems and transform propagation |
| `CyOrbeExamplePrefabs` | Prefabs and in-memory sector management |
| `CyOrbeExampleCAbi` | Dynamic components and C-facing chunk callbacks |

The prefab example uses Core; disk streaming belongs to the optional CyKive module. The C ABI example additionally requires `CYORBE_BUILD_CABI=ON`.
