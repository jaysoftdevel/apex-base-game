#pragma once

#include "world_map_projection.hpp"
#include <array>
#include <string_view>

namespace relay::hud_detail {
using rf::V3;
struct Cardinal {
    std::string_view label;
    V3 axis;
    V3 rim(V3 right,V3 forward) const {
        return {rf::dot(axis,right),0,-rf::dot(axis,forward)};
    }
};
// Match the full map basis. Only the positions rotate, never the glyphs.
inline constexpr std::array<Cardinal,4> compass{{
    {"N",{0,0,1}},{"E",{-1,0,0}},{"S",{0,0,-1}},{"W",{1,0,0}}
}};
}
