#pragma once

#include "cyorbe/world/World.h"

namespace cyorbe {

/// Holds OnAdd and OnSet back while something is put into a world piece by piece (a packet, a patch, a
/// document): the callbacks run in release(), with the values, relations and references complete.
/// OnRemove still runs at once, on data that is about to go. Observers that the host has deferred, or
/// that an outer hold keeps, stay so: their flush comes later.
class ObserverHold {
public:
    explicit ObserverHold(World& world) : world_(world), wasDeferred_(world.observers().isDeferred()) {
        world.observers().setDeferred(true);
    }
    ObserverHold(const ObserverHold&) = delete;
    ObserverHold& operator=(const ObserverHold&) = delete;
    ~ObserverHold() { restore(); }

    void release() {
        if (restore() && !wasDeferred_) {
            world_.flushObservers();
        }
    }

private:
    bool restore() noexcept {
        if (released_) {
            return false;
        }
        released_ = true; // before any callback, which may defer the observers itself
        world_.observers().setDeferred(wasDeferred_);
        return true;
    }

    World& world_;
    bool wasDeferred_;
    bool released_{false};
};

} // namespace cyorbe
