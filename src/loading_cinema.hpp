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
    static constexpr auto interval=std::chrono::nanoseconds(16666667);
    Clock::time_point previous_{},due_{};
    Clock::time_point resume_{};
    bool first_=true;
public:
    float elapsed{},delta{};
    // If rendering or Present consumed almost the entire refresh, give
    // asset uploads a window before starting another expensive frame.
    // Still pump input on every update. Forced captures bypass this gate.
    void presented(Clock::time_point now,bool benchmark=false) {
        using namespace std::chrono;
        // A slow benchmark preview can otherwise occupy almost every
        // available millisecond. Leave up to one refresh for asset work.
        auto budget=milliseconds(6);
        if (benchmark)
            budget=std::clamp(duration_cast<milliseconds>((now-previous_)/2),budget,milliseconds(16));
        resume_=now+budget;
    }
    bool sample(Clock::time_point now,bool force=false) {
        // Phase lock to 60 Hz. Small variations in polling/VSYNC must not
        // accumulate into a missed refresh. A late frame never queues a burst.
        if (!first_ && !force && (now<resume_ || now+std::chrono::microseconds(550)<due_ ||
            now-previous_<std::chrono::milliseconds(10))) return false;
        // Keep six-second shots in real time through 10 fps. Match the lens
        // step limit and resume gently after a long stall without catching up.
        const auto gap=first_?Clock::duration::zero():now-previous_;
        delta=gap>=std::chrono::milliseconds(250)?1.f/30.f:
            std::clamp(std::chrono::duration<float>(gap).count(),0.f,.1f);
        elapsed+=delta;
        previous_=now;
        if (first_ || force || now>=due_+interval/3) due_=now;
        due_+=interval;
        first_=false;
        return true;
    }
};
}
