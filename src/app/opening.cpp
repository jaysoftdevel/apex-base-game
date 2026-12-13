#include "game.hpp"
#include "load_progress.hpp"
#include "loading_screen.hpp"
#include "scene/opening_stage.hpp"

#include <algorithm>
#include <cmath>
#include <iostream>

namespace relay::app {
namespace {

constexpr std::array cuts{0.f,3.35f,6.65f,10.8f,16.3f,21.2f,25.25f,opening::lengthSeconds};
constexpr unsigned lastShot=unsigned(cuts.size()-2);

float smooth(float low,float high,float value) {
    const float t=rf::clamp((value-low)/(high-low));
    return t*t*(3.f-2.f*t);
}

bool skipOpening(rf::Platform& platform) {
    pollLoadEvents(platform);
    if (!platform.window) return false;
    SDL_Event event{};
    bool skip=false;
    while (SDL_PeepEvents(&event,1,2,vl::sdl::keyDown,vl::sdl::keyDown)>0) {
        const auto key=event.key.keysym.scancode;
        if (!event.key.repeat && (key==vl::sdl::key::enter || key==vl::sdl::key::esc || key==sdl::keypadEnter))
            skip=true;
    }
    return skip;
}

struct CameraShot {
    gfx::Camera camera;
    V3 target;
};

CameraShot openingCamera(unsigned shot,float seconds) {
    const float u=smooth(cuts[shot],cuts[shot+1],seconds);
    const auto car=opening::racePosition(seconds,0);
    const V3 up{0,1,0};
    V3 eye{},target{};
    float lens=38.f;
    switch (shot) {
    case 0:
        eye=rf::mix(V3{-5.80f,1.42f,5.51f},V3{-3.68f,1.09f,4.63f},u);
        target={0,.73f,.23f};
        lens=35.5f;
        break;
    case 1:
        eye=rf::mix(V3{5.40f,2.14f,-4.28f},V3{3.38f,1.51f,-3.69f},u);
        target=rf::mix(V3{.1f,.88f,-.27f},V3{.16f,.74f,-.57f},u);
        lens=39.f;
        break;
    case 2:
        eye=car.position-car.right*rf::mix(8.7f,6.6f,u)+car.forward*rf::mix(8.8f,6.2f,u)+up*rf::mix(2.40f,1.62f,u);
        target=car.position-car.forward*2.9f-car.right*3.0f+up*.61f;
        lens=47.f;
        break;
    case 3:
        eye=car.position-car.forward*rf::mix(8.15f,6.65f,u)+car.right*rf::mix(.07f,-1.25f,u)+up*1.67f;
        target=car.position+car.forward*4.4f-car.right*.9f+up*.89f;
        lens=47.f;
        break;
    case 4: {
        const auto marker=opening::racePosition(18.9f,0);
        eye=marker.position-marker.right*10.4f+marker.forward*2.9f+up*2.15f+up*(u*.86f);
        target=car.position-car.right*.8f+up*.75f;
        lens=42.f;
        break;
    }
    case 5:
        eye=car.position+car.forward*rf::mix(13.9f,8.5f,u)-car.right*rf::mix(4.5f,2.1f,u)+up*rf::mix(3.55f,1.28f,u);
        target=car.position-car.forward*2.1f-car.right*1.3f+up*.66f;
        lens=42.f;
        break;
    default:
        eye=car.position-car.forward*rf::mix(8.9f,24.f,u)+car.right*rf::mix(.8f,6.3f,u)+up*rf::mix(3.1f,13.2f,u);
        target=car.position+car.forward*rf::mix(5.1f,15.f,u)-car.right*2.2f+up*1.29f;
        lens=45.f;
        break;
    }
    return {{eye,rf::normalized(target-eye),lens,.07f,std::nullopt},target};
}

gfx::GraphicsSettings openingGraphics(const rf::Platform& platform,PerformanceTier tier) {
    const bool software=tier==PerformanceTier::Software;
    auto settings=software?gfx::GraphicsSettings::minimal():
        tier==PerformanceTier::Accelerated?gfx::GraphicsSettings::high():gfx::GraphicsSettings::balanced();
    const float pixels=float(std::max(1,platform.width))*float(std::max(1,platform.height));
    const float budget=software?512.f*288.f:1920.f*1080.f;
    settings.renderScale=std::clamp(std::sqrt(budget/pixels),.32f,1.f);
    settings.viewDistance=software?158.f:304.f;
    settings.antiAliasing=software?gfx::AntiAliasing::FXAA:gfx::AntiAliasing::TAA;
    settings.bloom=software?gfx::Quality::Low:gfx::Quality::High;
    settings.bloomThreshold=.98f;
    settings.bloomStrength=.11f;
    settings.reflections=software?gfx::Quality::Off:gfx::Quality::Medium;
    settings.shadows=software?gfx::Quality::Low:gfx::Quality::Medium;
    settings.motionBlur=software?gfx::Quality::Off:gfx::Quality::Medium;
    settings.depthOfField=software?gfx::Quality::Off:gfx::Quality::Low;
    settings.motionBlurStrength=.29f;
    settings.volumetricFog=gfx::Quality::Off;
    settings.autoExposure=false;
    settings.worldRayReflections=settings.worldRayShadows=false;
    settings.frameInterpolation=false;
    settings.localExposure=0.f;
    settings.vignette=.13f;
    return settings;
}

VehicleAudioPhysics engineSource(CarClass model,const opening::RacePosition& car,float seconds,unsigned lane) {
    const auto& spec=carSpec(model);
    const float progress=rf::clamp(car.speed/40.f);
    const int gear=1+int(car.speed/11.2f);
    const float shift=1.f-smooth(0.f,1.5f,std::fmod(car.speed,11.2f));
    VehicleAudioPhysics audio;
    audio.position=car.position-car.forward*(spec.length*.43f)+V3{0,.20f,0};
    audio.inductionOffset=car.forward*(spec.length*.56f);
    audio.velocity=car.forward*car.speed;
    audio.profile=unsigned(model);
    audio.identity=lane+1u;
    audio.idleRpm=spec.idle;
    audio.rpm=rf::mix(spec.idle+125.f*std::sin(seconds*2.2f),spec.redline*.94f,
        std::max(progress*.61f,smooth(0.f,10.2f,std::fmod(car.speed,11.2f))));
    audio.load=rf::mix(.13f,.89f,smooth(0.f,4.5f,car.speed));
    audio.throttle=audio.load;
    audio.gear=gear;
    audio.shift=gear>1?shift:0.f;
    audio.boost=spec.turbo?progress*.85f:0.f;
    audio.engineGain=lane==0?1.f:.72f;
    return audio;
}

class Opening {
public:
    Opening(gfx::Renderer& renderer,Scene& scene,Interface& ui,RacingAudio& audio,CarClass hero,
            unsigned detail,bool software)
        : renderer_(renderer),scene_(scene),ui_(ui),audio_(audio),stage_(renderer),detail_(detail),software_(software),
          models_{hero,hero==CarClass::ArgentX10?CarClass::VeloraGt:CarClass::ArgentX10,
                  hero==CarClass::Ironwood57?CarClass::MeridianR6:CarClass::Ironwood57} {}

    bool prepare(const std::filesystem::path& assets,LoadingScreen* loading) {
        const auto step=[&](std::string_view phase,float completion) {
            if (!loading) return true;
            loading->update(phase,completion);
            return !loading->skipRequested();
        };
        if (!step("Preparing the opening workshop",.95f)) return false;
        scene_.preparePreviewRoom(WorkshopRoom::Body);
        if (!step("Preparing the opening race",.965f)) return false;
        stage_.prepare(assets);
        for (auto model:models_) {
            if (!step("Loading the opening grid",.98f)) return false;
            (void)scene_.vehicleArt(model);
        }
        spray_.reserve(96);
        return true;
    }

    void frame(float seconds,float dt,float volume,bool live) {
        const auto shot=unsigned(std::clamp(std::upper_bound(cuts.begin(),cuts.end(),seconds)-cuts.begin()-1,
                                            std::ptrdiff_t{},std::ptrdiff_t(lastShot)));
        const auto camera=openingCamera(shot,seconds);
        const bool changed=shot!=lastShot_;
        if (changed) {
            renderer_.resetHistory(false);
            audio_.resetListener();
            lastShot_=shot;
        }
        std::array<VehicleAudioPhysics,3> sounds;
        if (shot<2u) {
            const auto room=shot==0u?WorkshopRoom::Performance:WorkshopRoom::Body;
            scene_.previewGarage(camera.camera,camera.target,seconds,dt,models_[0],room,smooth(1.2f,1.68f,seconds));
            const opening::RacePosition parked{{0,0,0},{0,0,1},{1,0,0}};
            sounds[0]=engineSource(models_[0],parked,seconds,0);
            sounds[0].rpm+=410.f*std::pow(.5f+.5f*std::sin(seconds*2.3f),2.f);
        } else {
            renderer_.begin(camera.camera,stage_.environment(seconds,dt,
                renderer_.settings().effective.reflections>=gfx::Quality::Medium));
            stage_.draw(camera.camera,seconds);
            spray_.clear();
            for (unsigned lane=0;lane<models_.size();++lane) {
                const auto car=opening::racePosition(seconds,lane);
                sounds[lane]=engineSource(models_[lane],car,seconds,lane);
                drawCar(camera.camera,car,sounds[lane],lane,seconds,changed);
            }
            renderer_.particles(spray_);
        }
        if (live) {
            const auto right=rf::normalized(rf::cross(camera.camera.direction,{0,1,0}));
            audio_.openingAudio(dt,camera.camera.position,right,std::span(sounds).first(shot<2u?1u:sounds.size()),volume,shot>=2u);
            for (const float beat:{7.20f,8.0f,8.8f,opening::releaseSeconds})
                if (previousTime_<beat && seconds>=beat && seconds-beat<.28f) audio_.cue(beat==opening::releaseSeconds);
        }
        const float chapterFade=1.f-std::min(smooth(cuts[shot],cuts[shot]+.26f,seconds),
            1.f-smooth(cuts[shot+1]-.27f,cuts[shot+1],seconds));
        ui_.openingTitles(seconds,smooth(25.45f,26.50f,seconds),chapterFade,live);
        renderer_.end();
        previousTime_=seconds;
    }

private:
    void drawCar(const gfx::Camera& camera,const opening::RacePosition& car,const VehicleAudioPhysics& audio,
                 unsigned lane,float seconds,bool preload) {
        auto& art=scene_.vehicleArt(models_[lane]);
        const auto& spec=carSpec(models_[lane]);
        const auto pose=objectBasis(car.position+V3{0,spec.ride,0}+car.forward*spec.massCenter(),car.yaw);
        const float distance=rf::length(camera.position-car.position);
        std::array<Wheel,4> wheels{};
        for (unsigned i=0;i<wheels.size();++i) {
            const bool front=i<2;
            wheels[i].springLength=spec.ride+wheelMountHeight-spec.radius(front);
            wheels[i].angle=car.travel/spec.radius(front);
            wheels[i].steer=front?car.steering:0.f;
        }
        VehicleLook look{spec.color};
        look.headlight=.54f;
        look.brake=seconds<opening::releaseSeconds?.36f:0.f;
        look.wetness=.65f;
        look.steering=car.steering;
        look.speed=car.speed;
        look.rpm=audio.rpm;
        if (preload) art.preloadParked(distance,detail_);
        const auto lod=art.draw(pose,look,wheels,distance,480000u+lane*2048u,lane==0,detail_);
        for (unsigned side=0;side<2;++side) {
            const auto& projector=art.lamp(VehicleLampKind::Head,side,lod);
            auto head=gfx::spotLightLumens(rf::transformPoint(pose,projector.position),
                car.forward+V3{0,-.081f,0},260.f,55.f,.17f,.44f,art.headlightTint());
            head.sourceRadiusMetres=projector.radius();
            head.sourceSpan=rf::transformVector(pose,projector.span);
            head.sourceCrossSpan=rf::transformVector(pose,projector.crossSpan);
            head.contactShadowReach=0.f;
            head.castShadow=!software_ && lane==0;
            head.shadowId=580000u+lane*8u+side;
            head.lensFlare=software_?0.f:.012f;
            renderer_.light(head);
            const auto& reflector=art.lamp(VehicleLampKind::Tail,side,lod);
            auto tail=gfx::spotLightLumens(rf::transformPoint(pose,reflector.position),
                car.forward*-1.f+V3{0,-.44f,0},1.6f+6.6f*look.brake,4.4f,.46f,1.11f,{1.f,.063f,.026f,1.f});
            tail.sourceRadiusMetres=reflector.radius();
            tail.contactShadowReach=0.f;
            renderer_.light(tail);
        }
        if (car.speed<5.f) return;
        const unsigned count=software_?8u:24u;
        for (unsigned i=0;i<count;++i) {
            const float p=seconds*2.3f+float(i)/float(count);
            const float age=p-std::floor(p), spread=random01(83u*lane+7u*i)-.5f;
            const auto wake=opening::racePosition(seconds-age*.35f,lane);
            const float halfTrack=spec.track(false)*.5f;
            const auto source=wake.position-wake.forward*(spec.wheelbase*.51f+.38f)+
                wake.right*((i%2u?halfTrack:-halfTrack)+spread*.99f*age)+V3{0,.06f+.59f*age,0};
            spray_.push_back({source,wake.forward*(-2.6f),{.36f,.51f,.72f,.14f*(1.f-age)},
                .14f+age*.42f,spread,1.2f,.74f,age,gfx::ParticleStyle::WaterMist,{}});
        }
    }

    gfx::Renderer& renderer_;
    Scene& scene_;
    Interface& ui_;
    RacingAudio& audio_;
    opening::Stage stage_;
    unsigned detail_;
    bool software_;
    std::array<CarClass,3> models_;
    std::vector<gfx::ParticleSprite> spray_;
    unsigned lastShot_=~0u;
    float previousTime_{};
};

} // namespace

void Game::showOpening(LoadingScreen* loading,const std::filesystem::path& capture) {
    if (loading && (loading->skipRequested() || skipOpening(platform_))) return;
    const auto tier=menu_.graphicsTier;
    const bool software=tier==PerformanceTier::Software;
    auto settings=openingGraphics(platform_,tier);
    auto geometry=menu_.graphics;
    geometry.geometry=software?1u:3u;
    scene_.setGraphics(geometry);
    renderer_.setSettings(settings);
    if (platform_.window) platform_.setVSync(true);
    const float volume=audioGain(menu_.audio.game);
    audio_.beginRace(volume);
    const auto restore=[&] {
        if (platform_.window) platform_.setVSync(menu_.vsync);
        audio_.silence(volume);
        scene_.cameraCut();
        setGraphics();
    };
    try {
        const auto hero=menu_.careerMode && careerSaveReady_?career_.active():menu_.model;
        Opening film(renderer_,scene_,ui_,audio_,hero,geometry.geometry,software);
        if (!film.prepare(rf::executableDirectory()/"assets",loading)) {
            restore();
            return;
        }
        if (!capture.empty()) {
            std::filesystem::create_directories(capture);
            constexpr std::array samples{1.8f,4.5f,8.0f,11.7f,12.15f,15.2f,18.3f,22.3f,27.7f};
            for (std::size_t i=0;i<samples.size();++i) {
                film.frame(samples[i],1.f/60.f,volume,false);
                renderer_.screenshot(capture/("opening-"+std::to_string(i+1u)+".ppm"));
            }
            renderer_.check();
        } else {
            auto previous=Clock::now();
            float elapsed=0.f,smoothed=1.f/60.f;
            auto adjustAfter=previous+std::chrono::milliseconds(1700);
            const float budget=software?1.f/24.f:1.f/55.f;
            for (;;) {
                if (skipOpening(platform_)) break;
                const auto now=Clock::now();
                platform_.dimensions();
                if (platform_.width<=0 || platform_.height<=0) {
                    previous=now;
                    SDL_Delay(16);
                    continue;
                }
                const float interval=std::chrono::duration<float>(now-previous).count();
                elapsed+=std::min(interval,.24f);
                if (elapsed>=opening::lengthSeconds) break;
                const float dt=std::clamp(interval,.001f,.12f);
                previous=now;
                smoothed=rf::mix(smoothed,dt,.13f);
                if (now>=adjustAfter && smoothed>budget*1.30f && settings.renderScale>.33f) {
                    settings.renderScale=std::max(.32f,settings.renderScale*.84f);
                    renderer_.setSettings(settings);
                    renderer_.resetHistory(false);
                    adjustAfter=now+std::chrono::milliseconds(1500);
                }
                film.frame(elapsed,dt,volume,true);
                platform_.present();
                const float cost=std::chrono::duration<float>(Clock::now()-now).count();
                if (budget-cost>.002f) SDL_Delay(static_cast<unsigned>((budget-cost)*1000.f));
            }
        }
    } catch (const std::runtime_error& error) {
        restore();
        if (!loading) throw;
        std::clog<<"Apex Relay opening: "<<error.what()<<'\n';
        return;
    }
    restore();
}

} // namespace relay::app
