---
id: entities
title: Entities, components and storage
description: Manage entity handles and component lifetimes in aligned archetype storage.
section: World and data
order: 10
revision: 2
---

## Entity lifetime {#lifetime}

Include `cyorbe/CyOrbe.h` for the Core interface. `World::createEntity()` returns an `EntityId`; `destroyEntity()` removes it and `isAlive()` checks whether it still identifies a live entity. An ID uses 32 index bits, 20 generation bits and 12 flag bits. Recycled slots increment their generation to reject stale handles; do not retain a destroyed handle as a persistent identity.

## Component operations {#components}

| Operation | Purpose |
| --- | --- |
| `world.add<T>(entity, args...)` | Construct or attach a typed component |
| `world.get<T>(entity)` | Read a component, checking for a null result |
| `world.getMut<T>(entity)` | Obtain mutable access and mark its chunk modified |
| `world.set<T>(entity, value)` | Assign a value through the world API |
| `world.remove<T>(entity)` | Remove the component |

Empty component types act as tags: they participate in matching without a payload column. Non-trivial components use construction/destruction operations during storage movement. A type that can be moved but not copied has its default value on prefab instances and clones. Two C++ types cannot share one name in a world: the second registration stops the program. A type is renamed through `ComponentTraits<T>::kCustomName`. Keep component names and IDs stable when they participate in persistence or integration contracts.

## Archetypes and chunks {#storage}

An archetype groups a sorted component signature. Adding or removing a component can move an entity to another archetype. Chunks use 16,384-byte buffers aligned to 64 bytes; each component column also begins at a 64-byte boundary. This is column alignment, not a promise that every element is individually 64-byte aligned.

Removing a row can fill its hole with another row. Structural changes therefore invalidate assumptions about addresses, rows and iteration order. Reacquire component pointers after those changes, and use [deferred commands](doc:scheduling#commands) during parallel processing.

## Public entry points {#api}

The relevant public headers are `core/Entity.h`, `core/Component.h`, `storage/Chunk.h`, `storage/Archetype.h` and `world/World.h` under `include/cyorbe/`. Use the world façade for ordinary entity work; direct storage access requires respecting its lifetime and synchronization rules.
