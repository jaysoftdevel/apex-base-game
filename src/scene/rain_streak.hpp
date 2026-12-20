#pragma once

#include "world_art.hpp"

namespace relay::scene_detail {

inline bool rainStreakBlocked(const RainCover& cover,const gfx::ParticleSprite& sprite) {
    // All backends orient and stretch the quad toward the screen. Include
    // its full extent so its lower tip never passes through a sloped deck.
    const float extent=sprite.size*(1.f+sprite.stretch*rf::length(sprite.velocity));
    const float radius=std::sqrt(extent*extent+sprite.size*sprite.size);
    return cover.blocks(sprite.position-V3{0,radius,0},radius);
}

} // namespace relay::scene_detail
