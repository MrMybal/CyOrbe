#include "diagnostics/Trace.h"
#include "cyorbe/schedule/Observer.h"

#include "cyorbe/world/World.h"

#include <algorithm>

namespace cyorbe {

void ObserverRegistry::clear() {
    listeners_.clear();
    handleIndex_.clear();
    pending_.clear();
    deferred_ = false;
}

void ObserverRegistry::restore(ObserverRegistry&& other) {
    const ObserverHandle next = std::max(nextHandle_, other.nextHandle_);
    *this = std::move(other);
    nextHandle_ = next;
}

ObserverHandle ObserverRegistry::subscribeRaw(ObserverEvent event, ComponentId compId,
                                              RawCallback callback) {
    if (!callback) {
        return kInvalidObserverHandle;
    }
    const ObserverHandle handle = nextHandle_++;
    const EventKey key{event, compId};
    listeners_[key].push_back(Entry{handle, std::move(callback)});
    handleIndex_.emplace(handle, key);
    return handle;
}

bool ObserverRegistry::unsubscribe(ObserverHandle handle) {
    auto it = handleIndex_.find(handle);
    if (it == handleIndex_.end()) {
        return false;
    }
    const EventKey key = it->second;
    handleIndex_.erase(it);

    if (auto lit = listeners_.find(key); lit != listeners_.end()) {
        auto& vec = lit->second;
        vec.erase(std::remove_if(vec.begin(), vec.end(),
                                 [handle](const Entry& e) { return e.handle == handle; }),
                  vec.end());
        if (vec.empty()) {
            listeners_.erase(lit);
        }
    }
    return true;
}

// Calls each callback with the component where it is at that moment. A callback that adds or removes
// a component moves the entity to another archetype; one that destroys another entity may move this
// one within its chunk: the address read before the first callback says nothing about the next.
void ObserverRegistry::dispatch(World& world, const std::vector<Entry>& callbacks, ComponentId compId,
                                EntityId entity, void* data) {
    bool first = true;
    for (const auto& entry : callbacks) {
        if (!entry.callback) {
            continue;
        }
        if (!first) {
            if (!world.hasRaw(entity, compId)) {
                return;
            }
            data = world.getMutRawNoOverride(entity, compId);
        }
        first = false;
        entry.callback(world, entity, data);
    }
}

bool ObserverRegistry::trigger(World& world, ObserverEvent event, ComponentId compId,
                               EntityId entity, void* data) {
    const EventKey key{event, compId};
    auto it = listeners_.find(key);
    if (it == listeners_.end() || it->second.empty()) {
        return false;
    }

    if (deferred_ && event != ObserverEvent::OnRemove) {
        pending_.push_back(PendingEvent{event, compId, entity});
        return false;
    }

    // Snapshot callbacks to remain safe if an observer subscribes/unsubscribes re-entrantly
    const auto snapshot = it->second;
    dispatch(world, snapshot, compId, entity, data);
    return true;
}

void ObserverRegistry::flush(World& world) {
    CYORBE_TRACE_SCOPE("CyOrbe.Observers.Flush");
    if (pending_.empty()) {
        return;
    }
    std::vector<PendingEvent> batch;
    batch.swap(pending_);

    const uint64_t content = world.contentId();
    for (const auto& ev : batch) {
        if (world.contentId() != content) {
            return; // a callback replaced what the world holds: the same ids name other entities
        }
        if (!world.isAlive(ev.entity) || !world.hasRaw(ev.entity, ev.compId)) {
            continue;
        }
        const EventKey key{ev.event, ev.compId};
        auto it = listeners_.find(key);
        if (it == listeners_.end() || it->second.empty()) {
            continue;
        }
        const auto snapshot = it->second;
        dispatch(world, snapshot, ev.compId, ev.entity, world.getMutRawNoOverride(ev.entity, ev.compId));
    }
}

} // namespace cyorbe
