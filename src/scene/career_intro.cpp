#include "career_intro_detail.hpp"
#include "scene.hpp"

#include <jsd/assets.hpp>
#include <frontier/platform.hpp>
#include <iostream>

namespace relay::career_intro {

namespace {

using scene_detail::smooth;

constexpr std::array cuts{0.f,1.65f,3.3f,6.8f,9.3f,11.1f,13.65f,15.2f,18.1f,21.5f,
    notebookCut,garageCut,30.05f,durationSeconds};

struct Shot {
    Room room;
    V3 eyeFrom,eyeTo,lookFrom,lookTo;
    float focalMillimetres, fNumber;
};

constexpr std::array shots{
    Shot{Room::Bedroom,{-1.07f,1.71f,-1.30f},{-1.30f,1.68f,-1.47f},
         {-2.95f,1.07f,-3.35f},{-2.95f,1.02f,-3.35f},27.f,5.6f},
    Shot{Room::Bedroom,{-2.31f,1.16f,-3.73f},{-2.29f,1.20f,-3.81f},
         {-2.96f,.82f,-3.20f},{-2.79f,.97f,-3.02f},40.f,3.7f},
    Shot{Room::Bedroom,{-1.29f,1.29f,-3.72f},{-.96f,1.38f,-3.51f},
         {-2.68f,.96f,-2.70f},{-2.06f,1.14f,-2.13f},27.f,4.0f},
    Shot{Room::Bedroom,{-3.38f,1.71f,-.89f},{-2.66f,1.63f,-1.05f},
         {-2.04f,1.19f,-1.72f},{-.76f,1.15f,-.54f},23.f,4.0f},
    Shot{Room::Bath,{2.65f,1.54f,-3.69f},{2.56f,1.52f,-3.66f},
         {1.02f,1.20f,-.92f},{1.17f,1.24f,-2.82f},24.f,4.0f},
    Shot{Room::Bath,{2.34f,1.34f,-2.79f},{2.18f,1.29f,-2.89f},
         {1.32f,1.23f,-3.63f},{1.32f,1.11f,-3.63f},39.f,3.3f},
    Shot{Room::Bath,{1.96f,1.28f,-3.42f},{1.95f,1.24f,-3.45f},
         {1.32f,1.035f,-3.73f},{1.32f,.987f,-3.76f},39.f,5.6f},
    Shot{Room::Bath,{2.82f,1.58f,-2.92f},{2.60f,1.57f,-2.99f},
         {1.16f,1.22f,-2.16f},{.93f,1.19f,-.68f},25.f,4.5f},
    Shot{Room::Kitchen,{-1.18f,1.59f,2.26f},{-.58f,1.48f,3.08f},
         {1.02f,1.14f,.70f},{1.04f,1.11f,3.12f},23.f,4.f},
    Shot{Room::Kitchen,{2.25f,1.31f,1.91f},{2.02f,1.28f,1.98f},
         {1.04f,1.05f,3.13f},{1.10f,1.04f,3.07f},36.f,4.f},
    Shot{Room::Kitchen,{1.89f,1.53f,2.89f},{1.78f,1.47f,2.88f},
         {notebook.x-.035f,notebook.y+.013f,notebook.z+.07f},
         {notebook.x-.025f,notebook.y+.013f,notebook.z+.06f},25.f,8.f},
    Shot{Room::Garage,{-7.82f,1.95f,11.94f},{-5.70f,1.72f,9.04f},
         {1.92f,1.26f,2.35f},{.93f,1.03f,2.57f},25.f,5.6f},
    Shot{Room::Garage,{2.20f,1.30f,5.08f},{2.57f,1.13f,4.67f},
         {-.81f,.91f,1.18f},{-.75f,.83f,.83f},26.f,5.2f},
};
static_assert(shots.size()+1u==cuts.size());

unsigned shotAt(float seconds) {
    return unsigned(std::clamp(std::upper_bound(cuts.begin(),cuts.end(),seconds)-cuts.begin()-1,
        std::ptrdiff_t{},std::ptrdiff_t(shots.size()-1u)));
}

gfx::Camera cameraFor(unsigned shot,float seconds,float aspect) {
    const auto& frame=shots[shot];
    const float t=smooth(cuts[shot],cuts[shot+1u],seconds);
    auto eye=rf::mix(frame.eyeFrom,frame.eyeTo,t);
    eye+=V3{.008f*std::sin(seconds*2.7f),.005f*std::sin(seconds*3.1f),.007f*std::cos(seconds*2.8f)};
    const auto target=shot==3u?actorPosition(seconds)+V3{0,.26f,0}:rf::mix(frame.lookFrom,frame.lookTo,t);
    const auto forward=rf::normalized(target-eye);
    gfx::CameraOptics optics;
    optics.sensorHeightMetres=.024f*std::clamp((16.f/9.f)/std::max(aspect,.58f),1.f,1.55f);
    optics.focalLengthMetres=frame.focalMillimetres*.001f;
    optics.focusDistanceMetres=rf::distance(eye,target);
    optics.fNumber=frame.fNumber;
    optics.shutterSeconds=1.f/75.f;
    gfx::Camera camera{eye,forward,optics.verticalFovDegrees(),.032f,optics};
    return camera;
}

gfx::Environment environment(float seconds,float dt,Room room,gfx::EnvironmentId daylight) {
    const bool exterior=room==Room::Garage;
    gfx::Environment env;
    env.image=daylight;
    env.imageBackgroundWeight=0.f;
    env.imageLightingWeight=exterior?.70f:.32f;
    env.skyColor={.49f,.65f,.82f,1};
    env.groundColor=exterior?Color{.23f,.27f,.20f,1}:Color{.34f,.32f,.29f,1};
    env.sunDirection=rf::normalized(V3{-.54f,.30f,room==Room::Bedroom || room==Room::Bath?-.78f:.78f});
    env.sunColor={1.f,.80f,.62f,1};
    env.sunIntensity=exterior?1.58f:.91f;
    env.ambientIntensity=exterior?.58f:.55f;
    env.shadowDistance=exterior?78.f:15.f;
    env.contactShadows=true;
    env.fogDensity=0.f;
    env.atmosphere.enabled=true;
    env.atmosphere.time=seconds;
    env.atmosphere.turbidity=2.24f;
    env.atmosphere.clouds=exterior?gfx::Quality::Low:gfx::Quality::Off;
    env.atmosphere.cloudCoverage=.29f;
    if (exterior) {
        env.aerial.extinctionPerMetre=.0029f;
        env.aerial.scaleHeightMetres=4.8f;
        env.aerial.albedo={.81f,.82f,.83f,1};
    }
    env.deltaSeconds=dt;
    env.bloomScale=.67f;
    env.motionBlurScale=.63f;
    return env;
}

class FilmGrade {
public:
    explicit FilmGrade(gfx::Renderer& renderer):renderer_(renderer),saved_(renderer.settings().requested) {
        auto grade=saved_;
        grade.toneMapper=gfx::ToneMapper::Filmic;
        grade.depthOfField=std::max(grade.depthOfField,gfx::Quality::Low);
        grade.maximumBlur=std::clamp(grade.maximumBlur,5.f,9.f);
        grade.autoFocus=false;
        grade.autoExposure=false;
        grade.exposureCompensation=.25f;
        grade.contrast=1.025f;
        grade.saturation=.96f;
        grade.temperature=.005f;
        grade.vignette=.12f;
        grade.motionBlur=std::max(grade.motionBlur,gfx::Quality::Low);
        grade.motionBlurStrength=.29f;
        grade.sharpening=.08f;
        grade.frameInterpolation=false;
        if (grade.shadows>=gfx::Quality::Medium) {
            grade.subsurfaceScattering=std::max(grade.subsurfaceScattering,gfx::Quality::Low);
            grade.ambientOcclusion=std::max(grade.ambientOcclusion,gfx::Quality::Low);
        }
        try { renderer_.setSettings(grade); }
        catch (...) {
            restore();
            throw;
        }
    }
    ~FilmGrade() { restore(); }
    FilmGrade(const FilmGrade&)=delete;
    FilmGrade& operator=(const FilmGrade&)=delete;

private:
    void restore() noexcept {
        try { renderer_.setSettings(saved_); }
        catch (...) { std::cerr<<"Could not restore the graphics settings from the career opening\n"; }
    }

    gfx::Renderer& renderer_;
    gfx::GraphicsSettings saved_;
};

} // namespace

std::string_view chapter(float seconds) {
    if (seconds<9.3f) return "Moorland / 06:12";
    if (seconds<15.2f) return "A quiet morning";
    if (seconds<garageCut) return "The first morning";
    return "Moorland Safehouse / 06:34";
}

Assets::~Assets() {
    for (auto item:meshes_) renderer_.destroyMesh(item);
    for (auto item:textures_) renderer_.destroyTexture(item);
    if (daylight_.value) renderer_.destroyEnvironment(daylight_);
}

gfx::MeshId Assets::mesh(const Mesh& data) {
    auto indexed=gfx::indexTriangleSoup(data);
    meshes_.push_back(renderer_.createIndexedMesh(indexed.vertices,indexed.indices));
    return meshes_.back();
}

gfx::TextureId Assets::texture(int width,int height,std::span<const unsigned char> rgba,bool srgb) {
    textures_.push_back(renderer_.createTexture(width,height,rgba,srgb));
    return textures_.back();
}

gfx::EnvironmentId Assets::daylight() {
    const auto image=jsd::loadHdr(rf::executableDirectory()/"assets"/"glassport"/"daylight.hdr");
    daylight_=renderer_.createEnvironment(image.width,image.height,image.rgb,1.12f);
    return daylight_;
}

struct Film::Impl {
    Impl(gfx::Renderer& device,Scene& scene,unsigned character,CarClass model)
        : renderer(device),grade(device),assets(device),set(assets),actor(assets,character),daylight(assets.daylight()),
          car(scene.vehicleArt(model)),look(carSpec(model).color) {
        look.dirt=.21f;
    }

    gfx::Renderer& renderer;
    FilmGrade grade;
    Assets assets;
    Set set;
    Actor actor;
    gfx::EnvironmentId daylight;
    VehicleArt& car;
    VehicleLook look;
    unsigned previousShot=unsigned(shots.size());
    bool garageCarReady=false;
};

Film::Film(gfx::Renderer& renderer,Scene& scene,unsigned characterIndex,CarClass starterCar)
    : impl_(std::make_unique<Impl>(renderer,scene,characterIndex,starterCar)) {}
Film::~Film()=default;

void Film::draw(float seconds,float dt,float aspect) {
    auto& film=*impl_;
    const auto shot=shotAt(seconds);
    if (shot!=film.previousShot) {
        film.renderer.resetHistory(false);
        film.previousShot=shot;
    }
    const auto room=shots[shot].room;
    const auto camera=cameraFor(shot,seconds,aspect);
    film.renderer.begin(camera,environment(seconds,dt,room,film.daylight));
    film.set.draw(film.renderer,room,seconds);
    film.actor.draw(film.renderer,seconds);
    if (room==Room::Garage) {
        constexpr unsigned closeDetail=3;
        if (!film.garageCarReady) {
            film.car.preloadParked(0.f,closeDetail);
            film.garageCarReady=true;
        }
        const VehicleStructureView structureView(camera,aspect);
        film.car.park(rf::distance(camera.position,{}),film.look,0.f,closeDetail,&structureView);
    }
    const float flash=seconds<garageCut?smooth(garageCut-.22f,garageCut-.01f,seconds):
        1.f-smooth(garageCut,garageCut+.31f,seconds);
    if (flash>0.f) film.renderer.rect(0,0,1280,720,{1.f,.96f,.88f,.95f*flash});
    const float matte=std::clamp(360.f*(1.f-aspect/2.06f),0.f,48.f);
    if (matte>0.f) {
        film.renderer.rect(0,0,1280,matte,{0,0,0,1});
        film.renderer.rect(0,720.f-matte,1280,matte,{0,0,0,1});
    }
    const float fade=1.f-smooth(0.f,.44f,seconds);
    if (fade>0.f) film.renderer.rect(0,0,1280,720,{0,0,0,fade});
}

} // namespace relay::career_intro
