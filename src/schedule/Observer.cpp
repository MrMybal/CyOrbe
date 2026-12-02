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

void ObserverRegistry::trigger(World& world, ObserverEvent event, ComponentId compId,
                               EntityId entity, void* data) {
    const EventKey key{event, compId};
    auto it = listeners_.find(key);
    if (it == listeners_.end() || it->second.empty()) {
        return;
    }

    if (deferred_ && event != ObserverEvent::OnRemove) {
        pending_.push_back(PendingEvent{event, compId, entity});
        return;
    }

    // Snapshot callbacks to remain safe if an observer subscribes/unsubscribes re-entrantly
    const auto snapshot = it->second;
    for (const auto& entry : snapshot) {
        if (entry.callback) {
            entry.callback(world, entity, data);
        }
    }
}

void ObserverRegistry::flush(World& world) {
    CYORBE_TRACE_SCOPE("CyOrbe.Observers.Flush");
    if (pending_.empty()) {
        return;
    }
    std::vector<PendingEvent> batch;
    batch.swap(pending_);

    for (const auto& ev : batch) {
        if (!world.isAlive(ev.entity) || !world.hasRaw(ev.entity, ev.compId)) {
            continue;
        }
        const EventKey key{ev.event, ev.compId};
        auto it = listeners_.find(key);
        if (it == listeners_.end() || it->second.empty()) {
            continue;
        }
        void* dataPtr = world.getMutRawNoOverride(ev.entity, ev.compId);
        const auto snapshot = it->second;
        for (const auto& entry : snapshot) {
            if (entry.callback) {
                entry.callback(world, ev.entity, dataPtr);
            }
        }
    }
}

} // namespace cyorbe
