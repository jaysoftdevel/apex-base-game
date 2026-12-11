#pragma once

#include "vehicle.hpp"
#include "world_weather.hpp"

namespace relay {
struct RacingLinePoint {
    V3 position;
    float offset{}, targetSpeed{}, criticalSpeed{}, braking{};
};

float racingLineStress(const RacingLinePoint&,float speed,float distanceAhead=0.f);
Color racingLineColor(float stress);

class RacingLine {
public:
    static constexpr float displayRange=94.f;
    RacingLine(const Track&,const CarSpec&);
    void update(const Vehicle&,const WeatherSurface&);
    RacingLinePoint at(float station) const;
private:
    struct Point {
        V3 position;
        SurfaceContact surface;
        float offset{}, distance{}, curvature{}, grade{}, bank{};
        float target{}, limit{}, braking{};
    };
    struct Conditions {
        unsigned wet{}, rain{}, wear{}, heat{}, damage{}, aero{};
        float grip{}, rainGrip{}, torque{}, drag{}, gearing{};
        bool wingLost{};
        bool operator==(const Conditions&) const = default;
    };
    float length_{}, spacing_{};
    bool closed_;
    std::vector<Point> points_;
    std::optional<Conditions> conditions_;
};
}
