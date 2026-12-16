#pragma once

#include "cyorbe/core/Component.h"
#include "cyorbe/core/Entity.h"
#include "cyorbe/core/JobSystem.h"
#include "cyorbe/query/QueryCache.h"
#include "cyorbe/storage/Archetype.h"
#include "cyorbe/storage/Chunk.h"

#include <cstdint>
#include <span>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

namespace cyorbe {

class World;

// Query term wrappers
template <typename T>
struct Read {
    using Component = std::remove_cvref_t<T>;
};

template <typename T>
struct Write {
    using Component = std::remove_cvref_t<T>;
};

template <typename T>
struct With {
    using Component = std::remove_cvref_t<T>;
};

template <typename T>
struct Without {
    using Component = std::remove_cvref_t<T>;
};

template <typename T>
struct Changed {
    using Component = std::remove_cvref_t<T>;
};

/// View over a single contiguous 16 KB SoA Chunk during query iteration.
class ChunkView {
public:
    ChunkView(Archetype* archetype, const ComponentRegistry* registry,
              uint32_t chunkIdx, uint64_t tick) noexcept
        : archetype_(archetype), registry_(registry), chunkIdx_(chunkIdx), currentTick_(tick) {}

    [[nodiscard]] uint32_t count() const noexcept {
        return archetype_->chunks()[chunkIdx_].count;
    }

    [[nodiscard]] uint32_t chunkIndex() const noexcept { return chunkIdx_; }
    [[nodiscard]] uint32_t archetypeId() const noexcept { return archetype_->id(); }
    [[nodiscard]] uint64_t currentTick() const noexcept { return currentTick_; }

    [[nodiscard]] std::span<const EntityId> entities() const noexcept {
        const auto& chunk = archetype_->chunks()[chunkIdx_];
        return {chunk.entities(), chunk.count};
    }

    [[nodiscard]] EntityId entity(uint32_t row) const noexcept {
        return archetype_->chunks()[chunkIdx_].entities()[row];
    }

    template <typename T>
    [[nodiscard]] const T* read() const noexcept {
        const ComponentId cid = registry_ ? registry_->idOf<T>() : componentIdOf<T>();
        const uint32_t col = archetype_->findDataColumn(cid);
        if (col == UINT32_MAX) {
            return nullptr;
        }
        return static_cast<const T*>(archetype_->columnPtr(chunkIdx_, col));
    }

    template <typename T>
    [[nodiscard]] T* write() noexcept {
        const ComponentId cid = registry_ ? registry_->idOf<T>() : componentIdOf<T>();
        const uint32_t col = archetype_->findDataColumn(cid);
        if (col == UINT32_MAX) {
            return nullptr;
        }
        archetype_->markColumnModified(chunkIdx_, col, currentTick_);
        return static_cast<T*>(archetype_->columnPtr(chunkIdx_, col));
    }

    [[nodiscard]] const void* readRaw(ComponentId compId) const noexcept {
        const uint32_t col = archetype_->findDataColumn(compId);
        if (col == UINT32_MAX) {
            return nullptr;
        }
        return archetype_->columnPtr(chunkIdx_, col);
    }

    [[nodiscard]] void* writeRaw(ComponentId compId) noexcept {
        const uint32_t col = archetype_->findDataColumn(compId);
        if (col == UINT32_MAX) {
            return nullptr;
        }
        archetype_->markColumnModified(chunkIdx_, col, currentTick_);
        return archetype_->columnPtr(chunkIdx_, col);
    }

    template <typename T>
    [[nodiscard]] bool hasChangedSince(uint64_t sinceTick) const noexcept {
        const ComponentId cid = registry_ ? registry_->idOf<T>() : componentIdOf<T>();
        const uint32_t col = archetype_->findDataColumn(cid);
        if (col == UINT32_MAX) {
            return false;
        }
        return archetype_->columnModifiedTick(chunkIdx_, col) > sinceTick;
    }

    [[nodiscard]] Archetype* archetype() const noexcept { return archetype_; }

private:
    Archetype* archetype_{nullptr};
    const ComponentRegistry* registry_{nullptr};
    uint32_t chunkIdx_{0};
    uint64_t currentTick_{0};
};

namespace detail {

template <typename Term>
struct TermTraits {
    using Component = std::remove_cvref_t<Term>;
    static constexpr bool isAccess  = true;
    static constexpr bool isWrite   = false;
    static constexpr bool isWith    = true;
    static constexpr bool isWithout = false;
    static constexpr bool isChanged = false;
    using ChunkArg = const Component*;
    using RowArg   = const Component&;
};

template <typename T>
struct TermTraits<Read<T>> {
    using Component = std::remove_cvref_t<T>;
    static constexpr bool isAccess  = true;
    static constexpr bool isWrite   = false;
    static constexpr bool isWith    = true;
    static constexpr bool isWithout = false;
    static constexpr bool isChanged = false;
    using ChunkArg = const Component*;
    using RowArg   = const Component&;
};

template <typename T>
struct TermTraits<Write<T>> {
    using Component = std::remove_cvref_t<T>;
    static constexpr bool isAccess  = true;
    static constexpr bool isWrite   = true;
    static constexpr bool isWith    = true;
    static constexpr bool isWithout = false;
    static constexpr bool isChanged = false;
    using ChunkArg = Component*;
    using RowArg   = Component&;
};

template <typename T>
struct TermTraits<With<T>> {
    using Component = std::remove_cvref_t<T>;
    static constexpr bool isAccess  = false;
    static constexpr bool isWrite   = false;
    static constexpr bool isWith    = true;
    static constexpr bool isWithout = false;
    static constexpr bool isChanged = false;
};

template <typename T>
struct TermTraits<Without<T>> {
    using Component = std::remove_cvref_t<T>;
    static constexpr bool isAccess  = false;
    static constexpr bool isWrite   = false;
    static constexpr bool isWith    = false;
    static constexpr bool isWithout = true;
    static constexpr bool isChanged = false;
};

template <typename T>
struct TermTraits<Changed<T>> {
    using Component = std::remove_cvref_t<T>;
    static constexpr bool isAccess  = false;
    static constexpr bool isWrite   = false;
    static constexpr bool isWith    = true;
    static constexpr bool isWithout = false;
    static constexpr bool isChanged = true;
};

template <typename... Ts>
struct TypeList {};

template <typename List, typename Term>
struct AppendIfAccess;

template <typename... Acc, typename Term>
struct AppendIfAccess<TypeList<Acc...>, Term> {
    using type = std::conditional_t<TermTraits<Term>::isAccess, TypeList<Acc..., Term>, TypeList<Acc...>>;
};

template <typename Acc, typename... Remaining>
struct FilterAccessTerms {
    using type = Acc;
};

template <typename Acc, typename First, typename... Rest>
struct FilterAccessTerms<Acc, First, Rest...> {
    using next = typename AppendIfAccess<Acc, First>::type;
    using type = typename FilterAccessTerms<next, Rest...>::type;
};

template <typename Term>
[[nodiscard]] auto fetchColumnArg(Archetype& arch, const ComponentRegistry& registry,
                                  uint32_t chunkIdx, uint64_t tick) noexcept {
    using Traits = TermTraits<Term>;
    using Comp = typename Traits::Component;
    // A tag has no column to hand out: Read<Tag> or Write<Tag> used to look for one, find none and
    // index the chunk with UINT32_MAX. Filter on a tag with With<Tag>.
    static_assert(!std::is_empty_v<Comp>,
                  "a tag (empty type) has no data: use With<Tag> to filter on it, not Read<Tag> or Write<Tag>");
    const uint32_t col = arch.findDataColumn(registry.idOf<Comp>());
    if constexpr (Traits::isWrite) {
        arch.markColumnModified(chunkIdx, col, tick);
        return static_cast<Comp*>(arch.columnPtr(chunkIdx, col));
    } else {
        return static_cast<const Comp*>(arch.columnPtr(chunkIdx, col));
    }
}

template <typename Fn, typename... AccessTerms>
void invokeChunkCallback(TypeList<AccessTerms...>, Fn&& fn, Archetype& arch,
                         const ComponentRegistry& registry, uint32_t chunkIdx, uint64_t tick) {
    ChunkView view(&arch, &registry, chunkIdx, tick);
    fn(view, fetchColumnArg<AccessTerms>(arch, registry, chunkIdx, tick)...);
}

template <typename Fn, typename... AccessTerms>
void invokeRowCallbacks(TypeList<AccessTerms...>, Fn&& fn, Archetype& arch,
                        const ComponentRegistry& registry, uint32_t chunkIdx, uint64_t tick) {
    auto ptrTuple = std::make_tuple(fetchColumnArg<AccessTerms>(arch, registry, chunkIdx, tick)...);
    const auto& chunk = arch.chunks()[chunkIdx];
    const EntityId* entities = chunk.entities();
    const uint32_t count = chunk.count;

    constexpr bool takesEntity = std::invocable<Fn&, EntityId, typename TermTraits<AccessTerms>::RowArg...>;

    for (uint32_t row = 0u; row < count; ++row) {
        std::apply(
            [&](auto*... ptrs) {
                if constexpr (takesEntity) {
                    fn(entities[row], ptrs[row]...);
                } else {
                    fn(ptrs[row]...);
                }
            },
            ptrTuple);
    }
}

} // namespace detail

/// Ergonomic C++20 query builder supporting Read, Write, With, Without, Changed, and Pair filters.
template <typename... Terms>
class QueryBuilder {
public:
    using AccessList = typename detail::FilterAccessTerms<detail::TypeList<>, Terms...>::type;

    explicit QueryBuilder(World& world);

    template <typename T>
    QueryBuilder& with();

    template <typename T>
    QueryBuilder& without();

    template <typename T>
    QueryBuilder& changed();

    QueryBuilder& withId(ComponentId id) {
        filter_.withIds.push_back(id);
        return *this;
    }

    QueryBuilder& withoutId(ComponentId id) {
        filter_.withoutIds.push_back(id);
        return *this;
    }

    QueryBuilder& changedId(ComponentId id) {
        filter_.withIds.push_back(id);
        changedIds_.push_back(id);
        return *this;
    }

    /// Sets the reference tick for Changed<T> filtering (chunks with lastModifiedTick > tick pass).
    QueryBuilder& sinceTick(uint64_t tick) noexcept {
        sinceTick_ = tick;
        return *this;
    }

    template <typename Fn>
    void eachChunk(Fn&& fn);

    template <typename Fn>
    void each(Fn&& fn);

    template <typename Fn>
    void parallelEachChunk(IJobSystem& jobSystem, Fn&& fn);

    [[nodiscard]] uint32_t count();

private:
    template <typename Term>
    void addTermToFilter();

    [[nodiscard]] bool chunkPassesChangeFilter(const Archetype& arch, uint32_t chunkIdx) const noexcept {
        if (changedIds_.empty()) {
            return true;
        }
        for (ComponentId cid : changedIds_) {
            const uint32_t col = arch.findDataColumn(cid);
            if (col != UINT32_MAX && arch.columnModifiedTick(chunkIdx, col) > sinceTick_) {
                return true;
            }
        }
        return false;
    }

    World* world_{nullptr};
    QueryFilter filter_;
    std::vector<ComponentId> changedIds_;
    uint64_t sinceTick_{0};
};

} // namespace cyorbe
