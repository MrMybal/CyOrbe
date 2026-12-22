// A second file for CyOrbe.WorldSafetyRegression: its anonymous namespace holds types that have the
// same names as those of WorldSafetyRegression.cpp, as two source files of a game may.
#include "cyorbe/CyOrbe.h"

namespace {

struct Data { // Data{float} in the other file
    double values[8]{};
};

struct Twin { // as large as the other one
    const char* text{"text"};
};

} // namespace

void addOtherData(cyorbe::World& world, cyorbe::EntityId entity) { world.add<Data>(entity); }
void addOtherTwin(cyorbe::World& world, cyorbe::EntityId entity) { world.add<Twin>(entity); }
bool seesOtherData(cyorbe::World& world, cyorbe::EntityId entity) {
    return world.has<Data>(entity) || world.get<Data>(entity) != nullptr || world.getMut<Data>(entity) != nullptr ||
           world.query<cyorbe::Read<Data>>().count() != 0u;
}
void recordOtherData(cyorbe::ThreadCommandBuffer& buffer, cyorbe::EntityId entity) {
    buffer.addComponent<Data>(cyorbe::CommandSortKey{1u, 0u, 0u, 0u}, entity);
}
