#pragma once

#include "scene/stream_roots.hpp"

namespace relay::test {
inline void streamedTrees(void (*check)(bool,const char*)) {
    std::vector<StaticNode> nodes;
    std::vector<unsigned> roots;
    unsigned cursor=0;
    for (unsigned i=0;i<7500;++i) {
        const auto count=1u+(i*29u)%8u;
        nodes.push_back({{float(i%90),0.f,float(i/90)},{.5f,1.f,.5f},cursor,cursor+count,0,0,
            i%4==0,i%5==0,i%6==0,i%17==0,i%9==0,std::uint8_t(i%3==0)});
        scene_detail::publishCityTree(nodes,roots,unsigned(nodes.size()-1));
        cursor+=count;
    }
    check(roots.size()<40 && roots.front()==0,"Small city uploads still generate one work item per frame");
    unsigned next=0;
    const auto visit=[&](auto&& self,unsigned id,unsigned depth)->void {
        const auto& node=nodes.at(id);
        check(depth<32 && node.begin==next,"Streaming changed draw order or produced a deep tree");
        if (node.left) {
            for (auto child:{node.left,node.right}) {
                const auto& c=nodes.at(child);
                const auto d=c.center-node.center;
                check(std::abs(d.x)+c.halfExtent.x<=node.halfExtent.x &&
                    std::abs(d.y)+c.halfExtent.y<=node.halfExtent.y &&
                    std::abs(d.z)+c.halfExtent.z<=node.halfExtent.z &&
                    (!c.casts || node.casts) && (!c.reflects || node.reflects) &&
                    (!c.hasBuildings || node.hasBuildings) && (!c.hasRidge || node.hasRidge) &&
                    (!c.hasStructure || node.hasStructure) && (!c.distantMask || node.distantMask),
                    "A streaming group culled a visible child");
                self(self,child,depth+1);
            }
        } else next=node.end;
        check(next==node.end,"Streamed root lost or duplicated geometry");
    };
    for (auto id:roots) visit(visit,id,0);
    check(next==cursor,"Streamed root coverage incomplete");
}
}
