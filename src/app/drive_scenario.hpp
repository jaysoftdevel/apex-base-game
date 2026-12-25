#pragma once
#include "vehicle.hpp"
#include "world_weather.hpp"

#include <cctype>
#include <optional>
#include <string>
#include <string_view>

namespace relay::app::drive {
enum class Time { Route, Day, Night };

// Canonical asset IDs and the same names that appear in the showroom.
inline std::string optionKey(std::string_view text) {
    std::string key;
    for (unsigned char ch:text) {
        if (ch==' ' || ch=='_') ch='-';
        key+=char(std::tolower(ch));
    }
    return key;
}

inline std::optional<CarClass> selectCar(std::string_view text) {
    const auto key=optionKey(text);
    for (const auto model:playableCars)
        if (vehicleAssetStem(model)==key || optionKey(carSpec(model).name)==key) return model;
    return {};
}

inline std::optional<Weather> selectWeather(std::string_view text) {
    const auto key=optionKey(text);
    for (unsigned i=0;i<unsigned(Weather::Count);++i)
        if (key==optionKey(weatherName(Weather(i)))) return Weather(i);
    return {};
}

struct Scenario {
    CarClass model=availableModel(CarClass::CalderaR);
    Time time=Time::Route;
    Weather weather=Weather::HeavyRain;

    WeatherFrame prepareWeather() const {
        // Preserve the original wind, cloud cover, visibility and saturation.
        if (weather==Weather::HeavyRain)
            return {Weather::HeavyRain,120.,16.f,.97f,1.f,.42f,1.f,{5.2f,0,-2.1f}};
        WorldWeather forecast(31u);
        forecast.setWeatherOverride(weather);
        return forecast.sample();
    }
    std::string_view clockLabel() const {
        return time==Time::Day?"12:00 fixed":time==Time::Night?"00:00 fixed":"16:00 to 22:00";
    }
};
}
