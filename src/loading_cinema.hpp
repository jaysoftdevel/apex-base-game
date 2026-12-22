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
    bool studio{};

    static LoadingCar from(const Vehicle& car) {
        return {car.model,car.setup,car.bodyStyle,car.color,car.damage,
                car.bodyDirt,car.bodyWetness,car.spoilerDeployment};
    }
    static LoadingCar selected(CarClass model,const Tune& tune,const BodyStyle& style) {
        const auto& spec=carSpec(model);
        return {model,setupFor(spec,tune),style,spec.color};
    }
};

struct LoadingSlide {
    unsigned first{},next{};
    float mix{};
    static constexpr unsigned count=3;
    static constexpr float interval=4.f,fade=.8f;
    static LoadingSlide at(float time) {
        const float local=std::fmod(std::max(0.f,time),interval*count);
        const unsigned index=unsigned(local/interval);
        const float t=rf::clamp((local-interval*float(index)-(interval-fade))/fade);
        return {index,(index+1u)%count,t*t*(3.f-2.f*t)};
    }
};

// Hold unchanged stills without submitting another frame. Advance from a
// wall clock so a long loading job never queues catch-up draws.
class LoadingClock {
    using Clock=std::chrono::steady_clock;
    Clock::time_point start_{},due_{};
    bool first_=true;
public:
    float elapsed{};
    bool sample(Clock::time_point now,bool force=false,bool changed=true) {
        if (first_) start_=now;
        if (!first_ && !force && now<due_) return false;
        const float seconds=std::chrono::duration<float>(now-start_).count();
        const auto old=LoadingSlide::at(elapsed), slide=LoadingSlide::at(seconds);
        if (!first_ && !force && !changed && old.first==slide.first && old.mix==slide.mix) return false;
        elapsed=seconds;
        first_=false;
        due_=now+std::chrono::milliseconds(slide.mix>0.f?33:80);
        return true;
    }
};
}
