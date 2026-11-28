#include "cyorbe/c_api/cyorbe_c.h"

#include <cstdio>
#include <cstring>

struct ScriptPosition {
    double x;
    double y;
    double z;
};

static void printChunk(const CyOrbeChunkView* chunk, void*) {
    const auto* positions = static_cast<const ScriptPosition*>(chunk->columns[0]);
    std::printf("Visited C ABI chunk #%u with %u entities; first entity pos=(%.1f, %.1f, %.1f)\n",
                chunk->chunk_index, chunk->entity_count,
                positions[0].x, positions[0].y, positions[0].z);
}

int main() {
    CyOrbeWorld* world = cyorbe_world_create();
    const CyOrbeComponentId posId =
        cyorbe_component_register(world, "scripting.Position", sizeof(ScriptPosition), alignof(ScriptPosition));

    for (int i = 0; i < 8; ++i) {
        const CyOrbeEntityId e = cyorbe_entity_create(world);
        const ScriptPosition pos{static_cast<double>(i) * 10.0, 1.0, -2.0};
        cyorbe_component_add(world, e, posId, &pos);
    }

    CyOrbeQueryDesc desc{};
    const uint8_t isWrite = 0u;
    desc.column_ids = &posId;
    desc.column_is_write = &isWrite;
    desc.column_count = 1u;

    cyorbe_query_each_chunk(world, &desc, printChunk, nullptr);
    cyorbe_world_destroy(world);
    return 0;
}
