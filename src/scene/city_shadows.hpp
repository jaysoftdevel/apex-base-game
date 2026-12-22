#pragma once

#include <frontier/culling.hpp>
#include <frontier/detail/sun_shadow_grid.hpp>
#include <frontier/renderer.hpp>

#include <algorithm>
#include <array>
#include <cmath>

namespace relay::scene_detail {

class CityShadowView {
public:
    CityShadowView(const rf::gfx::Camera& camera,float aspect,rf::V3 sun,
                   float distance,float lead,float ground)
        : floor_(ground-std::max(24.f,.22f*distance)),travelLimit_(rf::gfx::detail::sunCasterReach(distance)),
          inverseAltitude_(1.f/std::max(.02f,sun.y)) {
        const float reach=distance*1.14f+lead;
        const float far=camera.farPlane>0.f?std::min(camera.farPlane,reach):reach;
        const auto planes=rf::frustumPlanes(rf::cameraVisibilityMatrix(camera.position,
            rf::normalized(camera.direction),camera.fovDegrees,aspect,camera.nearPlane,far));
        for (std::size_t i=0;i<planes.size();++i) {
            const auto [x,y,z,offset]=planes[i];
            const rf::V3 normal{x,y,z};
            const float rate=-rf::dot(normal,sun);
            planes_[i]={normal,{std::abs(x),std::abs(y),std::abs(z)},offset,rate};
        }
    }

    bool intersects(const rf::VisibilityBounds& caster) const {
        const float drop=std::max(0.f,caster.center.y+caster.halfExtent.y-floor_);
        float enter=0.f,leave=std::min(travelLimit_,drop*inverseAltitude_);
        // The shifted box must satisfy all receiver planes at a common distance
        // along the sun ray. Clip that distance interval using the box's support.
        for (const auto& plane:planes_) {
            const float support=rf::dot(plane.normal,caster.center)+plane.offset+
                rf::dot(plane.absolute,caster.halfExtent)+.002f;
            if (support<0.f && plane.rate>0.f) enter=std::max(enter,-support/plane.rate);
            else if (support<0.f) return false;
            else if (plane.rate<0.f && support+plane.rate*leave<0.f) leave=-support/plane.rate;
            if (enter>leave) return false;
        }
        return true;
    }

private:
    struct Plane {
        rf::V3 normal,absolute;
        float offset,rate;
    };
    std::array<Plane,6> planes_;
    float floor_,travelLimit_,inverseAltitude_;
};

} // namespace relay::scene_detail
