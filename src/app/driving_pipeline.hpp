#pragma once

#include <algorithm>
#include <array>
#include <chrono>
#include <optional>
#include <stdexcept>
#include <utility>

namespace relay::app {

// Two CPU slots bound the lead to one input sample. The renderer owns the
// frozen draw/HUD data. Only the simulation worker owns the live world while
// the render thread submits that data. No copy of the physics world is needed.
template<class Controller,class Result>
class DrivingPipeline {
    using Timer=std::chrono::steady_clock;
    using Commands=decltype(std::declval<Controller&>().poll(true,true,false));
public:
    struct Slot {
        Commands input{};
        double seconds{};
        std::optional<Result> simulation;
    };
    struct Timing {
        double simulationMs{},overlapMs{},joinMs{};
    };
    explicit DrivingPipeline(Controller& controller):controls_(controller) {}

    // After an inspection stop, the next poll must not include paused time.
    void resetClock() { previous_=Timer::now(); }

    const Slot& acquire(bool orbit,bool driving,bool map) {
        if (!queued_) poll(orbit,driving,map);
        current_^=1u;
        queued_=false;
        return slots_[current_];
    }

    const Result* prepared() const {
        const auto& result=slots_[current_].simulation;
        return result?&*result:nullptr;
    }

    // Called after the last read of frame N gameplay data. SDL stays on
    // the owner thread. A queued transition goes through the normal frame
    // path exactly once, with no simulation or weather advancement here.
    template<class Pool,class Simulate,class Draw>
    Timing submit(Pool& pool,Simulate simulate,Draw draw) {
        if (queued_) throw std::logic_error("Driving frame already queued");
        auto& next=poll(true,true,false);
        if (!ordinaryDrive(next.input)) {
            draw();
            return {};
        }
        Timer::time_point start,finish;
        auto work=pool.submit([&] {
            start=Timer::now();
            next.simulation.emplace(simulate(next.seconds,next.input));
            finish=Timer::now();
        });
        const auto beginDraw=Timer::now();
        try {
            draw();
        } catch (...) {
            // A packaged-task future alone does not join on destruction.
            work.wait();
            throw;
        }
        const auto endDraw=Timer::now();
        work.get();
        const auto joined=Timer::now();
        using Ms=std::chrono::duration<double,std::milli>;
        const auto overlap=std::min(finish,endDraw)-std::max(start,beginDraw);
        return {Ms(finish-start).count(),std::max(0.,Ms(overlap).count()),Ms(joined-endDraw).count()};
    }

private:
    static bool ordinaryDrive(const Commands& c) {
        return !c.quit && !c.lostFocus && !c.displayChanged && !c.ui.back && !c.ui.accept &&
            !c.map && !c.recover && !c.service && !c.camera && !c.lights && !c.transmission && !c.screenshot;
    }
    Slot& poll(bool orbit,bool driving,bool map) {
        auto& next=slots_[current_^1u];
        const auto now=Timer::now();
        next.seconds=std::chrono::duration<double>(now-previous_).count();
        previous_=now;
        next.input=controls_.poll(orbit,driving,map);
        next.simulation.reset();
        queued_=true;
        return next;
    }

    Controller& controls_;
    Timer::time_point previous_=Timer::now();
    std::array<Slot,2> slots_;
    unsigned current_{};
    bool queued_{};
};

} // namespace relay::app
