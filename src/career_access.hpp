#pragma once

#include "career.hpp"
#include "career_workshops.hpp"
#include "navigation.hpp"

namespace relay {

inline const GarageSite* waypointWorkshop(const Waypoint& waypoint) {
    if (!waypoint.garage || (waypoint.facility!=Facility::Tuning && waypoint.facility!=Facility::BodyWorks)) return nullptr;
    for (const auto& site:cityLayout().garages())
        if (site.kind==*waypoint.facility && site.label()==waypoint.name) return &site;
    return nullptr;
}

inline bool waypointUnlocked(const Waypoint& waypoint,unsigned carClass,unsigned driverLevel) {
    if (waypoint.event) return raceUnlocked(*waypoint.event,carClass,driverLevel);
    const auto* site=waypointWorkshop(waypoint);
    return !site || workshopAccess(site,true).permits(driverLevel);
}

} // namespace relay
