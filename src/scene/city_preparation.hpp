#pragma once

#include <frontier/jobs.hpp>
#include <atomic>
#include <vector>

namespace relay::scene_detail {

// CPU-only visibility work for a single scene. Keep scratch storage across
// frames. No worker creates handles or mutates a renderer queue.
struct CityPreparation {
    struct Tile {
        float distanceSquared,carDistanceSquared;
        bool ahead,inGuard,wantsGeometry;
    };
    struct Masks { int viewport,guard; };
    struct Subtree {
        unsigned index;
        Masks masks;
        bool shadow,reflection;
    };
    struct Candidate {
        unsigned index;
        float distance,surfaceDistance,range;
        bool inView,reflected,inProbe,nearbyCaster,fineGroundCover,buildingSurface;
    };
    struct Selection {
        // A prop may span two BVH leaves. The worker reads its previous
        // hysteresis bit, and only the owner commits the new state.
        struct Prop { unsigned index; bool proxy; };
        std::vector<Prop> props;
        std::vector<Candidate> candidates;
        void reset() { props.clear(); candidates.clear(); }
    };
    // Written by the submission thread only. Mesh IDs can be reordered
    // when building a BVH, so each grove has an independent, stable ID.
    std::vector<unsigned char> distantGroves;
    std::vector<Tile> tiles;
    std::vector<Subtree> work;
    std::vector<Selection> results;

    template<class Process,class Emit>
    unsigned dispatch(rf::Jobs& pool,const Process& process,const Emit& emit) {
        if (work.empty()) return 0;
        if (results.size()<work.size()) results.resize(work.size());
        const auto run=[&](std::size_t i) {
            results[i].reset();
            process(work[i],results[i]);
        };
        unsigned lanes=1;
        if (work.size()<=4) {
            for (std::size_t i=0;i<work.size();++i) run(i);
        } else {
            // A skyline branch may need hundreds of tests while a hidden
            // street needs only one. Let each lane pull the next branch.
            std::atomic_size_t next{};
            lanes=pool.parallelFor(work.size(),4,[&](std::size_t,std::size_t) {
                for (;;) {
                    const auto i=next.fetch_add(1,std::memory_order_relaxed);
                    if (i>=work.size()) break;
                    run(i);
                }
            });
        }
        // Replay in depth-first order so residency priorities, ties, stable
        // transparent sorting and all context-bound calls are repeatable.
        for (std::size_t i=0;i<work.size();++i) emit(results[i]);
        return lanes;
    }
};
} // namespace relay::scene_detail
