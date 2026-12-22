#include "diagnostics/Trace.h"
#include "cyorbe/schedule/CommandBuffer.h"

#include "cyorbe/storage/Chunk.h"
#include "cyorbe/world/World.h"

#include <algorithm>
#include <new>

namespace cyorbe {

namespace {
constexpr size_t kArenaBlockSize = 16384u;
constexpr size_t kArenaAlignment = 64u;
} // namespace

ThreadCommandBuffer::ThreadCommandBuffer(uint32_t workerIdx) : workerIdx_(workerIdx) {}

ThreadCommandBuffer::~ThreadCommandBuffer() {
    reset();
    for (auto& block : blocks_) {
        if (block.memory != nullptr) {
            ::operator delete(block.memory, std::align_val_t{kArenaAlignment});
        }
    }
    blocks_.clear();
}

void ThreadCommandBuffer::reset() noexcept {
    // Destroy all recorded non-trivial component payloads in reverse order
    for (auto it = commands_.rbegin(); it != commands_.rend(); ++it) {
        if (it->payload != nullptr && it->typeInfo != nullptr) {
            it->typeInfo->destroyAt(it->payload);
        }
    }
    commands_.clear();
    for (auto& block : blocks_) {
        block.used = 0u;
    }
    activeBlock_ = 0u;
    nextLocalEntityId_ = 0u;
}

void* ThreadCommandBuffer::allocatePayload(size_t size, size_t alignment) {
    const size_t align = alignment < 8u ? 8u : alignment;

    while (activeBlock_ < blocks_.size()) {
        ArenaBlock& blk = blocks_[activeBlock_];
        const size_t alignedOffset = alignUp(blk.used, align);
        if (alignedOffset + size <= blk.capacity) {
            blk.used = alignedOffset + size;
            return blk.memory + alignedOffset;
        }
        ++activeBlock_;
    }

    const size_t blockCap = std::max(kArenaBlockSize, alignUp(size, kArenaAlignment));
    auto* mem = static_cast<std::byte*>(::operator new(blockCap, std::align_val_t{kArenaAlignment}));
    blocks_.push_back(ArenaBlock{mem, blockCap, size});
    activeBlock_ = blocks_.size() - 1u;
    return mem;
}

DeferredEntity ThreadCommandBuffer::createEntity(CommandSortKey key, EntityFlag flags) {
    const DeferredEntity handle{workerIdx_, nextLocalEntityId_++, true};
    Command cmd{};
    cmd.key = key;
    cmd.op = CommandOp::CreateEntity;
    cmd.deferredEntity = handle;
    cmd.createFlags = flags;
    cmd.usesDeferredEntity = true;
    commands_.push_back(cmd);
    return handle;
}

void ThreadCommandBuffer::destroyEntity(CommandSortKey key, EntityId entity) {
    Command cmd{};
    cmd.key = key;
    cmd.op = CommandOp::DestroyEntity;
    cmd.entity = entity;
    commands_.push_back(cmd);
}

void ThreadCommandBuffer::pushComponentCmd(CommandOp op, CommandSortKey key, EntityId entity,
                                           DeferredEntity deferred, const TypeInfo* info, void* payload) {
    Command cmd{};
    cmd.key = key;
    cmd.op = op;
    cmd.entity = entity;
    cmd.deferredEntity = deferred;
    cmd.usesDeferredEntity = deferred.isValid();
    cmd.compId = info->id;
    cmd.typeInfo = info;
    cmd.payload = payload;
    commands_.push_back(cmd);
}

void ThreadCommandBuffer::addTagRaw(CommandSortKey key, EntityId entity, ComponentId tagId) {
    Command cmd{};
    cmd.key = key;
    cmd.op = CommandOp::AddTag;
    cmd.entity = entity;
    cmd.compId = tagId;
    commands_.push_back(cmd);
}

void ThreadCommandBuffer::addTagRaw(CommandSortKey key, DeferredEntity entity, ComponentId tagId) {
    Command cmd{};
    cmd.key = key;
    cmd.op = CommandOp::AddTag;
    cmd.deferredEntity = entity;
    cmd.usesDeferredEntity = true;
    cmd.compId = tagId;
    commands_.push_back(cmd);
}

void ThreadCommandBuffer::removeComponentRaw(CommandSortKey key, EntityId entity, ComponentId compId) {
    Command cmd{};
    cmd.key = key;
    cmd.op = CommandOp::RemoveComponent;
    cmd.entity = entity;
    cmd.compId = compId;
    commands_.push_back(cmd);
}

void ThreadCommandBuffer::addRelation(CommandSortKey key, EntityId source, RelationId rel, EntityId target) {
    Command cmd{};
    cmd.key = key;
    cmd.op = CommandOp::AddRelation;
    cmd.entity = source;
    cmd.relationId = rel;
    cmd.relationTarget = target;
    commands_.push_back(cmd);
}

void ThreadCommandBuffer::addRelation(CommandSortKey key, DeferredEntity source, RelationId rel,
                                      EntityId target) {
    Command cmd{};
    cmd.key = key;
    cmd.op = CommandOp::AddRelation;
    cmd.deferredEntity = source;
    cmd.usesDeferredEntity = true;
    cmd.relationId = rel;
    cmd.relationTarget = target;
    commands_.push_back(cmd);
}

void ThreadCommandBuffer::removeRelation(CommandSortKey key, EntityId source, RelationId rel,
                                         EntityId target) {
    Command cmd{};
    cmd.key = key;
    cmd.op = CommandOp::RemoveRelation;
    cmd.entity = source;
    cmd.relationId = rel;
    cmd.relationTarget = target;
    commands_.push_back(cmd);
}

CommandBufferSet::CommandBufferSet(uint32_t workerCount) {
    resize(workerCount);
}

void CommandBufferSet::resize(uint32_t workerCount) {
    const uint32_t target = workerCount == 0u ? 1u : workerCount;
    if (buffers_.size() == target) {
        return;
    }
    buffers_.clear();
    buffers_.reserve(target);
    for (uint32_t i = 0u; i < target; ++i) {
        buffers_.push_back(std::make_unique<ThreadCommandBuffer>(i));
    }
}

bool CommandBufferSet::hasPendingCommands() const noexcept {
    for (const auto& buf : buffers_) {
        if (!buf->empty()) {
            return true;
        }
    }
    return false;
}

void CommandBufferSet::reset() noexcept {
    for (auto& buf : buffers_) {
        buf->reset();
    }
}

void CommandBufferSet::playback(World& world) {
    CYORBE_TRACE_SCOPE("CyOrbe.Commands.Playback");
    struct IndexedCmd {
        CommandSortKey key;
        uint32_t workerIdx;
        uint32_t cmdIdx;
    };

    size_t totalCmds = 0u;
    for (const auto& buf : buffers_) {
        totalCmds += buf->commands_.size();
    }
    CYORBE_TRACE_VALUE(trace::CommandCount, totalCmds);
    if (totalCmds == 0u) {
        return;
    }

    std::vector<IndexedCmd> order;
    order.reserve(totalCmds);
    std::vector<std::vector<EntityId>> resolvedEntities(buffers_.size());

    for (uint32_t w = 0u; w < buffers_.size(); ++w) {
        const auto& buf = *buffers_[w];
        resolvedEntities[w].assign(buf.nextLocalEntityId_, EntityId::null());
        for (uint32_t i = 0u; i < buf.commands_.size(); ++i) {
            order.push_back(IndexedCmd{buf.commands_[i].key, w, i});
        }
    }

    // Strict canonical sort: completely independent of workerIdx or thread timing!
    std::stable_sort(order.begin(), order.end(), [](const IndexedCmd& a, const IndexedCmd& b) {
        return a.key < b.key;
    });

    auto resolveTarget = [&](const ThreadCommandBuffer::Command& cmd) -> EntityId {
        if (cmd.usesDeferredEntity) {
            const auto& de = cmd.deferredEntity;
            if (de.workerIdx < resolvedEntities.size() &&
                de.localId < resolvedEntities[de.workerIdx].size()) {
                return resolvedEntities[de.workerIdx][de.localId];
            }
            return EntityId::null();
        }
        return cmd.entity;
    };

    for (const IndexedCmd& ref : order) {
        const auto& cmd = buffers_[ref.workerIdx]->commands_[ref.cmdIdx];
        switch (cmd.op) {
            case CommandOp::CreateEntity: {
                const EntityId created = world.createEntity(cmd.createFlags);
                const auto& de = cmd.deferredEntity;
                resolvedEntities[de.workerIdx][de.localId] = created;
                break;
            }
            case CommandOp::DestroyEntity: {
                const EntityId target = resolveTarget(cmd);
                if (target.isValid()) {
                    world.destroyEntity(target);
                }
                break;
            }
            case CommandOp::AddComponent:
            case CommandOp::SetComponent: {
                const EntityId target = resolveTarget(cmd);
                if (!target.isValid() || !world.isAlive(target) || cmd.typeInfo == nullptr) {
                    break;
                }
                world.registry().registerTypeInfo(*cmd.typeInfo); // stops when the world has another type there
                // The buffer owns the value and is done with it. Copied, a type that can be moved
                // only left its slot without a value.
                world.addRawMoved(target, cmd.compId, cmd.payload);
                break;
            }
            case CommandOp::AddTag: {
                const EntityId target = resolveTarget(cmd);
                if (target.isValid() && world.isAlive(target)) {
                    if (cmd.typeInfo != nullptr) {
                        world.registry().registerTypeInfo(*cmd.typeInfo);
                    }
                    world.addTagRaw(target, cmd.compId);
                }
                break;
            }
            case CommandOp::RemoveComponent: {
                const EntityId target = resolveTarget(cmd);
                if (target.isValid() && world.isAlive(target) &&
                    (cmd.typeInfo == nullptr || world.registry().accepts(*cmd.typeInfo))) {
                    world.removeRaw(target, cmd.compId);
                }
                break;
            }
            case CommandOp::AddRelation: {
                const EntityId src = resolveTarget(cmd);
                if (src.isValid() && cmd.relationTarget.isValid()) {
                    world.addRelation(src, cmd.relationId, cmd.relationTarget);
                }
                break;
            }
            case CommandOp::RemoveRelation: {
                const EntityId src = resolveTarget(cmd);
                if (src.isValid() && cmd.relationTarget.isValid()) {
                    world.removeRelation(src, cmd.relationId, cmd.relationTarget);
                }
                break;
            }
        }
    }

    reset();
}

} // namespace cyorbe
