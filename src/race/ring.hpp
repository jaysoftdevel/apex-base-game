#pragma once

#include "career.hpp"
#include "open_world.hpp"

namespace relay {

// The arch is visible regardless of eligibility. Only accepting the event is gated.
enum class RingAction { Ready, SlowDown, ClassLocked, LevelLocked, BothLocked };
struct RaceRing {
    Venue venue;
    RingAction action;
};

inline std::optional<RaceRing> raceRing(const OpenWorld& world,V3 position,V3 velocity,
                                       unsigned carClass,unsigned driverLevel) {
    const auto venue=world.nearbyEvent(position);
    if (!venue) return std::nullopt;
    const bool level=driverLevel>=raceRequiredLevel(*venue);
    if (!raceAllows(*venue,carClass))
        return RaceRing{*venue,level?RingAction::ClassLocked:RingAction::BothLocked};
    if (!level) return RaceRing{*venue,RingAction::LevelLocked};
    return RaceRing{*venue,rf::flatDistance({},velocity)<=OpenWorld::entrySpeed?
        RingAction::Ready:RingAction::SlowDown};
}

}
