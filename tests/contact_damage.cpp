#include "vehicle.hpp"
#include <cmath>
#include <iostream>
#include <stdexcept>

namespace {
using namespace relay;
void require(bool ok,const char* why) {
    if (!ok) throw std::runtime_error(why);
}
void exercise(jsd::PhysicsWorld& world,CarClass model) {
    const auto& spec=carSpec(model);
    Vehicle car(world,model,{},spec.color,10.f);
    // Rotate the car to guard against mixing body and world coordinates.
    car.previous.rotation=car.state.rotation={0,.6f,0,.8f};
    const auto basis=rf::compose({},car.previous.rotation);
    const auto vector=[&](V3 v) { return rf::transformVector(basis,v); };
    const float x=spec.width*.474f;
    const auto hit=[&](float speed,V3 tangent=V3{}) {
        car.collide(car.previous,{},vector({0,0,-1}),speed,vector(tangent),
                    V3{.1f,0,spec.length*.46f});
    };
    float previous=0.f;
    for (float speed:{5.f,14.5f,24.f,34.f}) {
        car.damage={};
        hit(speed);
        const auto& d=car.damage;
        require(d.scarCount!=0 && !d.scars[0].stroke(),"Impact lost its dent");
        const auto& dent=d.scars[0];
        const float depth=rf::length(dent.offset);
        require(depth>previous && depth<=dent.radius*.48f,"Non-progressive crush");
        require(dent.radius<=1.3f && d.engine>=0.f && d.engine<=1.f,"Damage exceeds save bounds");
        if (speed==5.f)
            require(depth<.035f && d.body<.04f && !d.missingParts(),"Low-speed bump tore off panels");
        if (speed==14.5f)
            require(depth>.11f && d.body>.24f && d.body<.4f,"Medium-speed work produced a shallow dent");
        if (speed==24.f)
            require(depth>.23f && d.body>.65f && d.hoodLost,"Severe frontal crash lacked structural damage");
        require(dent.offset.z<0.f && std::abs(dent.offset.x)<1.e-5f,"Dent left the impact axis");
        for (unsigned j=1;j<d.scarCount;++j)
            require(d.scars[j].abrasion==0.f,"A buckle created a second paint mark");
        previous=depth;
    }
    car.damage={};
    hit(80.f);
    require(car.damage.scars[0].radius<=1.3f && rf::length(car.damage.scars[0].offset)<=.525f &&
            car.damage.body==1.f,"Extreme impact exceeded crush room or save bounds");
    car.damage={};
    hit(14.5f);
    const auto first=rf::length(car.damage.scars[0].offset);
    hit(14.5f);
    require(car.damage.scarCount==1 && rf::length(car.damage.scars[0].offset)>first+.01f,"Lost plastic work");
    require(rf::length(car.damage.dentAt({0,0,-.45f*spec.length},.2f))<.001f,"Dent reached opposite bumper");
    car.damage={};
    hit(1.5f);
    const auto slide=[&](float z,float speed,unsigned other=91u) {
        car.traceScrape({},vector({-1,0,0}),vector({2,0,speed}),.8f,
                        V3{x,0,z-spec.massCenter()},other,1.f/120.f);
    };
    slide(0.f,0.f);
    require(!car.damage.scarCount,"Static pressure scratched the paint");
    // A flat wall may keep touching the same bumper corner for a long time.
    // Slide distance should wear through the paint without stretching the path.
    const auto grind=[&](int hz) {
        car.endScrape();
        car.damage={};
        const auto rub=[&] {
            car.traceScrape({},vector({-1,0,0}),vector({0,0,12}),.5f,
                V3{x,0,spec.length*.46f},18u,1.f/float(hz));
        };
        rub();
        const float initial=car.damage.scars[0].abrasion;
        for (int k=1;k<hz/2;++k) rub();
        const auto& spot=car.damage.scars[0];
        require(car.damage.scarCount==1 && spot.stroke() && spot.abrasion>initial+.2f &&
            spot.abrasion>.95f && spot.radius==PanelScar::tip &&
            spot.travel.z<-.999f && !car.damage.missingParts() && car.damage.body==0.f,
            "Sustained rubbing failed to remove the finish locally");
        return spot.abrasion;
    };
    const float slow=grind(60);
    require(std::abs(slow-grind(240))<.0001f,"Paint loss changed with tick frequency");
    car.endScrape();
    car.damage={};
    for (int j=0;j<=10;++j) slide(.2f-.04f*float(j),6.f);
    const auto& stroke=car.damage.scars[0];
    require(car.damage.scarCount==1 && stroke.stroke() && stroke.travel.z<-.999f &&
            std::abs(stroke.center.z)<1.e-4f && std::abs(stroke.center.x-x)<1.e-4f &&
            std::abs(stroke.radius-.2f-PanelScar::tip)<1.e-4f,"Trace missed its endpoints");
    require(car.damage.body==0.f && stroke.visualCrush()==0.f,"Grazing contact crushed the car");
    for (int j=0;j<20;++j) slide(-.2f,60.f);
    require(car.damage.scarCount==1 && stroke.radius<.221f,"Speed manufactured unwitnessed travel");
    car.endScrape();
    slide(-.22f,6.f);
    slide(-.23f,6.f,92u);
    slide(-.20f,-6.f,92u);
    slide(.42f,-6.f,92u);
    require(car.damage.scarCount==5 && car.damage.scars[3].travel.z>.999f,
            "Joined across a gap, object switch, reversal or contact jump");
    car.endScrape();
    car.damage={};
    hit(23.f);
    const float direct=rf::length(car.damage.scars[0].offset);
    car.damage={};
    hit(23.f,{16,0,0});
    require(std::abs(direct-rf::length(car.damage.scars[0].offset))<.00001f,
        "Tangential speed counted as crush energy");
    require(car.damage.scarCount==2 && car.damage.scars[0].travel.x<-.999f &&
            car.damage.scars[1].abrasion==0.f,"Glancing crease lost direction");
    for (unsigned i=0;i<32;++i) slide(.12f,12.f,i);
    require(car.damage.scarCount==car.damage.scars.size() && rf::length(car.damage.scars[0].offset)>.1f,
            "Repeated light scuffs evicted structural damage");
}
}
int main() try {
    jsd::PhysicsWorld world(rf::V3{0,-9.80665f,0},1);
    exercise(world,relay::productionCar);
    exercise(world,relay::CarClass::GritlineSedan);
    exercise(world,relay::CarClass::Portliner);
    for (unsigned m=relay::firstNpc;m<relay::carModelCount;++m)
        if (relay::installedTraffic(relay::CarClass(m))) exercise(world,relay::CarClass(m));
    std::cout<<"Vehicle contact damage checks passed\n";
} catch (const std::exception& e) {
    std::cerr<<e.what()<<'\n';
    return 1;
}
