#include "race.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <utility>

namespace relay {
namespace {
constexpr float tileMetres=72.f;
constexpr auto noProp=std::numeric_limits<std::size_t>::max();

std::pair<int,int> tileAt(V3 position) {
    return {int(std::floor(position.x/tileMetres)),int(std::floor(position.z/tileMetres))};
}

using Tiles=std::vector<std::pair<int,int>>;

bool containsTile(const Tiles& sorted,const std::pair<int,int>& tile) {
    return std::binary_search(sorted.begin(),sorted.end(),tile);
}

void sortTiles(Tiles& tiles) {
    std::sort(tiles.begin(),tiles.end());
    tiles.erase(std::unique(tiles.begin(),tiles.end()),tiles.end());
}

struct PropPhysics {
    float mass, releaseSpeed, mountImpulse, tiltImpulse, friction, restitution, linearDamping, angularDamping, damage;
};

PropPhysics propPhysics(const RoadsideSign& prop) {
    switch (prop.kind) {
    case RoadsideKind::TrashBin: return {18.f,1.45f,18.f,0.f,.63f,.28f,.22f,.80f,.24f};
    case RoadsideKind::Bench: return {48.f,4.7f,155.f,0.f,.70f,.12f,.18f,.61f,.41f};
    case RoadsideKind::BusShelter: return {180.f,9.f,920.f,0.f,.58f,.08f,.18f,.55f,.61f};
    case RoadsideKind::TrafficLight: return {107.f,8.8f,610.f,205.f,.55f,.11f,.11f,.51f,.53f};
    case RoadsideKind::StreetLight: return {143.f,10.4f,850.f,275.f,.53f,.10f,.12f,.40f,.60f};
    case RoadsideKind::Chevron: return {2.3f,.04f,.04f,0.f,.26f,.025f,.44f,.67f,0.f};
    case RoadsideKind::DistrictPost: return {12.f,3.1f,52.f,21.f,.57f,.14f,.12f,.46f,.28f};
    case RoadsideKind::DistrictPanel:
        // Half-extents give four times their product in square metres.
        return {2.4f+22.f*prop.halfExtent.x*prop.halfExtent.y,2.4f,48.f,0.f,.49f,.12f,.35f,.86f,.18f};
    case RoadsideKind::Sign: break;
    }
    // Wide direction signs use two mounting posts and a heavier crossbar.
    const float width=std::max(prop.halfExtent.x,prop.halfExtent.z);
    const float strength=1.f+rf::clamp((width-.30f)/1.20f)*1.32f;
    return {RoadsideSign::massKg*strength,7.f,52.f*strength,38.f*strength,.54f,.12f,.11f,.54f,.39f};
}

struct GroundContact {
    V3 point;
    float depth{};
};

std::array<GroundContact,8> support(const TerrainSurface& terrain,const jsd::BodyState& state,V3 half,
                                   const Mat4& basis) {
    std::array<GroundContact,8> contacts{};
    unsigned index=0;
    for (const float x:{-half.x,half.x}) for (const float y:{-half.y,half.y}) for (const float z:{-half.z,half.z}) {
        const auto point=state.position+rf::transformVector(basis,{x,y,z});
        const float depth=terrain.elevation(point.x,point.z)-point.y;
        contacts[index++]={point,depth};
    }
    std::sort(contacts.begin(),contacts.end(),[](const GroundContact& a,const GroundContact& b) {
        return a.depth>b.depth;
    });
    return contacts;
}

float inverseContactMass(const jsd::MassProperties& mass,V3 r,V3 direction,
                         const std::array<V3,3>& axes) {
    const auto torque=rf::cross(r,direction);
    const auto inertia=mass.inertiaDiagonalKgM2;
    const auto angular=axes[0]*(rf::dot(torque,axes[0])/std::max(.0001f,inertia.x))+
        axes[1]*(rf::dot(torque,axes[1])/std::max(.0001f,inertia.y))+
        axes[2]*(rf::dot(torque,axes[2])/std::max(.0001f,inertia.z));
    return float(mass.inverseMassPerKg)+rf::dot(direction,rf::cross(angular,r));
}
}

void Race::addObstacles(std::span<const WorldObstacle> obstacles) {
    // Buildings and other fixed shapes share one body per tile. The numerous
    // fixtures reserve individual solver bodies only in the vicinity of cars.
    std::map<RoadsideTile,std::vector<jsd::StaticBox>> tiles;
    for (const auto& obstacle:obstacles) {
        const auto p=obstacle.position;
        const float sy=std::sin(obstacle.yaw*.5f),cy=std::cos(obstacle.yaw*.5f);
        if (obstacle.roadsideSign==~0u) {
            const float sx=std::sin(obstacle.pitch*.5f),cx=std::cos(obstacle.pitch*.5f);
            const Quat rotation{cy*sx,sy*cx,-sy*sx,cy*cx};
            tiles[tileAt(p)].push_back({p,obstacle.halfExtent,rotation});
            continue;
        }
        const auto appearance=obstacle.roadsideSign;
        if (appearance>=roadsideAppearances_.size()) roadsideAppearances_.resize(std::size_t(appearance)+1u,noProp);
        if (roadsideAppearances_[appearance]!=noProp) continue;
        const auto index=roadsideSigns_.size();
        roadsideAppearances_[appearance]=index;
        auto& prop=roadsideSigns_.emplace_back();
        prop.barrierMounted=obstacle.barrierMounted;
        prop.releasePanel=obstacle.releasePanel;
        prop.appearance=appearance;
        prop.position=p;
        prop.halfExtent=obstacle.halfExtent;
        prop.kind=obstacle.roadsideKind;
        prop.yaw=obstacle.yaw;
        prop.cachedState.position=p;
        prop.cachedState.rotation={0.f,sy,0.f,cy};
        const auto tile=tileAt(p);
        roadsideSignTiles_[tile].push_back(index);
        if (containsTile(activeRoadsideTiles_,tile)) createRoadsideBody(index);
    }
    for (const auto& tile:tiles) wallBodies_.insert(world_.staticBoxes(tile.second,.57f,.06f).value);
    refreshRoadsideBodies();
}

void Race::createRoadsideBody(std::size_t index) {
    auto& prop=roadsideSigns_[index];
    if (prop.body!=jsd::Body{}) return;
    const auto profile=propPhysics(prop);
    jsd::BodySettings shape;
    shape.motion=jsd::MotionType::Static;
    shape.position=prop.cachedState.position;
    shape.rotation=prop.cachedState.rotation;
    shape.halfExtent=prop.halfExtent;
    shape.mass=profile.mass;
    shape.friction=profile.friction;
    shape.restitution=profile.restitution;
    shape.continuous=true;
    shape.angularDampingPerSecond=profile.angularDamping;
    shape.linearDampingPerSecond=profile.linearDamping;
    shape.maxAngularSpeedRadPerSecond=24.f;
    prop.body=world_.box(shape);
    roadsideSignBodies_.emplace(prop.body.value,index);
}

void Race::removeRoadsideBody(RoadsideSign& prop) {
    if (prop.body==jsd::Body{}) return;
    prop.cachedState=world_.state(prop.body);
    roadsideSignBodies_.erase(prop.body.value);
    world_.remove(prop.body);
    prop.body={};
}

void Race::refreshRoadsideBodies() {
    if (roadsideSigns_.empty()) return;
    sampledActorTiles_.clear();
    for (const auto& racer:racers) sampledActorTiles_.push_back(tileAt(racer.vehicle.state.position));
    for (const auto& vehicle:traffic_.cars()) sampledActorTiles_.push_back(tileAt(vehicle.vehicle.state.position));
    sortTiles(sampledActorTiles_);
    if (sampledActorTiles_==roadsideActorTiles_) return;
    sampledActorTiles_.swap(roadsideActorTiles_);
    sampledRoadsideTiles_.clear();
    for (const auto& [x,z]:roadsideActorTiles_)
        for (int i=x-1;i<=x+1;++i) for (int j=z-1;j<=z+1;++j) sampledRoadsideTiles_.emplace_back(i,j);
    sortTiles(sampledRoadsideTiles_);
    for (const auto& tile:activeRoadsideTiles_) {
        if (containsTile(sampledRoadsideTiles_,tile)) continue;
        const auto found=roadsideSignTiles_.find(tile);
        if (found==roadsideSignTiles_.end()) continue;
        for (const std::size_t index:found->second) {
            auto& prop=roadsideSigns_[index];
            if (!prop.moving) removeRoadsideBody(prop);
        }
    }
    for (const auto& tile:sampledRoadsideTiles_) {
        if (containsTile(activeRoadsideTiles_,tile)) continue;
        const auto found=roadsideSignTiles_.find(tile);
        if (found==roadsideSignTiles_.end()) continue;
        for (const std::size_t index:found->second) createRoadsideBody(index);
    }
    activeRoadsideTiles_.swap(sampledRoadsideTiles_);
}

const RoadsideSign* Race::roadsideProp(unsigned appearance) const {
    if (appearance>=roadsideAppearances_.size()) return nullptr;
    const auto index=roadsideAppearances_[appearance];
    return index==noProp?nullptr:&roadsideSigns_[index];
}

bool Race::roadsideSpawnClear(V3 center,V3 halfExtent,V3 forward) const {
    const auto right=rf::cross(forward,V3{0.f,1.f,0.f});
    const float reach=std::hypot(halfExtent.x,halfExtent.z)+2.f;
    const auto [firstX,firstZ]=tileAt(center-V3{reach,0.f,reach});
    const auto [lastX,lastZ]=tileAt(center+V3{reach,0.f,reach});
    for (int x=firstX;x<=lastX;++x) for (int z=firstZ;z<=lastZ;++z) {
        const auto tile=roadsideSignTiles_.find({x,z});
        if (tile==roadsideSignTiles_.end()) continue;
        for (const auto i:tile->second) {
            const auto& prop=roadsideSigns_[i];
            if (prop.body!=jsd::Body{}) continue; // Active fixtures are tested by the physics sweep.
            const auto delta=prop.cachedState.position-center;
            const float radius=std::hypot(prop.halfExtent.x,prop.halfExtent.z);
            if (std::abs(delta.y)<halfExtent.y+prop.halfExtent.y &&
                std::abs(rf::dot(delta,right))<halfExtent.x+radius &&
                std::abs(rf::dot(delta,forward))<halfExtent.z+radius) return false;
        }
    }
    return true;
}

jsd::BodyState Race::roadsideState(const RoadsideSign& prop,float alpha) const {
    return prop.body==jsd::Body{}?prop.cachedState:world_.interpolatedState(prop.body,alpha);
}

void Race::releaseRoadsideSigns(float dt) {
    refreshRoadsideBodies();
    if (roadsideSigns_.empty()) return;
    roadsideTime_+=dt;
    const auto release=[&](const Vehicle& vehicle) {
        const auto state=world_.state(vehicle.body);
        const auto velocity=state.velocity;
        if (velocity.x*velocity.x+velocity.z*velocity.z<.04f*.04f) return;
        const auto travel=velocity*dt;
        const float reach=vehicle.spec().length*.74f+rf::length(travel)+.25f;
        const auto nearCar=[&](std::size_t index) {
            const auto& prop=roadsideSigns_[index];
            const auto delta=prop.cachedState.position-state.position;
            const float width=std::hypot(prop.halfExtent.x,prop.halfExtent.z)+(prop.broken?prop.halfExtent.y:0.f);
            return !prop.moving && std::abs(delta.x)<reach+width && std::abs(delta.z)<reach+width &&
                std::abs(delta.y)<prop.halfExtent.y+vehicle.spec().height;
        };
        const V3 extent{reach+6.f,0,reach+6.f};
        const auto [firstX,firstZ]=tileAt(state.position-extent);
        const auto [lastX,lastZ]=tileAt(state.position+extent);
        bool nearProp=false;
        for (int x=firstX;x<=lastX && !nearProp;++x) for (int z=firstZ;z<=lastZ && !nearProp;++z) {
            const auto tile=roadsideSignTiles_.find({x,z});
            nearProp=tile!=roadsideSignTiles_.end() && std::any_of(tile->second.begin(),tile->second.end(),nearCar);
        }
        if (!nearProp) return;
        const auto hit=world_.sweep(vehicle.body,travel+rf::normalized(velocity)*.018f,{.staticOnly=true});
        if (!hit) return;
        const auto entry=roadsideSignBodies_.find(hit->body.value);
        if (entry==roadsideSignBodies_.end()) return;
        auto& prop=roadsideSigns_[entry->second];
        const auto profile=propPhysics(prop);
        const auto bumperVelocity=velocity+rf::cross(state.angularVelocity,hit->position-state.position);
        const float closing=-rf::dot(bumperVelocity,hit->normal);
        const float minimumSpeed=prop.broken?std::min(1.45f,profile.releaseSpeed):profile.releaseSpeed;
        if (closing<minimumSpeed) return;
        const float vehicleMass=float(world_.massProperties(vehicle.body).massKg);
        const float impulse=closing*profile.mass*vehicleMass/(profile.mass+vehicleMass);
        const float lever=std::max(0.f,hit->position.y-prop.position.y+prop.halfExtent.y);
        if (!prop.broken && (impulse<profile.mountImpulse || impulse*lever<profile.tiltImpulse)) return;
        // Predict anchor failure before collision resolution. Confirm the hit from
        // the actual contact before hiding an intact fixture or playing a sound.
        world_.motionType(prop.body,jsd::MotionType::Dynamic);
        prop.pendingRelease=prop.moving=true;
        prop.releaseTime=roadsideTime_;
        prop.restTime=0.f;
        movingRoadsideSigns_.push_back(entry->second);
    };
    for (const auto& racer:racers) release(racer.vehicle);
    for (const auto& car:traffic_.cars()) release(car.vehicle);
}

float Race::roadsideStrikeSpeed(const RoadsideSign& prop,float closingSpeed) {
    // Contact with a narrow fixture yields local damage without treating a small
    // object as a wall spanning the front bumper.
    return std::min(prop.kind==RoadsideKind::Sign?16.f:21.f,
        closingSpeed*propPhysics(prop).damage*(prop.broken?1.f:1.38f));
}

void Race::emitRoadsideImpact(RoadsideSign& prop,V3 position,V3 normal,float joules,bool broke) {
    if ((!broke && (joules<26.f || roadsideTime_-prop.lastImpact<.34)) || roadsideImpacts_.size()>=96) return;
    prop.lastImpact=roadsideTime_;
    roadsideImpacts_.push_back({prop.appearance,prop.kind,position,normal,world_.state(prop.body).velocity,
        std::min(joules,45000.f),broke,prop.body});
}

void Race::detachDistrictPanel(const RoadsideSign& post) {
    if (post.releasePanel>=roadsideAppearances_.size()) return;
    const auto index=roadsideAppearances_[post.releasePanel];
    if (index==noProp) return;
    auto& plate=roadsideSigns_[index];
    if (plate.kind!=RoadsideKind::DistrictPanel || plate.broken) return;
    createRoadsideBody(index);
    world_.motionType(plate.body,jsd::MotionType::Dynamic);
    if (!plate.moving) movingRoadsideSigns_.push_back(index);
    plate.pendingRelease=false;
    plate.moving=plate.broken=true;
    plate.restTime=0.f;
    plate.releaseTime=roadsideTime_;
    fallenSigns_.push_back(index);

    // Share the motion at the lower bracket just as the bolts shear. Apply
    // equal and opposite impulses, including the lever arms of both bodies.
    const auto stem=world_.state(post.body),face=world_.state(plate.body);
    const V3 joint=face.position-V3{0,.56f*plate.halfExtent.y,0};
    const auto velocity=[&](const jsd::BodyState& s) {
        return s.velocity+rf::cross(s.angularVelocity,joint-s.position);
    };
    const auto difference=velocity(stem)-velocity(face);
    const float speed=rf::length(difference);
    if (speed<.001f) return;
    const V3 axis=difference*(1.f/speed);
    const auto compliance=[&](jsd::Body body,const jsd::BodyState& s) {
        const auto basis=rf::compose({},s.rotation);
        const std::array axes{rf::transformVector(basis,{1,0,0}),rf::transformVector(basis,{0,1,0}),
                              rf::transformVector(basis,{0,0,1})};
        return inverseContactMass(world_.massProperties(body),joint-s.position,axis,axes);
    };
    const float impulse=std::min(speed/(compliance(post.body,stem)+compliance(plate.body,face)),
                                 propPhysics(plate).mountImpulse);
    world_.impulseAt(plate.body,axis*impulse,joint);
    world_.impulseAt(post.body,axis*(-impulse),joint);
}

void Race::collideRoadside(RoadsideSign& prop,const jsd::Contact& hit,bool vehicleContact) {
    const bool broke=vehicleContact && prop.pendingRelease && !prop.broken;
    if (vehicleContact) prop.pendingRelease=false;
    if (broke) {
        prop.broken=true;
        fallenSigns_.push_back(roadsideSignBodies_.at(prop.body.value));
        if (prop.kind==RoadsideKind::DistrictPost) detachDistrictPanel(prop);
    }
    if (!prop.broken && !vehicleContact) return;
    emitRoadsideImpact(prop,hit.position,hit.a==prop.body?hit.normal:hit.normal*-1.f,
        hit.estimatedNormalImpulseNs*hit.closingSpeedMps*.5f,broke);
}

void Race::transferBarrierImpact(const jsd::Contact& hit,V3 direction) {
    if (hit.closingSpeedMps<9.f || std::abs(direction.y)>.46f ||
        hit.estimatedNormalImpulseNs<500.f) return;
    const auto [x,z]=tileAt(hit.position);
    float closest=1.15f;
    std::size_t selected=noProp;
    for (int i=x-1;i<=x+1;++i) for (int j=z-1;j<=z+1;++j) {
        const auto tile=roadsideSignTiles_.find({i,j});
        if (tile==roadsideSignTiles_.end()) continue;
        for (const auto index:tile->second) {
            const auto& prop=roadsideSigns_[index];
            if (!prop.barrierMounted || prop.broken || prop.pendingRelease || prop.body==jsd::Body{}) continue;
            const float anchor=prop.position.y-prop.halfExtent.y;
            if (hit.position.y<anchor-.15f || hit.position.y>anchor+1.25f) continue;
            const float distance=rf::flatDistance(prop.position,hit.position);
            if (distance<closest) {
                selected=index;
                closest=distance;
            }
        }
    }
    if (selected==noProp) return;
    auto& prop=roadsideSigns_[selected];
    const auto profile=propPhysics(prop);
    const float impulse=std::min(profile.mass*8.f,hit.estimatedNormalImpulseNs*.11f*(1.f-.35f*closest));
    if (impulse<profile.mountImpulse) return;
    world_.motionType(prop.body,jsd::MotionType::Dynamic);
    const auto point=prop.position+V3{0,prop.halfExtent.y*.62f,0};
    world_.impulseAt(prop.body,(direction+V3{0,.26f,0})*impulse,point);
    prop.broken=prop.moving=true;
    prop.releaseTime=roadsideTime_;
    prop.restTime=0.f;
    fallenSigns_.push_back(selected);
    movingRoadsideSigns_.push_back(selected);
    emitRoadsideImpact(prop,point,direction,impulse*impulse/(2.f*profile.mass),true);
}

void Race::settleRoadsideSigns(float dt) {
    std::erase_if(movingRoadsideSigns_,[&](std::size_t index) {
        auto& prop=roadsideSigns_[index];
        if (prop.pendingRelease) {
            // A glancing prediction can miss after steering or a second contact.
            if (roadsideTime_-prop.releaseTime<.026) return false;
            world_.motionType(prop.body,jsd::MotionType::Static);
            world_.teleport(prop.body,prop.cachedState.position,prop.cachedState.rotation);
            prop.pendingRelease=prop.moving=false;
            if (!containsTile(activeRoadsideTiles_,tileAt(prop.cachedState.position))) removeRoadsideBody(prop);
            return true;
        }
        auto state=world_.state(prop.body);
        const auto transform=rf::compose({},state.rotation);
        const auto contacts=support(terrain(),state,prop.halfExtent,transform);
        const float depth=contacts.front().depth;
        if (depth>.003f) {
            const auto profile=propPhysics(prop);
            const auto mass=world_.massProperties(prop.body);
            const std::array axes{rf::transformVector(transform,{1,0,0}),
                rf::transformVector(transform,{0,1,0}),rf::transformVector(transform,{0,0,1})};
            const auto initial=state.position;
            state.position.y+=depth-.001f;
            world_.teleport(prop.body,state.position,state.rotation,false);
            unsigned supportCount=0;
            float impactEnergy=0.f;
            V3 strike{}, strikeNormal{};
            // Resolve nearby corners together so a long fallen post can rest on
            // its side instead of rocking indefinitely between opposite ends.
            for (const auto& floor:contacts) {
                if (floor.depth<depth-.025f) break;
                ++supportCount;
                const auto normal=terrain().ground(floor.point.x,floor.point.z,true).normal;
                const auto arm=floor.point-initial;
                const auto point=state.position+arm;
                const float closing=-rf::dot(normal,state.velocity+rf::cross(state.angularVelocity,arm));
                if (closing>0.f) {
                    const float inverseMass=inverseContactMass(mass,arm,normal,axes);
                    const float impulse=(1.f+(closing>1.3f?profile.restitution:0.f))*closing/inverseMass;
                    world_.impulseAt(prop.body,normal*impulse,point);
                    state=world_.state(prop.body);
                    const auto contactVelocity=state.velocity+rf::cross(state.angularVelocity,arm);
                    const auto slide=contactVelocity-normal*rf::dot(normal,contactVelocity);
                    const float speed=rf::length(slide);
                    if (speed>.001f) {
                        const auto direction=slide/speed;
                        const float tangential=std::min(speed/inverseContactMass(mass,arm,direction,axes),
                            profile.friction*impulse);
                        world_.impulseAt(prop.body,direction*(-tangential),point);
                        state=world_.state(prop.body);
                    }
                    const float energy=.5f*closing*closing/inverseMass;
                    if (energy>impactEnergy) {
                        impactEnergy=energy;
                        strike=point;
                        strikeNormal=normal;
                    }
                }
            }
            if (impactEnergy>=26.f) emitRoadsideImpact(prop,strike,strikeNormal,impactEnergy,false);
            if (supportCount>1u && rf::length(state.velocity)<.65f && impactEnergy<3.f) {
                world_.velocity(prop.body,state.velocity*.83f);
                world_.angularVelocity(prop.body,state.angularVelocity*.83f);
            }
            state=world_.state(prop.body);
        }
        const auto before=tileAt(prop.cachedState.position),after=tileAt(state.position);
        if (before!=after) {
            auto& indices=roadsideSignTiles_.at(before);
            std::erase(indices,index);
            roadsideSignTiles_[after].push_back(index);
        }
        prop.cachedState=state;
        const float speed=rf::length(state.velocity),spin=rf::length(state.angularVelocity);
        const bool quiet=!state.active || (depth>-.035f && speed<.42f && spin<.65f);
        // A sampled support can rock between corners without travelling. Ignore
        // brief corrections but restart the settling interval after a new hit.
        if (speed>.70f || spin>1.3f) prop.restTime=0.f;
        else prop.restTime=quiet?prop.restTime+dt:std::max(0.f,prop.restTime-dt*.5f);
        if (prop.restTime<.95f) return false;
        // Ground outside the highway uses height samples rather than a Jolt
        // collider. Let settled debris sleep as static until its next strike.
        world_.motionType(prop.body,jsd::MotionType::Static);
        prop.moving=false;
        if (!containsTile(activeRoadsideTiles_,after)) removeRoadsideBody(prop);
        return true;
    });
}

std::vector<RoadsideImpact> Race::takeRoadsideImpacts() { return std::exchange(roadsideImpacts_,{}); }

} // namespace relay
