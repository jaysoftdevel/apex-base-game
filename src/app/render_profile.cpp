#include "render_samples.hpp"
#include "game.hpp"
#include "geometry.hpp"

#include <fstream>
#include <iomanip>
#include <iostream>
#include <sstream>

namespace relay::app {

void Game::captureRenderProfile(const std::filesystem::path& out) {
    std::filesystem::create_directories(out);
    scene_.prepare();
    if (platform_.window && !platform_.setVSync(false))
        throw std::runtime_error("Could not disable VSync for the render profile");
    scene_.setViewport(platform_.width,platform_.height);
    std::ofstream report(out/"profile.txt"),frames(out/"frames.csv");
    if (!report || !frames) throw std::runtime_error("Could not open the render profile");
    const auto write=[&](std::string_view line) { report<<line<<'\n'; std::cout<<line<<std::endl; };
    write("Apex Relay " APEX_RELAY_VERSION " / JSD "+std::string(gfx::Version));
    write(renderer_.capabilities().renderer+" / "+renderer_.capabilities().version);
    write(std::to_string(platform_.width)+" x "+std::to_string(platform_.height)+
        " output / fixed sampling / VSync off / 24 warm-up and 24 measured frames per scene");
    const bool software=platform_.graphicsDriver().isSoftware();
    if (software) write("Minimal graphics on the software renderer");
    RenderSamples::profileCsvHeader(frames);

    struct Shot {
        const char* name;
        unsigned from,to;
        float first,last;
        WeatherFrame weather;
        V3 cameraOffset;
        CarClass model;
        bool rayGeometry=false;
    };
    constexpr std::array shots{
        Shot{"foundry-sun",5,65,.18f,.79f,{Weather::Clear,122.,13.1f,.14f,0,.035f,0,{2,0,1}},
            {4.7f,3.6f,-8.4f},productionCar},
        Shot{"exchange-wet-night",12,277,.39f,.68f,{Weather::Showers,160.,20.55f,.74f,.24f,.16f,.94f,{1.1f,0,1.8f}},
            {3.8f,1.9f,-7.3f},productionCar,true},
        Shot{"lakeside-fog",97,145,.12f,.76f,{Weather::SeaFog,138.,6.43f,.49f,0,.75f,.34f,{.9f,0,1}},
            {3.5f,3.7f,-8.9f},productionCar},
        Shot{"workshop-lighting",0,0,0,1,{},{},productionCar}
    };
    constexpr unsigned samples=24;
    constexpr float dt=1.f/30.f;
    for (const auto& shot:shots) {
        const auto preset=software?GraphicsPreset::Minimal:GraphicsPreset::High;
        auto options=graphics(preset);
        options.renderer.gpuProfiling=true;
        options.renderer.gpuTargetHz=0;
        if (shot.rayGeometry && !software) {
            options.renderer.reflections=gfx::Quality::Low;
            options.renderer.worldRayReflections=true;
            options.streetReflections=StreetReflections::ScreenSpace;
        }
        scene_.setGraphics(options,preset);
        renderer_.setSettings(options.renderer);
        renderer_.resetHistory();
        scene_.cameraCut();
        effects_.clear();
        effects_.configure(options.particles,options.decals,software);

        const auto* road=shot.from==shot.to?nullptr:&cityLayout().streetBetween(shot.from,shot.to);
        if (road) {
            const float length=(shot.last-shot.first)*road->length;
            scene_.warmCity(road->at((shot.first+shot.last)*.5f*road->length),130.f+length*.5f);
        }
        Race actor(layout_,shot.model,{},road?road->at(road->length*shot.first):V3{},
            road?road->heading(road->length*shot.first,true):V3{0,0,1});
        const auto draw=[&](float progress,float time) {
            if (!road) {
                const float yaw=rf::mix(.47f,1.63f,progress);
                const V3 target{0,.92f,.12f},eye=target+rf::rotate({4.8f,1.12f,4.7f},yaw);
                const gfx::Camera camera{eye,rf::normalized(target-eye),44.f,.055f,std::nullopt};
                scene_.previewGarage(camera,target,time,dt);
            } else {
                const float station=rf::mix(shot.first,shot.last,progress)*road->length;
                auto base=road->at(station,road->laneCenter(true,0));
                base.y=layout_.elevation(base.x,base.z);
                const V3 forward=road->heading(station,true),up{0,1,0};
                const V3 right=rf::cross(forward,up);
                auto& car=actor.racers.front().vehicle;
                car.place(actor.world(),base,forward);
                car.settleWheelContacts(actor.terrain());
                car.state.velocity=forward*18.f;car.speed=18.f;car.rpm=car.spec().redline*.58f;car.gear=3;
                for (unsigned i=0;i<car.wheels.size();++i)
                    car.wheels[i].angle=station/car.spec().radius(i<2);
                auto weather=shot.weather;
                weather.seconds+=time;
                actor.setWeather(weather);
                effects_.update(actor,{},dt);
                const auto eye=base+right*shot.cameraOffset.x+up*shot.cameraOffset.y+forward*shot.cameraOffset.z;
                const auto aim=base+forward*(shot.rayGeometry?13.f:10.f)+up*.52f;
                const gfx::Camera camera{eye,rf::normalized(aim-eye),50.f,.06f,std::nullopt};
                scene_.race(actor,effects_,CameraView::Chase,1.f,dt,{},&camera);
            }
            renderer_.end();
        };
        for (unsigned i=0;i<samples;++i) {
            draw(0.f,float(i)*dt);
            renderer_.waitForGpu();
        }
        RenderSamples values;
        for (unsigned i=0;i<samples;++i) {
            const auto start=Clock::now();
            draw(float(i)/float(samples-1),float(samples+i)*dt);
            renderer_.waitForGpu();
            const auto renderTime=Clock::now()-start;
            if (i==samples/2) {
                renderer_.check();
                renderer_.screenshot(out/(std::string(shot.name)+".ppm"));
            }
            const auto beforePresent=Clock::now();
            platform_.present();
            const double wall=std::chrono::duration<double>(renderTime+(Clock::now()-beforePresent)).count();
            values.add(wall,renderer_.statistics());
            RenderSamples::profileCsvFrame(frames,shot.name,i,wall,renderer_.statistics());
        }
        if (shot.rayGeometry && renderer_.settings().effective.worldRayReflections &&
            !renderer_.statistics().worldReflectionTracing)
            throw std::runtime_error("The wet-city profile did not exercise the reflection geometry");
        write("");
        write(shot.name);
        for (const auto& line:values.results()) write(line);
        write(values.residency());
    }
    const auto& cache=renderer_.shaderCacheStatistics();
    write("Shader programs, compiled "+std::to_string(cache.compiled)+" / restored "+std::to_string(cache.loaded)+
        " / compressed "+std::to_string(cache.compressedPrograms)+" / binary bytes "+std::to_string(cache.binaryBytes)+
        " / cache bytes "+std::to_string(cache.cacheBytes));
    if (!report || !frames) throw std::runtime_error("Could not write the render profile");
}

} // namespace relay::app
