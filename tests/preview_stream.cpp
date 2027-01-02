#include "loading_cinema.hpp"
#include "scene/vehicle_job.hpp"
#include <jsd/texture_build_cache.hpp>
#include <filesystem>
#include <fstream>
#include <vector>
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
void slowAnimationClock() {
    for (bool benchmark:{false,true}) {
        relay::LoadingClock clock;
        auto now=Clock::time_point{};
        require(clock.sample(now),"Missing first preview frame");
        for (int cycle=0;cycle<40;++cycle) {
            for (auto period:{50ms,100ms}) {
                clock.presented(now+period-16ms,benchmark);
                now+=period;
                require(clock.sample(now),"Missed a slow preview frame");
            }
        }
        require(std::abs(clock.elapsed-relay::LoadingShot::interval)<.001f,
                "Rendering below 30 fps stretched the loading shot");
        now+=150ms;
        require(clock.sample(now) && clock.delta<=.1f,"Slow preview exceeded the lens step");
        now+=2s;
        require(clock.sample(now) && clock.delta<=1.f/30.f,"Preview jumped after a pause");
        require(!clock.sample(now+1ms) && clock.sample(now+50ms) &&
                std::abs(clock.delta-.05f)<.001f,"Preview caught up after a pause");
    }
}
void loadingBudget() {
    relay::LoadingClock clock;
    auto start=Clock::time_point{};
    require(clock.sample(start),"Missing initial loading frame");
    clock.presented(start+2ms);
    require(clock.sample(start+17ms),"Fast presentation lost a refresh");
    clock.presented(start+42ms);
    require(!clock.sample(start+43ms) && clock.sample(start+48ms),"Slow presentation starved uploads");
    clock.presented(start+73ms);
    require(clock.sample(start+74ms,true),"Capture blocked by upload budget");
    relay::LoadingClock benchmark;
    require(benchmark.sample(start),"Missing first benchmark frame");
    benchmark.presented(start+2ms,true);
    require(benchmark.sample(start+17ms),"Fast benchmark preview lost a refresh");
    benchmark.presented(start+67ms,true);
    require(!benchmark.sample(start+73ms) && benchmark.sample(start+83ms),
            "Slow benchmark preview did not yield a bounded upload window");
    benchmark.presented(start+108ms,true);
    require(benchmark.sample(start+109ms,true),"Benchmark capture blocked by upload budget");
}
void cacheIntegrity() {
    namespace fs=std::filesystem;
    using jsd::texture_build::Slot;
    using Buffers=std::vector<std::vector<unsigned char>>;
    const auto dir=fs::temp_directory_path()/("relay-preview-"+std::to_string(Clock::now().time_since_epoch().count()));
    if (fs::space(dir.parent_path()).available<(257ull<<20)) return;
    require(fs::create_directory(dir),"Could not create scratch cache");
    struct Cleanup {
        fs::path path;
        ~Cleanup(){ std::error_code ec; fs::remove_all(path,ec); }
    } cleanup{dir};
    const Buffers source{{1,2,3,4,5,6,7,8,9},{35,70,105,140}};
    Buffers output{std::vector<unsigned char>(9),std::vector<unsigned char>(4)};
    Slot slot(dir,"test",{1,2,3,4});
    require(!slot.load(output),"Unexpected hit on empty cache");
    slot.save(source);
    require(slot.load(output) && output==source,"Cache changed a texture channel");
    require(!Slot(dir,"test",{1,2,3,5}).load(output),"Accepted an obsolete cache key");
    const auto path=dir/"test.bin";
    {
        std::fstream f(path,std::ios::binary|std::ios::in|std::ios::out);
        f.seekp(sizeof(jsd::texture_build::Key));
        f.put('x');
    }
    require(!slot.load(output),"Accepted corrupt texture");
    slot.save(source);
    require(slot.load(output) && output==source,"Could not replace invalid data");
    fs::resize_file(path,fs::file_size(path)-1);
    require(!slot.load(output),"Accepted incomplete texture");
    require(!Slot({},"disabled",{1,2,3,4}).load(output),"Disabled cache returned data");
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
    slowAnimationClock();
    loadingBudget();
    cacheIntegrity();
    previewJobs();
    std::cout<<"Preview handoff, cancellation, failure, shutdown, loading clock and cache integrity passed\n";
    return 0;
} catch (const std::exception& e) {
    std::cerr<<e.what()<<'\n';
    return 1;
}
