#include "parked_traffic.hpp"
#include "race.hpp"
#include "traffic.hpp"
#include "city/stadium.hpp"
#include "world_art.hpp"

#include <algorithm>
#include <cmath>
#include <map>

namespace relay {

namespace {

unsigned hash(unsigned seed) {
    seed=(seed^(seed>>16u))*0x7feb352du;
    seed=(seed^(seed>>15u))*0x846ca68bu;
    return seed^(seed>>16u);
}

Quat parkingRotation(V3 forward) {
    const float yaw=.5f*std::atan2(forward.x,forward.z);
    const float pitch=-.5f*std::asin(std::clamp(forward.y,-1.f,1.f));
    const float y=std::sin(yaw),x=std::sin(pitch),cy=std::cos(yaw),cx=std::cos(pitch);
    return {cy*x,y*cx,-y*x,cy*cx};
}

} // namespace

Mat4 ParkedCar::pose() const {
    const auto& spec=carSpec(model);
    const auto offset=rf::transformVector(rf::compose({},rotation),{0.f,spec.ride,spec.massCenter()});
    return rf::compose(ground+offset,rotation);
}

ParkedTraffic populateParking(std::span<const ParkingBay> bays,jsd::PhysicsWorld& world) {
    ParkedTraffic result;
    constexpr std::array colors{Color{.134f,.189f,.239f,1.f},Color{.593f,.573f,.523f,1.f},
        Color{.168f,.196f,.173f,1.f},Color{.487f,.083f,.074f,1.f},Color{.230f,.264f,.291f,1.f},
        Color{.044f,.058f,.067f,1.f},Color{.678f,.681f,.644f,1.f},Color{.083f,.188f,.295f,1.f}};
    std::map<std::pair<int,int>,std::vector<jsd::StaticBox>> tiles;
    const auto models=AmbientTraffic::parkingModels();
    if (models.empty()) return result;
    for (const auto& bay:bays) {
        if (!airport::vehicleAccess(bay.position,false)) continue;
        const unsigned roll=hash(bay.seed^0xf679a54du);
        // The stadium has thousands of spaces on exposed terraces. Keep
        // their local draw density comparable to a city block, not a garage.
        const bool arena=!bay.sheltered && stadium::reserved(bay.position);
        const unsigned occupancy=arena?5u:airport::contains(bay.position)?(bay.sheltered?20u:28u):
            (bay.sheltered?56u:48u);
        if (roll%100u>=occupancy) continue;
        const auto first=hash(roll)%models.size();
        auto model=models[first];
        const auto fits=[&](CarClass candidate) {
            const auto& car=carSpec(candidate);
            return car.length+.34f<=bay.length && car.width+.13f<=bay.width;
        };
        // A long pickup in the random draw must never reach into the aisle.
        // Retry with a fitting road car only in the new stadium lots.
        if (arena) for (std::size_t i=1;i<models.size() && !fits(model);++i)
            model=models[(first+i)%models.size()];
        if (!fits(model)) continue;
        const auto& spec=carSpec(model);

        const auto rotation=parkingRotation(bay.forward);
        auto& car=result.cars.emplace_back(ParkedCar{model,colors[(roll>>12u)%colors.size()],bay.position,rotation,bay.sheltered});
        const auto bodyCenter=rf::transformPoint(car.pose(),{0.f,spec.height*.51f-spec.ride,-spec.massCenter()});
        const auto cell=[](float value) { return int(std::floor(value/64.f)); };
        auto& tile=tiles[{cell(bay.position.x),cell(bay.position.z)}];
        tile.push_back({bodyCenter,{spec.width*.48f,spec.height*.44f,spec.length*.494f},rotation});
    }
    for (const auto& tile:tiles) world.staticBoxes(tile.second,.69f,.08f);
    result.visibility.build(unsigned(result.cars.size()),[&](unsigned index) {
        const auto& car=result.cars[index];
        const auto& spec=carSpec(car.model);
        return rf::VisibilityBounds{car.ground+V3{0.f,spec.height*.50f,0.f},
            {spec.length*.52f,spec.height*.67f,spec.length*.52f}};
    });
    return result;
}

void Race::addCityScenery(const WorldArt& city) {
    addObstacles(city.obstacles);
    addPromenade(city.promenade);
    addAccessGates(city);
    parking_=populateParking(city.parkingBays,world_);
}

} // namespace relay
