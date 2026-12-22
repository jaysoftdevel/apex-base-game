#include "startup_film.hpp"
#include "paint_finishes.hpp"
#include <frontier/sdl.hpp>
#include <jsd/filesystem.hpp>

namespace relay::app {
jsd::Image loadingStill(const LoadingCar& car,unsigned slide) {
    // Two fully lit exposures of the same view retain the reflections and
    // shadow detail while the finish changes. Decode only a requested view.
    const auto model=playableCar(car.model)?car.model:productionCar;
    const auto folder=rf::executableDirectory()/"assets"/"loading";
    const auto key=std::string(vehicleAssetStem(model))+"-"+std::to_string(slide);
    auto dark=jsd::loadImage(folder/(key+"-0.jpg"));
    const auto light=jsd::loadImage(folder/(key+"-1.jpg"));
    if (dark.width!=light.width || dark.height!=light.height || dark.rgba.empty() ||
        dark.rgba.size()!=light.rgba.size() || dark.rgba.size()!=std::size_t(dark.width)*dark.height*4u)
        throw std::runtime_error("Mismatched loading stills for "+key);
    const auto color=paintColor(car.style.paint,car.paint);
    const auto tint=[](float channel) {
        return int(std::lround(256.f*std::sqrt(rf::clamp((channel-.007f)/.933f))));
    };
    const int weight[]={tint(color.r),tint(color.g),tint(color.b)};
    for (std::size_t p=0;p<dark.rgba.size();p+=4) for (unsigned c=0;c<3;c++) {
        const int lo=dark.rgba[p+c],hi=light.rgba[p+c];
        dark.rgba[p+c]=static_cast<unsigned char>((lo*(256-weight[c])+hi*weight[c]+128)>>8);
    }
    return dark;
}
}
