#include "opening_stage.hpp"

#include <algorithm>
#include <cmath>
#include <jsd/assets.hpp>

namespace relay::opening {
namespace {

constexpr float sectionLength=64.f;
constexpr float laneWidth=3.45f;
constexpr Color concrete{.29f,.31f,.34f,1.f}, asphalt{.078f,.087f,.105f,1.f};
constexpr Color amber{1.f,.55f,.21f,1.f}, ice{.42f,.74f,1.f,1.f};

float centerLine(float z) {
    return 17.f*std::sin((z-42.f)*.0105f)+11.f*std::sin(z*.0042f);
}
V3 tangent(float z) {
    return rf::normalized(V3{(centerLine(z+.25f)-centerLine(z-.25f))*2.f,0,1});
}
V3 point(float z,float lateral,float height=roadHeight) {
    const auto along=tangent(z);
    return V3{centerLine(z),height,z}+V3{along.z,0,-along.x}*lateral;
}
float yawAt(float z) {
    const auto direction=tangent(z);
    return std::atan2(direction.x,direction.z);
}

void strip(MeshBuilder& mesh,float z,float end,float left,float right,float height,Color color) {
    mesh.quad(point(z,left,height),point(end,left,height),point(end,right,height),point(z,right,height),color,{0,1,0});
}

void facades(MeshBuilder& buildings,MeshBuilder& warm,MeshBuilder& cool,const Mesh& box,
             float z,unsigned section) {
    for (unsigned side=0;side<2;++side) for (unsigned row=0;row<3;++row) for (unsigned slot=0;slot<2;++slot) {
        const unsigned seed=section*131u+side*41u+row*11u+slot*7u;
        const float h=19.f+13.f*float(row)+46.f*random01(seed+17u);
        const float width=15.f+9.f*random01(seed+1u),depth=16.f+10.f*random01(seed+7u);
        const float front=z+12.f+float(slot)*29.f+6.f*random01(seed);
        const float x=centerLine(front)+(side?1.f:-1.f)*(29.f+float(row)*27.f+6.f*random01(seed+3u));
        const float color=.095f+.078f*random01(seed+591u);
        const Color stone{color*.72f,color*.89f,color*1.14f,1.f};
        constexpr float base=-5.4f;
        buildings.box(box,{x,base+h*.5f,front},{width,h,depth},stone);
        buildings.box(box,{x,base+h+.96f,front},{width*.77f,1.92f,depth*.75f},colored(stone,1.27f));
        buildings.box(box,{x+width*.16f,base+h+3.75f,front},{.15f,3.8f,.17f},colored(stone,.58f));
        const unsigned rows=unsigned(h/3.15f);
        const float streetFace=x+(side?-1.f:1.f)*(width*.5f+.026f);
        const float northFace=front-depth*.5f-.026f;
        for (unsigned floor=0;floor<rows;++floor) for (unsigned pane=0;pane<5;++pane) {
            const float floorY=base+1.3f+float(floor)*3.15f;
            const float offset=float(pane)-2.f;
            const auto select=seed*53u+floor*109u+pane*31u;
            const bool lit=random01(select)>.39f;
            auto& target=lit?(random01(select+9u)>.44f?warm:cool):buildings;
            const auto tint=lit?Color{.34f,.39f,.48f,1.f}:Color{.041f,.069f,.094f,1.f};
            const float pz=front+offset*depth*.174f,px=x+offset*width*.174f;
            const float halfRow=depth*.065f,halfFront=width*.065f;
            target.quad({streetFace,floorY,pz-halfRow},{streetFace,floorY+1.68f,pz-halfRow},
                {streetFace,floorY+1.68f,pz+halfRow},{streetFace,floorY,pz+halfRow},tint,{side?-1.f:1.f,0,0});
            target.quad({px-halfFront,floorY,northFace},{px-halfFront,floorY+1.68f,northFace},
                {px+halfFront,floorY+1.68f,northFace},{px+halfFront,floorY,northFace},tint,{0,0,-1});
        }
    }
}

gfx::Material roadway() {
    gfx::Material mat{{1,1,1,1}};
    mat.roughness=.29f;
    mat.wetness=.78f;
    mat.wetnessVariation=.33f;
    mat.surface=gfx::SurfaceKind::Concrete;
    mat.detail={47.f,.088f,.061f,.24f};
    mat.macroVariation=.38f;
    mat.planarReflection=true;
    return mat;
}

} // namespace

RacePosition racePosition(float seconds,unsigned lane) {
    constexpr std::array maximum{40.f,42.4f,39.4f}, stagger{0.f,3.65f,6.8f};
    const float elapsed=std::max(0.f,seconds-releaseSeconds-(lane==2?.21f:0.f));
    const float response=4.2f+.18f*float(lane);
    const float gain=-std::expm1(-elapsed/response);
    const float distance=maximum[lane]*std::max(0.f,elapsed-response*gain);
    const float z=-stagger[lane]+distance;
    const float offset=-laneWidth*(.5f+float(lane))-.42f*std::sin(elapsed*.39f+float(lane))*gain;
    const auto heading=tangent(z);
    return {point(z,offset),heading,{heading.z,0,-heading.x},yawAt(z),
        std::clamp((yawAt(z+2.f)-yawAt(z-2.f))*.70f,-.21f,.21f),z,distance,maximum[lane]*gain};
}

Stage::~Stage() {
    for (const auto& section:sections_)
        for (auto mesh:section.meshes)
            if (mesh.value) renderer_.destroyMesh(mesh);
    if (sky_.value) renderer_.destroyEnvironment(sky_);
}

void Stage::prepare(const std::filesystem::path& assets) {
    const auto sky=jsd::loadHdr(assets/"glassport/sunset.hdr");
    sky_=renderer_.createEnvironment(sky.width,sky.height,sky.rgb,1.5f);
    const auto box=gfx::makeBeveledBox(.065f,1);
    const auto straight=gfx::makeBox();
    for (unsigned section=0;section<17;++section) {
        const float z=-2.f*sectionLength+sectionLength*float(section);
        sections_.push_back({z,{}});
        auto& current=sections_.back();
        MeshBuilder deck,marks,building,warm,cool;
        for (unsigned segment=0;segment<16;++segment) {
            const float a=z+float(segment)*4.f,b=a+4.f;
            strip(deck,a,b,-12.f,12.f,roadHeight,asphalt);
            for (float lane:{-10.95f,-6.9f,-3.45f,3.45f,6.9f,10.95f}) {
                if (std::abs(lane)<10.f && (segment%3u)==2u) continue;
                strip(marks,a,b,lane-.067f,lane+.067f,roadHeight+.012f,{.59f,.61f,.65f,1.f});
            }
            for (float edge:{-11.42f,0.f,11.42f}) {
                const auto p=point(a,edge,roadHeight),q=point(b,edge,roadHeight);
                building.quad(p,q,q+V3{0,.68f,0},p+V3{0,.68f,0},concrete,{1,0,0});
                building.quad(p+V3{-.17f,.68f,0},q+V3{-.17f,.68f,0},
                    q+V3{.17f,.68f,0},p+V3{.17f,.68f,0},concrete,{0,1,0});
                building.quad(p+V3{.16f,0,0},q+V3{.16f,0,0},q+V3{.16f,.68f,0},p+V3{.16f,.68f,0},
                    concrete,{-1,0,0});
            }
        }
        building.box(straight,{centerLine(z+32.f),-5.7f,z+32.f},{152.f,.52f,64.f},{.05f,.07f,.078f,1.f});
        for (float u:{14.f,46.f}) for (float side:{-1.f,1.f}) {
            const float station=z+u;
            const auto foot=point(station,side*11.4f,roadHeight+.9f);
            building.box(box,foot+V3{0,2.1f,0},{.17f,5.6f,.18f},{.16f,.20f,.24f,1.f});
            building.box(box,foot+V3{0,-3.7f,0},{1.25f,7.2f,1.9f},concrete);
            const auto head=point(station,side*9.5f,roadHeight+5.73f);
            building.beam(straight,foot+V3{0,4.93f,0},head,.10f,.12f,concrete);
            (side<0.f?warm:cool).box(box,head,{.83f,.075f,.33f});
            auto lamp=gfx::spotLightLumens(head,{0,-1,.12f},1850.f,23.f,.49f,1.08f,side<0.f?amber:ice);
            lamp.contactShadowReach=0.f;
            lamp.fogScattering=.18f;
            lamps_.push_back(lamp);
        }
        if (section==2u || section==8u || section==13u) {
            const float station=z+22.f;
            const auto center=point(station,0,roadHeight+6.6f);
            for (float side:{-1.f,1.f})
                building.box(box,point(station,side*11.55f,roadHeight+3.f),{.21f,6.85f,.25f},concrete,yawAt(station));
            building.box(box,center,{23.5f,.34f,.31f},concrete,yawAt(station));
            building.box(box,point(station,-5.7f,roadHeight+6.18f),{7.3f,1.25f,.19f},{.044f,.19f,.17f,1},yawAt(station));
            for (float offset:{-8.25f,-6.52f,-4.81f,-3.12f}) {
                const auto face=point(station-.15f,offset,roadHeight+6.38f);
                cool.box(straight,face,{.74f,.052f,.055f},{.65f,.91f,.86f,1},yawAt(station));
                cool.box(straight,face-V3{0,.30f,0},{.048f,.40f,.055f},{.65f,.91f,.86f,1},yawAt(station));
            }
        }
        if (section==1u) {
            for (float offset:{-8.63f,-5.18f,-1.73f})
                strip(marks,-1.65f,-1.35f,offset-1.42f,offset+1.42f,roadHeight+.014f,{.81f,.81f,.77f,1.f});
        }
        facades(building,warm,cool,box,z,section);
        const std::array meshes{&deck,&marks,&building,&warm,&cool};
        for (unsigned i=0;i<meshes.size();++i)
            current.meshes[i]=renderer_.createMesh(meshes[i]->vertices);
    }
}

gfx::Environment Stage::environment(float seconds,float dt,bool reflections) const {
    gfx::Environment env;
    env.sunDirection={-.55f,.20f,.81f};
    env.sunColor={.49f,.65f,1.f,1.f};
    env.sunIntensity=.37f;
    env.ambientIntensity=.65f;
    env.skyColor={.033f,.083f,.174f,1.f};
    env.groundColor={.055f,.068f,.088f,1.f};
    env.image=sky_;
    env.imageBackgroundWeight=.34f;
    env.imageLightingWeight=.35f;
    env.atmosphere.time=seconds;
    env.deltaSeconds=dt;
    env.bloomScale=.74f;
    env.fogDensity=.12f;
    env.aerial={.0021f,roadHeight,39.f,{.38f,.46f,.58f,1.f},.30f};
    env.shadowDistance=84.f;
    env.contactShadows=false;
    env.motionBlurScale=.60f;
    if (reflections) env.reflectionPlaneHeight=roadHeight;
    return env;
}

void Stage::draw(const gfx::Camera& camera,float seconds) const {
    gfx::Material marking;
    marking.castShadow=false;
    marking.emissive={.042f,.047f,.057f,1.f};
    auto warm=marking,cool=marking;
    warm.emissive={1.22f,.66f,.24f,1.f};
    cool.emissive={.33f,.83f,1.34f,1.f};
    const std::array mats{roadway(),marking,gfx::Material{},warm,cool};
    const float reach=renderer_.settings().effective.viewDistance;
    for (unsigned i=0;i<sections_.size();++i) {
        const auto& section=sections_[i];
        if (std::abs(section.start+sectionLength*.5f-camera.position.z)>reach+sectionLength*.5f) continue;
        for (unsigned j=0;j<mats.size();++j) {
            gfx::Draw draw{section.meshes[j],{},mats[j],105000u+10u*i+j};
            draw.staticTransform=true;
            renderer_.submit(draw);
        }
    }
    for (const auto& lamp:lamps_)
        if (rf::flatDistance(camera.position,lamp.position)<95.f) renderer_.light(lamp);
    if (seconds<releaseSeconds+.8f) {
        const unsigned red=std::clamp(unsigned(std::max(0.f,seconds-6.7f)/.8f)+1u,1u,3u);
        for (unsigned n=0;n<3u;++n) {
            const auto position=point(22.f,-5.7f+(float(n)-1.f)*.54f,roadHeight+5.86f);
            const auto color=seconds>=releaseSeconds?Color{.075f,1.f,.22f,1.f}:Color{1.f,.078f,.041f,1.f};
            gfx::Material lens{{.18f,.18f,.19f,1.f}};
            if (n<red) lens.emissive=colored(color,4.f);
            lens.castShadow=false;
            renderer_.primitive(gfx::Primitive::Box,{position,{.33f,.25f,.14f},yawAt(22.f)},lens);
        }
    }
}

} // namespace relay::opening
