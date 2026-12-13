#include "career_intro_detail.hpp"
#include "career_intro_character.hpp"
#include "career_profile.hpp"

#include <frontier/platform.hpp>
#include <jsd/assets.hpp>
#include <stdexcept>

namespace relay::career_intro {
namespace {

using scene_detail::blend;
using scene_detail::smooth;
using scene_detail::turnX;

constexpr std::array assetNames{"mira.glb","jonah.glb","nadia.glb","elias.glb","tessa.glb","owen.glb"};

struct Pose {
    V3 hip{};
    float yaw{}, tilt{}, sit{}, gait{}, stride{}, wash{}, eat{}, headTurn{};
};

template<std::size_t count>
Pose walkTo(const std::array<V3,count>& points,float seconds,float start,float end) {
    std::array<float,count> lengths{};
    for (unsigned i=1;i<count;++i) lengths[i]=lengths[i-1]+rf::distance(points[i-1],points[i]);
    const auto point=[&](float distance) {
        const auto next=std::upper_bound(lengths.begin(),lengths.end(),distance);
        if (next==lengths.end()) return points.back();
        const auto i=std::size_t(next-lengths.begin());
        return rf::mix(points[i-1u],points[i],(distance-lengths[i-1u])/(lengths[i]-lengths[i-1u]));
    };
    const float t=rf::clamp((seconds-start)/(end-start));
    const float distance=lengths.back()*(.56f*t+.44f*smooth(0.f,1.f,t));
    const auto forward=point(std::min(lengths.back(),distance+.26f))-point(std::max(0.f,distance-.19f));
    Pose pose;
    pose.hip=point(distance);
    pose.yaw=std::atan2(forward.x,forward.z);
    pose.gait=smooth(start,start+.31f,seconds)*(1.f-smooth(end-.38f,end,seconds));
    pose.stride=distance/1.26f;
    pose.hip.y+=.017f*pose.gait*std::cos(pose.stride*4.f*rf::pi);
    return pose;
}

Pose actorPose(float seconds) {
    constexpr V3 offBed{-2.15f,.93f,-2.42f}, beforeSeat{1.05f,.93f,3.13f};
    if (seconds<leaveBed) {
        const float up=smooth(2.15f,4.48f,seconds);
        const float stand=smooth(4.65f,leaveBed-.42f,seconds);
        Pose pose;
        pose.hip=rf::mix(rf::mix(bedHips,V3{-2.40f,.60f,-2.42f},up),offBed,stand);
        pose.hip.y+=.005f*(1.f-up)*std::sin(seconds*2.7f);
        pose.yaw=rf::mix(0.f,1.42f,up);
        pose.tilt=rf::mix(-1.48f,.19f,up)-.19f*stand;
        pose.sit=up*(1.f-stand);
        pose.headTurn=.11f*smooth(1.4f,2.3f,seconds)-.08f*up;
        return pose;
    }
    if (seconds<arriveBath) {
        auto pose=walkTo(std::array{offBed,V3{-1.98f,.93f,-1.56f},V3{-1.29f,.93f,-.43f},V3{.99f,.93f,-.43f},
            V3{1.11f,.93f,-1.63f},sinkStand},seconds,leaveBed,arriveBath);
        pose.yaw+=std::remainder(1.42f-pose.yaw,2.f*rf::pi)*(1.f-smooth(leaveBed,leaveBed+.43f,seconds));
        pose.yaw+=std::remainder(rf::pi-pose.yaw,2.f*rf::pi)*smooth(arriveBath-.32f,arriveBath,seconds);
        return pose;
    }
    if (seconds<leaveBath) {
        Pose pose{sinkStand,rf::pi,.13f};
        pose.wash=smooth(arriveBath,arriveBath+.70f,seconds)*(1.f-smooth(14.55f,leaveBath,seconds));
        pose.headTurn=-.12f+.07f*std::sin(seconds*3.2f);
        return pose;
    }
    if (seconds<arriveTable) {
        auto pose=walkTo(std::array{sinkStand,V3{1.06f,.93f,-1.13f},V3{.54f,.93f,-.43f},
            V3{-.37f,.93f,.59f},V3{-.31f,.93f,2.94f},V3{.43f,.93f,3.19f},beforeSeat},seconds,leaveBath+.25f,arriveTable);
        const float turnAway=smooth(leaveBath,leaveBath+.53f,seconds);
        pose.yaw+=std::remainder(rf::pi-pose.yaw,2.f*rf::pi)*(1.f-turnAway);
        const float turn=smooth(arriveTable-.75f,arriveTable,seconds);
        pose.yaw+=std::remainder(rf::pi-pose.yaw,2.f*rf::pi)*turn;
        return pose;
    }
    if (seconds<garageCut) {
        const float sit=smooth(arriveTable,sitAtTable,seconds);
        Pose pose{rf::mix(beforeSeat,tableSeat,sit),rf::pi,.11f*sit,sit};
        const float biteA=smooth(21.3f,21.88f,seconds)*(1.f-smooth(22.40f,22.94f,seconds));
        const float biteB=smooth(23.05f,23.64f,seconds)*(1.f-smooth(24.23f,24.75f,seconds));
        pose.eat=std::max(biteA,biteB);
        pose.headTurn=.31f*smooth(23.9f,25.1f,seconds);
        return pose;
    }
    auto pose=walkTo(std::array{garageMarker,V3{-1.78f,.93f,4.55f},V3{-1.77f,.93f,3.08f}},
        seconds,garageCut+.36f,durationSeconds-.36f);
    pose.headTurn=-.43f*smooth(29.5f,32.2f,seconds);
    return pose;
}

gfx::Material cloth(Color color) {
    gfx::Material m{color};
    m.roughness=.92f;
    m.surface=gfx::SurfaceKind::FabricWeave;
    m.surfaceWorld=false;
    m.detail={262.f,.045f,.030f,.18f};
    m.sheen=.10f;
    m.castLocalShadow=false;
    return m;
}

} // namespace

V3 actorPosition(float seconds) { return actorPose(seconds).hip; }

Actor::Actor(Assets& assets,unsigned characterIndex)
    :character_(characterIndex<careerCharacterCount?characterIndex:0u),
     shapes_{assets.mesh(gfx::makeBeveledBox(.21f,4)),assets.mesh(gfx::makeSphere(28,20)),
        assets.mesh(character_art::shirt(careerProfiles[character_].woman)),
        assets.mesh(character_art::portraitShirt(careerProfiles[character_].woman)),
        assets.mesh(character_art::trouser())} {
    const auto path=rf::executableDirectory()/"assets"/"career"/assetNames[character_];
    const auto model=jsd::loadGltf(path);
    if (model.meshes.size()!=3u) throw std::runtime_error("Unexpected career character model");
    for (const auto& group:model.meshes) {
        const auto& source=model.materials.at(std::size_t(group.material));
        auto material=source.material;
        const auto& pixels=model.images.at(std::size_t(source.albedo));
        material.albedoTexture=assets.texture(pixels.width,pixels.height,pixels.rgba);
        material.castLocalShadow=false;
        material.surfaceWorld=false;
        if (source.name=="Skin") {
            material.diffuseWrap=.12f;
            material.subsurface=.24f;
            material.subsurfaceRadius=.007f;
            material.subsurfaceColor={.82f,.46f,.34f,1.f};
            material.detail={384.f,.012f,.026f,.07f};
        } else if (source.name=="Hair") {
            material.anisotropy=.32f;
            material.sheen=.11f;
        }
        head_.push_back({assets.mesh(group.vertices),material});
    }
    for (auto& sleeve:sleeves_)
        sleeve=assets.dynamicMesh(character_art::continuousSleeve({0,.36f,0},{.03f,.11f,.05f},{.04f,-.11f,.10f}));
}

void Actor::portrait(std::vector<gfx::Draw>& draws) const {
    const auto shirt=cloth(colored(careerProfiles[character_].shirt,.81f));
    const auto transform=rf::compose({0,-.593f,0},{});
    draws.push_back({shapes_.portraitTorso,{},shirt,11486998u,transform});
    uint64_t id=11487000u;
    for (const auto& part:head_) draws.push_back({part.mesh,{},part.material,++id,Mat4::identity()});
}

void Actor::draw(gfx::Renderer& renderer,float seconds) const {
    const auto& profile=careerProfiles[character_];
    auto pose=actorPose(seconds);
    constexpr std::array heights{.985f,1.05f,.964f,1.106f,.964f,1.054f};
    constexpr std::array builds{.97f,1.02f,.91f,1.13f,.95f,1.04f};
    const float height=heights[character_],width=builds[character_];
    const float stature=1.f+(height-1.f)*(1.f-pose.sit)*smooth(4.95f,6.1f,seconds);
    pose.hip.y*=stature;
    const auto jogger=cloth(blend({.107f,.118f,.134f,1.f},profile.shirt,.085f));
    const auto shirt=cloth(colored(profile.shirt,.81f));
    const auto seam=cloth(colored(profile.shirt,.62f));
    const auto shoe=cloth({.055f,.054f,.054f,1});
    const auto sole=cloth({.127f,.112f,.09f,1});
    gfx::Material skin{profile.skin};
    skin.roughness=.57f;
    skin.diffuseWrap=.12f;
    skin.subsurface=.28f;
    skin.subsurfaceRadius=.009f;
    skin.subsurfaceColor={.83f,.38f,.25f,1.f};
    skin.castLocalShadow=false;
    skin.surfaceWorld=false;
    skin.detail={355.f,.026f,.024f,.11f};
    gfx::Material metal{{.64f,.65f,.59f,1}};
    metal.metallic=.63f;
    metal.roughness=.36f;
    uint64_t id=11487000u;
    const auto part=[&](gfx::MeshId mesh,const gfx::Material& finish,const Mat4& basis,V3 center,V3 size) {
        scene_detail::submit(renderer,mesh,finish,basis*rf::compose(center,{},size),++id);
    };
    const auto segment=[](V3 a,V3 b) {
        const V3 up=rf::normalized(b-a);
        const auto across=std::abs(up.x)>.95f?V3{0,0,1}:V3{1,0,0};
        const V3 right=rf::normalized(across-up*rf::dot(across,up));
        const V3 front=rf::cross(right,up);
        Mat4 oriented;
        oriented.m={right.x,right.y,right.z,0,up.x,up.y,up.z,0,front.x,front.y,front.z,0,a.x,a.y,a.z,1};
        return oriented;
    };
    const auto limb=[&](const Mat4& basis,const gfx::Material& finish,V3 a,V3 b,float scale) {
        const float length=rf::distance(a,b);
        part(shapes_.sphere,finish,basis*segment(a,b),{0,length*.5f,0}, {scale,length+scale*.49f,scale*.88f});
    };
    const auto sewn=[&](gfx::MeshId mesh,const Mat4& basis,const gfx::Material& finish,V3 a,V3 b,float scale) {
        part(mesh,finish,basis*segment(a,b),{}, {scale,rf::distance(a,b),scale});
    };
    const auto hinge=[](V3 a,V3 b,float upper,float lower,V3 bias) {
        const float reach=std::clamp(rf::distance(a,b),.015f,upper+lower-.001f);
        const auto axis=rf::normalized(b-a);
        const auto outward=rf::normalized(bias-axis*rf::dot(axis,bias));
        const float along=(upper*upper-lower*lower+reach*reach)/(2.f*reach);
        return a+axis*along+outward*std::sqrt(std::max(0.f,upper*upper-along*along));
    };

    const float breath=.007f*std::sin(seconds*2.15f+.8f);
    const float step=pose.gait*std::sin(pose.stride*2.f*rf::pi);
    const Mat4 world=objectBasis(pose.hip,pose.yaw)*rf::compose({}, {},{width,stature,width});
    const Mat4 trunk=world*objectBasis({},step*.065f)*turnX(pose.tilt+.021f*pose.gait+.004f*breath);
    const Mat4 legs=world*turnX(pose.tilt*(1.f-pose.sit)*(1.f-smooth(4.4f,5.1f,seconds)));
    const Mat4 face=trunk*objectBasis({0,.593f+breath*.35f,.036f},pose.headTurn-step*.043f)*
        turnX(pose.wash*.21f+pose.eat*.15f-.025f*std::sin(seconds*2.f));
    part(shapes_.torso,shirt,trunk,{}, {1,1.f+breath,1.f+breath*1.6f});
    part(shapes_.sphere,jogger,legs,{0,-.021f,-.005f},{.345f,.208f,.211f});
    part(shapes_.sphere,seam,trunk,{0,.469f,.018f},{.138f,.028f,.139f});
    for (const auto& detail:head_)
        scene_detail::submit(renderer,detail.mesh,detail.material,face,++id);

    for (float side:{-1.f,1.f}) {
        const float phase=std::fmod(pose.stride+(side<0.f?.5f:0.f),1.f);
        constexpr float contact=.62f,reach=.38f;
        const float flight=rf::clamp((phase-contact)/(1.f-contact));
        const float footZ=phase<contact?rf::mix(reach,-reach,phase/contact):rf::mix(-reach,reach,smooth(0.f,1.f,flight));
        const float lift=pose.gait*.108f*std::sin(flight*rf::pi);
        const V3 hip{side*.100f,-.018f,-.018f};
        const float ground=-.855f-(pose.gait>.01f?(pose.hip.y/stature-.93f):0.f);
        const auto ankle=rf::mix(V3{side*.113f,ground+lift,-.018f+footZ*pose.gait},
            V3{side*.132f,-.446f,.453f},pose.sit);
        const auto knee=hinge(hip,ankle,.437f,.431f,{side*.05f,0,1});
        sewn(shapes_.trousers,legs,jogger,hip,knee,.173f);
        sewn(shapes_.trousers,legs,jogger,knee,ankle,.117f);
        const auto footwear=legs*objectBasis(ankle,side*.075f)*turnX(lift*(flight-.42f)*5.5f);
        part(shapes_.block,shoe,footwear,{0,-.032f,.063f},{.101f,.065f,.228f});
        part(shapes_.block,sole,footwear,{0,-.066f,.065f},{.105f,.016f,.237f});
        for (unsigned i=0;i<3u;++i)
            part(shapes_.block,seam,footwear,{0,-.002f,.041f+.016f*float(i)},{.066f,.003f,.006f});

        const float swing=std::cos(phase*2.f*rf::pi)*pose.gait;
        const V3 shoulder{side*.190f,.377f,.013f};
        auto wrist=rf::mix(V3{side*.224f,-.122f,.064f+.18f*swing},V3{side*.183f,.193f,.438f},pose.sit);
        if (pose.wash>0.f) {
            const float rub=.029f*std::sin(seconds*8.f+side*2.f);
            wrist=rf::mix(wrist,V3{side*.053f+rub,-.030f,.435f+.016f*std::sin(seconds*8.f)},pose.wash);
        }
        if (side>0.f && pose.eat>0.f) wrist=rf::mix(wrist,V3{.026f,.456f,.185f},pose.eat);
        if (side<0.f) {
            const float reachNotebook=smooth(24.8f,25.9f,seconds)*(1.f-smooth(27.29f,garageCut,seconds));
            const auto paperRest=rf::transformPoint(rf::inverse(trunk),{1.37f,.848f,2.95f});
            wrist=rf::mix(wrist,paperRest,reachNotebook);
        }
        const auto elbow=hinge(shoulder,wrist,.283f,.245f,{side*.35f,-.8f,-.34f});
        const auto cuff=rf::mix(elbow,wrist,pose.wash>0.f?.79f:.92f);
        const auto sleeve=sleeves_[unsigned(side>0.f)];
        renderer.updateMesh(sleeve,character_art::continuousSleeve(shoulder+V3{-side*.026f,.012f,0},elbow,cuff));
        scene_detail::submit(renderer,sleeve,shirt,trunk,++id);
        limb(trunk,skin,cuff,wrist,.050f);
        const auto hand=trunk*segment(wrist,wrist+rf::normalized(wrist-elbow));
        const float closed=rf::clamp(.19f+.15f*pose.gait+.40f*(side>0.f?pose.eat:0.f)+.18f*pose.wash);
        part(shapes_.sphere,skin,hand,{0,.033f,0},{.067f,.077f,.033f});
        for (unsigned finger=0;finger<4u;++finger) {
            constexpr std::array lengths{.043f,.052f,.055f,.047f};
            const float x=side*(float(finger)*.014f-.019f),length=lengths[finger];
            const V3 root{x,.057f,0.f}, joint{x*1.10f,.057f+length*.63f,.011f*closed};
            limb(hand,skin,root,joint,.014f);
            limb(hand,skin,joint,{x*1.16f,.057f+length*(1.f-.42f*closed),.031f*closed},.011f);
        }
        limb(hand,skin,{-side*.018f,.018f,0},{-side*.038f,.059f,.014f},.020f);
        if (side>0.f && seconds>=sitAtTable && seconds<notebookCut) {
            const V3 bowl=wrist+rf::mix(V3{-.016f,-.016f,.135f},V3{-.018f,.058f,-.037f},pose.eat);
            limb(trunk,metal,wrist,bowl,.010f);
            part(shapes_.sphere,metal,trunk,bowl,{.034f,.009f,.047f});
        }
    }
}

} // namespace relay::career_intro
