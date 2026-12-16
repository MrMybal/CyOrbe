// A tag (empty type) has no column: Read<Tag> and Write<Tag> are refused at compilation, With<Tag>
// is how a query filters on it (static_assert in cyorbe/query/Query.h).
//
// Built as it is (CyOrbe.TagColumnAccess), the file filters with With<Tag> and runs: the control.
// Built with CYORBE_EXPECT_TAG_READ or CYORBE_EXPECT_TAG_WRITE (CyOrbe.TagColumnRead/WriteRejected),
// it asks for the tag's column, and the test passes only if the build stops on that static_assert.
// Before, Read<Tag> compiled, found no column and indexed the chunk with UINT32_MAX.
#include "cyorbe/CyOrbe.h"

#include <cstdio>
#include <cstdlib>

namespace {

struct Marker {};

struct Payload {
    int value{0};
};

} // namespace

int main() {
    cyorbe::World world;
    const auto marked = world.createEntity();
    world.add<Payload>(marked, Payload{7});
    world.add<Marker>(marked);
    const auto plain = world.createEntity();
    world.add<Payload>(plain, Payload{3});

    int seen = 0;
    int sum = 0;
#if defined(CYORBE_EXPECT_TAG_READ)
    world.query<cyorbe::Read<Payload>, cyorbe::Read<Marker>>().eachChunk(
        [&](cyorbe::ChunkView& chunk, const Payload*, const Marker*) { seen += static_cast<int>(chunk.count()); });
#elif defined(CYORBE_EXPECT_TAG_WRITE)
    world.query<cyorbe::Read<Payload>, cyorbe::Write<Marker>>().eachChunk(
        [&](cyorbe::ChunkView& chunk, const Payload*, Marker*) { seen += static_cast<int>(chunk.count()); });
#else
    world.query<cyorbe::Read<Payload>, cyorbe::With<Marker>>().eachChunk(
        [&](cyorbe::ChunkView& chunk, const Payload* payload) {
            for (uint32_t row = 0u; row < chunk.count(); ++row) {
                ++seen;
                sum += payload[row].value;
            }
        });
#endif

    if (seen != 1 || sum != 7) {
        std::fprintf(stderr, "CyOrbe.TagColumnAccess FAILED: %d entity(ies), sum %d (expected 1 and 7).\n", seen, sum);
        return EXIT_FAILURE;
    }
    std::printf("CyOrbe.TagColumnAccess PASSED.\n");
    return EXIT_SUCCESS;
}
