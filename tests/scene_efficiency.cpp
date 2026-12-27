#include "scene_visibility.hpp"
#include "scene/asset_pipeline.hpp"
#include "scene/driving_optics.hpp"
#include "scene/stream_window.hpp"
#include "shadow_work.hpp"
#include <frontier/detail/driving_shutter.hpp>
#include <atomic>
#include <memory>
#include <thread>
#include "parcel_light.hpp"
#include "occlusion_grid.hpp"
#include "scenery/grove_maps.hpp"
#include "weather_synth.hpp"
#include <frontier/object_pool.hpp>

#include <cmath>
#include <iostream>
#include <random>
#include <stdexcept>
#include <vector>

namespace {
void require(bool condition,const char* why) {
    if (!condition) throw std::runtime_error(why);
}

void visibility() {
    std::mt19937 rng(991);
    std::uniform_real_distribution<float> coord(-540.f,540.f),radius(.05f,37.f);
    std::vector<rf::VisibilityBounds> boxes;
    for (unsigned i=0;i<4096;++i)
        boxes.push_back({{coord(rng),coord(rng)*.18f,coord(rng)},{radius(rng),radius(rng),radius(rng)}});
    const auto get=[&](unsigned i){return boxes.at(i);};
    relay::SceneVisibility tree;
    tree.build(3001,get);
    tree.append(3001,4096,get);
    for (int view=0;view<32;++view) {
        const rf::V3 eye{coord(rng),7,coord(rng)};
        const auto matrix=rf::cameraVisibilityMatrix(eye,{std::sin(float(view)),0,std::cos(float(view))},
                                                      60,1.77f,.1f,600.f,1.f);
        rf::CullingFrustum frustum(matrix);
        std::vector<unsigned> seen(boxes.size());
        tree.queryFrustum(frustum,eye,320.f,[&](unsigned i,const auto&){++seen.at(i);});
        for (std::size_t i=0;i<boxes.size();++i)
            require(seen[i]==unsigned(frustum.intersects(boxes[i]) && boxes[i].distanceSquared(eye)<=320.f*320.f),
                    "hierarchical clipping diverged from direct test");
    }

    const auto matrix=rf::cameraVisibilityMatrix({},{0,0,1},75,1.77f,.1f,900.f,1.f);
    relay::OcclusionGrid grid(matrix);
    for (int x:{-24,2}) grid.add({{float(x),-15,16},{22,0,0},{0,30,0},{0,0,-1}}, {},300.f);
    const rf::VisibilityBounds gap{{0,0,64},{3,4,1}},behind{{-29,0,64},{12,8,2}};
    require(!grid.hides(gap) && grid.hides(behind),"wall and gap setup");
    const relay::OpaqueFacade wall{{-5,-5,2},{10,0,0},{0,10,0},{0,0,-1}};
    const relay::ParcelLight light({&wall,1});
    const auto shade=light.shade({1,1,1,.25f},{},{0,0,1});
    const auto exposed=light.shade({1,1,1,.25f},{},{0,0,-1});
    require(shade.r<exposed.r && shade.b>0.f && shade.a==.25f,"diffuse wall bake");
    const auto flat=grid;
    grid.seal();
    for (unsigned i=0;i<25000;++i) {
        const rf::VisibilityBounds box{{coord(rng)*.24f,coord(rng)*.14f,coord(rng)*.17f+70.f},
                                       {radius(rng),radius(rng),radius(rng)*.5f}};
        require(flat.hides(box)==grid.hides(box),"tile depth changed the visibility result");
    }
    require(!grid.hides(gap) && grid.hides(behind),"tile swallowed an opening");
    grid.add({{-5,-15,14},{10,0,0},{0,30,0},{0,0,-1}}, {},300.f);
    require(grid.hides(gap),"depth changed after seal");
    grid.seal();
    require(grid.hides(gap) && !grid.hides({{0,0,8},{1,1,1}}),"near geometry was culled");
}

void horizon() {
    using namespace relay::scene_detail;
    constexpr auto rest=streamWindow(0,false,false,false);
    constexpr auto flat=streamWindow(73,false,false,false);
    constexpr auto bend=streamWindow(73,true,false,false);
    constexpr auto busy=streamWindow(73,true,true,false);
    constexpr auto entry=streamWindow(73,true,false,true);
    static_assert(entry.slots==0 && entry.reach==0);
    static_assert(bend.slots<=StreamWindow::capacity && busy.slots<flat.slots);
    static_assert(bend.scale>flat.scale && flat.scale>rest.scale && flat.reach>rest.reach);
    static_assert(bend.reveal>0 && busy.reveal==0 && rest.reveal==0);
    const auto matrix=[](float scale) {
        return rf::cameraVisibilityMatrix({},{0,0,1},90.f,1.f,.1f,600.f,scale);
    };
    for (unsigned resolution:{320u,720u,1080u,2160u}) {
        const auto vp=matrix(rf::rasterGuardScale(resolution,resolution));
        const rf::CullingFrustum draw(vp);
        const rf::CullingFrustum guard(matrix(bend.scale));
        const auto point=[](float x){ return rf::VisibilityBounds{{x,0,100},{.01f,.01f,.01f}}; };
        require(draw.intersects(point(100.f+200.f/float(resolution))),"clipped one-pixel jitter");
        require(!draw.intersects(point(110)) && guard.intersects(point(110)),"warm-only object drawn");
        require(!draw.intersects(point(136)) && guard.intersects(point(136)),"turn preload lost");
        require(draw.intersects({{118,0,100},{22,1,1}}),"large object clips the viewport edge");
        const auto sun=rf::normalized(rf::V3{1,1,0});
        const rf::gfx::detail::SunReceiverHull receivers(vp,sun,.01f);
        require(receivers.contributes(point(110)),"discarded offscreen sun caster");
        require(!receivers.contributes(point(-110)),"unreachable shadow caster retained");
    }
    const auto matrixFor=[](rf::V3 dir,float scale) {
        return rf::cameraVisibilityMatrix({},dir,69,1.78f,.1f,2400.f,scale);
    };
    // Sweep through sharp turns. The warming set must cover every visible bounds.
    for (int step=0;step<64;++step) {
        const auto angle=float(step)*.2f;
        const rf::V3 dir{std::sin(angle),0,std::cos(angle)};
        const auto window=streamWindow(float(step)*2.f,step%2==0,false,false);
        const rf::CullingFrustum viewport(matrixFor(dir,rf::rasterGuardScale(1280,720)));
        const rf::CullingFrustum guard(matrixFor(dir,window.scale));
        for (int x=-12;x<=12;++x) for (int z=-12;z<=12;++z) {
            const rf::VisibilityBounds bounds{{float(x)*9.f,4,float(z)*9.f},{2,5,4}};
            require(!viewport.intersects(bounds) || guard.intersects(bounds),"visible bounds outside warm guard");
        }
    }
}

void shutter() {
    using namespace relay::scene_detail;
    using namespace rf::gfx::detail;
    require(!shutterTravel(60,0,0,true) && !shutterTravel(60,1,1,true) &&
            !shutterTravel(80,1,0,false) && !shutterTravel(16,1,0,true),"shutter bypassed off switch");
    float previous=0;
    for (int speed=0;speed<=120;++speed) {
        const float travel=shutterTravel(float(speed),.6f,0,true);
        require(travel>=previous && travel<=1,"non-monotone shutter");
        previous=travel;
        for (bool radialOnly:{false,true}) {
            const float edge=roadShutter(travel,radialOnly);
            const float boost=boostShutter(.6f,1,1,1);
            const float combined=boost+edge*(1-boost);
            require(edge>=0.f && edge<=1.f && combined<=1.f,"radial overdrive");
        }
    }
    require(roadShutter(1,false)>.42f && drivingShutterGain(1,0)>3.70f,"high speed exposure");
    require(shutterPixels(0,1)==0.f && shutterPixels(4,0)==65.f &&
            shutterPixels(4,1)>84.f && shutterFractionLimit(1)>1.59f,"velocity clamp");
}

void assets() {
    using relay::scene_detail::prepareInOrder;
    constexpr std::array<unsigned,4> items{2,5,7,9};
    const auto owner=std::this_thread::get_id();
    std::vector<unsigned> installed;
    std::atomic<int> active{};
    std::atomic<bool> largeDone{};
    prepareInOrder(std::span<const unsigned>(items),[&](unsigned item) {
        require(++active==1,"overlapping decoders");
        if (item==7) require(largeDone.load(),"decoded ahead of an oversized asset");
        --active;
        return std::make_unique<unsigned>(item*3u);
    },[&](unsigned item,std::unique_ptr<unsigned> decoded) {
        require(owner==std::this_thread::get_id() && *decoded==item*3u,"wrong installation thread or payload");
        if (item==5) largeDone=true;
        installed.push_back(item);
    },[](const auto& data){return *data!=15;},[&] { require(owner==std::this_thread::get_id(),"pump thread"); });
    require(std::ranges::equal(installed,items),"out of order or missing install");
    installed.clear();
    bool propagated=false;
    try {
        prepareInOrder(std::span<const unsigned>(items),[](unsigned i) {
            if (i==5) throw std::logic_error("failed decode");
            return i;
        },[&](unsigned i,unsigned) {installed.push_back(i);},[](unsigned){return true;},[]{});
    } catch (const std::logic_error&) { propagated=true; }
    require(propagated && installed==std::vector<unsigned>{2},"failed decode published or swallowed");
}

void clumps() {
    using namespace relay::grove;
    for (unsigned quality=0;quality<4;++quality) {
        const auto d=switchDistance(quality,1.f);
        require(!useImpostor(false,d,d,true) && useImpostor(true,d,d,true),"LOD hysteresis");
        require(!useImpostor(true,165,d,true) && useImpostor(false,1000,d,true),"distance LOD");
        require(!useImpostor(true,1000,d,false),"untextured impostor");
        require(switchDistance(quality,1.5f)>d,"telephoto reach");
        require(trimU(quality,0)>.25f*float(quality) && trimU(quality,1)<.25f*float(quality+1),"trim gutter");
    }
    require(sky().sample(0,.68f)<sky().sample(0,1.f),"skylight bake");
    const auto crown=crownAtlas(),wood=barkTrims();
    require(crown.rgba==crownAtlas().rgba && wood.rgba==barkTrims().rgba,"non-deterministic maps");
    const auto relief=barkRelief(wood);
    require(relief.normal.rgba.size()==wood.rgba.size() && relief.orm.rgba.size()==wood.rgba.size(),
            "relief map sizes");
    unsigned coverage[4]{};
    for (int y=0;y<512;++y) for (int x=0;x<512;++x) {
        const auto a=(y*512+x)*4+3;
        require(wood.rgba[a]==255,"transparent bark");
        require(relief.normal.rgba[a-1]>127 && relief.orm.rgba[a-1]==0 && relief.orm.rgba[a-2]>200,
                "invalid wood finish");
        coverage[(y/256)*2+x/256]+=unsigned(crown.rgba[a]!=0);
    }
    for (auto count:coverage) require(count>5000 && count<53000,"cutout coverage");
}

void pool() {
    rf::ObjectPool<int> slots(3);
    for (int i=1;i<=3;++i) require(slots.push_back(i),"pool fill");
    require(!slots.push_back(4),"pool overflow");
    auto* recycled=&slots.active()[1];
    slots.eraseIf([](int v){return v==2;});
    require(slots.push_back(5) && recycled==&slots.active()[2],"slot not reused");
    require(slots.active()[0]==1 && slots.active()[1]==3 && slots.active()[2]==5,"sprite order");
    slots.clear();
    slots.resetBudget(1);
    require(slots.size()==0 && slots.push_back(6) && !slots.push_back(7),"density change");
}

void sound() {
    for (unsigned rate:{8000u,44100u,48000u,96000u}) {
        relay::WeatherSynth a,b;
        a.prepare(rate);
        b.prepare(rate);
        require(a.next(0,0,false)==std::array<float,2>{},"calm weather");
        double power=0,stereo=0;
        for (unsigned n=0;n<rate;++n) {
            const bool inside=n>rate/2;
            const auto v=a.next(.088f,.054f,inside);
            require(v==b.next(.088f,.054f,inside),"synthesis is not deterministic");
            require(std::abs(v[0])<.25f && std::abs(v[1])<.25f,"unbounded weather voice");
            power+=v[0]*v[0];
            stereo+=std::abs(v[0]-v[1]);
        }
        require(power>1.e-6*rate && stereo>1.f,"missing stereo detail");
    }
}
}
int main() try {
    horizon();
    shutter();
    assets();
    visibility();
    clumps();
    pool();
    sound();
    std::cout<<"Visibility, streaming, shutter, ordered decode, depth, groves, pooling and stereo synthesis passed\n";
} catch (const std::exception& e) {
    std::cerr<<e.what()<<'\n';
    return 1;
}
