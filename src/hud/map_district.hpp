#pragma once

#include "districts.hpp"

namespace relay::hud_detail {

using relay::mapDistricts;
using relay::districtAt;

class MinimapDistrict {
public:
    void reset() { current_=unset; }
    const MapDistrict& current() const { return mapDistricts[current_]; }
    std::string_view update(V3 position) {
        const auto next=districtAt(position);
        // Keep the label steady while changing lanes on a boundary road.
        if (current_==unset || (current_!=next && !nearDistrict(position,current_,18.f)))
            current_=next;
        return current().name;
    }
private:
    static constexpr unsigned unset=unsigned(mapDistricts.size());
    unsigned current_=unset;
};
}
