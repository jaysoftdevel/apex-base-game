#pragma once

#include "geometry.hpp"
#include "highway.hpp"
#include <cmath>

namespace relay::scene_detail {

// A guide corner starts at the route's height, up to 0.83 m along the
// grade from its anchor. Allow for the rise at that corner, but never
// project onto an unrelated deck below or terrain above a tunnel.
inline float guideSurfaceHeight(const Highway& highway,V3 point,const auto& pavement) {
    constexpr float reach=.25f;
    if (const auto deck=highway.contact(point,reach); deck && std::abs(deck->height-point.y)<=reach)
        return deck->height;
    const float ground=pavement(point);
    return std::abs(ground-point.y)<=reach?ground:point.y;
}

gfx::TextureId guideInk(gfx::Renderer& renderer);
gfx::MeshId guideMesh(gfx::Renderer& renderer,float range);
gfx::TextureId racingLineInk(gfx::Renderer& renderer);

} // namespace relay::scene_detail
