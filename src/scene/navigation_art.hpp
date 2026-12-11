#pragma once

#include "geometry.hpp"

namespace relay::scene_detail {

gfx::TextureId guideInk(gfx::Renderer& renderer);
gfx::MeshId guideMesh(gfx::Renderer& renderer,float range);
gfx::TextureId racingLineInk(gfx::Renderer& renderer);

} // namespace relay::scene_detail
