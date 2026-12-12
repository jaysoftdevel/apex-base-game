#pragma once

#include "world_art.hpp"

#include <frontier/culling.hpp>
#include <frontier/settings.hpp>

#include <algorithm>

namespace relay::scene_detail {

struct ViewBounds {
    V3 origin, forward, right, up;
    float vertical, horizontal;
    Mat4 matrix;
    rf::CullingFrustum frustum;
    ViewBounds(const gfx::Camera& camera,float aspect)
        : origin(camera.position),forward(rf::normalized(camera.direction)),
          right(rf::normalized(rf::cross(forward,std::abs(forward.y)>.999f?V3{0,0,1}:V3{0,1,0}))),
          up(rf::cross(right,forward)),vertical(std::tan(camera.fovDegrees*rf::pi/360)),horizontal(vertical*aspect),
          matrix(rf::cameraVisibilityMatrix(origin,forward,camera.fovDegrees,aspect,camera.nearPlane,
              camera.farPlane>0.f?camera.farPlane:gfx::maximumViewDistance)),
          frustum(matrix) {}
    bool sees(V3 point,V3 box,float range,float padding=0.f) const {
        const rf::VisibilityBounds bounds{point,box+V3{padding,padding,padding}};
        return bounds.distanceSquared(origin)<=range*range && frustum.intersects(bounds);
    }
};

inline float boundsDistanceSquared(V3 p,V3 center,V3 extent) {
    return rf::VisibilityBounds{center,extent}.distanceSquared(p);
}

inline bool opaquePass(const gfx::Material& material) {
    return material.alphaMode==gfx::AlphaMode::Opaque || material.alphaMode==gfx::AlphaMode::Mask;
}

inline constexpr float buildingViewDistance(float baseRange,bool richMaterials) {
    // Keep an extended backdrop on shorter presets and retain Max's existing skyline horizon.
    const float horizon=richMaterials?3600.f:3200.f;
    return std::max(baseRange,std::min(baseRange*(richMaterials?2.25f:2.f),horizon));
}

inline bool buildingLayer(SceneryLayer layer) {
    return layer==SceneryLayer::Buildings || layer==SceneryLayer::Skyline;
}

inline bool structuralLayer(SceneryLayer layer) {
    return layer==SceneryLayer::Main || buildingLayer(layer);
}

inline bool reflectionLayer(SceneryLayer layer) {
    return structuralLayer(layer) || layer==SceneryLayer::ArchitectureDetail ||
        layer==SceneryLayer::Advertising || layer==SceneryLayer::Billboard;
}

} // namespace relay::scene_detail
