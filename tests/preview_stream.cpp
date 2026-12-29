#include "loading_cinema.hpp"
#include "scene/vehicle_job.hpp"
#include <iostream>
#include <stdexcept>
#include <string_view>
#include <thread>
#include <chrono>
#include <memory>

namespace {
using namespace std::chrono_literals;
using Clock=std::chrono::steady_clock;
using Job=relay::scene_detail::VehicleJob<int>;
using Upload=jsd::RigidUpload;
void require(bool ok,const char* message) {
    if (!ok) throw std::runtime_error(message);
}
template<class Execute>
void finish(Job& job,Execute submit) {
    const auto end=Clock::now()+5s;
    while (!job.service(Clock::now()+2ms,submit,true))
        require(Clock::now()<end,"Preview stopped making progress");
}
void animationClock() {
    relay::LoadingClock clock;
    auto start=Clock::time_point{};
    auto last=start-1s;
    int frames=0;
    for (int step=0;step<1000;++step) {
        auto now=start+std::chrono::milliseconds(step);
        if (!clock.sample(now)) continue;
        require(now-last>=15ms,"Duplicate animation frame");
        ++frames;
        last=now;
    }
    require(frames==60,"Expected 60 frames for a 1 ms polling interval");
    require(clock.sample(start+3s) && clock.delta<=1.f/30.f,"Animation jumped on late frame");
    require(!clock.sample(start+3001ms) && clock.sample(start+3002ms,true),"Failed forced capture");
    require(!clock.sample(start+3003ms),"Catch-up burst after capture");
}
void previewJobs() {
    const auto owner=std::this_thread::get_id();
    auto execute=[&](Upload::Task task) {
        require(std::this_thread::get_id()==owner && !Upload::active(),"Wrong renderer thread");
        task();
        return true;
    };
    int commands=0;
    Job successful([&]{
        require(Upload::active() && std::this_thread::get_id()!=owner,"Wrong decoder thread");
        auto result=std::make_unique<int>(0);
        Upload::run([&]{++commands; *result=40;});
        Upload::run([&]{++commands; *result+=2;},Upload::Kind::Stage);
        return result;
    });
    bool deferred=false;
    finish(successful,[&](Upload::Task task){
        if (task.kind==Upload::Kind::Stage && !deferred) {
            deferred=true;
            return false;
        }
        return execute(task);
    });
    auto result=successful.take();
    require(result && *result==42 && commands==2 && deferred,"Lost or repeated a staged resource");
    for (int cycle=0;cycle<64;++cycle) {
        int live=0;
        Job obsolete([&]{
            Upload::run([&]{++live;});
            try {
                if (cycle%2==0) Upload::checkpoint();
                Upload::run([&]{++live;},Upload::Kind::Stage);
                return std::make_unique<int>(123);
            } catch (...) {
                Upload::run([&]{--live;},Upload::Kind::Release);
                throw;
            }
        });
        finish(obsolete,[&](Upload::Task task){
            execute(task);
            if (task.kind==Upload::Kind::Create) obsolete.cancel();
            return true;
        });
        require(!obsolete.take() && !live,"A cancelled model leaked or was published");
    }
    for (const bool onOwner:{false,true}) {
        Job failing([&]()->std::unique_ptr<int>{
            if (onOwner) Upload::run([]{throw std::invalid_argument("GPU");});
            throw std::invalid_argument("CPU");
        });
        finish(failing,execute);
        bool surfaced=false;
        try { auto unused=failing.take(); }
        catch (const std::invalid_argument& e) { surfaced=std::string_view(e.what())==(onOwner?"GPU":"CPU"); }
        require(surfaced,"Load error did not propagate");
    }
    // Exit while a command is pending. Destruction must keep servicing releases.
    int disposed=0;
    {
        Job shutdown([&]{
            Upload::run([&]{++disposed;},Upload::Kind::Release);
            return std::make_unique<int>(0);
        });
    }
    require(disposed==1,"Shutdown skipped a pending release");
}
}
int main() try {
    animationClock();
    previewJobs();
    std::cout<<"Preview handoff, cancellation, failure, shutdown and loading clock passed\n";
    return 0;
} catch (const std::exception& e) {
    std::cerr<<e.what()<<'\n';
    return 1;
}
