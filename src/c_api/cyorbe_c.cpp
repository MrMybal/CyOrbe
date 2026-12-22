#include "cyorbe/c_api/cyorbe_c.h"
#include "diagnostics/Trace.h"

#include "cyorbe/CyOrbe.h"

#include <cstring>
#include <memory>
#include <vector>

struct CyOrbeWorld {
    cyorbe::World impl;
};

struct CyOrbeScheduler {
    cyorbe::Scheduler impl;
    std::unique_ptr<cyorbe::WorkStealingJobSystem> mtJobSystem;
    cyorbe::InlineJobSystem inlineJobSystem;
    uint32_t cachedWorkers{0};
};

extern "C" {

uint32_t cyorbe_version_major(void) { return cyorbe::kVersionMajor; }
uint32_t cyorbe_version_minor(void) { return cyorbe::kVersionMinor; }
uint32_t cyorbe_version_patch(void) { return cyorbe::kVersionPatch; }

const char* cyorbe_version_string(void) {
    return cyorbe::versionString().data();
}

CyOrbeWorld* cyorbe_world_create(void) {
    return new CyOrbeWorld();
}

void cyorbe_world_destroy(CyOrbeWorld* world) {
    delete world;
}

void cyorbe_world_clear(CyOrbeWorld* world) {
    if (world != nullptr) {
        world->impl.clear();
    }
}

uint32_t cyorbe_world_entity_count(const CyOrbeWorld* world) {
    return world != nullptr ? world->impl.entityCount() : 0u;
}

uint64_t cyorbe_world_current_tick(const CyOrbeWorld* world) {
    return world != nullptr ? world->impl.currentTick() : 0ULL;
}

uint64_t cyorbe_world_advance_tick(CyOrbeWorld* world) {
    return world != nullptr ? world->impl.advanceTick() : 0ULL;
}

uint64_t cyorbe_world_state_hash64(const CyOrbeWorld* world) {
    return world != nullptr ? world->impl.stateHash64() : 0ULL;
}

CyOrbeEntityId cyorbe_entity_create(CyOrbeWorld* world) {
    if (world == nullptr) {
        return CYORBE_ENTITY_NULL;
    }
    return world->impl.createEntity().raw;
}

int cyorbe_entity_destroy(CyOrbeWorld* world, CyOrbeEntityId entity) {
    if (world == nullptr) {
        return 0;
    }
    return world->impl.destroyEntity(cyorbe::EntityId{entity}) ? 1 : 0;
}

int cyorbe_entity_is_alive(const CyOrbeWorld* world, CyOrbeEntityId entity) {
    if (world == nullptr) {
        return 0;
    }
    return world->impl.isAlive(cyorbe::EntityId{entity}) ? 1 : 0;
}

uint32_t cyorbe_entity_index(CyOrbeEntityId entity) {
    return cyorbe::EntityId{entity}.index();
}

uint32_t cyorbe_entity_generation(CyOrbeEntityId entity) {
    return cyorbe::EntityId{entity}.generation();
}

CyOrbeComponentId cyorbe_component_register(
    CyOrbeWorld* world,
    const char* name,
    uint32_t size,
    uint32_t alignment) {
    if (world == nullptr || name == nullptr || name[0] == '\0') {
        return CYORBE_COMPONENT_NULL;
    }
    const cyorbe::TypeInfo info = cyorbe::TypeInfo::makeDynamic(name, size, alignment);
    if (!world->impl.registry().accepts(info)) {
        return CYORBE_COMPONENT_NULL;
    }
    return world->impl.registry().registerTypeInfo(info).id;
}

CyOrbeComponentId cyorbe_component_find(const CyOrbeWorld* world, const char* name) {
    if (world == nullptr || name == nullptr) {
        return CYORBE_COMPONENT_NULL;
    }
    const auto* info = world->impl.registry().findByName(name);
    return info != nullptr ? info->id : CYORBE_COMPONENT_NULL;
}

void* cyorbe_component_add(
    CyOrbeWorld* world,
    CyOrbeEntityId entity,
    CyOrbeComponentId component_id,
    const void* initial_data) {
    if (world == nullptr) {
        return nullptr;
    }
    return world->impl.addRaw(cyorbe::EntityId{entity}, component_id, initial_data);
}

int cyorbe_component_set(
    CyOrbeWorld* world,
    CyOrbeEntityId entity,
    CyOrbeComponentId component_id,
    const void* data) {
    if (world == nullptr || data == nullptr) {
        return 0;
    }
    return world->impl.addRaw(cyorbe::EntityId{entity}, component_id, data) != nullptr ? 1 : 0;
}

int cyorbe_component_remove(
    CyOrbeWorld* world,
    CyOrbeEntityId entity,
    CyOrbeComponentId component_id) {
    if (world == nullptr) {
        return 0;
    }
    return world->impl.removeRaw(cyorbe::EntityId{entity}, component_id) ? 1 : 0;
}

int cyorbe_component_has(
    const CyOrbeWorld* world,
    CyOrbeEntityId entity,
    CyOrbeComponentId component_id) {
    if (world == nullptr) {
        return 0;
    }
    return world->impl.hasRaw(cyorbe::EntityId{entity}, component_id) ? 1 : 0;
}

const void* cyorbe_component_get(
    const CyOrbeWorld* world,
    CyOrbeEntityId entity,
    CyOrbeComponentId component_id) {
    if (world == nullptr) {
        return nullptr;
    }
    return world->impl.getRaw(cyorbe::EntityId{entity}, component_id);
}

void* cyorbe_component_get_mut(
    CyOrbeWorld* world,
    CyOrbeEntityId entity,
    CyOrbeComponentId component_id) {
    if (world == nullptr) {
        return nullptr;
    }
    return world->impl.getMutRaw(cyorbe::EntityId{entity}, component_id);
}

CyOrbeRelationId cyorbe_relation_child_of(void) { return cyorbe::kRelationChildOf; }
CyOrbeRelationId cyorbe_relation_instance_of(void) { return cyorbe::kRelationInstanceOf; }
CyOrbeRelationId cyorbe_relation_in_sector(void) { return cyorbe::kRelationInSector; }
CyOrbeRelationId cyorbe_relation_in_local_grid(void) { return cyorbe::kRelationInLocalGrid; }

int cyorbe_relation_add(
    CyOrbeWorld* world,
    CyOrbeEntityId source,
    CyOrbeRelationId relation,
    CyOrbeEntityId target) {
    if (world == nullptr) {
        return 0;
    }
    return world->impl.addRelation(cyorbe::EntityId{source}, relation, cyorbe::EntityId{target}) ? 1 : 0;
}

int cyorbe_relation_remove(
    CyOrbeWorld* world,
    CyOrbeEntityId source,
    CyOrbeRelationId relation,
    CyOrbeEntityId target) {
    if (world == nullptr) {
        return 0;
    }
    return world->impl.removeRelation(cyorbe::EntityId{source}, relation, cyorbe::EntityId{target}) ? 1 : 0;
}

int cyorbe_relation_has(
    const CyOrbeWorld* world,
    CyOrbeEntityId source,
    CyOrbeRelationId relation,
    CyOrbeEntityId target) {
    if (world == nullptr) {
        return 0;
    }
    return world->impl.hasRelation(cyorbe::EntityId{source}, relation, cyorbe::EntityId{target}) ? 1 : 0;
}

CyOrbeEntityId cyorbe_relation_parent_of(const CyOrbeWorld* world, CyOrbeEntityId child) {
    if (world == nullptr) {
        return CYORBE_ENTITY_NULL;
    }
    return world->impl.parentOf(cyorbe::EntityId{child}).raw;
}

uint32_t cyorbe_query_each_chunk(
    CyOrbeWorld* world,
    const CyOrbeQueryDesc* desc,
    CyOrbeChunkCallback callback,
    void* user_data) {
    CYORBE_TRACE_SCOPE("CyOrbe.CAbi.QueryChunks");
    if (world == nullptr || desc == nullptr) {
        return 0u;
    }

    cyorbe::QueryFilter filter{};
    for (uint32_t i = 0u; i < desc->column_count; ++i) {
        filter.withIds.push_back(desc->column_ids[i]);
    }
    for (uint32_t i = 0u; i < desc->with_count; ++i) {
        filter.withIds.push_back(desc->with_ids[i]);
    }
    for (uint32_t i = 0u; i < desc->without_count; ++i) {
        filter.withoutIds.push_back(desc->without_ids[i]);
    }
    for (uint32_t i = 0u; i < desc->changed_count; ++i) {
        filter.withIds.push_back(desc->changed_ids[i]);
    }
    filter.canonicalize();

    const auto& matched = world->impl.queryCache().matchingArchetypes(filter, world->impl.archetypes());
    const uint64_t tick = world->impl.currentTick();

    std::vector<void*> colPtrs(desc->column_count, nullptr);
    uint32_t totalEntities = 0u;

    for (cyorbe::Archetype* arch : matched) {
        const uint32_t nChunks = arch->chunkCount();
        for (uint32_t c = 0u; c < nChunks; ++c) {
            const auto& chunk = arch->chunks()[c];
            if (chunk.count == 0u) {
                continue;
            }

            if (desc->changed_count > 0u) {
                bool changed = false;
                for (uint32_t ci = 0u; ci < desc->changed_count; ++ci) {
                    const uint32_t col = arch->findDataColumn(desc->changed_ids[ci]);
                    if (col != UINT32_MAX && arch->columnModifiedTick(c, col) > desc->since_tick) {
                        changed = true;
                        break;
                    }
                }
                if (!changed) {
                    continue;
                }
            }

            for (uint32_t i = 0u; i < desc->column_count; ++i) {
                const uint32_t col = arch->findDataColumn(desc->column_ids[i]);
                if (col == UINT32_MAX) {
                    colPtrs[i] = nullptr;
                } else {
                    if (desc->column_is_write != nullptr && desc->column_is_write[i] != 0u) {
                        arch->markColumnModified(c, col, tick);
                    }
                    colPtrs[i] = arch->columnPtr(c, col);
                }
            }

            totalEntities += chunk.count;
            if (callback != nullptr) {
                static_assert(sizeof(cyorbe::EntityId) == sizeof(CyOrbeEntityId));
                CyOrbeChunkView view{};
                view.entity_count = chunk.count;
                view.chunk_index = c;
                view.archetype_id = arch->id();
                view.column_count = desc->column_count;
                view.entities = reinterpret_cast<const CyOrbeEntityId*>(chunk.entities());
                view.columns = colPtrs.empty() ? nullptr : colPtrs.data();
                callback(&view, user_data);
            }
        }
    }

    return totalEntities;
}

CyOrbeScheduler* cyorbe_scheduler_create(void) {
    return new CyOrbeScheduler();
}

void cyorbe_scheduler_destroy(CyOrbeScheduler* scheduler) {
    delete scheduler;
}

uint32_t cyorbe_scheduler_add_system(
    CyOrbeScheduler* scheduler,
    const char* name,
    CyOrbePhase phase,
    const CyOrbeComponentId* read_ids,
    uint32_t read_count,
    const CyOrbeComponentId* write_ids,
    uint32_t write_count,
    CyOrbeSystemCallback callback,
    void* user_data) {
    if (scheduler == nullptr) {
        return UINT32_MAX;
    }

    cyorbe::SystemDesc desc{};
    desc.name = name != nullptr ? name : "c_system";
    desc.phase = static_cast<cyorbe::Phase>(phase);
    for (uint32_t i = 0u; i < read_count; ++i) {
        desc.access.reads.push_back(read_ids[i]);
    }
    for (uint32_t i = 0u; i < write_count; ++i) {
        desc.access.writes.push_back(write_ids[i]);
    }
    desc.callback = [callback, user_data](cyorbe::SystemContext& ctx) {
        if (callback != nullptr) {
            // Reconstruct opaque CyOrbeWorld* (impl is at offset 0 of standard-layout-compatible wrapper)
            auto* cWorld = reinterpret_cast<CyOrbeWorld*>(&ctx.world);
            callback(cWorld, ctx.deltaTime, user_data);
        }
    };

    return scheduler->impl.registerSystem(std::move(desc));
}

void cyorbe_scheduler_run(
    CyOrbeScheduler* scheduler,
    CyOrbeWorld* world,
    uint32_t num_workers,
    double delta_time) {
    CYORBE_TRACE_SCOPE("CyOrbe.CAbi.RunScheduler");
    if (scheduler == nullptr || world == nullptr) {
        return;
    }
    if (num_workers <= 1u) {
        scheduler->impl.run(world->impl, scheduler->inlineJobSystem, delta_time);
    } else {
        if (!scheduler->mtJobSystem || scheduler->cachedWorkers != num_workers) {
            scheduler->mtJobSystem = std::make_unique<cyorbe::WorkStealingJobSystem>(num_workers);
            scheduler->cachedWorkers = num_workers;
        }
        scheduler->impl.run(world->impl, *scheduler->mtJobSystem, delta_time);
    }
}

} // extern "C"
