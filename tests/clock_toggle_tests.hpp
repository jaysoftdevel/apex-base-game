#pragma once

#include "world_weather.hpp"
#include <cmath>
#include <sstream>

namespace relay {
template<class Check>
void verifyClockToggle(Check check) {
    // Sample all minute boundaries, including noon, midnight and the final wrap.
    WorldWeather clock(239u,0.);
    for (int minute=0;minute<1440;++minute) {
        const auto initial=clock.sample();
        clock.toggleDayNight();
        const auto shifted=clock.sample();
        check(initial.minuteOfDay()==minute && shifted.minuteOfDay()==(minute+720)%1440,
            "The half-day toggle changed the minute or wrapped incorrectly");
        check(shifted.seconds==initial.seconds && shifted.elapsedDays==initial.elapsedDays &&
            shifted.kind==initial.kind && shifted.nextKind==initial.nextKind &&
            shifted.secondsUntilChange==initial.secondsUntilChange && shifted.rain==initial.rain &&
            shifted.cloud==initial.cloud && shifted.fog==initial.fog && shifted.wetness==initial.wetness &&
            rf::distance(shifted.wind,initial.wind)==0.f,
            "Changing local time advanced the weather or simulation");
        check(rf::dot(shifted.sunDirection(),initial.sunDirection())<-.9999f,
            "A half-day jump did not move the sun to the opposite side of the sky");
        clock.toggleDayNight();
        check(clock.sample().hours==initial.hours,"Two clock toggles left a time offset");
        clock.advance(WorldWeather::dayDuration/1440.);
    }

    WorldWeather live(162u,23.75),preview=live;
    preview.toggleDayNight();
    live.advance(129.625);
    preview.advance(129.625);
    const auto a=live.sample(),b=preview.sample();
    check(std::abs(std::abs(b.hours-a.hours)-12.f)<.00001f && b.seconds==a.seconds &&
        b.elapsedDays==a.elapsedDays && b.elapsedDays==1,"The preview clock stopped running across midnight");
    std::ostringstream original,shifted;
    live.write(original);
    preview.write(shifted);
    check(original.str()==shifted.str(),"A debug clock jump changed the serialized timeline");
    std::istringstream input(shifted.str());
    check(preview.read(input) && std::abs(preview.sample().hours-a.hours)<.001f,
        "A debug clock jump persisted after loading the saved world");
#ifndef NDEBUG
    preview.setWeatherOverride(Weather::HeavyRain);
    for (auto preset:{DebugTimeOfDay::Dawn,DebugTimeOfDay::Noon,DebugTimeOfDay::Dusk,DebugTimeOfDay::Night}) {
        preview.setDebugTime(preset);
        const int minutes=preview.sample().minuteOfDay();
        preview.toggleDayNight();
        check(preview.sample().minuteOfDay()==(minutes+720)%1440 && preview.sample().rain==1.f,
            "A locked debug preset prevented the half-day toggle or changed the selected weather");
        preview.toggleDayNight();
        check(preview.debugTime()==preset,"The debug time selector lost its fixed preset");
    }
#endif
}
}
