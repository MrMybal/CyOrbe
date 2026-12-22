#ifndef CYORBE_C_API_H
#define CYORBE_C_API_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#if defined(_WIN32) && defined(CYORBE_CABI_SHARED)
#    if defined(CYORBE_CABI_EXPORTS)
#        define CYORBE_C_API __declspec(dllexport)
#    else
#        define CYORBE_C_API __declspec(dllimport)
#    endif
#else
#    define CYORBE_C_API
#endif

/* ============================================================================
 * Opaque handles & stable value types (pure C99/C11 ABI)
 * ============================================================================ */

typedef struct CyOrbeWorld CyOrbeWorld;
typedef struct CyOrbeScheduler CyOrbeScheduler;

typedef uint64_t CyOrbeEntityId;
typedef uint64_t CyOrbeComponentId;
typedef uint32_t CyOrbeRelationId;

#define CYORBE_ENTITY_NULL    ((CyOrbeEntityId)0ULL)
#define CYORBE_COMPONENT_NULL ((CyOrbeComponentId)0ULL)

typedef enum CyOrbePhase {
    CYORBE_PHASE_PRE_UPDATE          = 0,
    CYORBE_PHASE_FIXED_PHYSICS       = 1,
    CYORBE_PHASE_UPDATE              = 2,
    CYORBE_PHASE_TRANSFORM_PROPAGATE = 3,
    CYORBE_PHASE_POST_UPDATE         = 4,
    CYORBE_PHASE_RENDER_EXTRACT      = 5
} CyOrbePhase;

typedef struct CyOrbeChunkView {
    uint32_t entity_count;
    uint32_t chunk_index;
    uint32_t archetype_id;
    uint32_t column_count;
    const CyOrbeEntityId* entities;
    void* const* columns; /* Each column pointer is 64-byte aligned */
} CyOrbeChunkView;

typedef struct CyOrbeQueryDesc {
    const CyOrbeComponentId* column_ids;    /* Columns exposed in CyOrbeChunkView::columns */
    const uint8_t* column_is_write;         /* 0 = read, 1 = write (bumps chunk modified tick) */
    uint32_t column_count;

    const CyOrbeComponentId* with_ids;      /* Additional required components/tags */
    uint32_t with_count;

    const CyOrbeComponentId* without_ids;   /* Excluded components/tags */
    uint32_t without_count;

    const CyOrbeComponentId* changed_ids;   /* Optional Change Detection filter */
    uint32_t changed_count;
    uint64_t since_tick;
} CyOrbeQueryDesc;

typedef void (*CyOrbeChunkCallback)(const CyOrbeChunkView* chunk, void* user_data);
typedef void (*CyOrbeSystemCallback)(CyOrbeWorld* world, double delta_time, void* user_data);

/* ============================================================================
 * Version
 * ============================================================================ */

CYORBE_C_API uint32_t cyorbe_version_major(void);
CYORBE_C_API uint32_t cyorbe_version_minor(void);
CYORBE_C_API uint32_t cyorbe_version_patch(void);
CYORBE_C_API const char* cyorbe_version_string(void);

/* ============================================================================
 * World Lifecycle
 * ============================================================================ */

CYORBE_C_API CyOrbeWorld* cyorbe_world_create(void);
CYORBE_C_API void cyorbe_world_destroy(CyOrbeWorld* world);
CYORBE_C_API void cyorbe_world_clear(CyOrbeWorld* world);
CYORBE_C_API uint32_t cyorbe_world_entity_count(const CyOrbeWorld* world);
CYORBE_C_API uint64_t cyorbe_world_current_tick(const CyOrbeWorld* world);
CYORBE_C_API uint64_t cyorbe_world_advance_tick(CyOrbeWorld* world);
CYORBE_C_API uint64_t cyorbe_world_state_hash64(const CyOrbeWorld* world);

/* ============================================================================
 * Entity Lifecycle
 * ============================================================================ */

CYORBE_C_API CyOrbeEntityId cyorbe_entity_create(CyOrbeWorld* world);
CYORBE_C_API int cyorbe_entity_destroy(CyOrbeWorld* world, CyOrbeEntityId entity);
CYORBE_C_API int cyorbe_entity_is_alive(const CyOrbeWorld* world, CyOrbeEntityId entity);
CYORBE_C_API uint32_t cyorbe_entity_index(CyOrbeEntityId entity);
CYORBE_C_API uint32_t cyorbe_entity_generation(CyOrbeEntityId entity);

/* ============================================================================
 * Dynamic Components & Zero-Byte Tags
 * ============================================================================ */

/* CYORBE_COMPONENT_NULL when the name is already that of a component of another size. */
CYORBE_C_API CyOrbeComponentId cyorbe_component_register(
    CyOrbeWorld* world,
    const char* name,
    uint32_t size,
    uint32_t alignment);

CYORBE_C_API CyOrbeComponentId cyorbe_component_find(const CyOrbeWorld* world, const char* name);

CYORBE_C_API void* cyorbe_component_add(
    CyOrbeWorld* world,
    CyOrbeEntityId entity,
    CyOrbeComponentId component_id,
    const void* initial_data);

CYORBE_C_API int cyorbe_component_set(
    CyOrbeWorld* world,
    CyOrbeEntityId entity,
    CyOrbeComponentId component_id,
    const void* data);

CYORBE_C_API int cyorbe_component_remove(
    CyOrbeWorld* world,
    CyOrbeEntityId entity,
    CyOrbeComponentId component_id);

CYORBE_C_API int cyorbe_component_has(
    const CyOrbeWorld* world,
    CyOrbeEntityId entity,
    CyOrbeComponentId component_id);

CYORBE_C_API const void* cyorbe_component_get(
    const CyOrbeWorld* world,
    CyOrbeEntityId entity,
    CyOrbeComponentId component_id);

CYORBE_C_API void* cyorbe_component_get_mut(
    CyOrbeWorld* world,
    CyOrbeEntityId entity,
    CyOrbeComponentId component_id);

/* ============================================================================
 * Relations
 * ============================================================================ */

CYORBE_C_API CyOrbeRelationId cyorbe_relation_child_of(void);
CYORBE_C_API CyOrbeRelationId cyorbe_relation_instance_of(void);
CYORBE_C_API CyOrbeRelationId cyorbe_relation_in_sector(void);
CYORBE_C_API CyOrbeRelationId cyorbe_relation_in_local_grid(void);

CYORBE_C_API int cyorbe_relation_add(
    CyOrbeWorld* world,
    CyOrbeEntityId source,
    CyOrbeRelationId relation,
    CyOrbeEntityId target);

CYORBE_C_API int cyorbe_relation_remove(
    CyOrbeWorld* world,
    CyOrbeEntityId source,
    CyOrbeRelationId relation,
    CyOrbeEntityId target);

CYORBE_C_API int cyorbe_relation_has(
    const CyOrbeWorld* world,
    CyOrbeEntityId source,
    CyOrbeRelationId relation,
    CyOrbeEntityId target);

CYORBE_C_API CyOrbeEntityId cyorbe_relation_parent_of(
    const CyOrbeWorld* world,
    CyOrbeEntityId child);

/* ============================================================================
 * Chunk-Based Queries
 * ============================================================================ */

CYORBE_C_API uint32_t cyorbe_query_each_chunk(
    CyOrbeWorld* world,
    const CyOrbeQueryDesc* desc,
    CyOrbeChunkCallback callback,
    void* user_data);

/* ============================================================================
 * Scheduler (C System Registration & Parallel Execution)
 * ============================================================================ */

CYORBE_C_API CyOrbeScheduler* cyorbe_scheduler_create(void);
CYORBE_C_API void cyorbe_scheduler_destroy(CyOrbeScheduler* scheduler);

CYORBE_C_API uint32_t cyorbe_scheduler_add_system(
    CyOrbeScheduler* scheduler,
    const char* name,
    CyOrbePhase phase,
    const CyOrbeComponentId* read_ids,
    uint32_t read_count,
    const CyOrbeComponentId* write_ids,
    uint32_t write_count,
    CyOrbeSystemCallback callback,
    void* user_data);

CYORBE_C_API void cyorbe_scheduler_run(
    CyOrbeScheduler* scheduler,
    CyOrbeWorld* world,
    uint32_t num_workers,
    double delta_time);

#ifdef __cplusplus
}
#endif

#endif /* CYORBE_C_API_H */
