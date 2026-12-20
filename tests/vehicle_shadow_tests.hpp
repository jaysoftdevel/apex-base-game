#pragma once

#include "scene/vehicle_contacts.hpp"
#include <algorithm>
#include <array>
#include <cmath>

namespace relay {

template<class Check>
void verifyVehicleShadowContacts(Check check) {
    for (const auto model:{CarClass::FoundryGt,CarClass::GritlinePickup}) {
        const auto& car=carSpec(model);
        const auto pose=rf::compose({0.f,car.ride,0.f});
        std::array<Wheel,4> wheels{};
        for (unsigned i=0;i<4u;++i) {
            auto& wheel=wheels[i];
            wheel.grounded=true;
            wheel.contactBlend=1.f;
            wheel.contact=car.wheelMount(i);
            wheel.contact.y=0.f;
            wheel.springLength=car.ride+wheelMountHeight-car.radius(i<2);
            wheel.deflection=.013f;
        }
        Damage damage{};
        std::array<bool,5> emitted{};
        float halfLength=0.f;
        const auto draw=[&](float floorFallback) {
            emitted.fill(false);
            scene_detail::vehicleContacts(car,pose,wheels,damage,{},100u,1.f,floorFallback,[&](const gfx::Draw& d) {
                const auto spot=unsigned(d.objectId-100u);
                check(spot<5u && !emitted[spot],"Vehicle contact submitted more than once");
                emitted.at(spot)=true;
                check(!d.material.castShadow && !d.material.receiveShadow && !d.material.castLocalShadow &&
                      !d.captureInReflections && !d.captureInProbes,
                      "Ambient fallback was lit, reflected or added to the shadow map");
                const auto& m=d.modelMatrix.value();
                const float hw=rf::length(rf::transformVector(m,{1,0,0}));
                const float hl=rf::length(rf::transformVector(m,{0,0,1}));
                if (spot==4u) {
                    check(hw<=car.width*.501f && hl<=car.length*.501f,
                          "Fallback floor darkened the road beyond the chassis");
                } else {
                    check(hw<=car.tread(spot<2)*.5f+.023f && hl<car.radius(spot<2),
                          "Contact patch is wider or longer than the tyre");
                    if (!spot) halfLength=hl;
                }
            });
            return std::count(emitted.begin(),emitted.end(),true);
        };
        check(draw(0.f)==4 && !emitted[4],"Sun shadow received an extra chassis silhouette");
        const auto lightlyLoaded=halfLength;
        wheels[0].deflection=.028f;
        check(draw(1.f)==5 && halfLength>lightlyLoaded,"Ground contact ignored tyre compression");
        damage.detached=crashPart(CrashPart::LeftFrontWheel);
        check(draw(0.f)==3 && !emitted[0],"Detached wheel still shaded the road");
        for (auto& wheel:wheels) wheel.grounded=false;
        check(draw(1.f)==0,"Airborne vehicle retained its contact shadow");
    }
}

}
