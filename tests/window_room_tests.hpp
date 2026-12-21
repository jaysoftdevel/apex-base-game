#pragma once

#include "scenery/windows.hpp"

#include <array>
#include <cstdint>
#include <stdexcept>

namespace relay::test {

inline void windowRooms() {
    using namespace scenery;
    static_assert(roomStyleCount==36u);
    std::array<bool,Count> darkSlots{};
    for (unsigned i=0;i<roomStyleCount;++i) {
        const auto lit=roomBackdrop(i),dark=darkRoomFinish(lit);
        if (roomStyleIndex(lit)!=i || roomFamily(lit)!=roomBackdrop(i%roomFamilyCount) ||
            !windowLightFinish(lit,false) || windowLightFinish(dark,true) || darkSlots.at(dark))
            throw std::runtime_error("Room finish mapping changed a family, reused a dark slot or lost night lighting");
        darkSlots[dark]=true;
    }

    std::uint64_t on=0,off=0;
    for (const auto kind:{BuildingKind::House,BuildingKind::Rowhouse,BuildingKind::Apartments,
            BuildingKind::Shop,BuildingKind::Workshop,BuildingKind::Office,BuildingKind::Tower}) {
        for (unsigned seed=0;seed<2048u;++seed) {
            const auto finish=windowStyle(kind,seed);
            if (!litRoomFinish(finish) || finish!=windowStyle(kind,seed))
                throw std::runtime_error("Room assignment must be deterministic and valid at every view distance");
            const auto family=roomFamily(finish);
            const bool office=kind==BuildingKind::Office || kind==BuildingKind::Tower;
            if ((family==ServerRoom && !office) || (office && family==LaundryRoom))
                throw std::runtime_error("An interior was selected for an unsuitable building use");
            (windowOccupied(kind,seed)?on:off)|=std::uint64_t{1}<<roomStyleIndex(finish);
        }
    }
    const auto all=(std::uint64_t{1}<<roomStyleCount)-1u;
    if (on!=all || off!=all)
        throw std::runtime_error("Every interior must be reachable in both occupied and empty windows");
}

} // namespace relay::test
