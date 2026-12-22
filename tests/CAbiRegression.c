#include "cyorbe/c_api/cyorbe_c.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int g_failures = 0;

static void check_impl(int cond, const char* expr, const char* file, int line) {
    if (!cond) {
        fprintf(stderr, "[C-ABI FAIL] %s:%d: %s\n", file, line, expr);
        ++g_failures;
    }
}

#define CHECK(expr) check_impl((expr) ? 1 : 0, #expr, __FILE__, __LINE__)

typedef struct CPosition {
    double x;
    double y;
    double z;
} CPosition;

typedef struct CVelocity {
    double vx;
    double vy;
    double vz;
} CVelocity;

typedef struct MoveSystemUserData {
    CyOrbeComponentId pos_id;
    CyOrbeComponentId vel_id;
    uint32_t chunks_visited;
    uint32_t entities_updated;
} MoveSystemUserData;

static void move_chunk_callback(const CyOrbeChunkView* chunk, void* user_data) {
    MoveSystemUserData* ud = (MoveSystemUserData*)user_data;
    CPosition* positions = (CPosition*)chunk->columns[0];
    const CVelocity* velocities = (const CVelocity*)chunk->columns[1];

    /* Verify strict 64-byte alignment on every C ABI chunk column */
    CHECK((((uintptr_t)chunk->entities) % 64u) == 0u);
    CHECK((((uintptr_t)positions) % 64u) == 0u);
    CHECK((((uintptr_t)velocities) % 64u) == 0u);

    for (uint32_t i = 0u; i < chunk->entity_count; ++i) {
        positions[i].x += velocities[i].vx;
        positions[i].y += velocities[i].vy;
        positions[i].z += velocities[i].vz;
    }
    ud->chunks_visited += 1u;
    ud->entities_updated += chunk->entity_count;
}

static void move_system_callback(CyOrbeWorld* world, double delta_time, void* user_data) {
    MoveSystemUserData* ud = (MoveSystemUserData*)user_data;
    (void)delta_time;

    CyOrbeComponentId cols[2] = { ud->pos_id, ud->vel_id };
    uint8_t is_write[2] = { 1u, 0u };

    CyOrbeQueryDesc desc;
    memset(&desc, 0, sizeof(desc));
    desc.column_ids = cols;
    desc.column_is_write = is_write;
    desc.column_count = 2u;

    cyorbe_query_each_chunk(world, &desc, move_chunk_callback, ud);
}

int main(void) {
    CHECK(cyorbe_version_major() == 0u);
    CHECK(cyorbe_version_minor() == 4u);
    CHECK(strcmp(cyorbe_version_string(), "0.4.0") == 0);

    CyOrbeWorld* world = cyorbe_world_create();
    CHECK(world != NULL);

    CyOrbeComponentId pos_id = cyorbe_component_register(
        world, "c_test.Position", (uint32_t)sizeof(CPosition), 8u);
    CyOrbeComponentId vel_id = cyorbe_component_register(
        world, "c_test.Velocity", (uint32_t)sizeof(CVelocity), 8u);
    CyOrbeComponentId tag_id = cyorbe_component_register(
        world, "c_test.StaticTag", 0u, 1u);

    CHECK(pos_id != CYORBE_COMPONENT_NULL);
    CHECK(vel_id != CYORBE_COMPONENT_NULL);
    CHECK(tag_id != CYORBE_COMPONENT_NULL);
    CHECK(cyorbe_component_find(world, "c_test.Position") == pos_id);
    CHECK(cyorbe_component_register(world, "c_test.Position", (uint32_t)sizeof(CPosition), 8u) == pos_id);
    /* A name is that of one component: another size is refused (it returned the id of the first). */
    CHECK(cyorbe_component_register(world, "c_test.Position", 64u, 8u) == CYORBE_COMPONENT_NULL);
    CHECK(cyorbe_component_register(world, "c_test.Position", 0u, 1u) == CYORBE_COMPONENT_NULL);

    CyOrbeEntityId parent = cyorbe_entity_create(world);
    CyOrbeEntityId child = cyorbe_entity_create(world);
    CHECK(cyorbe_entity_is_alive(world, parent) == 1);
    CHECK(cyorbe_entity_is_alive(world, child) == 1);
    CHECK(cyorbe_world_entity_count(world) == 2u);

    CPosition p0 = { 10.0, 20.0, 30.0 };
    CVelocity v0 = { 1.0, -2.0, 3.0 };
    CHECK(cyorbe_component_add(world, parent, pos_id, &p0) != NULL);
    CHECK(cyorbe_component_add(world, parent, vel_id, &v0) != NULL);
    CHECK(cyorbe_component_add(world, child, pos_id, &p0) != NULL);
    CHECK(cyorbe_component_add(world, child, vel_id, &v0) != NULL);
    cyorbe_component_add(world, child, tag_id, NULL);

    CHECK(cyorbe_component_has(world, child, tag_id) == 1);
    CHECK(cyorbe_relation_add(world, child, cyorbe_relation_child_of(), parent) == 1);
    CHECK(cyorbe_relation_parent_of(world, child) == parent);

    /* Run C system via C Scheduler */
    CyOrbeScheduler* sched = cyorbe_scheduler_create();
    CHECK(sched != NULL);

    MoveSystemUserData ud;
    memset(&ud, 0, sizeof(ud));
    ud.pos_id = pos_id;
    ud.vel_id = vel_id;

    CHECK(cyorbe_scheduler_add_system(
              sched, "C_Move", CYORBE_PHASE_UPDATE,
              &vel_id, 1u, &pos_id, 1u,
              move_system_callback, &ud) == 0u);

    cyorbe_scheduler_run(sched, world, 1u, 1.0);
    CHECK(ud.entities_updated == 2u);

    const CPosition* updated = (const CPosition*)cyorbe_component_get(world, parent, pos_id);
    CHECK(updated != NULL);
    if (updated != NULL) {
        CHECK(updated->x == 11.0 && updated->y == 18.0 && updated->z == 33.0);
    }

    CHECK(cyorbe_world_state_hash64(world) != 0ULL);

    /* Destroying parent cascades to child via ChildOf! */
    CHECK(cyorbe_entity_destroy(world, parent) == 1);
    CHECK(cyorbe_entity_is_alive(world, parent) == 0);
    CHECK(cyorbe_entity_is_alive(world, child) == 0);
    CHECK(cyorbe_world_entity_count(world) == 0u);

    cyorbe_scheduler_destroy(sched);
    cyorbe_world_destroy(world);

    if (g_failures != 0) {
        fprintf(stderr, "CyOrbe.CAbiRegression FAILED with %d error(s).\n", g_failures);
        return EXIT_FAILURE;
    }
    printf("CyOrbe.CAbiRegression PASSED (pure C11).\n");
    return EXIT_SUCCESS;
}
