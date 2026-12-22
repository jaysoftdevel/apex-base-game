#include "race.hpp"

#include "world_art.hpp"

#include <algorithm>

namespace relay {

airport::AirTrafficFrame Race::airTraffic() const {
    const bool runwayClosed=!openWorld_ && airportRace(track.venue());
    auto traffic=airport::airTraffic(runwayClosed?0.0:airTrafficClock(),airportSeed_);
    if (runwayClosed) {
        auto active=std::span(traffic.aircraft).first(traffic.count);
        const auto parked=std::ranges::remove_if(active,[](const auto& aircraft) {
            return aircraft.phase!=airport::FlightPhase::Docked;
        });
        traffic.count=unsigned(parked.begin()-active.begin());
        traffic.jetways.fill(0.f);
        for (const auto& aircraft:traffic.planes()) traffic.jetways[aircraft.stand]=1.f;
    }
    for (auto& flight:std::span(traffic.aircraft).first(traffic.count)) {
        flight.position=airport::toWorld(flight.position);
        flight.heading=airport::worldDirection(flight.heading);
    }
    return traffic;
}

std::span<const airport::Barrier> Race::accessBarriers() {
    static const auto arms=[] {
        std::array<airport::Barrier,airport::entryBarrierCount+northstar::entryArms.size()> all{};
        const auto terminal=airport::entryBarriers();
        const auto next=std::copy(terminal.begin(),terminal.end(),all.begin());
        std::copy(northstar::entryArms.begin(),northstar::entryArms.end(),next);
        return all;
    }();
    return arms;
}

void Race::addAccessGates(const WorldArt& city) {
    if (!city.airportBoom.value) return;
    const auto barriers=accessBarriers();
    for (unsigned index=0;index<barriers.size();++index) {
        auto& gate=accessGates_[index];
        if (gate.body.value!=jsd::Body{}.value) continue;
        const auto& arm=barriers[index];
        gate.body=world_.box({.position=arm.center(0.f),.halfExtent=airport::boomHalfExtent(arm),
            .rotation=arm.rotation(0.f),.friction=.44f,.restitution=.02f,.motion=jsd::MotionType::Kinematic});
        // Only the airport has a retracting vehicle stop below its boom.
        if (index>=airport::entryBarrierCount) continue;
        gate.blocker=world_.box({.position=arm.center(0.f)-V3{0.f,.44f,0.f},
            .halfExtent={.24f,.61f,arm.length*.5f+.18f},.rotation=arm.rotation(0.f),
            .friction=.65f,.restitution=.03f,.dynamic=false});
    }
}

float Race::gateLift(unsigned index,float alpha) const {
    const auto& gate=accessGates_[index];
    return rf::mix(gate.previousLift,gate.lift,rf::clamp(alpha));
}

void Race::updateAccessGates(float dt) {
    if (accessGates_.front().body.value==jsd::Body{}.value) return;
    const auto barriers=accessBarriers();
    const auto& player=racers.front().vehicle;
    constexpr float activeRange=490.f;
    for (unsigned index=0;index<barriers.size();++index) {
        const auto& arm=barriers[index];
        auto& gate=accessGates_[index];
        if (gate.lift==0.f && gate.hold==0.f && rf::flatDistance(player.state.position,arm.hinge)>activeRange) {
            gate.previousLift=0.f;
            continue;
        }
        const bool circuit=index>=airport::entryBarrierCount;
        const auto request=[&](const Vehicle& v) {
            return circuit?northstar::gateSensor(arm,v.state.position,v.state.velocity):
                arm.requestsAccess(v.state.position,std::abs(v.longitudinalSpeed()),gate.lift);
        };
        const bool open=request(player) || std::ranges::any_of(traffic_.cars(),[&](const TrafficCar& car) {
            return (circuit || car.airportDelivery) && request(car.vehicle);
        });
        gate.hold=open?1.7f:std::max(0.f,gate.hold-dt);
        gate.previousLift=gate.lift;
        const float target=gate.hold>0.f?1.f:0.f;
        const float next=std::clamp(gate.lift+(target>gate.lift?1.35f:-.73f)*dt,0.f,1.f);
        if (gate.lift==target) continue;
        gate.lift=next;
        world_.moveKinematic(gate.body,arm.center(next),arm.rotation(next),dt,{.block=false});
        if (circuit) continue;
        const bool passage=gate.passageOpen?next>.62f:next>.81f;
        if (passage!=gate.passageOpen) {
            gate.passageOpen=passage;
            world_.teleport(gate.blocker,arm.center(0.f)-V3{0.f,passage?4.0f:.44f,0.f},arm.rotation(0.f));
        }
    }
}

} // namespace relay
