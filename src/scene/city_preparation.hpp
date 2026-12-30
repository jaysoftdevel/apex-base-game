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
    std::vector<unsigned char> published;

    template<class Process,class Emit>
    unsigned dispatch(rf::Jobs& pool,const Process& process,const Emit& emit) {
        if (work.empty()) return 0;
        if (results.size()<work.size()) results.resize(work.size());
        const auto run=[&](std::size_t i) {
            results[i].reset();
            process(work[i],results[i]);
        };
        std::size_t emitted=0;
        unsigned lanes=1;
        if (work.size()<=4) {
            for (std::size_t i=0;i<work.size();++i) run(i);
        } else {
            // parallelFor runs lane zero on the calling thread. Give it
            // the first branch so it can start submitting while the rest
            // are culled. Only this lane touches the renderer or emitted.
            published.assign(work.size(),0);
            std::atomic_size_t next{1};
            lanes=pool.parallelFor(work.size(),4,[&](std::size_t first,std::size_t) {
                if (!first) {
                    run(0);
                    emit(results[emitted++]);
                }
                for (;;) {
                    // Drain a ready prefix in depth-first order. If a
                    // branch is late, help cull instead of spin-waiting.
                    if (!first) {
                        while (emitted<work.size() &&
                            std::atomic_ref(published[emitted]).load(std::memory_order_acquire))
                            emit(results[emitted++]);
                    }
                    const auto i=next.fetch_add(1,std::memory_order_relaxed);
                    if (i>=work.size()) break;
                    run(i);
                    std::atomic_ref(published[i]).store(1,std::memory_order_release);
                }
            });
        }
        // All remaining branches are complete after the join.
        for (;emitted<work.size();++emitted) emit(results[emitted]);
        return lanes;
    }
};
} // namespace relay::scene_detail
