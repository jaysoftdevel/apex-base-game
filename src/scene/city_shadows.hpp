#pragma once

#include <frontier/culling.hpp>
#include <frontier/renderer.hpp>

#include <algorithm>
#include <array>
#include <cmath>

namespace relay::scene_detail {

class CityShadowView {
public:
    CityShadowView(const rf::gfx::Camera& camera,float aspect,rf::V3 sun,
                   float distance,float lead,float ground)
        : floor_(ground-24.f),travelLimit_(std::max(80.f,1.15f*distance)),
          inverseAltitude_(1.f/std::max(.02f,sun.y)) {
        const float reach=distance*1.14f+lead;
        const float far=camera.farPlane>0.f?std::min(camera.farPlane,reach):reach;
        const auto planes=rf::frustumPlanes(rf::cameraVisibilityMatrix(camera.position,
            rf::normalized(camera.direction),camera.fovDegrees,aspect,camera.nearPlane,far));
        for (std::size_t i=0;i<planes.size();++i) {
            const auto [x,y,z,offset]=planes[i];
            const rf::V3 normal{x,y,z};
            planes_[i]={normal,{std::abs(x),std::abs(y),std::abs(z)},offset,
                std::max(0.f,-rf::dot(normal,sun))};
        }
    }

    bool intersects(const rf::VisibilityBounds& caster) const {
        const float drop=std::max(0.f,caster.center.y+caster.halfExtent.y-floor_);
        const float travel=std::min(travelLimit_,drop*inverseAltitude_);
        // Test the box swept along the light direction. Extending an axis-aligned box
        // instead would also admit buildings that can only shade neighboring streets.
        for (const auto& plane:planes_) {
            const float support=rf::dot(plane.normal,caster.center)+plane.offset+
                rf::dot(plane.absolute,caster.halfExtent)+plane.travel*travel;
            if (support<0.f) return false;
        }
        return true;
    }

private:
    struct Plane {
        rf::V3 normal,absolute;
        float offset,travel;
    };
    std::array<Plane,6> planes_;
    float floor_,travelLimit_,inverseAltitude_;
};

} // namespace relay::scene_detail
