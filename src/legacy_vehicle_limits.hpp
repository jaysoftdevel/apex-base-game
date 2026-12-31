#pragma once

#include "vehicle.hpp"
#include <array>

namespace relay {
// Versioned save files stored model slots and the physics-origin height.
inline constexpr unsigned originalCarCount=7;
inline constexpr unsigned retiredCarCount=24;
inline constexpr std::array<float,23> earlyCheckpointRide{
    0.5530f, 0.6100f, 0.5350f, 0.4090f, 0.6110f, 0.5710f, 0.4930f, 0.5280f, 0.4870f, 0.5710f, 0.5310f, 0.5630f, 0.5420f, 0.5760f, 0.5770f, 0.5260f, 0.5050f, 0.5220f, 0.5450f, 0.5570f, 0.5630f, 0.5390f, 0.5010f
};
inline constexpr std::array<float,retiredCarCount> priorCheckpointRide{
    0.5100f, 0.5720f, 0.5000f, 0.4090f, 0.6110f, 0.5740f, 0.5070f, 0.5270f, 0.5030f, 0.5510f, 0.5510f, 0.5500f, 0.5270f, 0.5450f, 0.5770f, 0.4860f, 0.5190f, 0.4560f, 0.5440f, 0.5340f, 0.5140f, 0.5090f, 0.5010f, 0.5940f
};

// Slot 30 predates the 0.0.26 fleet in slots 31-50. Never reuse these save IDs.
// Keep its serialized limits for migration without making those cars playable.
inline constexpr unsigned conceptFleetFirst=retiredConceptFirst;
struct RetiredVehicle {
    unsigned price;
    float ride, tank, idle, redline;
    int gears;
};
inline constexpr std::array<RetiredVehicle,21> conceptFleet{{
    {468000u,.474f,78.f,900.f,8250.f,7},
    {4800u,0.33900f,36.00000f,770.00000f,6800.00000f,5},
    {6500u,0.36100f,36.00000f,770.00000f,6800.00000f,5},
    {8200u,0.37900f,36.00000f,770.00000f,6800.00000f,5},
    {12400u,0.38200f,43.00000f,794.00000f,6800.00000f,5},
    {15800u,0.39700f,43.00000f,794.00000f,6800.00000f,5},
    {17400u,0.46800f,43.00000f,794.00000f,6800.00000f,5},
    {29900u,0.40500f,50.00000f,818.00000f,7300.00000f,6},
    {31900u,0.50300f,50.00000f,818.00000f,7300.00000f,6},
    {38200u,0.41700f,50.00000f,818.00000f,7300.00000f,6},
    {31800u,0.38900f,50.00000f,818.00000f,7300.00000f,6},
    {51800u,0.42200f,57.00000f,842.00000f,7550.00000f,6},
    {68900u,0.43600f,57.00000f,842.00000f,7550.00000f,6},
    {64800u,0.42800f,57.00000f,842.00000f,7550.00000f,6},
    {72000u,0.43900f,57.00000f,842.00000f,7550.00000f,6},
    {112000u,0.41700f,64.00000f,866.00000f,8250.00000f,6},
    {139000u,0.43300f,64.00000f,866.00000f,8250.00000f,6},
    {153000u,0.43500f,64.00000f,866.00000f,8250.00000f,6},
    {238000u,0.43200f,71.00000f,890.00000f,8250.00000f,7},
    {395000u,0.44400f,71.00000f,890.00000f,8250.00000f,7},
    {538000u,0.44300f,71.00000f,890.00000f,8250.00000f,7},
}};
inline constexpr unsigned conceptFleetEnd=conceptFleetFirst+conceptFleet.size();
static_assert(conceptFleetEnd==retiredConceptEnd);

// This slot is separated from the contiguous retirement block by a live car at 29.
inline constexpr RetiredVehicle retiredVehicle(unsigned slot) {
    if (slot==retiredFastbackSlot) return {81900u,.505f,60.f,760.f,7600.f,6};
    return conceptFleet.at(slot-conceptFleetFirst);
}

inline CarSpec checkpointVehicleSpec(CarClass model) {
    const auto index=unsigned(model);
    if (!retiredConcept(index)) return carSpec(model);
    const auto removed=retiredVehicle(index);
    auto spec=carSpec(productionCar);
    spec.stats=nullptr;
    spec.ride=removed.ride;
    spec.tank=removed.tank;
    spec.idle=removed.idle;
    spec.redline=removed.redline;
    spec.gearCount=removed.gears;
    return spec;
}

// Saves record the model slot and remaining supplies, but no calibration
// revision. Validate a reconfigured player's old values against the supported
// ranges first. Each reader then clamps them to the currently fitted hardware.
inline constexpr float savedTankLimit(const CarSpec& spec) {
    return spec.stats?500.f:spec.tank;
}
inline constexpr float savedNitrousLimit(const CarSpec& spec,float capacity) {
    // The same slot may previously have used a combustion engine.
    return spec.stats && spec.electric?3.8f:capacity;
}
}
