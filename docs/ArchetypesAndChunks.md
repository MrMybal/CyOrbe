# Archetypes & 16 KB SoA Chunks

## Memory Layout

Every `Chunk` allocates a **16,384-byte (16 KB)** buffer aligned to **64 bytes** (`kChunkAlignment = 64`) from `ChunkPool`:

```text
Offset 0 (64B aligned)     : EntityId[capacity]
Offset col0 (64B aligned)  : ComponentA[capacity]
Offset col1 (64B aligned)  : ComponentB[capacity]
...
```

- Every component column array starts on an exact **64-byte boundary**, allowing direct SIMD vectorization (AVX2 / AVX-512 / NEON) and contiguous GPU/physics buffer copies (`Cyveyl`, `Cyphys`).
- **Zero-byte tags** (`std::is_empty_v<T>` or dynamic `size == 0`) exist only in `ArchetypeSignature` and allocate **0 columns and 0 bytes** inside chunks.
- `ChunkPool` recycles released 16 KB blocks so steady-state entity creation/destruction performs zero heap allocations.

## Non-Trivial C++ Type Safety

`TypeInfo` distinguishes trivially copyable components from non-trivial C++ types (such as `std::string`, `std::vector`, custom RAII handles):

- Trivially copyable types relocate via `std::memcpy`.
- Non-trivial types strictly use `std::construct_at` (move-construct) followed by `std::destroy_at` during archetype transitions, cross-chunk swap-with-last removal, and world teardown.
- `Archetype::destroyRow` destroys components before patching the hole; `Archetype::fillVacatedRow` patches already-relocated slots without double destruction.

## O(1) Transitions & Change Detection

- Each `Archetype` caches `addEdges_[ComponentId]` and `removeEdges_[ComponentId]` so repeated transitions resolve in O(1).
- Each chunk stores `columnModifiedTicks[colIdx]`. Mutable accesses (`Write<T>`, `getMut<T>`, `set<T>`, `add<T>`) stamp `world.currentTick()`. Const reads (`Read<T>`, `get<T>`) never dirty the chunk.
- Queries with `Changed<T>` and `.sinceTick(lastTick)` skip unmodified chunks in O(1) without touching their payload memory.
