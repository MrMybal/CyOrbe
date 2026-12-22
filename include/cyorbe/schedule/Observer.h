#pragma once

#include "cyorbe/core/Component.h"
#include "cyorbe/core/Entity.h"

#include <cstdint>
#include <functional>
#include <unordered_map>
#include <vector>

namespace cyorbe {

class World;

enum class ObserverEvent : uint8_t {
    OnAdd    = 0,
    OnRemove = 1,
    OnSet    = 2
};

using ObserverHandle = uint64_t;
inline constexpr ObserverHandle kInvalidObserverHandle = 0ULL;

/// Observer registry dispatching OnAdd<T>, OnRemove<T>, and OnSet<T> hooks cleanly
/// (immediately or deferred to explicit sync points).
class ObserverRegistry {
public:
    using RawCallback = std::function<void(World&, EntityId, void*)>;

    ObserverRegistry() = default;

    void clear();

    /// Takes the observers of `other`, a copy made earlier of this registry. The handles given since
    /// are not given again: one that was kept names nothing, instead of the observer of someone else.
    void restore(ObserverRegistry&& other);

    ObserverHandle subscribeRaw(ObserverEvent event, ComponentId compId, RawCallback callback);
    bool unsubscribe(ObserverHandle handle);

    void setDeferred(bool deferred) noexcept { deferred_ = deferred; }
    [[nodiscard]] bool isDeferred() const noexcept { return deferred_; }

    /// Triggers observers for (event, compId, entity). If deferred_ is true (and event != OnRemove),
    /// queues the event until flush(world). OnRemove always executes before destruction so data is valid.
    /// A callback may change the entity: the next ones receive the component where it is by then, and
    /// are not called once the entity has lost it. Returns whether a callback ran: if so, `data` and
    /// any other pointer into the chunks may be stale.
    bool trigger(World& world, ObserverEvent event, ComponentId compId, EntityId entity, void* data);

    /// Dispatches all queued deferred observer notifications in deterministic FIFO order.
    void flush(World& world);

    /// Whether somebody subscribed to (event, compId).
    [[nodiscard]] bool observes(ObserverEvent event, ComponentId compId) const {
        return listeners_.contains(EventKey{event, compId});
    }

    [[nodiscard]] size_t pendingCount() const noexcept { return pending_.size(); }

private:
    struct Entry {
        ObserverHandle handle{kInvalidObserverHandle};
        RawCallback callback;
    };

    struct EventKey {
        ObserverEvent event;
        ComponentId compId;
        bool operator==(const EventKey&) const noexcept = default;
    };

    struct EventKeyHash {
        size_t operator()(const EventKey& k) const noexcept {
            return static_cast<size_t>(hashCombine64(static_cast<uint64_t>(k.event), k.compId));
        }
    };

    static void dispatch(World& world, const std::vector<Entry>& callbacks, ComponentId compId,
                         EntityId entity, void* data);

    struct PendingEvent {
        ObserverEvent event;
        ComponentId compId;
        EntityId entity;
    };

    ObserverHandle nextHandle_{1ULL};
    std::unordered_map<EventKey, std::vector<Entry>, EventKeyHash> listeners_;
    std::unordered_map<ObserverHandle, EventKey> handleIndex_;
    bool deferred_{false};
    std::vector<PendingEvent> pending_;
};

} // namespace cyorbe
