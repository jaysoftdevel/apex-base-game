#include "race_effects.hpp"
#include "surface_maps.hpp"
#include "rain_streak.hpp"
#include "view_bounds.hpp"
#include "draw_helpers.hpp"
#include "vehicle_fitment.hpp"
#include "wall_embers.hpp"
#include "wet_wake.hpp"

#include <algorithm>
#include <cmath>

namespace relay {

using namespace scene_detail;

namespace {
V3 wheelHeading(V3 forward,const Wheel& wheel) {
    const V3 steered=rf::rotate(forward,wheel.steer);
    return rf::normalized(steered-wheel.normal*rf::dot(steered,wheel.normal));
}

float poweredSlip(const Vehicle& car,unsigned corner) {
    const auto& wheel=car.wheels[corner];
    const float axleDrive=corner<2?car.spec().frontDrive:1.f-car.spec().frontDrive;
    if (car.gear==0 || car.throttle<.48f || !wheel.grounded || wheel.normal.y<.35f ||
        axleDrive<.02f || wheel.surface.loose>.34f || wheel.surface.surface==Surface::Grass) return 0.f;
    const float direction=car.gear<0?-1.f:1.f;
    const float force=wheel.longitudinalForce*direction;
    const float adhesion=wheel.normalLoad*wheel.gripLimit;
    if (force<=0.f || adhesion<100.f) return 0.f;
    const float load=smooth(.15f,.64f,wheel.normalLoad/(car.spec().mass*2.452f));
    const float slip=smooth(.78f,1.52f,wheel.slipRatio*direction/wheel.surface.peakRatio);
    return load*slip*smooth(.51f,.88f,force/adhesion)*smooth(.48f,.90f,car.throttle);
}

std::optional<float> impactFloor(const Race& race,V3 contact) {
    const auto down=race.world().rayCast(contact+V3{0,.23f,0},contact-V3{0,3.8f,0},{{},false,true});
    if (down && down->normal.y>.55f) return down->position.y;
    const float ground=race.terrain().elevationAt(contact);
    if (contact.y>=ground-.12f && contact.y<=ground+3.8f) return ground;
    return {};
}
}

void RaceEffects::emit(unsigned count,V3 position,V3 velocity,gfx::ParticleStyle style,Color color,float size,float life,
                       float spread,float gravity,float drag,float stretch,float positionJitter,std::optional<float> floor) {
    const std::size_t limit=wet_wake::budget[density_];
    const bool spark=style==gfx::ParticleStyle::Spark,rain=style==gfx::ParticleStyle::Rain;
    for (unsigned i=0;i<count && particles_.size()<limit;++i) {
        const auto rnd=[&](){return random01(++sequence_);};
        const float r=rnd();
        const V3 jitter{rnd()-.5f,(spark?.1f:-.26f)+rnd()*.85f,rnd()-.5f};
        gfx::ParticleSprite sprite;
        sprite.position=position+jitter*(spark?.08f:positionJitter);
        if (floor) sprite.position.y=std::max(sprite.position.y,*floor+.038f);
        sprite.velocity=velocity+jitter*spread;
        sprite.color=color;
        sprite.style=style;
        sprite.size=size*(.81f+r*.49f);
        sprite.rotation=rain || spark?0.f:r*rf::pi*2.f;
        if (spark) sprite.size*=.54f;
        sprite.stretch=spark?.010f/std::max(.004f,sprite.size):stretch;
        sprite.softness=rain?.145f:spark?.015f:.66f;
        if (floor || spark || style==gfx::ParticleStyle::Smoke)
            sprite.flight=gfx::ParticleFlight{{},floor?V3{0,1,0}:V3{},0.f,gravity,drag,floor.value_or(0.f)};
        particles_.push_back({sprite,life*(.72f+.56f*rnd()),0,gravity,drag});
    }
}
void RaceEffects::appendMark(const MarkPoint& from,const MarkPoint& to,TireMark kind) {
    if (kind==TireMark::Rubber) {
        projectedTires_.push_front({from.center,to.center,from.width,to.width,from.opacity,to.opacity,from.uv});
        if (projectedTires_.size()>1600u) projectedTires_.pop_back();
        return;
    }
    const auto nearby=std::find_if(marks_.rbegin(),marks_.rend(),[&](const MarkChunk& chunk) {
        return chunk.mesh.vertices.size()<64u*6u && boundsDistanceSquared(to.center,chunk.lo,{})<30.f*30.f;
    });
    if (nearby==marks_.rend()) {
        marks_.emplace_back();
        marks_.back().lo=marks_.back().hi=to.center;
    } else if (nearby!=marks_.rbegin()) {
        // Batch nearby wheels together, even when the previous racer marked a different part of the road.
        std::rotate(std::prev(nearby.base()),nearby.base(),marks_.end());
    }
    auto& chunk=marks_.back();
    const auto edge=[&](const MarkPoint& point,float u) {
        constexpr std::array<Color,3> inks{{{.018f,.016f,.015f,1},{.30f,.198f,.11f,1},{.112f,.13f,.069f,1}}};
        auto color=inks[unsigned(kind)];
        color.a=point.opacity;
        const auto p=point.center+point.across*(point.width*(2.f*u-1.f));
        chunk.lo={std::min(chunk.lo.x,p.x),std::min(chunk.lo.y,p.y),std::min(chunk.lo.z,p.z)};
        chunk.hi={std::max(chunk.hi.x,p.x),std::max(chunk.hi.y,p.y),std::max(chunk.hi.z,p.z)};
        return gfx::Vertex{p,point.normal,color,u,point.uv};
    };
    chunk.mesh.smoothQuad(edge(from,0.f),edge(to,0.f),edge(to,1.f),edge(from,1.f));
    chunk.dirty=true;
}
void RaceEffects::sampleTires(const Race& race,const PavingGrid* paving) {
    const auto anchor=race.racers.front().vehicle.state.position;
    for (unsigned i=0;i<race.racers.size();++i) {
        const auto& v=race.racers[i].vehicle;
        if (i && rf::flatDistance(v.state.position,anchor)>105.f) trails_[i]={};
        else sampleTires(v,trails_[i],race.weather(),paving);
    }
    unsigned slot=0;
    for (const auto& traffic:race.traffic()) {
        auto& trail=trafficTrails_[slot++];
        const auto& car=traffic.vehicle;
        if (trail.id!=traffic.id) trail={traffic.id,{}};
        if (rf::flatDistance(car.state.position,anchor)>65.f) trail.tires={};
        else sampleTires(car,trail.tires,race.weather(),paving);
    }
    while (marks_.size()>25) {
        if (marks_.front().handle.value) retiredMarks_.push_back(marks_.front().handle);
        marks_.pop_front();
    }
}

void RaceEffects::sampleTires(const Vehicle& v,std::span<TireTrail,4> tires,const WeatherFrame& weather,
                              const PavingGrid* paving) {
    for (unsigned j=0;j<v.wheels.size();++j) {
        const auto& wheel=v.wheels[j];
        auto& trail=tires[j];
        if (!wheel.grounded || wheel.normal.y<.35f) {
            trail={};
            continue;
        }
        const auto feedback=tireFeedback(wheel,v.spec(),v.brake);
        const float spin=poweredSlip(v,j);
        const bool grass=wheel.surface.surface==Surface::Grass;
        const auto kind=grass?TireMark::Grass:wheel.surface.loose>.34f?TireMark::Loose:TireMark::Rubber;
        const float wet=std::max(weather.wetness*.62f,rf::clamp(wheel.surface.waterDepth*280.f));
        const float rubber=std::max({.78f*feedback.braking,.86f*feedback.handbrake,
            .24f*feedback.cornering,.53f*feedback.wheelspin,.78f*spin});
        const float travel=std::hypot(wheel.groundSpeed,wheel.lateralSpeed);
        const float grassLoad=rf::clamp(wheel.normalLoad/(v.spec().mass*2.452f));
        const float opacity=grass?.45f*smooth(.28f,2.4f,travel)*(.57f+.43f*grassLoad)*
                (.79f+.21f*std::max(wet,wheel.skid)):
            kind==TireMark::Loose?(dustTrails_?.18f*smooth(.29f,.9f,wheel.skid):0.f):rubber*(1.f-wet*.67f);
        const float tread=v.spec().tread(j<2);
        const float width=tread*rf::mix(.36f,.56f,grass?smooth(.09f,.74f,wheel.skid):smooth(.05f,.56f,rubber));
        V3 center=wheel.contact;
        if (grass && paving) center.y=paving->elevation(cityLayout(),center);
        center+=wheel.normal*(grass?.044f:kind==TireMark::Loose?.025f:0.f);
        if (trail.active && trail.kind==kind) {
            const V3 delta=center-trail.last.center;
            const float length=rf::length(delta);
            const float spacing=opacity<.028f?.055f:kind==TireMark::Rubber?(spin>.10f?.15f:.31f):
                grass?.25f:.18f;
            if (length>spacing && length<3.4f && std::abs(delta.y)<.45f+length*.1f) {
                const auto across=rf::normalized(rf::cross(wheel.normal,delta));
                if (rf::dot(across,across)>.5f) {
                    if (!trail.drawn) trail.last.across=across;
                    const float end=opacity<.028f?std::min(1.f,.40f/length):1.f;
                    const MarkPoint next{trail.last.center+delta*end,across,wheel.normal,
                        opacity<.028f?0.f:opacity,width,trail.last.uv+length*end*.83f};
                    appendMark(trail.last,next,kind);
                    trail={next,opacity>=.028f,true,kind};
                    continue;
                }
            } else if (length<=spacing && opacity>=.028f) {
                if (kind==TireMark::Rubber && spin>.24f && travel<1.5f && !trail.drawn) {
                    const auto heading=wheelHeading(rf::transformVector(v.pose(1.f),{0,0,1}),wheel);
                    if (rf::dot(heading,heading)>.5f) {
                        const auto side=rf::normalized(rf::cross(wheel.normal,heading));
                        const MarkPoint leading{center-heading*.115f,side,wheel.normal,opacity*.84f,width,.0f};
                        const MarkPoint trailing{center+heading*.115f,side,wheel.normal,opacity*.67f,width,.19f};
                        // Deposit one contact patch until the wheel moves and extends the trail.
                        appendMark(leading,trailing,kind);
                        trail={trailing,true,true,kind};
                        trail.last.center=center;
                    }
                }
                continue;
            }
        }
        trail={{center,{},wheel.normal,spin>.10f?opacity*.52f:0.f,width,0.f},opacity>=.028f,false,kind};
    }
}
void RaceEffects::clearMarks() {
    for (const auto& chunk:marks_)
        if (chunk.handle.value) retiredMarks_.push_back(chunk.handle);
    marks_.clear();
    projectedTires_.clear();
    visibleTires_.clear();
    trails_={};
    trafficTrails_={};
}
void RaceEffects::clear() {
    particles_.clear();
    grind_={};
    contactLumens_=0.f;
    sprays_={};
    trafficWakes_={};
    clearMarks();
    emitClock_=rainClock_=0;
    exhaustPhase_=0;
    exhaustSample_.reset();
    sequence_=1349;
}
void RaceEffects::release(gfx::Renderer& renderer) {
    clearMarks();
    for (auto mesh:retiredMarks_) renderer.destroyMesh(mesh);
    retiredMarks_.clear();
    if (treadMask_.value) renderer.destroyTexture(treadMask_);
    treadMask_={};
}
RaceEffects::RaceEffects():particles_(wet_wake::budget[2]) {}

void RaceEffects::configure(unsigned density,bool markings,bool minimalMist) {
    density=std::min(density,3u);
    if (density_!=density || minimalMist_!=minimalMist) {
        minimalMist_=minimalMist;
        emitClock_=0.f;
        if (density_!=density) particles_.resetBudget(wet_wake::budget[density]);
        density_=density;
        grind_={};
        contactLumens_=0.f;
        particles_.clear();
        sprays_={};
        trafficWakes_={};
        rainClock_=0;
        exhaustSample_.reset();
    }
    dustTrails_=markings;
}
void RaceEffects::ageParticles(float dt) {
    contactLumens_*=std::exp(-43.f*dt);
    for (auto& p:particles_.active()) {
        p.time+=dt;
        if (p.sprite.style==gfx::ParticleStyle::Spark && !p.sprite.flight) {
            wall::integrate(p.sprite.position,p.sprite.velocity,dt,p.drag,p.emberFloor,p.time);
            p.sprite.age=rf::clamp(p.time/p.lifetime);
            continue;
        }
        p.sprite.age=rf::clamp(p.time/p.lifetime);
        if (p.sprite.flight) {
            p.sprite.flight->time=p.time;
            continue;
        }
        p.sprite.velocity=p.drift+(p.sprite.velocity-p.drift)/(1.f+p.drag*dt)+V3{0,p.gravity*dt,0};
        p.sprite.position+=p.sprite.velocity*dt;
    }
    particles_.eraseIf([](const Particle& p){return p.time>=p.lifetime;});
}
bool RaceEffects::emitInterval(float dt) {
    emitClock_+=dt;
    constexpr float interval=1.f/24.f;
    if (emitClock_<interval) return false;
    emitClock_=std::fmod(emitClock_,interval);
    return true;
}
void RaceEffects::spray(const Wheel& wheel,WheelSpray& flow,V3 motion,V3 outward,float tread,
                       const WeatherFrame& weather,const jsd::PhysicsWorld* world,float emission) {
    constexpr float interval=1.f/24.f;
    const float pathSpeed=std::hypot(wheel.groundSpeed,wheel.lateralSpeed);
    const auto source=wet_wake::sample(wheel.grounded,wheel.surface.loose,wheel.surface.waterDepth,tread,
                                       wheel.normalLoad,wheel.groundSpeed,wheel.lateralSpeed,wheel.longitudinalSlipSpeed);
    const auto normal=wheel.normal;
    const auto travel=rf::normalized(motion-normal*rf::dot(motion,normal));
    if (source.spray<=0.f || rf::dot(travel,travel)<.5f) { flow={}; return; }
    const auto lateral=outward-normal*rf::dot(outward,normal);
    const auto side=rf::normalized(lateral-travel*(.74f*rf::dot(lateral,travel)));
    const float speed=source.speed,load=source.load,shear=source.shear;
    const float spray=source.spray,puddle=source.puddle,motionScale=source.atomization;
    const float height=(.23f+speed*(.032f+.079f*puddle))*(.83f+.17f*load);
    const float spread=.31f+speed*(.055f+.09f*puddle)+1.4f*shear;
    const auto origin=wheel.contact-travel*.11f+side*(tread*.37f)+normal*.067f;
    // Fill the swept contact interval at motorway speed. Restrict the
    // extrapolation on sharply banked or uneven surfaces.
    const float sweep=std::min(pathSpeed*interval,rf::mix(.75f,2.7f,smooth(.88f,.99f,normal.y)));
    const V3 jet=travel*(speed*(.14f+.065f*puddle))+side*spread+normal*height;
    // One static ray per nearby wheel clamps the whole jet against a curb, wall or barrier.
    float room=1.f;
    if (world && spray>.085f) {
        if (const auto hit=world->rayCast(origin,origin+jet*.24f,{.staticOnly=true}))
            room=hit->fraction;
    }
    const auto budget=[&](float& fraction,float perSecond,unsigned limit) {
        fraction+=perSecond*interval;
        const auto count=std::min(limit,unsigned(fraction));
        fraction-=float(count);
        return count;
    };
    const float density=std::array{.23f,.50f,.80f,1.f}[density_]*emission;
    const unsigned drops=!density_?0u:budget(flow.droplets,density*(65.f*spray+95.f*puddle)*(.35f+.65f*motionScale),8u);
    const unsigned mist=budget(flow.mist,density*source.mistHz,5u);
    const std::size_t limit=wet_wake::budget[density_];
    for (unsigned j=0;j<drops+mist && particles_.size()<limit;++j) {
        const auto rnd=[&](){return random01(++sequence_);};
        const bool fine=j>=drops;
        const float fan=rnd(),heightVariation=rnd();
        gfx::ParticleSprite sprite;
        // Jitter along the contact path so individual batches do not form stationary bands.
        const float along=(float(fine?j-drops:j)+rnd())/float(fine?mist:drops);
        sprite.position=origin-travel*(along*sweep)+
            side*((rnd()-.5f)*tread*.81f)+normal*(rnd()*.045f);
        sprite.velocity=jet+side*((fan-.36f)*spread*1.35f)+
            travel*((rnd()-.48f)*speed*.18f)+normal*((heightVariation-.28f)*height*.92f);
        sprite.velocity=sprite.velocity*rf::mix(.34f,1.f,room);
        sprite.style=fine?gfx::ParticleStyle::WaterMist:gfx::ParticleStyle::WaterDrop;
        sprite.color=fine?Color{.63f,.67f,.69f,.053f+.18f*spray}:Color{.70f,.77f,.81f,.20f+.26f*spray};
        if (fine) {
            // Light mist travels farther sideways in the wheel wake than dense droplets.
            // Entrainment in the passing vehicle wake carries fine spray
            // forward initially, then drag brings it towards the wind speed.
            sprite.velocity+=travel*(room*speed*.19f)+side*((.15f+.32f*fan)*spread*room);
            // Entrained fog rises behind the shoulder of each tyre. Keep
            // the heavier ballistic droplets below it and avoid a solid veil.
            sprite.color.a*=.52f+.42f*heightVariation;
            sprite.velocity+=normal*(.19f+.28f*spray)*fan+side*((fan-.5f)*.36f*spread);
        }
        sprite.size=fine?(.13f+.21f*spray)*(.78f+rnd()*.65f)*(density_?.99f:1.40f):(.010f+.017f*puddle)*(.61f+rnd()*.90f);
        sprite.rotation=fine?rnd()*rf::pi*2.f:0.f;
        sprite.stretch=fine?.044f:.23f+.13f*motionScale;
        sprite.softness=fine?.46f:.095f;
        const float life=(fine?.36f+.33f*spray+.19f*motionScale:.16f+.28f*puddle)*(.72f+.47f*rnd())*rf::mix(.26f,1.f,room);
        sprite.flight=gfx::ParticleFlight{weather.wind*(fine?.83f:.18f),normal,
            0.f,fine?-1.15f:-9.81f,fine?3.05f:1.04f,rf::dot(wheel.contact,normal)};
        particles_.push_back({sprite,life,0.f,0.f,0.f});
    }
}
// A small rolling set keeps the fractional particle counts attached to each
// traffic car even when the simulation reorders its list. Prefer established
// wakes on a close pass. Only real, loaded rear tyre contacts can enter.
void RaceEffects::sprayTraffic(const Race& race,V3 eye) {
    struct Candidate {
        const TrafficCar* car{};
        float rank=100.f;
        float rate{};
    };
    const float reach=wet_wake::reach[density_];
    std::array<Candidate,8> slots{};
    std::span nearest(slots.data(),wet_wake::trafficCount[density_]);
    for (const auto& traffic:race.traffic()) {
        const auto& car=traffic.vehicle;
        const auto delta=car.state.position-eye;
        const float distanceSquared=rf::dot(delta,delta);
        if (distanceSquared>=reach*reach || car.speed<3.2f || traffic.lightFadeSeconds<=0.f) continue;
        const auto wet=[](const Wheel& w) {
            return w.grounded && w.normalLoad>=35.f && w.surface.waterDepth>=.00014f && w.surface.loose<=.38f;
        };
        if (!wet(car.wheels[2]) && !wet(car.wheels[3])) continue;
        const float distance=std::sqrt(distanceSquared);
        const bool active=std::ranges::find(trafficWakes_,traffic.id,&TrafficWake::id)!=trafficWakes_.end();
        const float rank=distance-(active?4.f:0.f)-std::min(car.speed,40.f)*.12f;
        auto slot=std::ranges::max_element(nearest,{},&Candidate::rank);
        if (rank<slot->rank) {
            const float fade=smooth(0.f,.70f,traffic.lightFadeSeconds)*(1.f-smooth(reach*.43f,reach,distance));
            *slot={&traffic,rank,.78f*fade};
        }
    }
    const auto previous=trafficWakes_;
    trafficWakes_={};
    for (std::size_t i=0;i<nearest.size();++i) {
        const auto& entry=nearest[i];
        if (!entry.car || entry.rate<=0.f || particles_.size()>=wet_wake::budget[density_]*9u/10u) continue;
        auto& current=trafficWakes_[i];
        current.id=entry.car->id;
        const auto old=std::ranges::find(previous,current.id,&TrafficWake::id);
        if (old!=previous.end()) current.rear=old->rear;
        const auto& car=entry.car->vehicle;
        const auto right=rf::transformVector(car.pose(1.f),{1.f,0.f,0.f});
        for (unsigned side=0;side<2;++side) {
            const auto& wheel=car.wheels[2u+side];
            if (!wheel.grounded || wheel.surface.loose>.38f) { current.rear[side]={}; continue; }
            const auto motion=car.state.velocity+rf::cross(car.state.angularVelocity,wheel.contact-car.state.position);
            spray(wheel,current.rear[side],motion,right*(side?1.f:-1.f),car.spec().tread(false),
                  race.weather(),density_>=2u && entry.rank<24.f?&race.world():nullptr,entry.rate);
        }
    }
}
void RaceEffects::tireSmoke(const Wheel& wheel,V3 forward,float outward,float tread,
                            const WeatherFrame& weather,float emission) {
    // At 24 emission samples/s, use stochastic rounding so small slip events
    // are not forced to produce at least one puff per sample. No new batch.
    const float amount=wheel.rubberSmoke;
    const auto rnd=[&]() { return random01(++sequence_); };
    const float rate=std::array{0.f,22.f,40.f,61.f}[density_]*emission;
    const unsigned count=unsigned(amount*rate/24.f+rnd());
    if (!count) return;
    const auto normal=wheel.normal;
    const auto rolling=wheelHeading(forward,wheel);
    const auto across=rf::normalized(rf::cross(normal,rolling));
    const auto motion=rolling*wheel.groundSpeed+across*wheel.lateralSpeed;
    const auto treadSlip=across*wheel.lateralSpeed-rolling*wheel.longitudinalSlipSpeed;
    // The smoke leaves with a small fraction of local tread speed. It is
    // entrained in the wake, rises and relaxes toward the surrounding wind.
    const float slipSpeed=rf::length(treadSlip);
    const auto jet=treadSlip*(1.55f/(12.f+slipSpeed));
    const auto wind=weather.wind*.76f;
    const float life=.75f+.78f*amount;
    const auto sweep=motion*(1.f/std::max(24.f,rf::length(motion)*.64f));
    const std::size_t limit=wet_wake::budget[density_];
    for (unsigned j=0;j<count && particles_.size()<limit;++j) {
        const float phase=(float(j)+rnd())/float(count);
        const float eddy=rnd(),local=rnd()-.5f;
        gfx::ParticleSprite sprite;
        sprite.position=wheel.contact-sweep*phase+across*(tread*(.27f*outward+.78f*local))+
                        normal*(.08f+.065f*eddy);
        const float carry=.052f+.055f*rnd();
        const float spread=.27f+.51f*rnd();
        sprite.velocity=motion*carry+jet*(.42f+.72f*eddy)+
                        across*(outward*spread+.72f*local)+
                        normal*(.32f+.68f*eddy)+wind*.14f;
        sprite.style=gfx::ParticleStyle::Smoke;
        const float grey=.48f+.12f*rnd();
        sprite.color={grey,grey,grey*.987f,(.058f+.112f*amount)*(.78f+.36f*rnd())};
        sprite.size=(.135f+.175f*amount)*(.80f+.53f*rnd());
        sprite.rotation=rnd()*rf::pi*2.f;
        sprite.softness=.25f+.18f*eddy;
        sprite.flight=gfx::ParticleFlight{wind,normal,0.f,.85f+.64f*amount,1.56f+.61f*rnd(),
                                            rf::dot(wheel.contact,normal)};
        particles_.push_back({sprite,life*(.75f+.43f*rnd()),0.f,0.f,0.f});
    }
}
void RaceEffects::surfaceParticles(const Vehicle& car,V3 forward,const WeatherFrame& weather,
                                   std::span<WheelSpray> flows,const jsd::PhysicsWorld* world) {
    const auto velocity=car.state.velocity;
    const float speed=car.speed;
    const auto right=rf::normalized(rf::cross(V3{0,1,0},forward));
    for (unsigned j=0;j<car.wheels.size();++j) {
        const auto& wheel=car.wheels[j];
        const auto& ground=wheel.surface;
        const float side=j%2u?1.f:-1.f;
        if (!flows.empty()) {
            if (wheel.grounded && ground.loose<=.38f && ground.waterDepth>=.00014f) {
                // In a slide, the rear contact velocity can be several m/s
                // sideways relative to the chassis centre.
                auto motion=velocity+rf::cross(car.state.angularVelocity,wheel.contact-car.state.position);
                if (speed<6.f && std::abs(wheel.longitudinalSlipSpeed)>3.f)
                    motion=motion-wheelHeading(forward,wheel)*(.44f*wheel.longitudinalSlipSpeed*
                        (1.f-smooth(1.f,6.f,speed)));
                spray(wheel,flows[j],motion,right*side,car.spec().tread(j<2),weather,world);
            } else flows[j]={};
        }
        if (!wheel.grounded) continue;
        if (wheel.rubberSmoke>0.f && ground.waterDepth<.00014f)
            tireSmoke(wheel,forward,side,car.spec().tread(j<2),weather,flows.empty()?.42f:1.f);
        if (flows.empty()) continue; // Traffic has its own water budget.
        if (speed<5.f || (j<2 && wheel.skid<.45f && wheel.hydroplaning<.19f)) continue;
        const V3 p=wheel.contact+wheel.normal*.065f;
        if (ground.loose>.55f) {
            if (speed<8.f && wheel.skid<.28f) continue;
            const float dust=rf::clamp(speed/49.f+wheel.skid)*(1.f-.55f*ground.compaction)*
                (1.f-.72f*weather.wetness);
            const unsigned count=1u+unsigned(dust*3.1f);
            emit(count,p,velocity*.26f+V3{0,.41f,0},gfx::ParticleStyle::Sand,{.69f,.455f,.267f,.25f+dust*.22f},
                 .19f+.27f*dust,1.14f,2.5f,.15f,1.03f,.42f);
            if (density_>=2 && wheel.skid>.41f && ground.compaction<.67f)
                emit(1,p,velocity*.36f+wheel.normal*.96f,gfx::ParticleStyle::Sand,{.49f,.31f,.16f,.62f},.048f,.49f,2.7f,-10.f,.38f,.45f);
        }
    }
}
std::optional<unsigned> RaceEffects::takeExhaustSample() {
    const auto sample=exhaustSample_;
    exhaustSample_.reset();
    return sample;
}

void RaceEffects::exhaust(const Vehicle& car,const Mat4& pose,const VehicleFitment& fitment,
                          const WeatherFrame& weather,float distance) {
    const auto& spec=car.spec();
    const float reach=std::array{0.f,22.f,47.f,72.f}[density_];
    if (distance>=reach || spec.electric || car.disabled() || car.rpm<spec.idle*.50f) return;
    // A healthy engine does not continuously produce visible soot. Humidity
    // is approximated from local fog and rain for short condensation wisps.
    const float condensation=std::max(smooth(.09f,.48f,weather.fog),.56f*smooth(.05f,.85f,weather.rain));
    const float visible=condensation*(1.f-smooth(reach*.70f,reach,distance))*(1.f-smooth(8.f,21.f,car.speed));
    if (visible<=.02f) return;
    const float flow=smooth(spec.idle*.72f,spec.redline*.69f,car.rpm);
    const auto rear=rf::transformVector(pose,{0,0,-1});
    const auto up=rf::transformVector(pose,{0,1,0});
    const auto velocity=car.state.velocity*.23f+rear*(.67f+flow*1.22f)+up*.14f+weather.wind*.29f;
    const auto puff=[&](V3 outlet) {
        outlet.z-=spec.massCenter()+.069f;
        emit(1,rf::transformPoint(pose,outlet),velocity,gfx::ParticleStyle::Steam,
            {.66f,.66f,.66f,visible*(.09f+.052f*flow)},
            .049f+.029f*flow,.36f+.19f*flow,.12f,.29f,1.64f,.08f,.042f);
    };
    bool fitted=false;
    for (const unsigned bank:{0u,1u,2u}) {
        const auto& bounds=fitment.exhaust(bank);
        if (!bounds.valid) continue;
        fitted=true;
        puff({(bounds.min.x+bounds.max.x)*.5f,(bounds.min.y+bounds.max.y)*.5f,bounds.min.z});
    }
    if (!fitted) {
        const float x=-spec.width*.27f;
        const float y=.235f-spec.ride;
        const auto& bumper=fitment.bounds(CrashPart::RearBumper);
        const float tail=bumper.valid?bumper.min.z:-spec.length*.49f;
        // A deep diffuser recess may return the tray rather than the tailpipe plane.
        puff({x,y,std::min(fitment.end(-1.f,x,y,tail),tail+.09f)});
    }
}
void RaceEffects::rainParticles(V3 position,V3 velocity,const WeatherFrame& weather,float dt) {
    if (weather.rain<=0.f) {
        rainClock_=0.f;
        return;
    }
    const float rain=rf::clamp(weather.rain);
    const float fade=smooth(0.f,.20f,rain);
    rainClock_+=45.f*dt*float(std::array{0u,8u,16u,25u}[density_])*rain;
    const auto drops=unsigned(rainClock_);
    rainClock_-=float(drops);
    for (unsigned j=0;j<drops;++j) {
        const auto rnd=[&](){return random01(++sequence_);};
        const V3 p=position+velocity*.17f+V3{(rnd()-.5f)*37.f,3.2f+rnd()*11.f,(rnd()-.5f)*37.f};
        const float mass=rnd();
        const V3 falling=weather.wind*rf::mix(.42f,.63f,mass)+V3{0,-rf::mix(9.4f,15.7f,mass),0};
        emit(1,p,falling,gfx::ParticleStyle::Rain,{.78f,.87f,.95f,(.20f+rain*.27f)*fade},
            rf::mix(.012f,.024f,mass),.70f,.74f,-3.2f,.15f,rf::mix(.42f,.81f,mass),.15f);
    }
}
void RaceEffects::roadsideParticles(const RoadsideImpact& hit,std::optional<float> floor) {
    if (!(hit.energy>0.f) || !std::isfinite(hit.energy)) return;
    struct Fragments {
        Color tint;
        float size;
        unsigned amount;
    };
    constexpr std::array materials{
        Fragments{{.67f,.71f,.72f,.91f},.036f,5u}, // Painted sign and zinc mount.
        Fragments{{.28f,.37f,.37f,.92f},.058f,5u}, // Bin housing and lid.
        Fragments{{.47f,.31f,.18f,.91f},.068f,8u}, // Timber bench slats.
        Fragments{{.42f,.47f,.49f,.95f},.055f,8u}, // Shelter frame and fittings.
        Fragments{{.68f,.57f,.27f,.93f},.058f,6u}, // Signal body.
        Fragments{{.48f,.53f,.54f,.95f},.042f,6u}, // Lamp door and footplate.
        Fragments{{.98f,.80f,.17f,.92f},.027f,4u}, // Reflective chevron.
        Fragments{{.60f,.62f,.64f,.89f},.023f,3u}, // Galvanized fasteners.
        Fragments{{.29f,.42f,.61f,.90f},.021f,3u}, // Enamel chips.
    };
    static_assert(materials.size()==unsigned(RoadsideKind::DistrictPanel)+1u);
    const auto index=unsigned(hit.kind);
    if (index>=materials.size()) return;
    const auto& material=materials[index];
    const float energy=std::sqrt(rf::clamp(hit.energy/5200.f));
    const float strength=energy*(hit.broke?1.f:.61f);
    const V3 drift=hit.velocity*.28f;
    const V3 chips=drift-hit.normal*(hit.broke?.85f:-.95f)+V3{0,.76f+1.35f*strength,0};
    const unsigned fragments=2u+unsigned(float(material.amount)*strength*float(density_)*.53f);
    emit(fragments,hit.position,chips,gfx::ParticleStyle::Chip,
        material.tint,material.size,.35f+.32f*strength,1.9f+3.1f*strength,-9.81f,.66f,.34f,.13f,floor);

    const bool shelter=hit.kind==RoadsideKind::BusShelter;
    const bool powered=hit.kind==RoadsideKind::StreetLight || hit.kind==RoadsideKind::TrafficLight;
    if (shelter || (powered && !hit.broke)) {
        // Shelter glass fractures on the strike; lamp lenses on the fall.
        const auto glass=hit.position+(shelter && hit.broke?V3{0,.65f,0}:V3{});
        const unsigned shards=4u+unsigned(float(density_)*(shelter?12.f:5.f)*strength);
        emit(shards,glass,chips+V3{0,.42f,0},gfx::ParticleStyle::Chip,{.65f,.83f,.86f,.86f},
            .037f,.60f,2.1f+3.9f*strength,-9.81f,.52f,.25f,.13f,floor);
    }
    if (powered && hit.broke)
        emit(2u+unsigned(8.f*strength*float(density_)),hit.position,chips,gfx::ParticleStyle::Spark,
            {2.8f,1.51f,.63f,.80f},.018f,.21f,4.4f,-9.81f,1.0f,4.0f);
    if (floor && (hit.broke || strength>.27f))
        emit(2u+unsigned(8.f*strength),{hit.position.x,*floor+.09f,hit.position.z},drift*.32f+V3{0,.38f,0},
            gfx::ParticleStyle::Dust,{.48f,.44f,.38f,.46f},.16f+.15f*strength,.75f,1.5f,.09f,2.5f,0,.065f,floor);
}
void RaceEffects::wallParticles(const Race& race,const WallContact& hit,float dt,float strike) {
    const bool burst=strike>0.f;
    const float wet=rf::clamp(race.weather().wetness);
    const auto normal=hit.normal;
    const float speed=hit.speed;
    const auto along=rf::normalized(hit.tangent);
    float intensity=0.f;
    unsigned count=0;
    float sweepSeconds=0.f;
    const float quality=std::array{0.f,.31f,.65f,1.f}[density_];
    if (burst) {
        // A direct blow gives a short, wide burst. A light push into a
        // wall sheds paint or dust without an explosion of sparks.
        intensity=smooth(.08f,.84f,strike)*(.70f+.30f*hit.metal)*(1.f-.38f*wet);
        count=unsigned(quality*intensity*(25.f+15.f*hit.metal));
    } else {
        if (speed<.55f) {
            grind_={};
            return;
        }
        const auto predicted=grind_.point+hit.tangent*dt;
        if (rf::dot(normal,grind_.normal)<.86f || rf::distance(predicted,hit.point)>1.85f)
            grind_={};
        else sweepSeconds=dt;
        grind_.point=hit.point;
        grind_.normal=normal;
        grind_.distance+=dt*speed;
        const float heat=wall::heat(hit,wet,grind_.distance);
        if (heat<=.001f) return;
        // Small discontinuities in the wall feed irregular showers. Tie
        // the modulation to metres travelled instead of render frames.
        const float grain=.80f+.30f*std::sin(2.94f*grind_.distance)+.18f*std::sin(7.21f*grind_.distance);
        intensity=heat*grain;
        const float rate=intensity*(247.f+107.f*hit.metal);
        count=wall::emitted(rate*quality,dt,grind_.remaining);
        if (!count) return;
    }

    const auto origin=hit.point+normal*.042f;
    const auto floor=impactFloor(race,hit.point+normal*.28f);
    const float floorY=floor?*floor+.016f:-1.e6f;
    if (burst && strike>.055f) {
        const float grit=rf::clamp(strike*1.52f)*(1.f-.63f*hit.metal);
        const auto throwVelocity=normal*(.62f+strike*1.25f)+hit.tangent*.12f;
        emit(1u+unsigned(quality*grit*11.f),origin,throwVelocity,gfx::ParticleStyle::Chip,
            {.37f,.33f,.27f,.87f},.018f+.013f*grit,.42f,2.1f+grit*3.2f,-9.81f,1.56f,.2f,.055f,floor);
        if (wet<.72f)
            emit(1u+unsigned(quality*grit*4.f),origin,throwVelocity*.61f,gfx::ParticleStyle::Dust,
                {.60f,.53f,.45f,.34f*grit*(1.f-wet)},.18f+.13f*grit,.53f,1.25f,.12f,2.75f,0,.086f,floor);
    }
    if (!count) return;
    const auto limit=wet_wake::budget[density_];
    const auto rnd=[&](){return random01(++sequence_);};
    const auto up=rf::normalized(rf::projectOnPlane({0,1,0},normal));
    const auto lateral=rf::cross(normal,up);
    const float scatter=burst?1.8f+5.25f*intensity:.54f+1.79f*intensity;
    for (unsigned i=0;i<count && particles_.size()<limit;++i) {
        // Stagger launch times along the contact line so a low frame rate
        // cannot turn a continuous grind into regularly spaced clusters.
        float age=sweepSeconds*(float(i)+rnd())/float(count);
        const float mass=rnd();
        const float scale=.57f+.74f*mass;
        const float speedShare=.09f+.58f*rnd();
        const auto kick=normal*(.24f+scatter*rnd())+up*((rnd()-.55f)*scatter*2.35f)+
            lateral*((rnd()-.5f)*scatter*(burst?3.15f:.83f));
        gfx::ParticleSprite s;
        s.style=gfx::ParticleStyle::Spark;
        s.position=origin-hit.tangent*age+up*((rnd()-.5f)*.075f);
        s.velocity=along*(std::min(speed,72.f)*speedShare)+kick;
        s.size=(.0075f+.006f*intensity)*scale;
        s.stretch=(.008f+.007f*rnd())/s.size;
        s.softness=.014f;
        const float life=(.106f+.133f*mass+.119f*rnd())*(1.f-.34f*wet);
        const float drag=1.38f+3.74f*(1.f-mass);
        wall::integrate(s.position,s.velocity,age,drag,floorY,age);
        s.age=rf::clamp(age/life);
        particles_.push_back({s,life,age,-9.81f,drag,{},floorY});
    }
    // One light at the hottest contact illuminates the nearby bodywork
    // and road. Individual fragments never allocate lights or shadow maps.
    const float lumens=(burst?108.f:52.f)*intensity;
    if (lumens>contactLumens_) {
        contactLight_=origin+normal*.074f;
        contactLumens_=lumens;
    }
}

void RaceEffects::update(const Race& race,std::span<const RaceImpact> impacts,float dt,
        std::span<const RoadsideImpact> roadside) {
    if (!density_ && !minimalMist_) return;
    dt=std::min(.06f,dt);
    const auto& player=race.racers.front().vehicle;
    ageParticles(dt);
    if (!density_) {
        // Minimal keeps only the two rear fans and a small shared mist pool.
        if (emitInterval(dt)) {
            for (unsigned i=0;i<race.racers.size();++i) {
                const auto& v=race.racers[i].vehicle;
                if (i && rf::flatDistance(v.state.position,player.state.position)>29.f) { sprays_[i]={}; continue; }
                const auto right=rf::transformVector(v.pose(1.f),{1,0,0});
                for (unsigned j=2;j<4;++j) {
                    const auto& w=v.wheels[j];
                    const auto motion=v.state.velocity+rf::cross(v.state.angularVelocity,w.contact-v.state.position);
                    spray(w,sprays_[i][j],motion,right*(j==2?-1.f:1.f),v.spec().tread(false),race.weather(),nullptr,i?.38f:1.f);
                }
            }
            sprayTraffic(race,player.state.position);
        }
        return;
    }
    wallParticles(race,race.wallContact(),dt,0.f);
    for (const auto& event:roadside) {
        if (rf::flatDistance(player.state.position,event.position)<75.f)
            roadsideParticles(event,impactFloor(race,event.position));
    }
    for (const auto& event:impacts) {
        const auto& impact=event.impact;
        if (event.racer && rf::flatDistance(player.state.position,impact.point)>70.f) continue;
        if (!event.racer && event.wallMetal>=0.f) {
            // Paint damage has a cooldown. Sustained abrasion is driven
            // independently above by every physics contact, never by scars.
            if (impact.scrape>0.f) continue;
            wallParticles(race,{impact.point,impact.normal,impact.tangent,rf::length(impact.tangent),
                1.f,event.wallMetal},dt,impact.severity);
        } else if (impact.scrape>0.f) {
            emit(2+unsigned(float(density_)*5.f*impact.scrape),impact.point,
                impact.tangent*.29f+impact.normal*1.85f,gfx::ParticleStyle::Spark,
                {2.85f,1.21f,.29f,.84f},.027f,.275f,3.7f,-13.f,.83f,4.1f);
        } else if (event.roadsideAppearance==~0u) {
            emit((6+density_*2)+unsigned(float(density_)*13.f*impact.severity),impact.point,
                 impact.normal*(4.4f+5.6f*impact.severity)+impact.tangent*.17f+V3{0,1.5f,0},
                 gfx::ParticleStyle::Spark,{3.4f,1.44f,.38f,.94f},.036f,.49f,10.5f,-17.f,1.3f,4.8f);
        }
        constexpr uint32_t panels=crashPart(CrashPart::LeftHeadlight)-1u;
        constexpr uint32_t glazing=(crashPart(CrashPart::LeftFrontWheel)-1u)&~panels;
        const auto floor=(impact.detached || impact.severity>.50f)?impactFloor(race,impact.point):std::nullopt;
        if (impact.detached&glazing)
            emit(7+density_*6,impact.point,impact.normal*3.4f+impact.tangent*.21f+V3{0,2.5f,0},
                gfx::ParticleStyle::Chip,{.72f,.84f,.87f,.83f},.064f,.73f,6.1f,-9.81f,.42f,.26f,.13f,floor);
        if (impact.detached&panels)
            emit(4+density_*3,impact.point,impact.normal*2.7f+impact.tangent*.13f+V3{0,1.8f,0},
                gfx::ParticleStyle::Chip,{.32f,.34f,.36f,.91f},.038f,.56f,5.0f,-9.81f,.54f,.31f,.13f,floor);
        if (floor && impact.severity>.50f) {
            const auto base=V3{impact.point.x,*floor+.087f,impact.point.z};
            const float wet=race.weather().wetness;
            const auto tint=blend({.50f,.46f,.41f,.52f},{.65f,.73f,.78f,.39f},wet);
            const auto flow=V3{impact.tangent.x,0.f,impact.tangent.z};
            emit(4u+density_*4u,base,flow*.105f+V3{0,.47f,0},wet>.42f?gfx::ParticleStyle::WaterMist:gfx::ParticleStyle::Smoke,
                tint,.28f+.14f*impact.severity,1.32f,2.1f,.10f,2.8f,0,.09f,floor);
        }
    }
    if (emitInterval(dt)) {
        exhaustSample_=exhaustPhase_;
        exhaustPhase_=(exhaustPhase_+1u)%3u;
        const float reach=std::array{0.f,23.f,62.f,120.f}[density_];
        const auto wreckEffects=[&](const Vehicle& v,const Mat4& pose) {
            if (v.bottoming>.23f && v.speed>10.f) {
                const V3 p=rf::transformPoint(pose,{0,-v.spec().halfHeight+.075f,0});
                emit(2u+unsigned(v.bottoming*4.f),p,v.state.velocity*.34f+V3{0,.71f,0},gfx::ParticleStyle::Spark,
                    {3.7f,1.37f,.28f,.89f},.028f,.41f,5.5f,-12.f,1.15f,4.3f);
            }
            if (v.damage.engine>.23f) {
                const float end=v.spec().electric?0.f:v.spec().frontWeight<.47f?-.27f:.32f;
                const V3 p=rf::transformPoint(pose,{0,v.spec().electric?-.12f:.32f,
                    v.spec().length*end-v.spec().massCenter()});
                emit(1+unsigned(v.damage.engine*2),p,v.state.velocity*.33f+V3{0,.75f,0},gfx::ParticleStyle::Smoke,
                     v.damage.engine>.71f?Color{.18f,.19f,.22f,.65f}:Color{.39f,.42f,.44f,.42f},.33f,1.36f,1.5f,.16f,.77f,0);
            }
        };
        for (unsigned i=0;i<race.racers.size();++i) {
            const auto& v=race.racers[i].vehicle;
            const V3 offset=v.state.position-player.state.position;
            if (rf::dot(offset,offset)>reach*reach) {
                sprays_[i]={};
                continue;
            }
            const auto pc=v.pose(1.f);
            const auto forward=rf::transformVector(pc,{0,0,1});
            const auto* sprayWorld=i==0?&race.world():nullptr;
            surfaceParticles(v,forward,race.weather(),sprays_[i],sprayWorld);
            wreckEffects(v,pc);
        }
        sprayTraffic(race,player.state.position);
        for (const auto& traffic:race.traffic()) {
            const auto& v=traffic.vehicle;
            const V3 offset=v.state.position-player.state.position;
            if (rf::dot(offset,offset)>=reach*reach) continue;
            const bool smoking=std::ranges::any_of(v.wheels,[](const Wheel& w) { return w.rubberSmoke>0.f; });
            const bool damaged=v.damage.engine>.23f || (v.bottoming>.23f && v.speed>10.f);
            if (!smoking && !damaged) continue;
            const auto pose=v.pose(1.f);
            if (smoking)
                surfaceParticles(v,rf::transformVector(pose,{0,0,1}),race.weather(),{},nullptr);
            if (damaged) wreckEffects(v,pose);
        }
    }
    rainParticles(player.state.position,player.state.velocity,race.weather(),dt);
}
void RaceEffects::draw(gfx::Renderer& renderer,const ViewBounds& view,std::vector<gfx::ParticleSprite>& sprites,
                       const RainCover& cover,bool localLights,V3 trackingVelocity) {
    if (localLights && density_>=2u && contactLumens_>1.f &&
        view.sees(contactLight_,{1.8f,1.8f,1.8f},28.f)) {
        auto spill=gfx::pointLightLumens(contactLight_,contactLumens_,1.8f,{1.f,.32f,.068f,1.f});
        spill.sourceRadiusMetres=.11f;
        spill.contactShadowReach=0.f;
        spill.fogScattering=.06f;
        renderer.light(spill);
    }
    // Drop impacted particles permanently. Hiding them for one frame only
    // would allow wind to carry a dead drop out from under the roof again.
    particles_.eraseIf([&](const Particle& p) {
        return p.sprite.style==gfx::ParticleStyle::Rain && rainStreakBlocked(cover,p.sprite);
    });
    for (const auto& p:particles_.active()) {
        auto s=p.sprite;
        if (!s.flight) {
            const V3 delta=s.position-view.origin;
            if (rf::dot(delta,delta)>125.f*125.f) continue;
            const bool spark=s.style==gfx::ParticleStyle::Spark;
            const bool rain=s.style==gfx::ParticleStyle::Rain;
            if (spark) {
                s.color=wall::temperature(s.age,.63f+.57f*rf::clamp(s.size/.016f));
                s.stretch=std::min(s.stretch,.5f*p.time/s.size);
                s.velocity=s.velocity-trackingVelocity;
            }
            if (!spark && !rain && s.style!=gfx::ParticleStyle::Chip) s.size*=1.f+s.age*1.55f;
            const float fade=1.f-s.age;
            s.color.a*=std::sqrt(fade)*(spark || rain?1.f:fade);
            // All three backends cull the final sprite extent at batch preparation.
            if (s.color.a<=0.f) continue;
        }
        sprites.push_back(s);
    }
    visibleTires_.clear();
    for (const auto& decal:projectedTires_) {
        const auto middle=(decal.from+decal.to)*.5f;
        const auto radius=rf::length(decal.to-decal.from)*.5f+std::max(decal.fromWidth,decal.toWidth);
        if (view.sees(middle,{radius,radius,radius},112.f,.035f)) visibleTires_.push_back(decal);
    }
    if (!visibleTires_.empty()) renderer.tireDecals(visibleTires_);
    for (auto retired:retiredMarks_) renderer.destroyMesh(retired);
    retiredMarks_.clear();
    if (marks_.empty()) return;
    if (!treadMask_.value) {
        constexpr unsigned edge=64;
        std::array<unsigned char,edge*edge*4> pixels;
        for (unsigned z=0;z<edge;++z) for (unsigned x=0;x<edge;++x) {
            const float across=(float(x)+.5f)/edge;
            const float along=(float(z)+.5f)/edge;
            const float feather=1.f-smooth(.68f,.99f,std::abs(across*2.f-1.f));
            const float flat=1.f-.26f*std::pow(.5f+.5f*std::cos(8.f*rf::pi*across),9.f);
            const float grain=.77f+.23f*random01(x*6451u+z*3817u+1093u);
            const float smear=.85f+.15f*std::sin((3.f*along+across)*2.f*rf::pi);
            const auto i=(z*edge+x)*4;
            pixels[i]=pixels[i+1]=pixels[i+2]=255;
            pixels[i+3]=static_cast<unsigned char>(255.f*feather*flat*grain*smear+.5f);
        }
        treadMask_=renderer.createTexture(edge,edge,pixels,false);
    }
    gfx::Material material;
    material.albedoTexture=treadMask_;
    material.roughness=1.f;
    material.indirectSpecular=0.f;
    material.alphaMode=gfx::AlphaMode::Blend;
    material.castShadow=false;
    material.temporalReactive=true;
    for (auto& chunk:marks_) {
        const auto center=(chunk.lo+chunk.hi)*.5f,span=(chunk.hi-chunk.lo)*.5f;
        if (!view.sees(center,span,112.f,.035f)) continue;
        if (chunk.dirty) {
            if (chunk.handle.value) renderer.updateMesh(chunk.handle,chunk.mesh.vertices);
            else chunk.handle=renderer.createMesh(chunk.mesh.vertices);
            chunk.dirty=false;
        }
        if (chunk.handle.value) renderer.submit({chunk.handle,{},material,8900u+chunk.handle.value,std::nullopt});
    }
}

} // namespace relay
