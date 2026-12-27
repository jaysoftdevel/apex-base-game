#include "scene_visibility.hpp"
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
    visibility();
    clumps();
    pool();
    sound();
    std::cout<<"Frustum, depth, groves, pooling and stereo synthesis passed\n";
} catch (const std::exception& e) {
    std::cerr<<e.what()<<'\n';
    return 1;
}
