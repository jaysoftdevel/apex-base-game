#pragma once
#include "loading_cinema.hpp"
#include <jsd/assets.hpp>

namespace relay::app {
// The initial window and the in-game loader share the same offline artwork.
jsd::Image loadingStill(const LoadingCar&,unsigned slide);
class StartupFilm {
public:
    explicit StartupFilm(const LoadingCar& car): first_(loadingStill(car,0)) {}
    bool take(jsd::Image& frame) {
        if (first_.rgba.empty()) return false;
        frame=std::move(first_);
        return true;
    }
private:
    jsd::Image first_;
};
}
