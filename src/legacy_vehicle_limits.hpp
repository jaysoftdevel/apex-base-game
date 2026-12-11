#pragma once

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
}
