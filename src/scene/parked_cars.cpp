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
        look.npc=true;
        look.headlampGain=0.f;
        look.wetness=car.sheltered?0.f:wetness;
        // Stable finish variation even when the visibility list is re-sorted.
        const float grime=float((index*2654435761u)>>24u)/255.f;
        look.dirt=car.sheltered?.038f+.07f*grime:.095f+.26f*grime;
        const float distance=rf::distance(view.origin,bounds.center);
        const auto id=(1ull<<50)+std::uint64_t(index)*256u;
        auto pose=car.pose();
        auto& art=trafficArt(car.model,id,distance,true,distance*1.35f,pose);
        look.drawInCamera=!vehicleOccluded(art,pose,distance);
        if (!look.drawInCamera && renderer_.inspectionStage()<gfx::InspectionStage::Lighting) return;
        // Parked vehicles have their switched circuits off. Unswitched KHR
        // emitters retain their authored state.
        art.drawAuthoredLights(pose,{},(1ull<<32)+index);
        art.draw(pose,look,{},distance,id,false,options_.geometry);
    });
}

} // namespace relay
