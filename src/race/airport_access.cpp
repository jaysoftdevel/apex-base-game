#include "race.hpp"

#include "world_art.hpp"

namespace relay {

void Race::addAirportGates(const WorldArt& city) {
    if (!city.airportBoom.value) return;
    const auto barriers=airport::entryBarriers();
    for (unsigned index=0;index<barriers.size();++index) {
        auto& gate=airportGates_[index];
        if (gate.body.value!=jsd::Body{}.value) continue;
        const auto& arm=barriers[index];
        gate.body=world_.box({.position=arm.center(0.f),.halfExtent=airport::boomHalfExtent(arm),
            .rotation=arm.rotation(0.f),.friction=.44f,.restitution=.02f,.motion=jsd::MotionType::Kinematic});
    }
}

float Race::airportGateLift(unsigned index,float alpha) const {
    const auto& gate=airportGates_[index];
    return rf::mix(gate.previousLift,gate.lift,rf::clamp(alpha));
}

void Race::updateAirportGates(float dt) {
    if (airportGates_.front().body.value==jsd::Body{}.value) return;
    const auto barriers=airport::entryBarriers();
    const auto& player=racers.front().vehicle;
    constexpr float activeRange=460.f;
    if (rf::flatDistance(player.state.position,barriers.front().hinge)>activeRange &&
        std::ranges::all_of(airportGates_,[](const auto& gate) { return gate.lift==0.f && gate.hold==0.f; }))
        return;
    for (unsigned index=0;index<barriers.size();++index) {
        const auto& arm=barriers[index];
        auto& gate=airportGates_[index];
        const auto approaching=[&](const Vehicle& vehicle) {
            return arm.requestsAccess(vehicle.state.position,
                std::abs(vehicle.longitudinalSpeed()),gate.lift);
        };
        const bool open=approaching(player) || std::ranges::any_of(traffic_.cars(),[&](const TrafficCar& car) {
            return approaching(car.vehicle);
        });
        gate.hold=open?1.7f:std::max(0.f,gate.hold-dt);
        gate.previousLift=gate.lift;
        const float target=gate.hold>0.f?1.f:0.f;
        const float next=std::clamp(gate.lift+(target>gate.lift?1.35f:-.73f)*dt,0.f,1.f);
        if (gate.lift==target) continue;
        gate.lift=next;
        world_.moveKinematic(gate.body,arm.center(next),arm.rotation(next),dt,{.block=false});
    }
}

} // namespace relay
