// CyOrbe.WorldSafetyRegression: ordinary uses of the world that used to lose or mix data without an
// error (audit of 2026-12-22). Each case names the finding it covers.
//   CyOrbeWorldSafetyTests [case...]                    runs the named cases only.
//   CyOrbeWorldSafetyTests --expect-panic <case> <text>  succeeds when the case panics with <text>.
#include "ExpectPanic.h"
#include "cyorbe/CyOrbe.h"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#endif

// tests/WorldSafetySameName.cpp
void addOtherData(cyorbe::World& world, cyorbe::EntityId entity);
void addOtherTwin(cyorbe::World& world, cyorbe::EntityId entity);
bool seesOtherData(cyorbe::World& world, cyorbe::EntityId entity);
void recordOtherData(cyorbe::ThreadCommandBuffer& buffer, cyorbe::EntityId entity);

// Not trivially copyable: says itself what counts in the hash of a world.
struct Script {
    std::string source;
    int cachedLine{0}; // not part of the state
};
template <>
struct cyorbe::ComponentTraits<Script> {
    static constexpr std::string_view kCustomName = "test.Script";
    static void hash(const Script& script, uint64_t& seed) noexcept {
        seed = cyorbe::hashBytes64(script.source.data(), script.source.size(), seed);
    }
};

namespace {

int gFailures = 0;

void checkImpl(bool cond, const char* expr, const char* file, int line) {
    if (!cond) {
        std::fprintf(stderr, "[FAIL] %s:%d: %s\n", file, line, expr);
        ++gFailures;
    }
}

#define CHECK(expr) checkImpl(static_cast<bool>(expr), #expr, __FILE__, __LINE__)

struct Bar {
    int value{0};
};

struct Health {
    int value{0};
};

struct Name {
    std::string text;
};

struct Label {
    std::string text;
};

// Longer than the small buffer of std::string: the characters are on the heap.
std::string longText(int i) { return "a name that does not fit in the string itself, number " + std::to_string(i); }

// B1: an argument of add() may point into a component of the entity that is about to move.
void testAddReadsItsArgumentsBeforeMovingTheEntity() {
    {
        cyorbe::World world;
        std::vector<cyorbe::EntityId> e;
        for (int i = 1; i <= 3; ++i) {
            e.push_back(world.createEntity());
            world.add<Bar>(e.back(), i);
        }
        // e[0] leaves its row, which the last entity (value 3) takes.
        world.add<Health>(e[0], world.get<Bar>(e[0])->value);
        CHECK(world.get<Health>(e[0])->value == 1);
        CHECK(world.get<Bar>(e[0])->value == 1 && world.get<Bar>(e[1])->value == 2 && world.get<Bar>(e[2])->value == 3);
    }
    for (const bool shortText : {true, false}) {
        cyorbe::World world;
        std::vector<cyorbe::EntityId> e;
        for (int i = 0; i < 4; ++i) {
            e.push_back(world.createEntity());
            world.add<Name>(e.back(), Name{shortText ? std::to_string(i) : longText(i)});
        }
        world.add<Label>(e[1], world.get<Name>(e[1])->text);
        CHECK(world.get<Label>(e[1])->text == world.get<Name>(e[1])->text);
        CHECK(world.get<Label>(e[1])->text == (shortText ? std::to_string(1) : longText(1)));
        // The only entity of its archetype: its chunk goes back to the pool.
        world.set<Label>(e[1], Label{world.get<Name>(e[1])->text});
        world.add<Bar>(e[1], static_cast<int>(world.get<Label>(e[1])->text.size()));
        CHECK(world.get<Bar>(e[1])->value == static_cast<int>(world.get<Name>(e[1])->text.size()));
        // On a component already there, from itself.
        world.add<Name>(e[1], *world.get<Name>(e[1]));
        CHECK(world.get<Name>(e[1])->text == world.get<Label>(e[1])->text);
    }
}

// B1, addRaw (command buffers, prefabs, C ABI): the initial value may point into the world.
void testAddRawReadsItsValueBeforeMovingTheEntity() {
    cyorbe::World world;
    const auto& pod = world.registerDynamicComponent("test.Pod", 12u, 4u);
    const auto& copy = world.registerDynamicComponent("test.PodCopy", 12u, 4u);
    std::vector<cyorbe::EntityId> e;
    for (uint32_t i = 1u; i <= 3u; ++i) {
        const uint32_t value[3] = {i, i * 10u, i * 100u};
        e.push_back(world.createEntity());
        CHECK(world.addRaw(e.back(), pod.id, value) != nullptr);
    }
    CHECK(world.addRaw(e[0], copy.id, world.getRaw(e[0], pod.id)) != nullptr);
    const uint32_t expected[3] = {1u, 10u, 100u};
    CHECK(std::memcmp(world.getRaw(e[0], copy.id), expected, sizeof(expected)) == 0);
    CHECK(std::memcmp(world.getRaw(e[0], pod.id), expected, sizeof(expected)) == 0);

    // A type with a destructor, from a component of the same entity, then from itself.
    world.registerComponent<Name>();
    world.registerComponent<Label>();
    const auto nameId = cyorbe::componentIdOf<Name>();
    for (int i = 0; i < 3; ++i) {
        world.add<Name>(e[static_cast<size_t>(i)], Name{longText(i)});
    }
    CHECK(world.addRaw(e[1], nameId, world.getRaw(e[1], nameId)) != nullptr);
    CHECK(world.get<Name>(e[1])->text == longText(1));
    // From the row that fills the hole of the entity that moves.
    const auto f = world.createEntity();
    world.add<Bar>(f, 7);
    const auto g = world.createEntity();
    world.add<Bar>(g, 8);
    CHECK(world.addRaw(f, cyorbe::componentIdOf<Bar>(), world.getRaw(g, cyorbe::componentIdOf<Bar>())) != nullptr);
    CHECK(world.get<Bar>(f)->value == 8);
}

struct Extra {
    int value{0};
};

struct Marked {};

// B2: a callback that changes the entity moves its components. The callbacks that follow, OnSet and
// the caller of add() must see the component where it is now.
void testAddReturnsTheLiveComponentAfterCallbacks() {
    cyorbe::World world;
    // Others share the archetypes, so that a stale pointer falls on a neighbour, not on free memory.
    std::vector<cyorbe::EntityId> neighbours;
    for (int i = 0; i < 4; ++i) {
        neighbours.push_back(world.createEntity());
        world.add<Health>(neighbours.back(), 1000 + i);
    }
    int secondCallback = 0;
    int onSet = 0;
    world.onAdd<Health>([](cyorbe::World& w, cyorbe::EntityId e, Health&) { w.add<Extra>(e, 5); });
    world.onAdd<Health>([&](cyorbe::World& w, cyorbe::EntityId e, Health& health) {
        CHECK(&health == w.get<Health>(e));
        secondCallback = health.value;
        w.add<Marked>(e); // moves it again before OnSet
    });
    world.onSet<Health>([&](cyorbe::World& w, cyorbe::EntityId e, Health& health) {
        CHECK(&health == w.get<Health>(e));
        onSet = health.value;
        health.value += 1;
    });

    const auto a = world.createEntity();
    const auto b = world.createEntity();
    Health& health = world.add<Health>(a, 100);
    CHECK(&health == world.get<Health>(a));
    CHECK(secondCallback == 100 && onSet == 100);
    CHECK(health.value == 101);
    health.value = 999;
    CHECK(world.get<Health>(a)->value == 999);
    CHECK(world.get<Extra>(a)->value == 5 && world.has<Marked>(a));

    const Health raw{55};
    void* slot = world.addRaw(b, cyorbe::componentIdOf<Health>(), &raw);
    CHECK(slot == world.getRaw(b, cyorbe::componentIdOf<Health>()));
    CHECK(world.get<Health>(b)->value == 56);
    for (int i = 0; i < 4; ++i) {
        CHECK(world.get<Health>(neighbours[static_cast<size_t>(i)])->value == 1000 + i);
    }
}

// B2: a callback that removes the component, or destroys the entity, ends the notification; the
// reference returned by add() then names a slot of the world, never the row of another entity.
void testCallbacksThatRemoveWhatWasAdded() {
    for (const bool destroy : {false, true}) {
        cyorbe::World world;
        std::vector<cyorbe::EntityId> neighbours;
        for (int i = 0; i < 3; ++i) {
            neighbours.push_back(world.createEntity());
            world.add<Name>(neighbours.back(), Name{longText(i)});
        }
        int later = 0;
        world.onAdd<Name>([&](cyorbe::World& w, cyorbe::EntityId e, Name&) {
            if (destroy) {
                w.destroyEntity(e);
            } else {
                w.remove<Name>(e);
            }
        });
        world.onAdd<Name>([&](cyorbe::World&, cyorbe::EntityId, Name&) { ++later; });
        world.onSet<Name>([&](cyorbe::World&, cyorbe::EntityId, Name&) { ++later; });
        const auto e = world.createEntity();
        Name& name = world.add<Name>(e, Name{longText(9)});
        name.text = "written by the caller";
        CHECK(later == 0);
        CHECK(world.isAlive(e) != destroy && !world.has<Name>(e));
        const Name value{longText(8)};
        const auto f = world.createEntity();
        CHECK(world.addRaw(f, cyorbe::componentIdOf<Name>(), &value) == nullptr);
        for (int i = 0; i < 3; ++i) {
            CHECK(world.get<Name>(neighbours[static_cast<size_t>(i)])->text == longText(i));
        }
    }
}

// B2, deferred observers and OnRemove: each callback receives the component where it is.
void testDeferredAndRemoveCallbacksFollowTheComponent() {
    cyorbe::World world;
    std::vector<cyorbe::EntityId> e;
    for (int i = 0; i < 3; ++i) {
        e.push_back(world.createEntity());
        world.add<Bar>(e.back(), i);
    }
    int seen = -1;
    world.onAdd<Health>([](cyorbe::World& w, cyorbe::EntityId id, Health&) { w.add<Extra>(id, 1); });
    world.onAdd<Health>([&](cyorbe::World& w, cyorbe::EntityId id, Health& health) {
        CHECK(&health == w.get<Health>(id));
        seen = health.value;
    });
    world.observers().setDeferred(true);
    world.add<Health>(e[0], 10);
    world.add<Health>(e[1], 11);
    CHECK(seen == -1);
    world.flushObservers();
    CHECK(seen == 11);
    world.observers().setDeferred(false);

    int removed = -1;
    world.onRemove<Bar>([](cyorbe::World& w, cyorbe::EntityId id, const Bar&) { w.remove<Extra>(id); });
    world.onRemove<Bar>([&](cyorbe::World& w, cyorbe::EntityId id, const Bar& bar) {
        CHECK(&bar == w.get<Bar>(id));
        removed = bar.value;
    });
    CHECK(world.remove<Bar>(e[0]));
    CHECK(removed == 0 && !world.has<Bar>(e[0]) && !world.has<Extra>(e[0]));
    CHECK(world.get<Bar>(e[1])->value == 1 && world.get<Bar>(e[2])->value == 2);
}

// B7: what waits for a flush is about the content it was queued for, not about the one that a
// callback puts in its place, whose entities have the same ids.
void testDeferredEventsEndWithTheirContent() {
    cyorbe::World world;
    int before = 0, after = 0;
    const auto fill = [](cyorbe::World& w) {
        for (int i = 0; i < 3; ++i) {
            w.add<Health>(w.createEntity(), i);
        }
    };
    world.onAdd<Health>([&](cyorbe::World& w, cyorbe::EntityId, Health&) {
        ++before;
        w.clear();
        w.onAdd<Health>([&](cyorbe::World&, cyorbe::EntityId, Health&) { ++after; });
        fill(w);
    });
    world.observers().setDeferred(true);
    fill(world);
    world.flushObservers();
    world.flushObservers();
    CHECK(before == 1 && after == 3);
}

// B3: a system that reads Changed<T> since its last run sees every write once, wherever the write
// comes from: a later phase, a deferred command, an observer, the host between two runs.
void testReactiveSystemSeesEveryChangeOnce() {
    for (const uint32_t workers : {1u, 4u}) {
        cyorbe::World world;
        const auto e = world.createEntity();
        world.add<Bar>(e, 0);
        cyorbe::WorkStealingJobSystem jobs(workers);
        cyorbe::Scheduler scheduler;
        int frame = 0;
        std::vector<int> seen; // the value of Bar at each run that saw a change
        std::vector<int> ownWrites;
        scheduler.addSystem("Reader", cyorbe::Phase::Update).read<Bar>().run([&](cyorbe::SystemContext& ctx) {
            ctx.world.query<cyorbe::Read<Bar>, cyorbe::Changed<Bar>>().sinceTick(ctx.lastRunTick).each([&](const Bar& bar) {
                seen.push_back(bar.value);
            });
        });
        scheduler.addSystem("SelfWriter", cyorbe::Phase::Update).write<Extra>().run([&](cyorbe::SystemContext& ctx) {
            ctx.world.query<cyorbe::Write<Extra>, cyorbe::Changed<Extra>>().sinceTick(ctx.lastRunTick).each([&](Extra& extra) {
                ++extra.value;
                ownWrites.push_back(frame);
            });
        });
        scheduler.addSystem("LaterPhase", cyorbe::Phase::PostUpdate).write<Bar>().run([&](cyorbe::SystemContext& ctx) {
            if (frame == 3) {
                ctx.world.getMut<Bar>(e)->value = 3;
            } else if (frame == 5) {
                ctx.cmd().setComponent<Bar>(cyorbe::CommandSortKey{ctx.systemOrderId, 0u, 0u, 0u}, e, Bar{5});
            }
        });
        const auto step = [&] {
            ++frame;
            scheduler.run(world, jobs, 0.0);
        };
        step(); // 1: sees the initial value
        step();
        CHECK(seen == std::vector<int>{0});
        step(); // 3: written after the reader
        step(); // 4: seen
        step(); // 5: written by a command played back after the reader
        CHECK((seen == std::vector<int>{0, 3}));
        step(); // 6: seen
        CHECK((seen == std::vector<int>{0, 3, 5}));
        world.getMut<Bar>(e)->value = 7; // the host, between two runs
        step(); // 7
        step(); // 8
        CHECK((seen == std::vector<int>{0, 3, 5, 7}));
        world.add<Extra>(e, 0); // also changes the archetype
        step(); // 9: SelfWriter sees the new component, then not its own write
        step(); // 10
        step(); // 11
        CHECK((ownWrites == std::vector<int>{9}));
    }
}

// B3: the marks of the systems are ticks of one content. After a clear, or a load that puts the tick
// of the save back, a mark from before is ahead of everything that is written.
void testReactiveSystemSeesAReplacedContent() {
    cyorbe::World world;
    cyorbe::InlineJobSystem jobs;
    cyorbe::Scheduler scheduler;
    int seen = 0;
    scheduler.addSystem("Reader", cyorbe::Phase::Update).read<Bar>().run([&](cyorbe::SystemContext& ctx) {
        ctx.world.query<cyorbe::Read<Bar>, cyorbe::Changed<Bar>>().sinceTick(ctx.lastRunTick).each([&](const Bar&) { ++seen; });
    });
    world.add<Bar>(world.createEntity(), 1);
    for (int i = 0; i < 50; ++i) {
        scheduler.run(world, jobs, 0.0);
    }
    CHECK(seen == 1);

    seen = 0;
    world.clear();
    const auto e = world.createEntity();
    world.add<Bar>(e, 2);
    scheduler.run(world, jobs, 0.0);
    CHECK(seen == 1);
    scheduler.run(world, jobs, 0.0);
    CHECK(seen == 1);

    seen = 0;
    world.setCurrentTick(1u); // the tick of an earlier state
    world.getMut<Bar>(e)->value = 3;
    scheduler.run(world, jobs, 0.0);
    CHECK(seen == 1);

    // The same scheduler on another world.
    cyorbe::World other;
    seen = 0;
    other.add<Bar>(other.createEntity(), 4);
    scheduler.run(other, jobs, 0.0);
    CHECK(seen == 1);
}

// Movable, not copyable.
struct Holder {
    std::unique_ptr<int> value;
};

// Movable, neither copyable nor constructible from nothing: reaches a world through a command only
// (add<T> needs a value for an entity that is not alive).
struct Handle {
    explicit Handle(int v) : value(std::make_unique<int>(v)) {}
    std::unique_ptr<int> value;
};

// B9: where a value would be copied and cannot be, the component is default (or absent), never raw memory.
void testComponentsThatCannotBeCopied() {
    cyorbe::World world;
    // Memory that is not zero under the slots to come.
    {
        std::vector<cyorbe::EntityId> filler;
        for (int i = 0; i < 64; ++i) {
            filler.push_back(world.createEntity());
            world.add<Name>(filler.back(), Name{longText(i)});
        }
        for (const auto e : filler) {
            world.destroyEntity(e);
        }
    }
    const auto prefab = world.createPrefab();
    world.add<Bar>(prefab, 3);
    world.add<Holder>(prefab, std::make_unique<int>(7));
    cyorbe::CommandBufferSet commands(1u);
    commands.forWorker(0u).addComponent<Handle>(cyorbe::CommandSortKey{}, prefab, 8);
    commands.playback(world);
    CHECK(world.has<Handle>(prefab) && *world.get<Handle>(prefab)->value == 8);

    const auto instance = world.instantiatePrefab(prefab);
    CHECK(world.get<Bar>(instance)->value == 3);
    CHECK(world.has<Holder>(instance) && world.get<Holder>(instance)->value == nullptr);
    CHECK(!world.has<Handle>(instance));
    world.getMut<Holder>(instance)->value = std::make_unique<int>(70);
    world.prefabs().clearAllOverrides(instance);
    world.propagatePrefab(prefab); // cannot give its value: the instance keeps its own
    CHECK(*world.get<Holder>(instance)->value == 70);
    CHECK(*world.get<Holder>(prefab)->value == 7 && *world.get<Handle>(prefab)->value == 8);

    cyorbe::World other;
    const auto clone = other.cloneEntityFrom(world, instance);
    CHECK(other.get<Bar>(clone)->value == 3);
    CHECK(other.has<Holder>(clone) && other.get<Holder>(clone)->value == nullptr);
    const auto prefabClone = other.cloneEntityFrom(world, prefab);
    CHECK(other.has<Bar>(prefabClone) && !other.has<Handle>(prefabClone));

    // addRaw copies: it refuses, and leaves the entity as it was.
    const Holder source{std::make_unique<int>(9)};
    const auto e = world.createEntity();
    CHECK(world.addRaw(e, cyorbe::componentIdOf<Holder>(), &source) == nullptr);
    CHECK(!world.has<Holder>(e));
    CHECK(world.addRaw(e, cyorbe::componentIdOf<Handle>()) == nullptr); // no value to give it
    CHECK(!world.has<Handle>(e));
    world.add<Holder>(e, std::make_unique<int>(10));
    CHECK(world.addRaw(e, cyorbe::componentIdOf<Holder>(), &source) == nullptr);
    CHECK(*world.get<Holder>(e)->value == 10);
}

// B9: a deferred command owns its value and moves it into the world.
void testCommandsMoveTheirValue() {
    cyorbe::World world;
    cyorbe::CommandBufferSet commands(1u);
    const auto e = world.createEntity();
    auto& buffer = commands.forWorker(0u);
    buffer.addComponent<Holder>(cyorbe::CommandSortKey{0u, 0u, 0u, 0u}, e, std::make_unique<int>(5));
    buffer.addComponent<Handle>(cyorbe::CommandSortKey{0u, 0u, 0u, 1u}, e, 6);
    buffer.setComponent<Holder>(cyorbe::CommandSortKey{0u, 0u, 0u, 2u}, e, Holder{std::make_unique<int>(50)});
    commands.playback(world);
    CHECK(world.has<Holder>(e) && world.get<Holder>(e)->value != nullptr && *world.get<Holder>(e)->value == 50);
    CHECK(world.has<Handle>(e) && *world.get<Handle>(e)->value == 6);
}

struct Data { // Data{double[8]} in WorldSafetySameName.cpp
    float value{0.0f};
};

struct Twin { // as large as the one of WorldSafetySameName.cpp
    uint64_t number{0};
};

// B10: a type is not read through the column of another that has its name.
void testTypesOfTheSameNameAreNotMixed() {
    cyorbe::World world;
    const auto e = world.createEntity();
    world.add<Data>(e, 2.0f);
    CHECK(!seesOtherData(world, e));
    CHECK(world.get<Data>(e)->value == 2.0f);

    // Each world has its own types: the other one is fine there.
    cyorbe::World other;
    const auto f = other.createEntity();
    addOtherData(other, f);
    CHECK(seesOtherData(other, f) && !other.has<Data>(f));

    // The slots for entities that are not alive are one per type.
    const cyorbe::EntityId gone;
    CHECK(static_cast<void*>(&world.add<Bar>(gone)) != static_cast<void*>(&world.add<Name>(gone)));
}

// B11: a type has one name, whatever it is registered by. A name given to registerComponent<T> was used
// by the world and not by the commands, the scheduler and the saves, which know the type only.
template <typename T, typename Registry>
void registerUnder(Registry& registry, std::string_view name) {
    if constexpr (requires { registry.template registerComponent<T>(name); }) {
        registry.template registerComponent<T>(name);
    } else {
        registry.template registerComponent<T>();
    }
}
void testATypeHasOneName() {
    cyorbe::World world;
    registerUnder<Bar>(world, "game.Bar");
    registerUnder<Health>(world.registry(), "game.Health");
    CHECK(world.registry().idOf<Bar>() == cyorbe::componentIdOf<Bar>());
    CHECK(world.registry().idOf<Health>() == cyorbe::componentIdOf<Health>());

    const auto e = world.createEntity();
    world.add<Bar>(e, 1);
    world.add<Health>(e, 1);
    cyorbe::CommandBufferSet commands(1u);
    commands.forWorker(0u).setComponent<Bar>(cyorbe::CommandSortKey{0u, 0u, 0u, 0u}, e, Bar{2});
    commands.forWorker(0u).removeComponent<Health>(cyorbe::CommandSortKey{0u, 0u, 0u, 1u}, e);
    commands.playback(world);
    CHECK(world.get<Bar>(e)->value == 2);
    CHECK(!world.has<Health>(e));
}

// B12: a component that a callback took away has no OnRemove of its own any more.
void testDestroyedEntityLosesAComponentOnTheWay() {
    cyorbe::World world;
    int bars = 0, healths = 0;
    // Whichever comes first removes the other one, which is told by that removal, once.
    world.onRemove<Bar>([&](cyorbe::World& w, cyorbe::EntityId e, const Bar& bar) {
        CHECK(bar.value == 1);
        ++bars;
        w.remove<Health>(e);
    });
    world.onRemove<Health>([&](cyorbe::World& w, cyorbe::EntityId e, const Health& health) {
        CHECK(health.value == 2);
        ++healths;
        w.remove<Bar>(e);
    });
    const auto e = world.createEntity();
    world.add<Bar>(e, 1);
    world.add<Health>(e, 2);
    CHECK(world.destroyEntity(e));
    CHECK(!world.isAlive(e) && bars == 1 && healths == 1);
}

// B12: an entity that is being destroyed is not destroyed a second time by its callbacks.
void testDestroyFromOnRemove() {
    cyorbe::World world;
    int bars = 0, healths = 0;
    cyorbe::EntityId parent = world.createEntity();
    const auto child = world.createEntity();
    world.add<Health>(parent, 7);
    world.add<Bar>(child, 1);
    world.addRelation<cyorbe::ChildOf>(child, parent);
    world.onRemove<Bar>([&](cyorbe::World& w, cyorbe::EntityId e, const Bar&) {
        ++bars;
        CHECK(!w.destroyEntity(e));      // itself
        CHECK(!w.destroyEntity(parent)); // the one whose destruction brought it here
        CHECK(w.isAlive(e) && w.isAlive(parent));
    });
    world.onRemove<Health>([&](cyorbe::World&, cyorbe::EntityId, const Health&) { ++healths; });
    CHECK(world.destroyEntity(parent));
    CHECK(!world.isAlive(child) && !world.isAlive(parent) && bars == 1 && healths == 1);
    CHECK(world.entityCount() == 0u);
}

// B12: the same for a component that is being removed.
void testRemoveFromOnRemove() {
    cyorbe::World world;
    int bars = 0;
    world.onRemove<Bar>([&](cyorbe::World& w, cyorbe::EntityId e, const Bar&) {
        ++bars;
        CHECK(!w.remove<Bar>(e));
    });
    const auto e = world.createEntity();
    world.add<Bar>(e, 1);
    CHECK(world.remove<Bar>(e));
    CHECK(!world.has<Bar>(e) && bars == 1);
    world.add<Bar>(e, 2);
    CHECK(world.remove<Bar>(e) && bars == 2);
}

// B12: nothing is attached to an entity that is being destroyed: the relation would outlive it.
void testRelationToAnEntityBeingDestroyed() {
    cyorbe::World world;
    const auto dying = world.createEntity();
    const auto other = world.createEntity();
    world.add<Bar>(dying, 1);
    world.onRemove<Bar>([&](cyorbe::World& w, cyorbe::EntityId e, const Bar&) {
        CHECK(!w.addRelation<cyorbe::ChildOf>(other, e));
        CHECK(!w.addRelation<cyorbe::ChildOf>(e, other));
    });
    CHECK(world.destroyEntity(dying));
    CHECK(world.childrenOf(other).empty() && !world.parentOf(other).isValid());
}

// B13: an entity is never its own ancestor.
void testParentCyclesAreRefused() {
    cyorbe::World world;
    std::vector<cyorbe::EntityId> e;
    for (int i = 0; i < 4; ++i) {
        e.push_back(world.createEntity());
        cyorbe::LocalTransform local{};
        local.translation.x = 1.0;
        world.add<cyorbe::LocalTransform>(e.back(), local);
        world.add<cyorbe::WorldTransform>(e.back());
    }
    CHECK(world.addRelation<cyorbe::ChildOf>(e[0], e[1]));
    CHECK(!world.addRelation<cyorbe::ChildOf>(e[1], e[0]));
    CHECK(world.addRelation<cyorbe::ChildOf>(e[1], e[2]));
    CHECK(!world.addRelation<cyorbe::ChildOf>(e[2], e[0]));
    CHECK(!world.parentOf(e[2]).isValid() && world.parentOf(e[0]) == e[1]); // nothing changed
    CHECK(world.addRelation<cyorbe::ChildOf>(e[0], e[3]));                 // another parent
    CHECK(world.addRelation<cyorbe::ChildOf>(e[2], e[0]));                 // no longer a cycle
    for (int i = 0; i < 3; ++i) {
        world.propagateTransforms();
        CHECK(world.get<cyorbe::WorldTransform>(e[1])->translation.x == 4.0); // e3 > e0 > e2 > e1
    }

    // A command does not either, and a prefab can be instantiated.
    const auto prefab = world.createPrefab();
    const auto child = world.createPrefab();
    world.addRelation<cyorbe::ChildOf>(child, prefab);
    cyorbe::CommandBufferSet commands(1u);
    commands.forWorker(0u).addRelation(cyorbe::CommandSortKey{}, prefab, cyorbe::kRelationChildOf, child);
    commands.playback(world);
    CHECK(!world.parentOf(prefab).isValid());
    const auto instance = world.isAlive(prefab) && !world.parentOf(prefab).isValid() ? world.instantiatePrefab(prefab)
                                                                                    : cyorbe::EntityId::null();
    CHECK(world.childrenOf(instance).size() == 1u);
}

struct Padded {
    uint8_t a;
    uint32_t b; // three bytes of padding before it
    double c;
    uint16_t d; // six after it
};

// B14: the bytes between the fields are no part of the state.
void testStateHashIgnoresPadding() {
    const auto hashOf = [](int filler, double c) {
        cyorbe::World world;
        world.registerComponent<Padded>();
        const auto e = world.createEntity();
        alignas(Padded) unsigned char bytes[sizeof(Padded)];
        std::memset(bytes, filler, sizeof bytes);
        auto* value = reinterpret_cast<Padded*>(bytes);
        value->a = 1u;
        value->b = 2u;
        value->c = c;
        value->d = 4u;
        world.addRaw(e, cyorbe::componentIdOf<Padded>(), bytes);
        return world.stateHash64();
    };
    CHECK(hashOf(0x00, 3.0) == hashOf(0xFF, 3.0));
    CHECK(hashOf(0x00, 3.0) != hashOf(0x00, 3.5));
}

// B14: a type that is not trivially copyable is in the hash when its traits say how.
void testStateHashOfTheTraits() {
    const auto hashOf = [](const char* source, int cachedLine) {
        cyorbe::World world;
        world.add<Script>(world.createEntity(), Script{source, cachedLine});
        return world.stateHash64();
    };
    CHECK(hashOf("a", 1) != hashOf("b", 1));
    CHECK(hashOf("a", 1) == hashOf("a", 2));
}

// The time the threads of this process have spent running, in milliseconds.
double processorMs() {
#if defined(_WIN32)
    FILETIME created{}, exited{}, kernel{}, user{};
    GetProcessTimes(GetCurrentProcess(), &created, &exited, &kernel, &user);
    const auto ticks = [](const FILETIME& t) { return (uint64_t{t.dwHighDateTime} << 32u) | t.dwLowDateTime; };
    return static_cast<double>(ticks(kernel) + ticks(user)) / 10000.0;
#else
    return 1000.0 * static_cast<double>(std::clock()) / CLOCKS_PER_SEC;
#endif
}

// O1: with fewer tasks than threads, the others (and the caller) sleep.
void testIdleWorkersSleep() {
    cyorbe::WorkStealingJobSystem jobs(8u);
    const auto sleep = [](uint32_t) { std::this_thread::sleep_for(std::chrono::milliseconds(300)); };
    const std::vector<std::function<void(uint32_t)>> tasks{sleep, sleep};
    const double before = processorMs();
    jobs.executeBatch(tasks);
    const double spent = processorMs() - before;
    std::printf("(%.0f ms of processor) ", spent);
    CHECK(spent < 100.0); // it was the time of five threads or so
}

// O1: nobody sleeps through a task or the end of a batch: small ones, one after the other, and batches
// started from the tasks of others.
void testBatchesAlwaysEnd() {
    cyorbe::WorkStealingJobSystem jobs(4u);
    std::atomic<uint32_t> done{0u};
    for (uint32_t round = 0u; round < 3000u; ++round) {
        jobs.parallelFor(1u + round % 7u, 1u, [&](uint32_t begin, uint32_t end, uint32_t) {
            if (round % 5u == 0u) {
                jobs.parallelFor(3u, 1u, [&](uint32_t b, uint32_t e, uint32_t) { done += e - b; });
            }
            if (round % 500u == 0u) {
                std::this_thread::sleep_for(std::chrono::milliseconds(1)); // long enough for the others to sleep
            }
            done += end - begin;
        });
    }
    uint32_t expected = 0u;
    for (uint32_t round = 0u; round < 3000u; ++round) {
        expected += (1u + round % 7u) * (round % 5u == 0u ? 4u : 1u);
    }
    CHECK(done.load() == expected);
}

// A1: the content of a world is set aside and put back as it was.
void testContentIsSetAside() {
    cyorbe::World world;
    int added = 0;
    world.onAdd<Bar>([&](cyorbe::World&, cyorbe::EntityId, Bar&) { ++added; });
    const auto gone = world.createEntity();
    const auto prefab = world.createPrefab();
    world.add<Bar>(prefab, 1);
    world.add<Name>(prefab, Name{longText(1)});
    const auto instance = world.instantiatePrefab(prefab);
    world.set<Bar>(instance, Bar{5});
    const auto parent = world.createEntity();
    cyorbe::LocalTransform local{};
    local.translation.x = 2.0;
    world.add<cyorbe::LocalTransform>(parent, local);
    world.add<cyorbe::LocalTransform>(instance, local);
    world.add<cyorbe::WorldTransform>(instance);
    world.addRelation<cyorbe::ChildOf>(instance, parent);
    world.destroyEntity(gone);
    world.setCurrentTick(42u);
    world.propagateTransforms();
    const uint64_t hash = world.stateHash64();
    const uint64_t contentId = world.contentId();
    const int addedBefore = added;

    {
        cyorbe::World::Content aside = world.takeContent();
        CHECK(world.entityCount() == 0u && world.currentTick() == 1u && world.contentId() != contentId);
        CHECK(world.stateHash64() == cyorbe::World{}.stateHash64());
        const auto e = world.createEntity();
        world.add<Name>(e, Name{longText(2)});
        world.add<Bar>(e, 9); // its observer is aside
        CHECK(added == addedBefore && world.query<cyorbe::Read<Bar>>().count() == 1u);
        const auto handle = world.onAdd<Bar>([](cyorbe::World&, cyorbe::EntityId, Bar&) {});
        world.putContent(std::move(aside));
        const auto later = world.onAdd<Bar>([](cyorbe::World&, cyorbe::EntityId, Bar&) {});
        CHECK(later != handle && !world.removeObserver(handle) && world.removeObserver(later));
    }
    CHECK(world.stateHash64() == hash && world.contentId() == contentId && world.currentTick() == 42u);
    CHECK(world.isAlive(prefab) && world.isAlive(instance) && !world.isAlive(gone));
    CHECK(world.get<Name>(instance)->text == longText(1));
    CHECK(world.query<cyorbe::Read<Bar>>().count() == 2u);
    CHECK(world.prefabs().isOverridden(instance, cyorbe::componentIdOf<Bar>()));
    world.add<cyorbe::WorldTransform>(parent);
    world.propagateTransforms();
    CHECK(world.get<cyorbe::WorldTransform>(instance)->translation.x == 4.0);
    world.add<Bar>(world.createEntity(), 1);
    CHECK(added == addedBefore + 1);

    // Never put back: destroyed with what it holds, without a word to the observers.
    world.onRemove<Name>([](cyorbe::World&, cyorbe::EntityId, const Name&) { CHECK(false); });
    (void)world.takeContent();
    CHECK(world.entityCount() == 0u);
}

// A1: a component type is forgotten, and its name can be another type's: a module compiled again.
void testTypeIsForgotten() {
    cyorbe::World world;
    const cyorbe::ComponentId id = cyorbe::componentIdOf<Data>();
    CHECK(!world.unregisterComponent(id)); // never registered
    const auto e = world.createEntity();
    world.add<Data>(e, 1.0f);
    world.add<Data>(cyorbe::EntityId{}, 1.0f); // the slot for entities that are not alive has a value
    CHECK(!world.unregisterComponent(id));     // in use
    world.clear();
    CHECK(world.unregisterComponent(id));
    CHECK(world.registry().find(id) == nullptr && world.registry().findByName(cyorbe::componentNameOf<Data>()) == nullptr);
    const auto f = world.createEntity();
    addOtherData(world, f); // the type of that name in the other file: 64 bytes instead of 4
    CHECK(seesOtherData(world, f) && !world.has<Data>(f));
}

// A1: a system is taken out; the ids and the order of the others do not change.
void testSystemIsRemoved() {
    cyorbe::World world;
    cyorbe::Scheduler scheduler;
    cyorbe::InlineJobSystem jobs;
    std::string ran;
    const auto captured = std::make_shared<int>(0);
    const auto add = [&](char name) {
        return scheduler.addSystem(std::string(1, name)).exclusive().run([&ran, name, captured](cyorbe::SystemContext&) {
            ran += name;
        });
    };
    const uint32_t a = add('a'), b = add('b'), c = add('c');
    scheduler.run(world, jobs);
    CHECK(ran == "abc" && captured.use_count() == 4);
    CHECK(scheduler.removeSystem(b));
    CHECK(captured.use_count() == 3); // what the callback held goes with it
    CHECK(!scheduler.removeSystem(b) && !scheduler.removeSystem(99u));
    CHECK(scheduler.activeSystemCount() == 2u && scheduler.systemCount() == 3u);
    ran.clear();
    scheduler.run(world, jobs);
    CHECK(ran == "ac");
    const uint32_t d = add('d');
    CHECK(a == 0u && c == 2u && d == 3u);
    ran.clear();
    scheduler.run(world, jobs);
    CHECK(ran == "acd");
    scheduler.clear();
    CHECK(scheduler.activeSystemCount() == 0u && captured.use_count() == 1);
}

// B17: the size of the stack does not limit how deep a hierarchy is.
constexpr uint32_t kDeep = 50'000u;

std::vector<cyorbe::EntityId> makeChain(cyorbe::World& world, bool prefabs) {
    std::vector<cyorbe::EntityId> chain;
    chain.reserve(kDeep);
    for (uint32_t i = 0u; i < kDeep; ++i) {
        chain.push_back(prefabs ? world.createPrefab() : world.createEntity());
        if (i > 0u) {
            world.addRelation<cyorbe::ChildOf>(chain[i], chain[i - 1u]);
        }
    }
    return chain;
}

void testDeepHierarchyIsDestroyed() {
    cyorbe::World world;
    const auto chain = makeChain(world, false);
    world.add<Bar>(chain.back(), 1);
    int bars = 0;
    world.onRemove<Bar>([&](cyorbe::World& w, cyorbe::EntityId, const Bar&) {
        ++bars;
        CHECK(w.isAlive(chain.front()));
    });
    CHECK(world.destroyEntity(chain.front()));
    CHECK(world.entityCount() == 0u && bars == 1);
}

void testDeepHierarchyIsMeasured() {
    cyorbe::World world;
    auto chain = makeChain(world, false);
    // The deepest first in the order of the slots: the whole chain is walked up at once.
    cyorbe::World reversed;
    std::vector<cyorbe::EntityId> up;
    for (uint32_t i = 0u; i < kDeep; ++i) {
        up.push_back(reversed.createEntity());
        reversed.add<cyorbe::LocalTransform>(up.back());
    }
    for (uint32_t i = kDeep - 1u; i > 0u; --i) {
        reversed.addRelation<cyorbe::ChildOf>(up[i - 1u], up[i]); // up[i] is the root so far, and has no parent
    }
    for (cyorbe::World* w : {&world, &reversed}) {
        w->propagateTransforms();
    }
    CHECK(world.hierarchy().depthOf(chain.back()) == kDeep - 1u && world.hierarchy().depthOf(chain.front()) == 0u);
    CHECK(reversed.hierarchy().depthOf(up.front()) == kDeep - 1u && reversed.hierarchy().depthOf(up.back()) == 0u);
}

void testDeepPrefabIsInstantiated() {
    cyorbe::World world;
    const auto chain = makeChain(world, true);
    world.add<Bar>(chain.back(), 5);
    const auto instance = world.instantiatePrefab(chain.front());
    CHECK(world.entityCount() == 2u * kDeep);
    auto e = instance;
    uint32_t depth = 1u;
    while (!world.childrenOf(e).empty()) {
        e = world.childrenOf(e).front();
        ++depth;
    }
    CHECK(depth == kDeep && world.prefabOf(e) == chain.back() && world.get<Bar>(e) != nullptr);
}

// B17: the order did not change: the children first, in their order, then the parent; and the
// instances of a prefab tree are created from the top, each before its children.
void testHierarchyOrder() {
    cyorbe::World world;
    std::vector<cyorbe::EntityId> e;
    for (int i = 0; i < 7; ++i) {
        e.push_back(world.createPrefab());
        world.add<Bar>(e.back(), i);
    }
    // 0 (1 (3 4) 2 (5 6))
    for (int i = 1; i < 7; ++i) {
        world.addRelation<cyorbe::ChildOf>(e[static_cast<size_t>(i)], e[static_cast<size_t>((i - 1) / 2)]);
    }
    std::string created, destroyed;
    world.onAdd<Bar>([&](cyorbe::World& w, cyorbe::EntityId entity, const Bar&) {
        created += std::to_string(w.get<Bar>(entity)->value);
    });
    world.onRemove<Bar>([&](cyorbe::World&, cyorbe::EntityId, const Bar& bar) { destroyed += std::to_string(bar.value); });
    const auto instance = world.instantiatePrefab(e[0]);
    CHECK(created == "0134256");
    std::string children;
    for (const auto child : world.childrenOf(instance)) {
        children += std::to_string(world.get<Bar>(child)->value);
    }
    CHECK(children == "12");
    CHECK(world.destroyEntity(instance));
    CHECK(destroyed == "3415620");
}

// B10: two types under one name in one world stop the program with a message. Run one by one
// (--expect-panic), each ends in the handler.
void panicOnAdd() {
    cyorbe::World world;
    std::vector<cyorbe::EntityId> e;
    for (int i = 0; i < 3; ++i) {
        e.push_back(world.createEntity());
        world.add<Data>(e.back(), static_cast<float>(i));
    }
    addOtherData(world, e[0]);
}
void panicOnSameSize() {
    cyorbe::World world;
    const auto e = world.createEntity();
    world.add<Twin>(e);
    addOtherTwin(world, e);
}
void panicOnCommand() {
    cyorbe::World world;
    cyorbe::CommandBufferSet commands(1u);
    const auto e = world.createEntity();
    commands.forWorker(0u).addComponent<Data>(cyorbe::CommandSortKey{}, e, 1.0f);
    recordOtherData(commands.forWorker(0u), e);
    commands.playback(world);
}

struct TestCase {
    const char* name;
    void (*run)();
};

constexpr TestCase kCases[] = {
    {"B1-add", testAddReadsItsArgumentsBeforeMovingTheEntity},
    {"B1-addRaw", testAddRawReadsItsValueBeforeMovingTheEntity},
    {"B2-add", testAddReturnsTheLiveComponentAfterCallbacks},
    {"B2-removed", testCallbacksThatRemoveWhatWasAdded},
    {"B2-deferred", testDeferredAndRemoveCallbacksFollowTheComponent},
    {"B7-flush", testDeferredEventsEndWithTheirContent},
    {"B3-reactive", testReactiveSystemSeesEveryChangeOnce},
    {"B3-replaced", testReactiveSystemSeesAReplacedContent},
    {"B9-copies", testComponentsThatCannotBeCopied},
    {"B9-commands", testCommandsMoveTheirValue},
    {"B10-names", testTypesOfTheSameNameAreNotMixed},
    {"B11-name", testATypeHasOneName},
    {"B12-lost", testDestroyedEntityLosesAComponentOnTheWay},
    {"B12-destroy", testDestroyFromOnRemove},
    {"B12-remove", testRemoveFromOnRemove},
    {"B12-relation", testRelationToAnEntityBeingDestroyed},
    {"B13-cycle", testParentCyclesAreRefused},
    {"B14-padding", testStateHashIgnoresPadding},
    {"B14-traits", testStateHashOfTheTraits},
    {"O1-idle", testIdleWorkersSleep},
    {"O1-batches", testBatchesAlwaysEnd},
    {"A1-content", testContentIsSetAside},
    {"A1-type", testTypeIsForgotten},
    {"A1-system", testSystemIsRemoved},
    {"B17-destroy", testDeepHierarchyIsDestroyed},
    {"B17-depth", testDeepHierarchyIsMeasured},
    {"B17-prefab", testDeepPrefabIsInstantiated},
    {"B17-order", testHierarchyOrder},
};

constexpr TestCase kPanics[] = {
    {"B10-add", panicOnAdd},
    {"B10-same-size", panicOnSameSize},
    {"B10-command", panicOnCommand},
};

} // namespace

int main(int argc, char** argv) {
    if (argc == 4 && std::string_view(argv[1]) == "--expect-panic") {
        for (const TestCase& test : kPanics) {
            if (std::string_view(argv[2]) == test.name) {
                return cyorbe_test::expectPanic(test.run, argv[3]);
            }
        }
        return EXIT_FAILURE;
    }
    for (const TestCase& test : kCases) {
        bool selected = argc < 2;
        for (int i = 1; i < argc; ++i) {
            selected = selected || std::string_view(argv[i]) == test.name;
        }
        if (!selected) {
            continue;
        }
        const int before = gFailures;
        std::printf("  %-28s", test.name);
        std::fflush(stdout); // a case that crashes is named
        test.run();
        std::printf("%s\n", gFailures == before ? "ok" : "FAILED");
        std::fflush(stdout);
    }
    if (gFailures != 0) {
        std::fprintf(stderr, "CyOrbe.WorldSafetyRegression FAILED with %d error(s).\n", gFailures);
        return EXIT_FAILURE;
    }
    std::printf("CyOrbe.WorldSafetyRegression PASSED.\n");
    return EXIT_SUCCESS;
}
