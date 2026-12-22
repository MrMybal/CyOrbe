// CyOrbe.WorldSafetyRegression: ordinary uses of the world that used to lose or mix data without an
// error (audit of 2026-12-22). Each case names the finding it covers.
//   CyOrbeWorldSafetyTests [case...]   runs the named cases only.
#include "cyorbe/CyOrbe.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <string_view>
#include <vector>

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

struct TestCase {
    const char* name;
    void (*run)();
};

constexpr TestCase kCases[] = {
    {"B1-add", testAddReadsItsArgumentsBeforeMovingTheEntity},
    {"B1-addRaw", testAddRawReadsItsValueBeforeMovingTheEntity},
};

} // namespace

int main(int argc, char** argv) {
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
