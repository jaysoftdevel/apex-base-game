#pragma once

#include "track.hpp"

#include <array>
#include <cstddef>
#include <string_view>

namespace relay::hud_detail {
struct MapDistrict { std::string_view name; V3 position; };

inline constexpr std::array mapDistricts{
    MapDistrict{"WESTBANK",{-1280.f,0.f,132.f}},MapDistrict{"EXCHANGE",{-775.f,0.f,180.f}},
    MapDistrict{"NORTH QUARTER",{-530.f,0.f,1080.f}},MapDistrict{"CIVIC CENTER",{219.f,0.f,468.f}},
    MapDistrict{"EASTBANK",{900.f,0.f,102.f}},MapDistrict{"ORCHARDS",{455.f,0.f,-1392.f}},
    MapDistrict{"EAST FIELDS",{1126.f,0.f,547.f}},MapDistrict{"HIGHRIDGE",{-200.f,0.f,2495.f}},
    MapDistrict{"GLASSHOUSE",{2595.f,0.f,480.f}},MapDistrict{"GRANARY",{225.f,0.f,-3350.f}},
    MapDistrict{"BEACON RIDGE",{-2920.f,0.f,470.f}}
};

class MinimapDistrict {
public:
    void reset() { current_=mapDistricts.size(); }

    std::string_view update(V3 position) {
        const auto distanceSquared=[&](std::size_t index) {
            const auto delta=position-mapDistricts[index].position;
            return delta.x*delta.x+delta.z*delta.z;
        };
        std::size_t nearest=0;
        float distance=distanceSquared(nearest);
        for (std::size_t index=1;index<mapDistricts.size();++index) {
            const float candidate=distanceSquared(index);
            if (candidate<distance) {
                nearest=index;
                distance=candidate;
            }
        }
        if (current_==mapDistricts.size()) current_=nearest;
        if (nearest!=current_) {
            // Hold the name until the car is 18 m across the nearest district boundary.
            const float spacing=rf::flatDistance(mapDistricts[current_].position,mapDistricts[nearest].position);
            if (distanceSquared(current_)-distance>=2.f*spacing*18.f) current_=nearest;
        }
        return mapDistricts[current_].name;
    }

private:
    std::size_t current_=mapDistricts.size();
};
}
