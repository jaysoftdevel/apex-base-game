#include "../src/app/driving_pipeline.hpp"
#include <frontier/jobs.hpp>

#include <atomic>
#include <future>
#include <iostream>
#include <stdexcept>
#include <thread>

namespace {
using namespace std::chrono_literals;

void check(bool valid,const char* text) {
    if (!valid) throw std::runtime_error(text);
}

struct Command {
    struct { bool back{},accept{}; } ui;
    bool quit{},lostFocus{},displayChanged{},map{},recover{},service{},camera{},lights{},transmission{},screenshot{};
    unsigned serial{};
};
struct Controls {
    Command pending;
    unsigned polls{};
    std::thread::id owner=std::this_thread::get_id();
    Command poll(bool orbit,bool driving,bool map) {
        check(orbit && driving && !map,"unexpected poll state");
        check(owner==std::this_thread::get_id(),"input moved off the owner thread");
        auto value=std::exchange(pending,Command{});
        value.serial=++polls;
        return value;
    }
};
using Frames=relay::app::DrivingPipeline<Controls,unsigned>;

void exercise(rf::Jobs& pool) {
    Controls controls;
    Frames frames(controls);
    const auto& first=frames.acquire(true,true,false);
    check(first.input.serial==1 && !frames.prepared(),"incorrect pipeline priming");

    std::promise<void> running,submitted;
    auto active=running.get_future();
    auto drawStarted=submitted.get_future();
    const auto timing=frames.submit(pool,[&](double dt,const Command& next) {
        check(controls.owner!=std::this_thread::get_id(),"simulation remained on render thread");
        check(next.serial==2 && dt>=0.,"worker received the wrong input");
        running.set_value();
        check(drawStarted.wait_for(5s)==std::future_status::ready,"no concurrent rendering");
        return next.serial;
    },[&] {
        check(active.wait_for(5s)==std::future_status::ready,"no concurrent simulation");
        check(first.input.serial==1 && !frames.prepared(),"worker modified the current slot");
        submitted.set_value();
    });
    check(timing.overlapMs>0. && timing.overlapMs<=timing.simulationMs,"invalid overlap measurement");
    const auto& second=frames.acquire(true,true,false);
    check(&first!=&second && frames.prepared() && *frames.prepared()==2 && controls.polls==2,
          "prefetched input was dropped or polled twice");

    unsigned draws=0,steps=0;
    for (unsigned i=0;i<512;++i) {
        frames.submit(pool,[&](double,const Command& cmd) {
            ++steps;
            return cmd.serial;
        },[&] { ++draws; });
        const auto& slot=frames.acquire(true,true,false);
        check(slot.input.serial==i+3 && frames.prepared() && *frames.prepared()==i+3,"frame reorder");
    }
    check(draws==512 && steps==512 && controls.polls==514,"input, simulation or draw count changed");

    const auto transition=[&](bool& edge) {
        edge=true;
        const auto before=controls.polls;
        frames.submit(pool,[&](double,const Command&) { return ++steps; },[&] { ++draws; });
        const auto& frame=frames.acquire(true,true,false);
        check(frame.input.serial==before+1 && !frames.prepared() && steps==512,"transition advanced gameplay");
    };
    auto& c=controls.pending;
    transition(c.quit); transition(c.lostFocus); transition(c.displayChanged); transition(c.ui.back);
    transition(c.ui.accept); transition(c.map); transition(c.recover); transition(c.service); transition(c.camera);
    transition(c.lights); transition(c.transmission); transition(c.screenshot);
    check(draws==524,"transition dropped a render");
}

void failures(rf::Jobs& pool) {
    Controls controls;
    Frames frames(controls);
    frames.acquire(true,true,false);
    bool caught=false;
    std::atomic<bool> done=false;
    try {
        frames.submit(pool,[&](double,const Command&) {
            std::this_thread::sleep_for(2ms);
            done.store(true);
            return 0u;
        },[]{ throw std::logic_error("render failure"); });
    } catch (const std::logic_error&) { caught=true; }
    check(caught && done.load(),"simulation outlived failing draw");
    frames.acquire(true,true,false);
    caught=false;
    try {
        frames.submit(pool,[](double,const Command&)->unsigned { throw std::logic_error("simulation failure"); },[]{});
    } catch (const std::logic_error&) { caught=true; }
    check(caught,"lost worker failure");
}
}

int main() try {
    rf::Jobs pool(1);
    exercise(pool);
    failures(pool);
    std::cout<<"Driving pipeline checks passed\n";
    return 0;
} catch (const std::exception& e) {
    std::cerr<<e.what()<<'\n';
    return 1;
}
