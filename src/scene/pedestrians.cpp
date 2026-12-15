#include "scene.hpp"
#include "view_bounds.hpp"
#include "draw_helpers.hpp"

namespace relay {

using namespace scene_detail;

namespace {
const auto& pedestrianHair() {
    struct Groom {
        std::array<V3,96*3> points;
        std::array<unsigned,96> starts;
    };
    static const auto groom=[] {
        Groom g{};
        for (unsigned i=0;i<g.starts.size();++i) {
            const float angle=float(i)*2.39996323f;
            const float height=rf::mix(.13f,1.f,(float(i)+.5f)/float(g.starts.size()));
            const float ring=std::sqrt(1.f-height*height);
            const V3 root{.100f*ring*std::cos(angle),.071f*height,.101f*ring*std::sin(angle)};
            g.starts[i]=i*3;
            g.points[i*3]=root;
            g.points[i*3+1]=root+V3{.004f,.007f,-.004f};
            g.points[i*3+2]=root+V3{.011f,.006f,-.013f};
        }
        return g;
    }();
    return groom;
}
}

void Scene::drawPedestrians(const WorldArt& world,const gfx::Camera& camera,const WeatherFrame& weather) {
    const float range=std::min(renderer_.settings().effective.viewDistance,
        std::array{0.f,44.f,78.f,107.f}[options_.clutter]);
    if (range<=0.f) return;
    const ViewBounds bounds(camera,aspect_);
    struct Visible {
        const SidewalkWalk* walk;
        V3 position;
        float distance, along, yaw, pace;
        unsigned seed;
    };
    std::array<Visible,32> nearest;
    unsigned count=0;
    for (const auto& walk:world.sidewalkWalks) {
        if (rf::flatDistance(walk.start,camera.position)>range+27.f) continue;
        const float length=rf::flatDistance(walk.start,walk.end);
        const float cruise=rf::mix(.94f,1.53f,random01(walk.seed+86u));
        constexpr float accelTime=.43f;
        const float travelTime=length/cruise+accelTime;
        constexpr float turnTime=.81f;
        const float legTime=travelTime+turnTime;
        const auto direction=walk.end-walk.start;
        const auto cross=rf::normalized(rf::cross(V3{0,1,0},direction));
        const float yaw=std::atan2(direction.x,direction.z);
        for (const unsigned index:{0u,1u}) {
            const float clock=float(std::fmod(weather.seconds+79.0*random01(walk.seed)+float(index)*legTime,
                double(legTime*2.f)));
            const bool back=clock>=legTime;
            const float walkClock=clock-(back?legTime:0.f);
            const float stop=std::max(0.f,travelTime-walkClock);
            float along=cruise*(walkClock-accelTime*.5f);
            if (walkClock<accelTime) along=.5f*cruise*walkClock*walkClock/accelTime;
            else if (stop<accelTime) along=length-.5f*cruise*stop*stop/accelTime;
            const V3 position=rf::mix(walk.start,walk.end,(back?length-along:along)/length)+
                cross*(index==0u?-.24f:.24f);
            const float distance=rf::flatDistance(position,camera.position);
            if (distance>=range || !bounds.sees(position+V3{0,1.05f,0},{.45f,1.19f,.45f},range,1.f)) continue;
            const auto end=nearest.begin()+count;
            const auto at=std::lower_bound(nearest.begin(),end,distance,
                [](const Visible& item,float d){return item.distance<d;});
            if (at==nearest.end()) continue;
            const float turn=smooth(travelTime,legTime,walkClock);
            const float pace=rf::clamp(std::min(walkClock,stop)/accelTime);
            count=std::min(unsigned(nearest.size()),count+1);
            std::move_backward(at,nearest.begin()+count-1,nearest.begin()+count);
            *at={&walk,position,distance,along,yaw+(float(back)+turn)*rf::pi,pace,walk.seed*2u+index};
        }
    }
    constexpr std::array<Color,8> outerwear{{{.14f,.24f,.31f,1},{.39f,.12f,.094f,1},{.32f,.27f,.18f,1},
        {.12f,.24f,.20f,1},{.40f,.42f,.37f,1},{.20f,.16f,.25f,1},{.45f,.31f,.116f,1},{.13f,.145f,.18f,1}}};
    constexpr std::array<Color,4> skinTone{{{.38f,.21f,.146f,1},{.61f,.42f,.29f,1},{.22f,.123f,.083f,1},{.52f,.33f,.23f,1}}};
    for (const auto& person:std::span(nearest).first(count)) {
        const unsigned seed=person.seed;
        const auto& city=cityLayout();
        const float floor=person.walk->elevated?person.position.y:city.elevation(person.position.x,person.position.z);
        const V3 foot{person.position.x,floor+.030f,person.position.z};
        const float height=rf::mix(.894f,1.092f,random01(seed+173u));
        const float build=rf::mix(.89f,1.11f,random01(seed+11u));
        const Mat4 pose=objectBasis(foot,person.yaw)*rf::compose({}, {},{build,height,build});
        const auto material=[&](Color tint,float roughness) {
            gfx::Material m{tint};
            m.roughness=roughness;
            m.castShadow=person.distance<38.f;
            m.castLocalShadow=false;
            return m;
        };
        const auto coat=material(outerwear[(seed/19u)%outerwear.size()],.83f);
        const auto denim=material((seed%3u==0u)?Color{.117f,.154f,.194f,1}:Color{.093f,.095f,.096f,1},.88f);
        auto skin=material(skinTone[(seed/83u)%skinTone.size()],.66f);
        skin.diffuseWrap=.21f;
        skin.subsurface=.28f;
        skin.subsurfaceRadius=.012f;
        skin.subsurfaceColor={.82f,.35f,.22f,1};
        const auto shoe=material(seed%4u==0u?Color{.36f,.35f,.31f,1}:Color{.048f,.048f,.054f,1},.75f);
        const auto hair=material(seed%5u==0u?Color{.20f,.139f,.069f,1}:Color{.056f,.042f,.033f,1},.88f);
        const bool near=person.distance<37.f;
        uint64_t id=6000000u+uint64_t(seed)*32u+(near?0u:19u);
        const auto part=[&](gfx::MeshId mesh,const gfx::Material& m,V3 center,V3 size,float tilt=0.f) {
            const auto rotation=rf::Quat{std::sin(tilt*.5f),0,0,std::cos(tilt*.5f)};
            submit(renderer_,mesh,m,pose*rf::compose(center,rotation,size),++id);
        };
        const auto limb=[&](const gfx::Material& m,V3 a,V3 b,float width,float depth) {
            const V3 d=b-a;
            part(pedestrianBody_,m,(a+b)*.5f,{width,rf::length(d)+.025f,depth},std::atan2(d.z,d.y));
        };
        const float stride=person.along/1.31f;
        const float bob=.026f*person.pace*std::cos(stride*4.f*rf::pi);
        part(pedestrianBody_,denim,{0,.956f+bob,0},{.304f,.235f,.214f});
        part(pedestrianBody_,coat,{0,1.24f+bob,.012f},{.382f,.496f,.228f},.056f);
        part(pedestrianHead_,skin,{0,1.646f+bob,.041f},{.191f,.235f,.192f});
        part(pedestrianHead_,hair,{0,1.716f+bob,.013f},{.202f,.144f,.204f});
        if (options_.strandHair && person.distance<14.f) {
            const auto& groom=pedestrianHair();
            const gfx::HairStrands strands{groom.points,groom.starts,.0016f,.00055f,
                colored(hair.albedo,.68f),colored(hair.albedo,1.18f),.49f,.07f,.38f,.43f};
            renderer_.hair(strands,pose*rf::compose({0,1.716f+bob,.013f}),
                (uint64_t{1}<<35)+seed);
        }
        if (near) {
            part(pedestrianHead_,skin,{0,1.494f+bob,.026f},{.106f,.161f,.11f});
            if (seed%5u<2u) part(pedestrianBody_,shoe,{0,1.233f+bob,-.167f},{.264f,.374f,.162f},.086f);
        }
        for (float side:{-1.f,1.f}) {
            const float phase=stride+(side>0.f?.5f:0.f);
            const float cycle=phase-std::floor(phase);
            const float swing=smooth(.61f,1.f,cycle);
            const float reach=person.pace*(cycle<.61f?rf::mix(.40f,-.40f,cycle/.61f):rf::mix(-.40f,.40f,swing));
            const float lift=cycle>.61f?person.pace*.152f*std::sin((cycle-.61f)/.39f*rf::pi):0.f;
            const V3 hip{side*.100f,.94f+bob,-.021f};
            const V3 knee{side*.104f,.53f+lift*.63f,reach*.57f+.084f};
            const V3 ankle{side*.110f,.102f+lift,reach};
            if (near) {
                limb(denim,knee,hip,.151f,.166f);
                limb(denim,ankle,knee,.114f,.122f);
            } else limb(denim,ankle,hip,.144f,.148f);
            part(pedestrianBody_,shoe,ankle+V3{0,-.055f,.045f},{.118f,.091f,.216f},-.16f*lift);
            const float armSwing=-.172f*person.pace*std::cos(cycle*2.f*rf::pi);
            const V3 shoulder{side*.206f,1.435f+bob,.013f};
            const V3 elbow{side*.247f,1.192f+bob,armSwing*.37f-.032f};
            const V3 wrist{side*.250f,1.001f+bob,armSwing+.056f};
            if (near) {
                limb(coat,elbow,shoulder,.116f,.124f);
                limb(coat,wrist,elbow,.095f,.101f);
                part(pedestrianHead_,skin,wrist+V3{0,-.042f,.017f},{.082f,.115f,.080f});
            } else limb(coat,wrist,shoulder,.114f,.118f);
        }
    }
}

} // namespace relay
