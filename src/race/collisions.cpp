#include "race.hpp"
#include "paint_finishes.hpp"
#include "wall_contact.hpp"
#include "legacy_vehicle_limits.hpp"

#include <jsd/project.hpp>
#include <algorithm>
#include <cmath>
#include <utility>

namespace relay {

void Race::addPromenade(const PromenadeGround& promenade) {
    if (promenade.triangles().empty()) return;
    wallBodies_.insert(world_.staticTriangleMesh(promenade.triangles(),.64f).value);
    promenade_=&promenade;
    weatherSurface_.setPromenade(promenade);
}
float Race::wallMetal(jsd::Body solid,V3 normal) const {
    // Do not turn the top of a deck or the underside of an overpass into a
    // wall. Only permanent structure IDs participate, so deferred audio can
    // classify a cached contact even after the other body was destroyed.
    if (solid==jsd::Body{} || std::abs(normal.y)>.55f) return -1.f;
    if (motorwayBarrier(solid)) return .54f; // Cast parapet, galvanized fittings.
    return wallBodies_.contains(solid.value)?.20f:-1.f;
}

namespace {
// Longitudinal stations are fractions of chassis length. Heights are fractions of
// the overall height above ground. Only collision proxy dimensions are stored here.
struct DetachmentBounds {
    float hoodRear, hoodFront, trunkSeam, mirror;
    float hoodHeight, trunkHeight;
};

constexpr DetachmentBounds detachmentBounds{.135f,.448f,-.322f,.072f,.694f,.689f};
}

void Race::fragment(const Vehicle& vehicle,const Impact& impact,CrashPart panel) {
    if (debris_.size()>=32)
        return;
    const auto& spec=vehicle.spec();
    const auto basis=vehicle.pose(1.f)*rf::compose({0,0,-spec.massCenter()});
    const V3 above=rf::transformVector(basis,{0,1,0});
    const auto& design=detachmentBounds;
    const bool wheel=(crashPart(panel)&wheelCrashParts)!=0;
    const unsigned corner=wheel?unsigned(panel)-unsigned(CrashPart::LeftFrontWheel):0u;
    const float side=(wheel?corner%2==0:panel==CrashPart::LeftMirror || panel==CrashPart::LeftSkirt)?-1.f:1.f;
    V3 pivot,extents;
    float mass=9.f;
    switch (panel) {
    case CrashPart::Hood: {
        const float z=(design.hoodRear+design.hoodFront)*.5f;
        pivot={0,design.hoodHeight*spec.height-spec.ride,z*spec.length};
        extents={spec.width*.34f,.042f,(design.hoodFront-design.hoodRear)*spec.length*.45f};
        mass=12.f;
        break;
    }
    case CrashPart::RearDeck: {
        const float z=(design.trunkSeam-.5f)*.5f;
        pivot={0,design.trunkHeight*spec.height-spec.ride,z*spec.length};
        extents={spec.width*.35f,.061f,(design.trunkSeam+.5f)*spec.length*.39f};
        break;
    }
    case CrashPart::Wing:
        pivot=aeroCenter(spec,AeroRearWing,0.f);
        extents={spec.width*.41f,.077f,spec.length*.057f};
        break;
    case CrashPart::FrontBumper: case CrashPart::RearBumper:
        pivot={0,spec.height*.306f-spec.ride,spec.length*(panel==CrashPart::FrontBumper?.455f:-.455f)};
        extents={spec.width*.43f,spec.height*.118f,.17f};
        mass=8.f;
        break;
    case CrashPart::LeftMirror: case CrashPart::RightMirror:
        pivot={side*spec.width*.54f,spec.height*.62f-spec.ride,design.mirror*spec.length};
        extents={.115f,.057f,.09f};
        mass=1.4f;
        break;
    case CrashPart::LeftSkirt: case CrashPart::RightSkirt:
        pivot={side*spec.width*.46f,spec.height*.135f-spec.ride,0};
        extents={.074f,.053f,spec.wheelbase*.28f};
        mass=4.f;
        break;
    case CrashPart::LeftFrontWheel: case CrashPart::RightFrontWheel:
    case CrashPart::LeftRearWheel: case CrashPart::RightRearWheel: {
        const float radius=spec.radius(corner<2);
        pivot={0,0,0};
        extents={radius,radius,radius};
        mass=17.f+spec.tread(corner<2)*25.f;
        break;
    }
    default: return;
    }
    jsd::BodySettings shape;
    constexpr float clearance=.032f;
    V3 releaseAxis=above;
    V3 mount=pivot;
    if (wheel) {
        mount=vehicle.localWheel(corner);
        mount.y-=vehicle.wheels[corner].springLength*.43f;
        mount.z+=spec.massCenter();
        mount.y+=.04f;
        const float treadHalf=spec.tread(corner<2)*.5f;
        mount.x=side*(spec.width*.474f+treadHalf+clearance);
        releaseAxis=rf::transformVector(basis,{side,0,0});
    } else if (panel==CrashPart::FrontBumper || panel==CrashPart::RearBumper) {
        const float end=panel==CrashPart::FrontBumper?1.f:-1.f;
        mount.z=spec.massCenter()+end*(spec.length*.460f+extents.z+clearance);
        releaseAxis=rf::transformVector(basis,{0,0,end});
    } else if (panel==CrashPart::LeftMirror || panel==CrashPart::RightMirror ||
               panel==CrashPart::LeftSkirt || panel==CrashPart::RightSkirt) {
        mount.x=side*std::max(std::abs(mount.x),spec.width*.474f+extents.x+clearance);
        releaseAxis=rf::transformVector(basis,{side,0,0});
    } else {
        mount.y=std::max(mount.y,spec.halfHeight+extents.y+clearance);
    }
    shape.position=rf::transformPoint(basis,mount);
    shape.halfExtent=extents;
    shape.rotation=vehicle.state.rotation;
    shape.mass=mass;
    shape.restitution=.22f;
    shape.friction=.6f;
    shape.angularDampingPerSecond=.5f;
    jsd::Body body;
    Quat meshRotation;
    if (wheel) {
        constexpr float diagonal=.70710678118f;
        const auto q=vehicle.state.rotation;
        shape.rotation={diagonal*(q.x-q.y),diagonal*(q.y+q.x),diagonal*(q.z-q.w),diagonal*(q.w+q.z)};
        meshRotation={0,0,diagonal,diagonal};
        extents.y=spec.tread(corner<2)*.5f;
        body=world_.cylinder(shape,extents.y,extents.x);
    } else {
        body=world_.box(shape);
    }
    const V3 inherited=vehicle.state.velocity+rf::cross(vehicle.state.angularVelocity,shape.position-vehicle.state.position);
    auto separation=releaseAxis*(1.15f+1.6f*impact.severity)+above*.55f;
    if (!wheel) {
        const float tangentSpeed=rf::length(impact.tangent);
        if (tangentSpeed>.05f) separation+=impact.tangent*(std::min(tangentSpeed,24.f)*.08f/tangentSpeed);
    }
    world_.velocity(body,inherited+separation);
    const float spin=wheel?rf::clamp(vehicle.wheels[corner].omega,-65.f,65.f):0.f;
    const auto tumble=rf::transformVector(basis,{spin,0,0});
    const auto lever=impact.point-shape.position;
    const auto twist=wheel?V3{}:rf::cross(lever,separation)*(.62f+impact.severity*.35f);
    world_.angularVelocity(body,vehicle.state.angularVelocity+tumble+twist);
    auto style=vehicle.bodyStyle;
    style.paint=vehiclePaint(style.paint,&vehicle!=&racers.front().vehicle);
    debris_.push_back({body,vehicle.model,panel,style,vehicle.setup.aeroTier,vehicle.color,pivot,
        vehicle.damage.scars,wheel?uint8_t{}:vehicle.damage.scarCount,extents,meshRotation,0.f});
}
void Race::collisions(float dt,DriveTimes* timing) {
    struct Participant {
        Vehicle* vehicle{};
        Racer* racer{};
        TrafficCar* traffic{};
        unsigned racerIndex=fieldSize;
    };
    struct Crash {
        Participant actor;
        V3 point{}, normal{}, tangent{}, localPoint{};
        float equivalentSpeed{};
        bool twoCars=false;
        unsigned roadsideAppearance=~0u;
        float wallMetal=-1.f;
    };
    struct Scuff {
        Participant actor;
        V3 point{}, normal{}, tangent{}, localPoint{};
        jsd::Body other{};
        float strength{};
        float wallMetal=-1.f;
    };
    constexpr std::size_t participants=fieldSize+AmbientTraffic::maxCars;
    std::array<Crash,participants> crashes{};
    std::array<Scuff,participants> scuffs{};
    const auto actor=[&](jsd::Body body)->Participant {
        for (unsigned i=0;i<racers.size();++i)
            if (racers[i].vehicle.body==body)
                return {&racers[i].vehicle,&racers[i],nullptr,i};
        if (auto* traffic=traffic_.find(body))
            return {&traffic->vehicle,nullptr,traffic};
        return {};
    };
    const auto slot=[&](const Participant& hit)->std::size_t {
        return hit.racer?hit.racerIndex:fieldSize+std::size_t(hit.traffic-traffic_.cars().data());
    };
    const auto isTrafficCone=[&](jsd::Body body) {
        return std::ranges::any_of(trafficCones_,[&](const TrafficCone& cone) { return cone.body==body; });
    };
    const auto scrapeStrength=[](float speed,float load) {
        return rf::clamp(speed/16.f)*(.55f+.45f*rf::clamp(load));
    };
    const auto roadside=[&](jsd::Body body)->RoadsideSign* {
        const auto found=roadsideSignBodies_.find(body.value);
        return found==roadsideSignBodies_.end()?nullptr:&roadsideSigns_[found->second];
    };
    const auto considerImpact=[&](const auto& event,float closing,float impulse,const Participant& a,
                                   const Participant& b,jsd::Body solid,const RoadsideSign* post) {
        const float invA=float(world_.massProperties(event.a).inverseMassPerKg);
        const float invB=float(world_.massProperties(event.b).inverseMassPerKg);
        const float invPair=invA+invB;
        if (invPair<=0.f) return;
        // Bound the solver's impulse estimate by the compression impulse. Its excess is rebound.
        const float energy=.5f*closing*std::min(impulse,closing/invPair);
        const bool twoCars=a.vehicle && b.vehicle;
        for (const bool first:{true,false}) {
            const auto& hit=first?a:b;
            if (!hit.vehicle) continue;
            const auto cooldown=hit.racer?hit.racer->impactCooldown:hit.traffic->impactCooldown;
            if (cooldown>0.f) continue;
            const float invMass=first?invA:invB;
            // Approximate crush compliance from vehicle mass, or assign full work to a car striking a fixed wall.
            const float share=invMass/invPair;
            float equivalentSpeed=std::sqrt(2.f*energy*share*invMass);
            if (post) equivalentSpeed=roadsideStrikeSpeed(*post,closing);
            auto& crash=crashes[slot(hit)];
            if (equivalentSpeed<std::max(2.45f,crash.equivalentSpeed)) continue;
            const float sign=first?-1.f:1.f;
            crash={hit,event.position,event.normal*sign,event.tangent*(-sign),
                first?event.localPointA:event.localPointB,equivalentSpeed,twoCars,post?post->appearance:~0u,
                wallMetal(solid,event.normal)};
        }
    };
    for (const auto& event:world_.contacts()) {
        if (timing && event.began && !event.sensor) {
            const auto driver=racers.front().vehicle.body;
            if ((event.a==driver && traffic_.find(event.b)) ||
                (event.b==driver && traffic_.find(event.a))) ++timing->npcContactStarts;
        }
        const float closing=event.closingSpeedMps;
        if (!event.began || event.sensor || closing<.45f || event.estimatedNormalImpulseNs<=0.f) continue;
        const auto a=actor(event.a),b=actor(event.b);
        if (!a.vehicle && !b.vehicle) {
            if (auto* prop=roadside(event.a); prop && prop->moving) collideRoadside(*prop,event,false);
            if (auto* prop=roadside(event.b); prop && prop->moving) collideRoadside(*prop,event,false);
            continue;
        }
        const auto solid=a.vehicle?event.b:event.a;
        if (solid==motorwayStructure_) transferBarrierImpact(event,a.vehicle?event.normal:event.normal*-1.f);
        auto* post=roadside(solid);
        if (post) collideRoadside(*post,event,true);
        if (closing<2.45f) continue;
        if (isTrafficCone(solid)) continue;
        considerImpact(event,closing,event.estimatedNormalImpulseNs,a,b,solid,post);
    }
    for (auto& racer:racers) racer.scrapeCooldown=std::max(0.f,racer.scrapeCooldown-dt);
    WallContact sliding;
    auto& player=racers.front().vehicle;
    for (const auto& contact:world_.contactMotion()) {
        if (contact.separationMetres>0.f) continue;
        // A persistent pair is not another contact start. In particular
        // never break signs or count a benchmark collision twice.
        if (contact.renewedClosingSpeedMps>=2.45f && contact.normalImpulseNs>0.f) {
            const auto a=actor(contact.a),b=actor(contact.b);
            const auto solid=a.vehicle?contact.b:contact.a;
            if ((a.vehicle || b.vehicle) && !roadside(solid) && !isTrafficCone(solid))
                considerImpact(contact,contact.renewedClosingSpeedMps,contact.normalImpulseNs,a,b,solid,nullptr);
        }
        if (contact.slidingSpeedMps<.55f) continue;
        const bool playerFirst=contact.a==player.body;
        const bool playerContact=playerFirst || contact.b==player.body;
        const float metal=playerContact?wallMetal(playerFirst?contact.b:contact.a,contact.normal):-1.f;
        if (metal>=0.f) {
            const auto candidate=wall::sample(player,contact,playerFirst,metal);
            if (candidate.load*candidate.speed>sliding.load*sliding.speed) sliding=candidate;
        }
        const auto a=actor(contact.a),b=actor(contact.b);
        if ((!a.vehicle && !b.vehicle) || isTrafficCone(a.vehicle?contact.b:contact.a)) continue;
        for (const bool first:{true,false}) {
            const auto& hit=first?a:b;
            if (!hit.vehicle) continue;
            const auto index=slot(hit);
            // Jolt reports A relative to B. Both the sliding direction and the
            // inward normal reverse on the second body. Its anchor is its own
            // surface point, before simulation moves the cars apart.
            const float sign=first?-1.f:1.f;
            const auto normal=contact.normal*sign;
            const auto& vehicle=*hit.vehicle;
            const float compression=contact.normalImpulseNs/(vehicle.spec().mass*1.35f);
            const float pressure=wall::tirePressure(vehicle,normal)/(vehicle.spec().mass*7.8f);
            const float strength=scrapeStrength(contact.slidingSpeedMps,std::max(compression,pressure));
            // Keep a body-side grind visible if the floor pan also rubs the
            // road. Only the strongest real contact within a class wins.
            const bool side=std::abs(normal.y)<.65f;
            const bool hadSide=scuffs[index].actor.vehicle && std::abs(scuffs[index].normal.y)<.65f;
            if (side!=hadSide?side:strength>scuffs[index].strength)
                scuffs[index]={hit,contact.position,normal,contact.tangent*(-sign),
                    first?contact.localPointA:contact.localPointB,first?contact.b:contact.a,strength,metal};
        }
    }
    wall::advance(wallContact_,wallGap_,sliding,player.state.position,dt);
    const auto useTerrainContact=[&](Participant hit) {
        const auto i=slot(hit);
        const float impactCooldown=hit.racer?hit.racer->impactCooldown:hit.traffic->impactCooldown;
        const auto& strike=hit.vehicle->groundStrike;
        if (impactCooldown<=0.f && strike.speed>crashes[i].equivalentSpeed)
            crashes[i]={hit,strike.point,strike.normal,strike.tangent,strike.localPoint,strike.speed,false};
        const auto& scrape=hit.vehicle->groundScrape;
        // The chassis sampler requires a ground reaction at the point. Wheel
        // slip and nearby terrain alone never qualify for paint wear.
        const float strength=scrapeStrength(scrape.speed,1.f);
        if (strength>scuffs[i].strength && (!scuffs[i].actor.vehicle || std::abs(scuffs[i].normal.y)>=.65f))
            scuffs[i]={hit,scrape.point,scrape.normal,scrape.tangent,scrape.localPoint,{},strength};
        if (!scuffs[i].actor.vehicle) hit.vehicle->endScrape();
    };
    for (unsigned i=0;i<racers.size();++i)
        useTerrainContact({&racers[i].vehicle,&racers[i],nullptr,i});
    for (auto& car:traffic_.cars())
        useTerrainContact({&car.vehicle,nullptr,&car});
    for (const auto& crash:crashes) {
        if (!crash.actor.vehicle) continue;
        const auto& hit=crash.actor;
        auto& vehicle=*hit.vehicle;
        const auto impact=vehicle.collide(vehicle.previous,crash.point,crash.normal,crash.equivalentSpeed,
            crash.tangent,crash.localPoint);
        auto& cooldown=hit.racer?hit.racer->impactCooldown:hit.traffic->impactCooldown;
        cooldown=.14f;
        if (hit.racer && impact.severity>.25f) hit.racer->caution=3.4f+impact.severity;
        if (hit.traffic) {
            hit.traffic->respondToImpact(impact.severity);
            if (crash.twoCars && impact.severity>.14f) hit.traffic->requestHorn();
        }
        impacts_.push_back({hit.racerIndex,impact,crash.roadsideAppearance,crash.wallMetal});
        constexpr uint32_t solids=(crashPart(CrashPart::RightSkirt)*2u-1u)|wheelCrashParts;
        for (unsigned i=0;i<unsigned(CrashPart::Count);++i) {
            const auto panel=static_cast<CrashPart>(i);
            if (impact.detached&solids&crashPart(panel)) fragment(vehicle,impact,panel);
        }
    }
    for (std::size_t i=0;i<scuffs.size();++i) {
        const auto& scuff=scuffs[i];
        const auto& hit=scuff.actor;
        if (!hit.vehicle) continue;
        // Preserve the full contact trail, including the first tick of a
        // heavy sideswipe. Only the sound and particle events are throttled.
        hit.vehicle->traceScrape(scuff.point,scuff.normal,scuff.tangent,scuff.strength,
            scuff.localPoint,scuff.other.value,dt);
        auto& cooldown=hit.racer?hit.racer->scrapeCooldown:hit.traffic->scrapeCooldown;
        if (cooldown>0.f || crashes[i].equivalentSpeed>7.f || rf::length(scuff.tangent)<2.25f) continue;
        impacts_.push_back({hit.racerIndex,
            Impact{.point=scuff.point,.normal=scuff.normal,.scrape=scuff.strength,.tangent=scuff.tangent},
            ~0u,scuff.wallMetal});
        cooldown=rf::mix(.17f,.083f,scuff.strength);
    }
}
void Race::updateDebris(float dt) {
    for (auto& piece:debris_) {
        piece.age+=dt;
        const auto state=world_.state(piece.body);
        const auto rotation=rf::compose({},state.rotation);
        const bool wheel=(crashPart(piece.panel)&wheelCrashParts)!=0;
        const float axial=std::abs(rotation.m[5]);
        const float halfHeight=wheel
            ?piece.halfExtent.x*std::sqrt(std::max(0.f,1.f-axial*axial))+piece.halfExtent.y*axial
            :piece.halfExtent.x*std::abs(rotation.m[1])+piece.halfExtent.y*axial+piece.halfExtent.z*std::abs(rotation.m[9]);
        const float floor=terrain().elevationAt(state.position)+halfHeight;
        if (state.position.y<floor && state.velocity.y<0) {
            world_.teleport(piece.body,{state.position.x,floor,state.position.z},state.rotation,false);
            const float drag=wheel?.93f:.73f;
            world_.velocity(piece.body,{state.velocity.x*drag,std::abs(state.velocity.y)*.24f,state.velocity.z*drag});
        }
        if (piece.age>12.f)
            world_.remove(piece.body);
    }
    std::erase_if(debris_,[](const Debris& piece){return piece.age>12.f;});
}

std::vector<RaceImpact> Race::takeImpacts() { return std::exchange(impacts_,{}); }

} // namespace relay
