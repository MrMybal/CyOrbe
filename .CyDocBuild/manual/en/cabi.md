---
id: cabi
title: Use the C interface
description: Register dynamic components and expose CyOrbe to an FFI host.
section: Integration
order: 40
revision: 2
---

## Build and link {#link}

Enable `CYORBE_BUILD_CABI` and link `CyOrbe::CAbi`. Include `cyorbe/c_api/cyorbe_c.h` from C99/C11 or an FFI declaration generator. The public header is C-facing; the implementation is C++20 and static consumers need the C++ runtime. In a CMake consumer containing only C sources, use a C++ linker when necessary.

## Minimal C example {#example}

```c
#include "cyorbe/c_api/cyorbe_c.h"

typedef struct Position { double x, y, z; } Position;

int main(void) {
    CyOrbeWorld* world = cyorbe_world_create();
    if (!world) return 1;
    CyOrbeComponentId position = cyorbe_component_register(
        world, "game.Position", sizeof(Position), 8);
    CyOrbeEntityId entity = cyorbe_entity_create(world);
    Position value = { 1.0, 2.0, 3.0 };
    cyorbe_component_add(world, entity, position, &value);
    cyorbe_world_destroy(world);
    return 0;
}
```

This example uses a POD struct of three doubles with an eight-byte alignment. Use the actual size and alignment for your own ABI layout. Register a size of zero for a tag. A name that is known already with another size gives `CYORBE_COMPONENT_NULL`.

## Handles and callbacks {#handles}

`CyOrbeWorld*` and `CyOrbeScheduler*` are opaque handles. Entity and component IDs are 64-bit values; relation IDs are 32-bit values. Match widths, struct packing and callback conventions exactly in the host language. Keep callback functions and user data alive until they are no longer registered or in use.

`cyorbe_query_each_chunk()` passes a `CyOrbeChunkView` to a callback. Its column arrays start at 64-byte boundaries. Respect `entity_count`; pointers are borrowed and cannot outlive the iteration/storage state. Describe required columns, read/write access, inclusion/exclusion and changed-tick filtering through `CyOrbeQueryDesc`.

## Language integration {#ffi}

C#, Lua, Zig, Python and other languages can bind to this interface, but language-specific wrappers are not supplied here. Decide whether your application will link the static library into a host or build its own shared FFI wrapper. `examples/CAbiScriptingHost.cpp` demonstrates chunk callbacks; the public C header is the reference for function signatures and data layouts.
