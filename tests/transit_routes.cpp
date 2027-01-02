#include "traffic.hpp"
#include "city_layout.hpp"
#include <cmath>
#include <iostream>
#include <stdexcept>

int main() try {
    using namespace relay;
    static_assert(AmbientTraffic::governedSpeed(13.f,0.f)==13.f);
    static_assert(AmbientTraffic::governedSpeed(22.f,17.f)==17.f);
    static_assert(AmbientTraffic::governedSpeed(0.f,17.f)==0.f);
    AmbientTraffic::prepareNetwork();
    // Both traffic and guided driving must use the centre of each
    // unmarked half of the carriageway, even where local roads widen.
    bool checkedClover=false;
    for (const auto& road:cityLayout().streets()) {
        if (road.travelDirection()) {
            if (road.laneCenter(road.travelDirection()>0,0)!=0.f)
                throw std::runtime_error("One-way traffic shifted away from the lane axis");
            continue;
        }
        if (road.kind!=StreetKind::Local) continue;
        const float halfLane=road.halfWidth*.5f;
        if (std::abs(road.laneCenter(true,0)-halfLane)>.001f ||
            std::abs(road.laneCenter(false,0)+halfLane)>.001f)
            throw std::runtime_error("Local traffic is not midway between the divider and the curb");
        if (road.name=="Clover Close" && std::abs(road.halfWidth-5.5f)<.01f)
            checkedClover=true;
    }
    if (!checkedClover) throw std::runtime_error("Missing Clover Close two-way test section");
    unsigned failures=0;
    for (unsigned i=0;i<carModelCount;++i) {
        const auto model=CarClass(i);
        const auto routes=AmbientTraffic::publicTransportRoutes(model);
        if (!publicTransport(model)) {
            if (npcGlb(model) && vehicleEntry(model).wheelbase>=3.6f && !AmbientTraffic::freightClass(model))
                throw std::runtime_error("Long wheelbase NPC routed onto unrestricted turns");
            if (routes) throw std::runtime_error("Non-transit model assigned to scheduled service");
            continue;
        }
        if (playableCar(model) || !installedTraffic(model))
            throw std::runtime_error("Incorrect public transport catalog membership");
        const auto& spec=carSpec(model);
        std::cout<<spec.name<<" ("<<spec.length<<" x "<<spec.width<<" x "<<spec.height
                 <<" m)  "<<routes<<" compatible loops\n";
        if (!routes) ++failures;
    }
    for (auto model:AmbientTraffic::parkingModels())
        if (publicTransport(model) || AmbientTraffic::freightClass(model))
            throw std::runtime_error("Bus or truck assigned to ambient parking");
    for (const auto player:playableCars) {
        const auto visitors=AmbientTraffic::visitingModels(player);
        if (visitors!=AmbientTraffic::visitingModels(player))
            throw std::runtime_error("Nondeterministic visitors");
        for (auto visitor:visitors)
            if (!playableCar(visitor) || publicTransport(visitor))
                throw std::runtime_error("Invalid visiting model");
    }
    for (unsigned seed=0;seed<8192;++seed)
        if (publicTransport(AmbientTraffic::modelFor(seed)) ||
            publicTransport(AmbientTraffic::modelAt(seed,{},true)))
            throw std::runtime_error("Bus assigned to ordinary traffic");
    return failures?1:0;
} catch (const std::exception& error) {
    std::cerr<<error.what()<<'\n';
    return 1;
}
