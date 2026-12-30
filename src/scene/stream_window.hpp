#pragma once

#include <algorithm>
#include <chrono>
#include <vector>
#include <frontier/culling.hpp>

namespace relay::scene_detail {

// A forecast is speculative. Visit the closest branches first and spread
// dense routes over several frames. Visible draws never use this cursor.
// Streamed roots may be merged while a scan is suspended, but their child
// IDs and batch ranges stay stable. Resume by batch, not by root ordinal.
class RoadForecastScan {
    std::vector<unsigned> pending_;
    unsigned first_{},next_{},limit_{};
public:
    void reset(unsigned batches=0u) {
        pending_.clear();
        first_=next_=0u;
        limit_=batches;
    }
    bool active() const { return next_<limit_ || !pending_.empty(); }

    template<class Nodes,class Roots,class Visit>
    void advance(const Nodes& nodes,const Roots& roots,rf::V3 car,Visit visit) {
        using Clock=std::chrono::steady_clock;
        const auto deadline=Clock::now()+std::chrono::microseconds(650);
        for (unsigned n=0;n<4096u && active();++n) {
            if (n && !(n%32u) && Clock::now()>=deadline) break;
            if (pending_.empty()) {
                const auto root=std::upper_bound(roots.begin(),roots.end(),next_,
                    [&](unsigned batch,unsigned id){return batch<nodes[id].end;});
                if (root==roots.end()) { reset(); return; }
                first_=next_;
                next_=nodes[*root].end;
                pending_.push_back(*root);
            }
            const auto& node=nodes[pending_.back()];
            pending_.pop_back();
            if (node.end<=first_ || node.begin>=limit_ || !visit(node) || !node.left) continue;
            const auto distance=[&](unsigned id) {
                const auto& child=nodes[id];
                return rf::VisibilityBounds{child.center,child.halfExtent}.distanceSquared(car);
            };
            const bool leftFirst=distance(node.left)<=distance(node.right);
            pending_.push_back(leftFirst?node.right:node.left);
            pending_.push_back(leftFirst?node.left:node.right);
        }
    }
};

// Only for asynchronous requests. No speed-dependent term belongs in the
// projection used to create the camera draw list.
struct StreamWindow {
    static constexpr unsigned capacity=40;
    float scale,reach,reveal;
    unsigned slots;
};
inline constexpr StreamWindow streamWindow(float speed,bool turning,bool busy,bool priming) {
    if (priming) return {1.f,0.f,0.f,0};
    const float fast=std::clamp((speed-16.f)/48.f,0.f,1.f);
    const float turn=turning?1.f:0.f;
    const float range=std::clamp(128.f+speed*3.4f,128.f,360.f);
    const unsigned slots=24u+unsigned(12.f*fast)+unsigned(4.f*turn);
    return {rf::cameraGuardScale+.15f*fast+.13f*turn,
            busy?std::min(range,170.f):range,
            busy?0.f:95.f*fast+28.f*turn,busy?8u:slots};
}

} // namespace relay::scene_detail
