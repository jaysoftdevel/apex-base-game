#include "scene.hpp"
#include "view_bounds.hpp"

namespace relay {

void Scene::drawParkedCars(const ParkedTraffic& parking,const scene_detail::ViewBounds& view,float wetness) {
    const float range=std::array{84.f,125.f,176.f,218.f}[options_.geometry];
    const auto visible=[&](const rf::VisibilityBounds& bounds) {
        return bounds.distanceSquared(view.origin)<range*range && view.frustum.intersects(bounds);
    };
    parking.visibility.query(visible,[&](unsigned index,const rf::VisibilityBounds& bounds) {
        if (!visible(bounds)) return;
        const auto& car=parking.cars[index];
        VehicleLook look{car.paint};
        look.headlampGain=0.f;
        look.wetness=car.sheltered?0.f:wetness;
        look.dirt=.13f;
        const float distance=rf::distance(view.origin,bounds.center);
        const auto id=(1ull<<50)+std::uint64_t(index)*256u;
        vehicleArt(car.model).draw(car.pose(),look,{},distance,id,false,options_.geometry);
    });
}

} // namespace relay
