#pragma once
#include <frontier/renderer.hpp>
#include <frontier/sdl.hpp>
#include <algorithm>
#include <array>
#include <cmath>
#include <chrono>
#include <deque>
#include <utility>
#include <vector>
#include <cstdint>
#include <optional>
#include <string_view>

namespace relay::app::drive {
enum class Action { Pause, Back, Forward, Less, More };
using Stage=rf::gfx::InspectionStage;
constexpr std::optional<Action> benchmarkKey(int scancode,int symbol) {
    using namespace vl::sdl::key;
    if (scancode==space) return Action::Pause;
    if (scancode==left) return Action::Back;
    if (scancode==right) return Action::Forward;
    if (symbol==',') return Action::Less;
    if (symbol=='.') return Action::More;
    // SDL physical comma and period on layouts without the ASCII symbols.
    if (scancode==54) return Action::Less;
    if (scancode==55) return Action::More;
    return {};
}

constexpr std::uint64_t tickAt(double seconds,unsigned hz) {
    // Floor on the absolute timeline. Five 10 ms requests = 12 ticks at
    // 240 Hz, including after reversals from fractional presentation times.
    return std::uint64_t(seconds*hz+1.e-7);
}
// The fixed-step clock is also used after a manual step. 1200 units/s
// represent both a 240 Hz tick and a 10 ms step exactly, even on long runs.
inline double nextFixed(double current,unsigned ticks,unsigned hz) {
    constexpr unsigned units=1200;
    return (std::round(current*units)+double(ticks)*(units/hz))/units;
}
// Wall time is independent of pause, time stepping and timeline jumps.
// Track the last presentation so an idle pause only redraws once at expiry.
struct LayerToast {
    using Clock=std::chrono::steady_clock;
    Clock::time_point deadline{};
    bool onScreen{};
    void show(Clock::time_point now) { deadline=now+std::chrono::seconds(3); }
    bool present(Clock::time_point now) { return onScreen=now<deadline; }
    bool needsClear(Clock::time_point now) const { return onScreen && now>=deadline; }
};

struct Inspection {
    Stage stage=Stage::Full;
    bool paused{};
    unsigned pauses{},steps{},changes{};
    constexpr bool used() const { return pauses || changes; }
    static constexpr std::string_view label(Stage value) {
        constexpr std::array<std::string_view,9> labels{
            "Wireframe", "Solid meshes", "Vertex processing", "Surface shading",
            "Lighting + shadows", "Transparency + FX", "Screen + temporal",
            "Post + grading", "Full preset"};
        return labels[unsigned(value)-1];
    }
    constexpr std::string_view name() const { return label(stage); }
    // Consume ordered key edges. Only time commands return a destination.
    constexpr std::optional<double> press(Action key,double now,double origin) {
        if (key==Action::Pause) {
            paused=!paused;
            if (paused) ++pauses;
        } else if (key==Action::Less || key==Action::More) {
            const int index=std::clamp(int(stage)+(key==Action::More?1:-1),1,int(Stage::Full));
            if (Stage(index)!=stage) ++changes;
            stage=Stage(index);
        } else if (paused) {
            ++steps;
            return std::max(origin,now+(key==Action::Forward?.010:-.010));
        }
        return {};
    }
};

// Recent frames stay close to a checkpoint. Thin older snapshots to one
// every eight seconds. Retain the actual frame boundaries for replay so
// navigation and the driving weather clock keep the original cadence.
template<class State>
struct History {
    std::deque<State> recent,older;
    std::vector<double> boundaries;
    double origin() const { return older.empty()?recent.front().at:older.front().at; }
    void clear() { recent.clear(); older.clear(); boundaries.clear(); }
    template<class... Args> void record(double t,Args&&... args) {
        if (boundaries.empty() || t>boundaries.back()) boundaries.push_back(t);
        if (!recent.empty() && t-recent.back().at<.25) return;
        recent.emplace_back(t,std::forward<Args>(args)...);
        while (recent.size()>1 && t-recent.front().at>6.) {
            if (older.empty() || recent.front().at-older.back().at>=8.)
                older.emplace_back(std::move(recent.front()));
            recent.pop_front();
        }
    }
    const State& rewind(double target) {
        while (!recent.empty() && recent.back().at>target) recent.pop_back();
        while (!older.empty() && older.back().at>target) older.pop_back();
        if (recent.empty()) {
            recent.emplace_back(std::move(older.back()));
            older.pop_back();
        }
        while (!boundaries.empty() && boundaries.back()>target) boundaries.pop_back();
        return recent.back();
    }
};

// GPU timestamps can retire several frames after a stage switch. Attribute
// them only to the actual timed frame, never to the stage polling the query.
struct LayerTimings {
    struct Measurements {
        unsigned frames{},gpuFrames{},cpuFrames{};
        double wall{},gpu{},cpu{},draws{},passes{},lights{},particles{};
    };
    std::array<Measurements,unsigned(Stage::Full)> results{};
    struct Pending { std::uint64_t id{}; unsigned slot{}; };
    std::array<Pending,256> pending{};

    void record(Stage stage,const rf::gfx::Statistics& stats,double wall,std::optional<double> cpu) {
        const auto index=unsigned(stage)-1;
        auto& m=results[index];
        ++m.frames;
        m.wall+=wall;
        if (cpu) {
            ++m.cpuFrames;
            m.cpu+=*cpu;
        }
        m.draws+=stats.drawCalls;
        m.passes+=stats.graphPasses;
        m.lights+=stats.localLights;
        m.particles+=stats.particleSprites;
        if (stats.frameId) pending[stats.frameId%pending.size()]={stats.frameId,index};
    }
    void collect(const rf::gfx::Statistics& stats) {
        const auto id=stats.gpuTimingFrameId;
        if (!id || !(stats.gpuMilliseconds>0.) || !std::isfinite(stats.gpuMilliseconds)) return;
        auto& match=pending[id%pending.size()];
        if (match.id!=id) return;
        auto& m=results[match.slot];
        ++m.gpuFrames;
        m.gpu+=stats.gpuMilliseconds;
        match={};
    }
};
}
