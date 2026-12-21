#pragma once

#include "world_art.hpp"
#include "scene/street_lighting.hpp"
#include "scenery/junction_lighting.hpp"
#include <frontier/optics.hpp>

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <string>
#include <vector>

namespace relay::app {

void verifyJunctionFixtures(const CityLayout&,const WorldArt&);

// Full-power, wet-night estimate at the pavement. Ignore occlusion and light
// from traffic, buildings and ordinary street lamps so they cannot mask a gap.
inline unsigned verifyJunctionLighting(const CityLayout& city,const WorldArt& world) {
    std::vector<std::vector<unsigned>> lamps(city.junctions().size());
    for (const auto& fixture:world.intersectionLamps) {
        const auto id=fixture.light;
        const auto entry=std::lower_bound(world.streetLights.begin(),world.streetLights.end(),id);
        if (entry==world.streetLights.end() || *entry!=id || !scenery::junctionLamp(world.lights.at(id)) ||
            !world.lights.at(id).stableDirectLighting)
            throw std::runtime_error("Missing or unstable intersection light");
        if (world.roadsideLightOwners.at(id)!=~0u && city.roadClearance(fixture.foot)<=1.25f)
            throw std::runtime_error("Intersection light pole encroaches on a road");
        lamps.at(fixture.junction).push_back(unsigned(entry-world.streetLights.begin()));
    }

    unsigned checked=0;
    for (unsigned j=0;j<city.junctions().size();++j) {
        const auto& node=city.junctions()[j];
        if (node.streets.size()<3u && node.islandRadius<=0.f) continue;
        const auto check=[&](V3 p,double minimum) {
            p.y=world.pavingGrid.elevation(city,p);
            double lux=0.;
            for (const auto i:lamps[j]) {
                const auto& light=world.lights[world.streetLights[i]];
                const auto delta=p-light.position;
                const float d=rf::length(delta);
                if (d>=light.radius || delta.y>=0.f) continue;
                const float edge=std::cos(light.outerCone);
                const float t=rf::clamp((rf::dot(rf::normalized(light.direction),delta/d)-edge)/
                    (std::cos(light.innerCone)-edge));
                const float fade=1.f-std::pow(d/light.radius,4.f);
                const float scale=scene_detail::streetPoolScale*scene_detail::wetStreetTransmission*
                    world.streetLightOverlapGain.at(i)*t*t*(3.f-2.f*t)*fade*fade;
                lux+=gfx::illuminanceLux(light.intensity*scale,d,-delta.y/d);
            }
            if (!(lux>=minimum))
                throw std::runtime_error("Insufficient street lighting at junction "+std::to_string(j));
        };
        check(node.position,3.);
        for (const auto arm:node.streets) {
            const auto& road=city.streets()[arm];
            const float distance=node.radius+2.f;
            const float station=road.junctions[0]==j?distance:road.length-distance;
            for (bool forward:{false,true}) for (unsigned lane=0;lane<road.lanesPerDirection();++lane) {
                const auto end=road.at(station,road.laneCenter(forward,lane));
                check(end,1.);
                check(rf::mix(node.position,end,.55f),1.);
            }
        }
        for (unsigned k=0;k<16;++k) {
            const float angle=float(k)*rf::pi/8.f;
            check(node.position+V3{std::cos(angle),0,std::sin(angle)}*(node.radius*.93f),1.);
        }
        ++checked;
    }
    return checked;
}

} // namespace relay::app
