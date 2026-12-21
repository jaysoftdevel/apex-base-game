#pragma once

#include "race/wall_contact.hpp"
#include "scene/wall_embers.hpp"
#include <stdexcept>

namespace relay::test {
inline void wallGrind(const Vehicle& player) {
    const auto expect=[](bool pass) {
        if (!pass) throw std::runtime_error("Wall impact or sliding contact regression");
    };
    jsd::ContactMotion m;
    m.position={0,.6f,0};
    m.normal={1,0,0};
    m.tangent={0,0,34.f};
    m.slidingSpeedMps=34.f;
    m.normalImpulseNs=player.spec().mass*1.6f;
    const auto a=wall::sample(player,m,true,.2f);
    m.normal=m.normal*-1.f;
    m.tangent=m.tangent*-1.f;
    const auto b=wall::sample(player,m,false,.2f);
    expect(a.normal.x==-1.f && a.normal.x==b.normal.x && b.tangent.z==a.tangent.z &&
           a.speed==34.f && a.load>.99f);
    expect(wall::sample(player,m,false,-1.f).speed==0.f);
    m.slidingSpeedMps=.25f;
    expect(wall::sample(player,m,false,.2f).speed==0.f);
    expect(wall::heat(a,0.f,2.f)>wall::heat(a,1.f,2.f));
    auto cold=a;
    cold.speed=1.f;
    expect(wall::heat(cold,0.f,4.f)==0.f);
    auto held=a;
    float gap=0.f;
    wall::advance(held,gap,{},a.point,.01f);
    expect(held.load>0.f && held.load<a.load && held.point.z>0.f);
    wall::advance(held,gap,{},a.point,.025f);
    expect(held.speed==0.f);
    wall::advance(held,gap,a,a.point,.01f);
    wall::advance(held,gap,{},{19,3,7},.01f);
    expect(held.speed==0.f);
    for (unsigned hz:{24u,30u,60u,144u}) {
        unsigned sparks=0;
        float carry=0.f;
        for (unsigned i=0;i<hz;++i) sparks+=wall::emitted(183.5f,1.f/float(hz),carry);
        expect(sparks==183u);
    }
    V3 position{0,.05f,0},velocity{0,-3.f,11.f};
    float elapsed=0.f;
    wall::integrate(position,velocity,.03f,1.9f,.01f,elapsed);
    expect(position.y>=.01f && velocity.y>0.f && velocity.z<8.f && elapsed>0.f);
    const auto hot=wall::temperature(0.f,1.f),dim=wall::temperature(.85f,1.f);
    expect(hot.r>hot.g && hot.g>hot.b && dim.g/dim.r<hot.g/hot.r && dim.r<hot.r*.35f);
}
} // namespace relay::test
