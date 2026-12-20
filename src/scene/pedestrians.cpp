#include "scene.hpp"
#include "view_bounds.hpp"
#include "draw_helpers.hpp"

namespace relay {

using namespace scene_detail;

namespace {
    constexpr std::array<Color,8> outerwear{{{.14f,.24f,.31f,1},{.39f,.12f,.094f,1},{.32f,.27f,.18f,1},
        {.12f,.24f,.20f,1},{.40f,.42f,.37f,1},{.20f,.16f,.25f,1},{.45f,.31f,.116f,1},{.13f,.145f,.18f,1}}};
    constexpr std::array<Color,4> skinTone{{{.38f,.21f,.146f,1},{.61f,.42f,.29f,1},{.22f,.123f,.083f,1},{.52f,.33f,.23f,1}}};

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

// At street distances a single cut-paper silhouette replaces the articulated
// mesh parts. All eight walk frames are local-space vector art. No sprite
// atlas, per-frame vertex upload or transparent sorting is required.
void Scene::prepareStreetWalkers() {
    for (unsigned index=0;index<streetWalkers_.size();++index) {
        const unsigned look=index/8u;
        const float phase=float(index%8u)*rf::pi*.25f;
        const float swing=.22f*std::sin(phase);
        const float bob=.024f*std::cos(phase*2.f);
        const Color ink{.018f,.014f,.028f,1},denim{.075f,.096f,.15f,1};
        const Color jacket=outerwear[look],face=skinTone[look%skinTone.size()];
        std::vector<gfx::Vertex> v;
        v.reserve(240);
        float z=0.f;
        // Front-facing trapezoids in the local XY plane, layered back to front.
        const auto band=[&](float x,float y,float a,float u,float t,float b,Color tint) {
            const V3 n{0,0,1};
            const gfx::Vertex left{{x-a,y,z},n,tint},right{{x+a,y,z},n,tint};
            const gfx::Vertex top{{u-b,t,z},n,tint},end{{u+b,t,z},n,tint};
            v.insert(v.end(),{left,right,end,end,top,left});
            z+=.0016f;
        };
        for (const float dir:{-1.f,1.f}) {
            const float hip=dir*.078f;
            const float heel=hip+dir*swing;
            const float lift=.106f*std::max(0.f,dir*std::cos(phase));
            const float knee=(hip+heel)*.5f+.60f*lift;
            const Color shade=dir<0.f?colored(denim,.61f):denim;
            band(heel,.062f+lift,.068f,knee,.493f,.076f,ink);
            band(knee,.478f,.079f,hip,1.00f+bob,.109f,ink);
            band(heel,.089f+lift,.046f,knee,.50f,.055f,shade);
            band(knee,.492f,.055f,hip,.966f+bob,.081f,shade);
            band(heel+.035f,lift,.106f,heel,.121f+lift,.077f,ink);
            band(heel+.038f,.011f+lift,.090f,heel+.040f,.037f+lift,.082f,{.88f,.84f,.72f,1});
            const float hand=dir*.223f-dir*swing*.48f;
            band(hand,.979f+bob,.058f,dir*.181f,1.447f+bob,.085f,ink);
            band(hand,1.06f+bob,.04f,dir*.181f,1.422f+bob,.061f,colored(jacket,.75f));
            band(hand,.985f+bob,.032f,hand,1.048f+bob,.038f,face);
        }
        band(0,.902f+bob,.195f,.009f,1.448f+bob,.219f,ink);
        band(0,.94f+bob,.169f,.01f,1.427f+bob,.196f,jacket);
        band(-.092f,.957f+bob,.064f,-.155f,1.376f+bob,.028f,colored(jacket,.54f));
        band(.053f,1.391f+bob,.112f,.108f,1.43f+bob,.08f,colored(jacket,1.75f));
        band(.015f,1.447f+bob,.19f,.018f,1.56f+bob,.094f,ink);
        band(.026f,1.509f+bob,.057f,.032f,1.675f+bob,.122f,ink);
        band(.032f,1.678f+bob,.122f,.024f,1.794f+bob,.07f,ink);
        band(.045f,1.535f+bob,.049f,.059f,1.666f+bob,.081f,face);
        band(.095f,1.617f+bob,.045f,.084f,1.645f+bob,.048f,ink);
        if (look%2u) band(.066f,1.684f+bob,.159f,.022f,1.726f+bob,.094f,colored(jacket,1.23f));
        streetWalkers_[index]=renderer_.createMesh(v);
    }
}

void Scene::drawPedestrians(const WorldArt& world,const ViewBounds& bounds,const WeatherFrame& weather) {
    const float range=std::min(renderer_.settings().effective.viewDistance,
        std::array{0.f,44.f,78.f,107.f}[options_.clutter]);
    if (range<=0.f) return;
    struct Visible {
        const SidewalkWalk* walk;
        V3 position;
        float distance, along, yaw, pace;
        unsigned seed;
    };
    std::array<Visible,32> nearest;
    unsigned count=0;
    for (const auto& walk:world.sidewalkWalks) {
        if (rf::flatDistance(walk.start,bounds.origin)>range+27.f) continue;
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
            const float distance=rf::flatDistance(position,bounds.origin);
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
            m.celShaded=true;
            m.indirectSpecular=0.f;
            m.castShadow=person.distance<38.f;
            m.castLocalShadow=false;
            return m;
        };
        if (person.distance>=34.f) {
            const V3 toward=bounds.origin-foot;
            const float yaw=std::atan2(toward.x,toward.z);
            const float lateral=std::sin(person.yaw-yaw);
            const float mirror=lateral<0.f?-1.f:1.f;
            const float width=build*(.83f+.17f*std::abs(lateral));
            const unsigned frame=person.pace<.1f?0u:unsigned(person.along*8.f/1.31f)%8u;
            const auto card=streetWalkers_[((seed/19u)%outerwear.size())*8u+frame];
            auto paper=material({1,1,1,1},.9f);
            paper.doubleSided=true;
            paper.castShadow=false;
            submit(renderer_,card,paper,objectBasis(foot,yaw)*rf::compose({}, {},{width*mirror,height,1.f}),
                6000000u+uint64_t(seed)*32u+31u);
            continue;
        }
        const auto coat=material(outerwear[(seed/19u)%outerwear.size()],.83f);
        const auto denim=material((seed%3u==0u)?Color{.117f,.154f,.194f,1}:Color{.093f,.095f,.096f,1},.88f);
        auto skin=material(skinTone[(seed/83u)%skinTone.size()],.66f);
        skin.diffuseWrap=.21f;
        const auto shoe=material(seed%4u==0u?Color{.36f,.35f,.31f,1}:Color{.048f,.048f,.054f,1},.75f);
        const auto hair=material(seed%5u==0u?Color{.20f,.139f,.069f,1}:Color{.056f,.042f,.033f,1},.88f);
        uint64_t id=6000000u+uint64_t(seed)*32u;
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
        part(pedestrianHead_,skin,{0,1.494f+bob,.026f},{.106f,.161f,.11f});
        if (seed%5u<2u) part(pedestrianBody_,shoe,{0,1.233f+bob,-.167f},{.264f,.374f,.162f},.086f);
        for (float side:{-1.f,1.f}) {
            const float phase=stride+(side>0.f?.5f:0.f);
            const float cycle=phase-std::floor(phase);
            const float swing=smooth(.61f,1.f,cycle);
            const float reach=person.pace*(cycle<.61f?rf::mix(.40f,-.40f,cycle/.61f):rf::mix(-.40f,.40f,swing));
            const float lift=cycle>.61f?person.pace*.152f*std::sin((cycle-.61f)/.39f*rf::pi):0.f;
            const V3 hip{side*.100f,.94f+bob,-.021f};
            const V3 knee{side*.104f,.53f+lift*.63f,reach*.57f+.084f};
            const V3 ankle{side*.110f,.102f+lift,reach};
            limb(denim,knee,hip,.151f,.166f);
            limb(denim,ankle,knee,.114f,.122f);
            part(pedestrianBody_,shoe,ankle+V3{0,-.055f,.045f},{.118f,.091f,.216f},-.16f*lift);
            const float armSwing=-.172f*person.pace*std::cos(cycle*2.f*rf::pi);
            const V3 shoulder{side*.206f,1.435f+bob,.013f};
            const V3 elbow{side*.247f,1.192f+bob,armSwing*.37f-.032f};
            const V3 wrist{side*.250f,1.001f+bob,armSwing+.056f};
            limb(coat,elbow,shoulder,.116f,.124f);
            limb(coat,wrist,elbow,.095f,.101f);
            part(pedestrianHead_,skin,wrist+V3{0,-.042f,.017f},{.082f,.115f,.080f});
        }
    }
}

} // namespace relay
