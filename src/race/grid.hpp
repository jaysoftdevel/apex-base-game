#pragma once

#include "race.hpp"

namespace relay::race_detail {

struct GridEntry {
    CarClass model;
    Tune tune;
};

std::array<GridEntry,fieldSize> classGrid(Venue,CarClass,const Tune&);

} // namespace relay::race_detail
