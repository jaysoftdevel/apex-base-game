#pragma once

#include "world_art.hpp"
#include <algorithm>
#include <bit>

namespace relay::scene_detail {

// The original world occupies root zero. Streaming appends small immutable
// trees in draw order. Join adjacent trees of comparable weight, without
// moving a batch or changing an index held by a scan already in flight.
inline void publishCityTree(std::vector<StaticNode>& nodes,std::vector<unsigned>& roots,unsigned root) {
    constexpr unsigned maxGroup=4096;
    while (!roots.empty() && roots.back()!=0u) {
        const auto left=roots.back();
        const auto& a=nodes[left];
        const auto& b=nodes[root];
        if (b.end-a.begin>maxGroup || std::bit_width(a.end-a.begin)>std::bit_width(b.end-b.begin)) break;
        const auto l=a.center-a.halfExtent,r=b.center-b.halfExtent;
        const auto u=a.center+a.halfExtent,v=b.center+b.halfExtent;
        const V3 low{std::min(l.x,r.x),std::min(l.y,r.y),std::min(l.z,r.z)};
        const V3 high{std::max(u.x,v.x),std::max(u.y,v.y),std::max(u.z,v.z)};
        const StaticNode parent{(low+high)*.5f,(high-low)*.5f+V3{.001f,.001f,.001f},
            a.begin,b.end,left,root,a.casts || b.casts,a.reflects || b.reflects,
            a.hasBuildings || b.hasBuildings,a.hasRidge || b.hasRidge,a.hasStructure || b.hasStructure,
            std::uint8_t(a.distantMask|b.distantMask)};
        nodes.push_back(parent);
        roots.pop_back();
        root=unsigned(nodes.size()-1);
    }
    roots.push_back(root);
}
}
