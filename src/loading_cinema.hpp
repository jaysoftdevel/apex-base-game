#pragma once

#include "vehicle.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>

namespace relay {

// The pending race, trade-in or checkpoint can be discarded on Esc. Nothing
// rendered by the loader may borrow storage from one of those transactions.
struct LoadingCar {
    CarClass model;
    Setup setup;
    BodyStyle style;
    Color paint;
    Damage damage{};
    float dirt{},wetness{},spoiler{};

    static LoadingCar from(const Vehicle& car) {
        return {car.model,car.setup,car.bodyStyle,car.color,car.damage,
                car.bodyDirt,car.bodyWetness,car.spoilerDeployment};
    }
    static LoadingCar selected(CarClass model,const Tune& tune,const BodyStyle& style) {
        const auto& spec=carSpec(model);
        return {model,setupFor(spec,tune),style,spec.color};
    }
};

// These are camera paths, independent of resolution, car and refresh rate.
// Cut between sets only after the lens has finished easing into the subject.
struct LoadingShot {
    unsigned index;
    float phase;
    static constexpr float interval=6.f;
    static LoadingShot at(float seconds) {
        const float u=std::fmod(std::max(seconds,0.f),interval*3.f)/interval;
        const unsigned shot=std::min(2u,unsigned(u));
        const float t=rf::clamp(u-float(shot));
        return {shot,t*t*(3.f-2.f*t)};
    }
};

class LoadingClock {
    using Clock=std::chrono::steady_clock;
    Clock::time_point start_{},due_{};
    bool first_=true;
public:
    float elapsed{};
    bool sample(Clock::time_point now,bool force=false) {
        if (first_) start_=now;
        if (!first_ && !force && now<due_) return false;
        elapsed=std::chrono::duration<float>(now-start_).count();
        first_=false;
        // Never queue a burst of catch-up renders after an upload.
        due_=now+std::chrono::milliseconds(33);
        return true;
    }
};
}
