#pragma once

#include "scene_visibility.hpp"
#include "vehicle.hpp"

#include <span>
#include <vector>

namespace relay {

struct ParkingBay;

struct ParkedCar {
    CarClass model;
    Color paint;
    V3 ground;
    Quat rotation;
    bool sheltered;
    Mat4 pose() const;
};

struct ParkedTraffic {
    std::vector<ParkedCar> cars;
    SceneVisibility visibility;
};

ParkedTraffic populateParking(std::span<const ParkingBay>,jsd::PhysicsWorld&);

} // namespace relay
