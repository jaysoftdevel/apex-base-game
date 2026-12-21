#pragma once

#include "world_art.hpp"

#include <frontier/culling.hpp>
#include <frontier/settings.hpp>

#include <algorithm>
#include <cmath>

namespace relay::scene_detail {

struct ViewBounds {
    V3 origin, forward, right, up;
    float vertical, horizontal, farDistance;
    Mat4 matrix;
    rf::CullingFrustum frustum;
    ViewBounds(const gfx::Camera& camera,float aspect)
        : origin(camera.position),forward(rf::normalized(camera.direction)),
          right(rf::normalized(rf::cross(forward,std::abs(forward.y)>.999f?V3{0,0,1}:V3{0,1,0}))),
          up(rf::cross(right,forward)),vertical(std::tan(camera.fovDegrees*rf::pi/360)),horizontal(vertical*aspect),
          farDistance(camera.farPlane>0.f?camera.farPlane:gfx::maximumViewDistance),
          matrix(rf::cameraVisibilityMatrix(origin,forward,camera.fovDegrees,aspect,camera.nearPlane,farDistance)),
          frustum(matrix,origin,forward,farDistance) {}
    bool sees(V3 point,V3 box,float range,float padding=0.f) const {
        const rf::VisibilityBounds bounds{point,box+V3{padding,padding,padding}};
        return bounds.distanceSquared(origin)<=range*range && frustum.intersects(bounds);
    }

    rf::CullingFrustum textureGuard(const gfx::Camera& camera,float aspect,float reach) const {
        constexpr float guard=30.f*rf::pi/180.f;
        const float side=std::min(std::atan(horizontal)+guard,89.5f*rf::pi/180.f);
        auto projection=rf::perspective(camera.fovDegrees*rf::pi/180.f,aspect,camera.nearPlane,reach);
        projection.m[0]=1.f/std::tan(side);
        return rf::CullingFrustum(projection*rf::lookAt(origin,origin+forward),origin,forward,reach);
    }
};

inline float boundsDistanceSquared(V3 p,V3 center,V3 extent) {
    return rf::VisibilityBounds{center,extent}.distanceSquared(p);
}

inline bool opaquePass(const gfx::Material& material) {
    return material.alphaMode==gfx::AlphaMode::Opaque || material.alphaMode==gfx::AlphaMode::Mask;
}

// Keep the low-poly ridge and its lettering together across the central
// districts. This is a minimum only for those meshes, not a city-wide LOD.
inline constexpr float ridgeViewDistance=5200.f;

inline constexpr float buildingViewDistance(float baseRange,bool richMaterials) {
    const float horizon=richMaterials?7200.f:gfx::maximumViewDistance;
    return std::max(baseRange,std::min(baseRange*(richMaterials?2.25f:2.f),horizon));
}

inline bool buildingLayer(SceneryLayer layer) {
    return layer==SceneryLayer::Buildings || layer==SceneryLayer::Skyline;
}

inline bool structuralLayer(SceneryLayer layer) {
    return layer==SceneryLayer::Main || layer==SceneryLayer::Infrastructure ||
        layer==SceneryLayer::Ridge || buildingLayer(layer);
}

inline bool reflectionLayer(SceneryLayer layer) {
    return structuralLayer(layer) || layer==SceneryLayer::ArchitectureDetail ||
        layer==SceneryLayer::Advertising || layer==SceneryLayer::Billboard;
}

} // namespace relay::scene_detail
