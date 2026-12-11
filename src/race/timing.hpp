#pragma once

#include "race.hpp"

namespace relay::race_detail {

// Index the timing marks by total course distance so consecutive laps never alias.
inline constexpr float timingSpacing=5.f;
inline constexpr float missedPassage=-1.f;

} // namespace relay::race_detail
