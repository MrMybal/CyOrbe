# CyOrbe C ABI Guide (`CyOrbe::CAbi`)

`include/cyorbe/c_api/cyorbe_c.h` exposes a pure **C99/C11** ABI designed for FFI bindings (C#, Lua, Zig, Python, Rust).

## Core Concepts

- **Opaque Handles**: `CyOrbeWorld*`, `CyOrbeScheduler*`.
- **Value Types**: `CyOrbeEntityId` (`uint64_t`), `CyOrbeComponentId` (`uint64_t`), `CyOrbeRelationId` (`uint32_t`).
- **Dynamic Components**: register arbitrary POD structs or zero-byte tags (`size == 0`) at runtime with `cyorbe_component_register(world, name, size, alignment)`.
- **64-Byte Aligned Chunk Iteration**: `cyorbe_query_each_chunk()` delivers contiguous `CyOrbeChunkView` slices where every column pointer is 64-byte aligned and supports `with`, `without`, `write` dirty tracking, and `changed` (`since_tick`) filtering.
- **Relations & Scheduling**: attach `ChildOf`/`InstanceOf`/`InSector`/`InLocalGrid` and register C callbacks into the parallel DAG `CyOrbeScheduler`.

## Minimal Pure C11 Example

```c
#include "cyorbe/c_api/cyorbe_c.h"

typedef struct Position { double x, y, z; } Position;

int main(void) {
    CyOrbeWorld* w = cyorbe_world_create();
    CyOrbeComponentId pos_id = cyorbe_component_register(w, "game.Position", sizeof(Position), 8);
    CyOrbeEntityId e = cyorbe_entity_create(w);
    Position p = { 1.0, 2.0, 3.0 };
    cyorbe_component_add(w, e, pos_id, &p);
    cyorbe_world_destroy(w);
    return 0;
}
```

See [CAbiRegression.c](../tests/CAbiRegression.c) and [CAbiScriptingHost.cpp](../examples/CAbiScriptingHost.cpp) for complete examples.
