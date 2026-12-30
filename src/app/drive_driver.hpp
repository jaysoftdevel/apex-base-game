#pragma once
#include "drive_passing.hpp"
#include "drive_clearance.hpp"
#include "race.hpp"
#include "vehicle_clearance.hpp"

namespace relay::app::drive {

// A path-following benchmark controller. The route is unchanged by a pass.
// Decisions are made at 30 Hz, independent of presentation and capture rates.
class Driver {
    const Itinerary& route_;
    std::shared_ptr<const std::vector<V3>> centreline_;
    double progress_{};
    float distance_{},speed_,accel_{},offset_{},lateral_{},desiredOffset_{};
    float target_{},room_{},wait_{},lastSteer_{};
    unsigned substep_{},passing_{};
    float slipYaw_{},slipGoal_{},yawRate_{},entryBrake_{},rearm_{};
    bool sliding_{},driftCounted_{};
    bool blockedPass_{},emergency_{};
    static constexpr float step=1.f/240.f;
    static V3 left(V3 forward) { return rf::normalized(rf::cross(V3{0,1,0},forward)); }
    Pose shifted(float s,float offset) const {
        auto p=route_.at(s);
        p.position+=left(p.heading)*offset;
        return p;
    }
    PassLane active_{};
    PassKind initialKind_{};
    std::vector<PassTraffic> traffic_;
    bool divided_{};
    float maxLeft_=std::numeric_limits<float>::infinity();
    // Controller lag, usable deceleration and the space to leave at a
    // fork. Use the same stopping curve to admit a pass and to brake.
    static constexpr float response=.65f, deceleration=6.4f, bufferMetres=6.f;
    float returnBy_{},pavementEnd_{},passSpeed_{};
    // A dense moving queue may outlast our first predicted return slot.
    // Only buy more time in a same-direction through lane, and only while
    // it remains on the original road. Stop at the first gap in support,
    // even if the same lane count reappears beyond a split.
    float passingPavement(PassLane lane,const PassRoad& start) const {
        if (lane.kind==PassKind::Opposing || lane.kind==PassKind::Turn) return returnBy_;
        float end=returnBy_;
        while (end+4.f<route_.ends.back()) {
            const auto next=passRoad(route_.at(end+4.f));
            if (next.road!=start.road || !next.supports(lane)) break;
            end+=4.f;
        }
        return end;
    }
    bool passed_{};
    unsigned meeting_{};
    bool backing_{};
    float furthest_{};
    unsigned haltedTicks_{};

    static bool atStopLine(const Pose& p,const WeatherFrame& weather,float overhang) {
        const auto& city=cityLayout();
        const auto at=city.nearestRoad(p.position,true);
        const auto& street=city.streets()[at.street];
        const auto [along,offset]=street.project(p.position);
        if (std::abs(offset)>street.halfWidth ||
            std::abs(p.position.y-city.streetElevation(street,along,offset))>1.3f) return false;
        const float cosine=rf::dot(street.heading(at.along,true),p.heading);
        const bool forward=cosine>0.f;
        if (std::abs(cosine)<.80f || (!street.travelDirection() && (forward?offset:-offset)<-.25f)) return false;
        const auto& marks=approachMarkings(city,at.street,!forward);
        const float gap=(forward?street.length-along:along)-marks.stop-overhang;
        if (!marks.signalled || gap< -1.5f || gap>8.f || signalFlashes(weather,marks.overnightFlash)) return false;
        return signalAspect(weather,street.junctions[forward],marks.stage,marks.stageCount,
                            marks.overnightFlash)!=SignalAspect::Green;
    }
    // A low target speed alone is not evidence of a traffic jam. Intersect
    // both oriented bodies with the short strip of road we need to restart.
    bool trafficBlocked(const Race& race,std::span<const TrafficCar> vehicles) const {
        if (vehicles.empty()) return false;
        const auto p=shifted(distance_,offset_);
        const auto& car=race.racers.front().vehicle;
        auto body=drive_clearance::envelope(car,p.heading);
        if (atStopLine(p,race.weather(),.5f*body.length-car.spec().massCenter())) return false;
        // Match the largest standing headway in choose(), plus the bumper margin.
        constexpr float room=6.4f+.55f+.40f;
        bool blocked=false;
        for (const auto& other:vehicles) {
            const auto delta=other.vehicle.state.position-body.center;
            if (std::abs(delta.y)>2.55f || rf::dot(delta,delta)>24.f*24.f) continue;
            const auto npc=drive_clearance::envelope(other.vehicle,
                rf::transformVector(other.vehicle.pose(1.f),{0,0,1}));
            const auto separation=npc.center-body.center;
            const auto intersects=[&](float reach,float margin) {
                for (auto axis:{body.forward,body.right(),npc.forward,npc.right()}) {
                    const float travel=rf::dot(p.heading,axis)*reach;
                    if (std::abs(rf::dot(separation,axis)-.5f*travel)>
                        body.radius(axis)+npc.radius(axis)+.5f*std::abs(travel)+margin) return false;
                }
                return true;
            };
            const bool contact=intersects(0.f,.06f);
            if (!contact && (rf::dot(separation,p.heading)<=0.f || !intersects(room,.38f))) continue;
            if (other.waitingAtSignal() && rf::dot(npc.forward,p.heading)>.65f) return false;
            blocked=true;
        }
        return blocked;
    }

    void reposition(Race& race,float s,float initialSpeed) {
        const auto p=route_.at(s);
        auto& car=race.racers.front().vehicle;
        progress_=distance_=furthest_=s;
        speed_=initialSpeed;
        accel_=lateral_=offset_=desiredOffset_=target_=lastSteer_=wait_=0.f;
        passing_=meeting_=haltedTicks_=substep_=0u;
        active_={};
        divided_=false;
        maxLeft_=std::numeric_limits<float>::infinity();
        room_=500.f;
        returnBy_=pavementEnd_=passSpeed_=slipYaw_=slipGoal_=yawRate_=entryBrake_=rearm_=0.f;
        passed_=backing_=blockedPass_=emergency_=sliding_=driftCounted_=false;
        input={};
        car.place(race.world(),p.position,p.heading);
        align(race,p);
        car.settleWheelContacts(race.terrain());
        for (unsigned j=0;j<4;++j) car.wheels[j].omega=initialSpeed/car.spec().radius(j<2);
    }

    // Count physics ticks, not submitted frames. A legitimate reverse or
    // an overtake in motion starts a new interval. Never use wall time.
    void recoverIfBlocked(Race& race,std::span<const TrafficCar> vehicles) {
        constexpr unsigned limit=5u*240u;
        if (done() || std::abs(speed_)>.25f || (target_>.5f && room_>1.55f && !emergency_) ||
            !trafficBlocked(race,vehicles)) {
            haltedTicks_=0;
            return;
        }
        if (++haltedTicks_<=limit || (haltedTicks_-limit-1u)%60u) return;
        auto& car=race.racers.front().vehicle;
        RecoveryProbe probe(race.world(),car);
        // Keep the original route and weather schedule. Probe the first
        // clear gap after the queue, including rear and crossing traffic.
        const float base=std::max(furthest_,distance_);
        const float end=std::min(base+96.f,route_.ends.back()-.25f);
        for (float s=std::min(base+9.f,end);s<=end && s>base+.01f;s+=2.f) {
            const auto p=route_.at(s);
            const auto ahead=route_.at(std::min(s+6.f,route_.ends.back()));
            if (rf::dot(p.heading,ahead.heading)<.87f) continue;
            const auto side=left(p.heading);
            const auto tooClose=[&](const TrafficCar& npc) {
                const auto& v=npc.vehicle;
                const auto box=drive_clearance::envelope(v,rf::transformVector(v.pose(1.f),{0,0,1}));
                const auto delta=box.center-p.position+p.heading*car.spec().massCenter();
                const auto overlaps=[&](V3 axis,float span) {
                    const float start=rf::dot(delta,axis),finish=start+rf::dot(box.velocity,axis)*2.1f;
                    return std::min(start,finish)<span && std::max(start,finish)>-span;
                };
                return overlaps({0,1,0},2.6f) &&
                    overlaps(side,.5f*car.spec().width+box.radius(side)+.60f) &&
                    overlaps(p.heading,.5f*car.spec().length+box.radius(p.heading)+5.f);
            };
            if (std::ranges::any_of(vehicles,tooClose) ||
                !probe.clear(p.position,p.heading,true)) continue;
            ++resets;
            recoveryMetres+=s-distance_;
            reposition(race,s,0.f);
            return;
        }
        // The entire stretch is occupied. Remain stopped and retry at 4 Hz.
    }
    // Check an escape in our own lane before making room to steer. A
    // stopped queue or a fast rear approach must prevent reversing.
    bool reverseClear(const Race& race,const Pose& path) const {
        if (distance_<5.f || furthest_-distance_>4.5f || std::abs(lateral_)>.1f) return false;
        const auto side=left(path.heading);
        const auto behind=route_.at(distance_-4.f);
        if (rf::dot(path.heading,behind.heading)<.995f ||
            std::abs(rf::dot(behind.position-path.position,side))>.18f) return false;
        for (const auto& n:traffic_) {
            if (n.s>0.f && n.id==meeting_) continue;
            if (n.intersects(-.3f,.3f,0.f,2.4f,-1.35f,1.35f)) return false;
        }
        for (const auto& car:race.parkedTraffic().cars) {
            const auto delta=car.ground-path.position;
            const float s=rf::dot(delta,path.heading);
            if (s>=-11.f && s<1.f && std::abs(delta.y)<3.f && std::abs(rf::dot(delta,side))<3.1f)
                return false;
        }
        return true;
    }
    // Two motorists can stop nose to nose as one finishes a turn onto
    // a narrow street. Ease toward our own kerb where the pavement allows
    // it. This is a meeting manoeuvre, never a pass or a route change.
    bool canGiveWay(const Race& race,const Pose& path,float shift) const {
        const auto& city=cityLayout();
        const auto ref=city.nearestRoad(path.position,true);
        const auto& street=city.streets()[ref.street];
        if (street.travelDirection() || street.lanesPerDirection()!=1 || street.airportAccess ||
            street.circuit!=CircuitSection::None || street.kind==StreetKind::Bridge) return false;
        const float span=.5f*race.racers.front().vehicle.spec().width+.65f;
        for (float d:{0.f,2.f,4.f,6.f,8.f}) {
            const auto pose=shifted(distance_+d,shift);
            const auto point=street.project(pose.position);
            if (std::abs(point.offset)+span>street.halfWidth || point.along<2.f ||
                point.along>street.length-2.f || rf::dot(pose.heading,path.heading)<.985f ||
                std::abs(city.streetElevation(street,point.along,point.offset)-pose.position.y)>.6f) return false;
        }
        for (const auto& parked:race.parkedTraffic().cars) {
            const auto delta=parked.ground-path.position;
            const float s=rf::dot(delta,path.heading);
            if (s> -5.f && s<14.f && std::abs(delta.y)<3.f &&
                std::abs(rf::dot(delta,left(path.heading))-shift)<span+1.6f) return false;
        }
        return true;
    }
    static float crossing(float shift) {
        return .66f+std::abs(shift)/4.5f;
    }
    bool corridor(PassLane lane,const PassRoad& road,float reach,V3 forward) const {
        if (route_.ends.back()-distance_<reach) return false;
        const bool opposed=lane.kind==PassKind::Opposing;
        const auto start=route_.at(distance_).position;
        const auto finish=route_.at(distance_+reach).position;
        auto previous=forward;
        for (float d=0.f;;d=std::min(d+5.f,reach)) {
            const auto p=route_.at(distance_+d);
            // The local driving frame follows the road. A long, gentle
            // bend on a divided highway is fine, an abrupt fork is not.
            if (rf::dot(p.heading,forward)<(opposed?.992f:.81f) ||
                rf::dot(p.heading,previous)<.997f) return false;
            previous=p.heading;
            if (opposed && p.position.y>rf::mix(start.y,finish.y,d/reach)+.75f) return false;
            const auto next=passRoad(p);
            if (next.road!=road.road || !next.supports(lane)) return false;
            if (d>=reach) return true;
        }
    }

    struct Gap {
        float metres=500.f,velocity=0.f,length{};
        unsigned id{};
        bool aligned{};
    };
    Gap gapAt(float x) const {
        Gap gap;
        for (const auto& n:traffic_) {
            if (n.s<=0.f || n.s-n.length>=gap.metres) continue;
            const float horizon=std::clamp((n.s-n.length)/std::max(3.f,speed_-n.v),0.f,1.8f);
            // Include time alongside the vehicle. A car can clear our nose
            // and still clip the rear quarter before the pass finishes.
            const float alongside=std::clamp((n.s+n.length)/std::max(3.f,speed_-n.v),0.f,1.8f);
            const float projected=n.x+n.drift*(n.aligned?alongside:horizon);
            if (x<std::min(n.x,projected)-n.width || x>std::max(n.x,projected)+n.width) continue;
            gap={n.s-n.length,n.v,n.length,n.id,n.aligned};
        }
        return gap;
    }
    bool clearTo(float from,float to,float duration) const {
        for (const auto& n:traffic_) {
            if (n.intersects(std::min(from,to),std::max(from,to),0.f,duration,speed_,
                             2.4f+std::max(0.f,n.v-speed_)*.42f)) return false;
        }
        return true;
    }
    // A convoy can close the gap in the home lane after we pull out.
    // Rejoin in stages instead of waiting for two lanes to clear at once.
    // Only settle in a through lane on the same side of the road.
    bool stepBack(const PassRoad& lanes) {
        if (active_.kind!=PassKind::Multiple || std::abs(offset_-active_.shift)>.5f) return false;
        for (unsigned i=0;i<lanes.count;++i) {
            const auto leg=lanes.choices[i];
            if (leg.kind!=PassKind::Regular || leg.shift*offset_<=0.f ||
                std::abs(leg.shift)>=std::abs(offset_)-2.8f) continue;
            const float duration=crossing(offset_-leg.shift);
            const float reach=std::max(15.f,speed_*(duration+.40f));
            if (distance_+reach>=pavementEnd_ || !clearTo(offset_,leg.shift,duration) ||
                !corridor(leg,lanes,reach,route_.at(distance_).heading)) continue;
            const auto next=gapAt(leg.shift);
            if (next.metres<6.f+std::max(0.f,speed_-next.velocity)*(duration+.6f)) continue;
            active_=leg;
            desiredOffset_=leg.shift;
            return true;
        }
        return false;
    }
    struct PassPlan {
        PassLane lane{};
        float mergeEnd{},speed{},cost{};
    };

    // Brake laterally early enough to settle at the actual lane centre.
    // The old spring still left 30 cm to travel at the predicted end of a
    // normal single-lane pass. Use the same profile when testing a gap.
    static float lateralStep(float x,float v,float destination,float speed,float dt) {
        constexpr float acceleration=7.5f, settle=.075f;
        const float delta=destination-x;
        const float distance=std::abs(delta);
        const float stepLimit=acceleration*dt;
        const float limit=std::min(4.8f,std::max(0.f,speed)*.78f);
        if (distance<=stepLimit*dt && std::abs(delta/dt-v)<=stepLimit) return std::clamp(delta/dt,-limit,limit);
        // A constant deceleration followed by a short linear ease. The
        // half-step compensates for integrating with the updated velocity.
        constexpr float tail=acceleration*settle*settle;
        const float half=.5f*stepLimit;
        const float approach=distance<=tail?distance/settle:
            std::sqrt(2.f*acceleration*(distance-.5f*tail+half*settle)+half*half)-half;
        const float request=std::copysign(approach,delta);
        return std::clamp(v+std::clamp(request-v,-stepLimit,stepLimit),-limit,limit);
    }
    // Use the same short-horizon veto when ranking candidates and when
    // steering. A blocked first choice must not starve the next free lane.
    bool laneHazard(float shift,float duration,unsigned leadId) const {
        const float displacement=std::abs(offset_);
        for (const auto& n:traffic_) {
            if (n.id==leadId) continue;
            const float horizon=n.v<0.f?duration+2.7f:1.55f;
            if (n.intersects(shift,shift,0.f,horizon,speed_,3.5f) ||
                (displacement<.8f*std::abs(shift) && n.intersects(std::min(offset_,shift),
                    std::max(offset_,shift),0.f,.85f,speed_,1.4f))) return true;
        }
        return false;
    }
    std::optional<PassPlan> plan(PassLane lane,const PassRoad& road,const Gap& lead,
                                 float cruise,V3 forward) const {
        const float shift=lane.shift;
        const bool opposed=lane.kind==PassKind::Opposing;
        const bool borrowed=opposed || lane.kind==PassKind::Turn;
        const float rate=std::max(0.f,lead.velocity);
        if (cruise<rate+.6f || speed_>cruise+3.f) return {};
        const float out=crossing(shift);
        if (laneHazard(shift,out,lead.id)) return {};
        const float pull=5.5f;
        const float accelerate=std::max(0.f,(cruise-speed_)/pull);
        const auto travel=[&](float t) {
            const float a=std::min(t,accelerate);
            return speed_*t+pull*a*(t-.5f*a);
        };
        // Sweep out, along the lane and back. The normal controller
        // continues to check new traffic every 1/30 s during execution.
        const auto conflict=[&](float x,float next,float a,float b,float margin) {
            const float s0=travel(a),s1=travel(b);
            for (const auto& n:traffic_) {
                const float rear=n.s<0.f?std::max(0.f,n.v-speed_)*.45f:0.f;
                if (n.crosses(x,next,s0,s1,a,b,margin+rear)) return true;
            }
            return false;
        };
        const auto cross=[&](float from,float to,float begin,float margin) {
            float x=from,v=0.f;
            const int segments=int(std::ceil(out*8.f));
            const float dt=out/float(segments);
            for (int i=0;i<segments;++i) {
                const float a=begin+float(i)*dt;
                float next=x;
                for (int j=0;j<4;++j) {
                    const float t=a+float(j)*dt*.25f;
                    v=lateralStep(next,v,to,speed_+pull*std::min(t,accelerate),dt*.25f);
                    next+=v*dt*.25f;
                }
                if (conflict(x,next,a,a+dt,margin)) return false;
                x=next;
            }
            return true;
        };
        if (!cross(0.f,shift,0.f,1.35f)) return {};
        const float gain=lead.metres+2.f*lead.length+7.f;
        const float limit=borrowed?9.f-out:11.f;
        // Start looking for a slot beyond the front bumper, continuing
        // beyond a tightly spaced group instead of aiming between trucks.
        float checked=out;
        for (float back=out;back<=limit;back+=.20f) {
            if (back>checked && conflict(shift,shift,checked,back,3.8f)) return {};
            checked=back;
            if (travel(back)-rate*back<gain) continue;
            const float end=back+out+.35f;
            const float reach=travel(end)+3.f;
            if (distance_+reach>=route_.ends.back()) return {};
            if (!cross(shift,0.f,back,4.2f) || conflict(0.f,0.f,back+out,end,5.f)) continue;
            // Keep a margin beyond the moving obstacle and check the whole
            // opposing carriageway we traverse, including the return.
            float open=7.f;
            for (const auto& n:traffic_) {
                if (opposed && (n.opposite || n.v<0.f) && n.s>0.f && n.x>0.f && n.x<shift+n.width+1.f &&
                    n.s-n.length<reach+std::max(0.f,-n.v)*(end+1.f)+12.f) return {};
                if (n.s>0.f && n.v<cruise && std::abs(n.x-shift)<n.width+.25f)
                    open=std::min(open,(n.s-n.length)/std::max(1.f,cruise-n.v));
            }
            const float stop=bufferMetres+response*speed_+speed_*speed_/(2.f*deceleration);
            if (!corridor(lane,road,road.divided?std::max(reach,stop):reach,forward)) return {};
            // Prefer a clear through lane. A busy next lane can cost more
            // than crossing a second lane. Keep opposing exposure short.
            const float penalty=opposed?3.f:borrowed?1.6f:0.f;
            const float cost=end+penalty+.85f*(7.f-open)+.08f*std::abs(shift);
            return PassPlan{lane,distance_+reach,cruise,cost};
        }
        return {};
    }

    void choose(const Race& race,std::span<const TrafficCar> vehicles) {
        const auto path=route_.at(distance_);
        const auto forward=path.heading,side=left(forward);
        const auto& car=race.racers.front().vehicle;
        const float wet=rf::clamp(race.weather().wetness);
        const float preview=5.f+speed_*.46f;
        const auto ahead=route_.at(distance_+preview);
        const auto far=route_.at(distance_+std::max(38.f,speed_*2.6f));
        const float bend=rf::dot(forward,far.heading);
        const float turn=std::atan2(rf::dot(ahead.heading,side),rf::dot(ahead.heading,forward));
        lastSteer_=std::clamp((turn*car.spec().wheelbase/preview+.11f*(desiredOffset_-offset_)-lateral_*.065f)/
                               std::max(.08f,car.steerRange()),-1.f,1.f);
        // Preserve the curvature and braking envelope in bends. Carry
        // more of the available speed into a straight, up to the limiter.
        const float limit=car.spec().upgrades.speedLimit;
        const float cruise=std::min(limit>0.f?limit:76.f,
            std::min(path.speed,ahead.speed+1.6f)*(1.f-.025f*wet));
        target_=std::min(cruise,std::sqrt(9.f*std::max(0.f,route_.ends.back()-distance_))+.75f);
        const float headway=.69f+.21f*wet;
        auto swept=drive_clearance::envelope(car,forward);
        swept.velocity=forward*speed_+side*lateral_;
        const auto lanes=passRoad(path);
        bool brakeEarly=false,seen=false,yieldCrossing=false;
        traffic_.clear();
        for (const auto& traffic:vehicles) {
            const auto& npc=traffic.vehicle;
            const auto delta=npc.state.position-path.position;
            float lon=rf::dot(delta,forward);
            if (lon< -195.f || lon>560.f || std::abs(rf::dot(delta,side))>75.f) continue;
            const auto ref=route_.at(std::max(0.f,distance_+lon));
            if (std::abs(ref.position.y-npc.state.position.y)>2.7f) continue;
            const auto axis=ref.heading;
            const auto across=left(axis);
            const auto diff=npc.state.position-ref.position;
            if (lon>0.f && distance_+lon<route_.ends.back()) {
                const float along=rf::dot(diff,axis);
                // Reject distant switchbacks whose projected station folds
                // back onto the car across a hairpin or a parallel street.
                if (std::abs(along)>std::max(9.f,lon*.36f)) continue;
                lon+=along;
            }
            const float lat=rf::dot(diff,across);
            const float rate=rf::dot(npc.state.velocity,axis),drift=rf::dot(npc.state.velocity,across);
            const auto nose=rf::transformVector(npc.pose(1.f),{0,0,1});
            if (lon>0.f && lon<95.f && !brakeEarly) {
                const auto box=drive_clearance::envelope(npc,nose);
                brakeEarly=drive_clearance::closing(swept,box,.8f+.38f*wet);
            }
            // Anticipate a signalled cut-in before a ramp starts bending.
            // Yield while the merge is ahead, without holding up a pass on
            // a vehicle indicating away from the driving line.
            const float separation=lat-offset_;
            if (lon>0.f && lon<110.f && std::abs(separation)<4.9f &&
                separation*traffic.turnSignal>1.8f && rf::dot(nose,axis)>.91f && speed_>rate+2.f) {
                const float closing=speed_-rate;
                if (lon<9.f+closing*(.65f+.25f*wet)+closing*closing/13.f) {
                    brakeEarly=true;
                    target_=std::min(target_,std::max(0.f,rate+std::max(0.f,lon-11.f)*.20f));
                }
            }
            const float parallel=std::abs(rf::dot(nose,axis)),cross=std::abs(rf::dot(nose,across));
            const float length=.5f*(car.spec().length+npc.spec().length*parallel+npc.spec().width*cross)+.55f;
            const float width=.5f*(car.spec().width+npc.spec().width*parallel+npc.spec().length*cross)+.37f;
            // Predict the mainline gap where the collector actually joins.
            // A through car several metres left of us now can occupy our
            // lane at the end of the taper even with zero lateral speed.
            if (lanes.toThrough>0.f && lanes.road && lon>0.f && lon<180.f &&
                parallel>.97f && rate>0.f && lat>1.f && speed_>rate+1.f) {
                const auto beside=passRoad(ref);
                const float closing=speed_-rate;
                if (beside.road==lanes.road && std::abs(lat-beside.toThrough)<1.1f &&
                    lon<length+12.f+.6f*speed_+closing*closing/10.f) {
                    const float t=std::min(4.5f,lon/closing);
                    const auto merge=passRoad(route_.at(distance_+lon+rate*t));
                    if (merge.road==lanes.road && merge.toThrough<width+.4f) {
                        const float space=std::max(0.f,lon-length-5.f);
                        const float match=rate+std::sqrt(9.f*space);
                        target_=std::min(target_,match);
                        yieldCrossing|=closing*closing>14.f*space;
                    }
                }
            }
            // The nearest bumper is not yet in our lane when a truck is
            // approaching a crossing at right angles. Compare arrival windows
            // while there is still space to brake on the wet approach.
            if (parallel<.60f && lon>0.f && lon<185.f && speed_>5.f &&
                separation*drift<0.f && std::abs(drift)>1.5f && speed_>rate+1.f) {
                const float enter=(std::abs(separation)-width-.8f)/std::abs(drift);
                const float leave=(std::abs(separation)+width+1.f)/std::abs(drift);
                const float arrival=(lon-length)/(speed_-rate);
                const float departure=(lon+length)/(speed_-rate);
                if (enter<3.6f && enter<departure+.62f && leave+.45f>arrival &&
                    lon<length+5.f+speed_*.35f+speed_*speed_/13.f) {
                    const float remaining=std::max(0.f,lon-length-4.5f);
                    target_=std::min(target_,std::sqrt(11.f*remaining));
                    yieldCrossing|=speed_*speed_>15.f*remaining;
                }
            }
            traffic_.push_back({lon,lat,rate,drift,length,width,traffic.id,rf::dot(nose,axis)>.80f,rf::dot(nose,axis)<-.50f});
            if (passing_ && traffic.id==passing_) {
                seen=true;
                if (lon< -length-7.f) passed_=true;
            }
        }

        const Gap home=gapAt(0.f);
        // Re-evaluate the gap on every guidance step, including from rest.
        // Leave enough pavement for the lateral move if the lead car stops.
        const float closing=std::max(0.f,speed_-home.velocity);
        const bool blocked=home.aligned && (home.velocity<3.f || (home.metres<40.f && speed_<cruise*.78f));
        // Begin searching while there is still time to cross several lanes
        // without first matching a slow lorry's speed.
        const float look=std::max({42.f,speed_*3.85f,closing*closing/11.f+speed_*1.1f});
        const bool approach=home.metres<std::min(265.f,look) &&
            home.metres>std::max(blocked?3.9f:5.5f,closing*1.13f);
        if (!passing_ && !meeting_ && wait_>.65f && home.id && !home.aligned &&
            home.metres>-.6f && home.metres<6.5f && std::abs(offset_)<.08f) {
            for (const auto& n:traffic_) {
                if (n.id!=home.id || !n.opposite || n.x<.90f || std::abs(n.v)+std::abs(n.drift)>.45f) continue;
                const float shift=std::clamp(n.x-n.width-.64f,-2.36f,-1.12f);
                if (n.x-shift<n.width+.35f || !canGiveWay(race,path,shift)) break;
                const bool occupied=std::ranges::any_of(traffic_,[&](const auto& other) {
                    return other.id!=n.id && other.intersects(shift,0.f,0.f,2.4f,1.f,.9f);
                });
                if (!occupied) {
                    meeting_=n.id;
                    desiredOffset_=shift;
                    backing_=home.metres<std::max(1.35f,(n.width-n.x)*1.45f+.92f);
                }
                break;
            }
        }
        if (!passing_ && !meeting_ && std::abs(slipYaw_)<.025f && std::abs(offset_)<.005f && home.id && home.aligned && approach &&
            home.velocity>=-.35f && home.velocity+(blocked?.65f:1.35f)<cruise && bend>.956f) {
            std::optional<PassPlan> best;
            const auto consider=[&](float speed) {
                for (unsigned i=0;i<lanes.count;++i) {
                    const auto option=plan(lanes.choices[i],lanes,home,speed,forward);
                    if (option && (!best || option->cost<best->cost)) best=option;
                }
            };
            consider(cruise);
            // A short urban block can allow a lower-speed pass and safe
            // re-entry even though a full-throttle pass would reach the turn.
            const float reduced=std::max({12.f,speed_,home.velocity+6.f});
            if (!best && reduced+2.f<cruise) consider(reduced);
            if (best) {
                desiredOffset_=best->lane.shift;
                active_=best->lane;
                divided_=lanes.divided;
                initialKind_=active_.kind;
                returnBy_=best->mergeEnd;
                passSpeed_=best->speed;
                pavementEnd_=passingPavement(active_,lanes);
                passing_=home.id;
                seen=true;
                blockedPass_=blocked;
                passed_=false;
                ++passAttempts;
                if (blocked) ++blockedPassAttempts;
            }
        }

        const float displacement=std::abs(offset_);
        bool yielding=false;
        if (passing_ && desiredOffset_!=0.f) {
            const float shift=desiredOffset_;
            target_=std::min(target_,passSpeed_);
            const float duration=crossing(shift);
            // Even at a standstill the last few metres are reserved for
            // re-entry. A zero-speed horizon must not cancel the merge.
            const bool atEnd=divided_ && distance_+14.f>=pavementEnd_;
            bool ending=atEnd || distance_+speed_*(duration+.25f)>=returnBy_ ||
                !lanes.supports(active_) || !passRoad(route_.at(distance_+speed_*duration)).supports(active_);
            const bool danger=laneHazard(shift,duration,passing_);
            // Stay out to clear the next closely spaced slower vehicle if
            // merging now would immediately require braking and moving out
            // again. Never extend a loan into opposing traffic or an exit.
            const bool through=active_.kind==PassKind::Regular || active_.kind==PassKind::Multiple;
            const bool parallelConnector=lanes.parallelConnector && lanes.supports(active_);
            const float catchRate=speed_-home.velocity;
            if (!atEnd && passed_ && through && !danger && home.aligned && home.id && catchRate>2.f &&
                home.metres<speed_*(duration+1.2f)) {
                const float catchTime=(home.metres+2.f*home.length+8.f)/catchRate;
                const float need=distance_+std::max(speed_,cruise)*(catchTime+duration+.6f);
                if (need<pavementEnd_ && catchTime<4.2f && lanes.supports(active_)) {
                    passing_=home.id;
                    seen=true;
                    passed_=false;
                    returnBy_=std::max(returnBy_,need);
                    ending=false;
                }
            }
            if (!seen || passed_ || danger || ending) {
                // Retreat behind the blocker if the destination lane closes.
                // From alongside, hold separation until there is room to merge.
                if (displacement<.4f || clearTo(offset_,0.f,crossing(offset_))) desiredOffset_=0.f;
                else if ((passed_ || (divided_ && ending)) && stepBack(lanes)) {
                    // The lane change itself is now the next merge horizon.
                    returnBy_=std::max(returnBy_,distance_+speed_*duration);
                } else if (danger || (ending && !passed_ && !parallelConnector)) yielding=true;
                else {
                    // A leader can accelerate in a two-lane connector. Leave
                    // room to brake for the actual fork and to cross back.
                    // On the mainline keep the earlier median safeguard.
                    constexpr float decel=5.4f;
                    const float margin=decel*(duration+.50f);
                    const float remaining=std::max(0.f,pavementEnd_-distance_-16.f);
                    const float safe=std::sqrt(2.f*decel*remaining+margin*margin)-margin;
                    target_=std::min(target_,std::max(0.f,safe));
                }
            }
        }
        // The navigation line can move a full lane toward the divider at
        // a fork. Keep enough room to stop if the return lane stays busy.
        // Begin this check while the overtake is still going as planned.
        if (passing_ && divided_ && desiredOffset_!=0.f) {
            const float available=std::max(0.f,pavementEnd_-distance_-bufferMetres);
            constexpr float reaction=response*deceleration;
            const float safe=std::sqrt(2.f*deceleration*available+reaction*reaction)-reaction;
            target_=std::min(target_,safe);
        }
        if (passing_ && desiredOffset_==0.f && displacement<.005f && std::abs(lateral_)<.08f) {
            if (passed_) {
                ++overtakes;
                if (blockedPass_) ++blockedOvertakes;
                if (initialKind_==PassKind::Multiple) ++multiLaneOvertakes;
                if (initialKind_==PassKind::Opposing) ++opposingOvertakes;
                if (initialKind_==PassKind::Turn) ++turnLaneOvertakes;
            }
            passing_=0;
        }
        room_=500.f;
        const auto follow=[&](const Gap& lane,float buffer=2.7f) {
            if (lane.metres>250.f) return;
            room_=std::min(room_,lane.metres);
            const float v=std::max(0.f,lane.velocity);
            const float remain=std::max(0.f,lane.metres-buffer);
            const float safe=std::sqrt(v*v+12.6f*remain);
            const float flow=v+(remain-headway*v)*.70f;
            target_=std::min(target_,std::max(0.f,std::min(safe,flow)));
        };
        const bool reserve=desiredOffset_==0.f && blocked && home.id && lanes.count;
        const bool creep=passing_ && desiredOffset_!=0.f && blockedPass_ && speed_<4.f && home.metres>1.5f;
        const float buffer=reserve?6.4f:creep?1.25f:home.id && !home.aligned && home.velocity<.45f?5.1f:2.7f;
        if (meeting_) {
            const auto found=std::ranges::find(traffic_,meeting_,&PassTraffic::id);
            if (backing_) {
                // A close nose-to-nose meeting can leave less than a metre
                // for a two metre sideways move. Back up at walking speed,
                // rechecking clearance on every guidance step.
                if (found==traffic_.end() || found->s-found->length>=1.45f*std::abs(desiredOffset_)+1.f ||
                    found->s<=0.f || found->x>found->width+.12f) backing_=false;
                else {
                    target_=reverseClear(race,path)?-1.22f:0.f;
                    emergency_=false;
                    lastSteer_=slipGoal_=entryBrake_=0.f;
                    if (target_==0.f && wait_>2.f) {
                        meeting_=0;
                        backing_=false;
                        desiredOffset_=0.f;
                    }
                    wait_=std::abs(speed_)<.1f?wait_+8.f*step:0.f;
                    return;
                }
            }
            if (found==traffic_.end() || found->s< -found->length-1.8f) {
                if (clearTo(offset_,0.f,crossing(offset_))) {
                    meeting_=0;
                    desiredOffset_=0.f;
                }
            }
        }
        // Do not brake down to following speed during a verified exit
        // when there is time to clear the lead. Keep the closing-body and
        // cut-in checks active even during that brief acceleration window.
        const bool leaving=passing_ && desiredOffset_!=0.f && home.id==passing_ && !brakeEarly &&
            !yielding && home.metres>std::max(9.f,closing*1.45f+5.f);
        if (!meeting_ && !leaving && (displacement<2.65f || desiredOffset_==0.f)) follow(home,buffer);
        if (displacement>.1f) {
            const auto current=gapAt(offset_);
            if (!leaving || current.id!=passing_) follow(current,buffer);
        }
        if (desiredOffset_!=0.f) follow(gapAt(desiredOffset_));
        if (yielding) {
            // A queued follower can keep the return sweep occupied
            // indefinitely. When fully in a through lane, roll forward
            // within it to open a gap. Never creep into a closing taper.
            const bool roll=divided_ && active_.kind!=PassKind::Turn &&
                lanes.supports(active_) && std::abs(desiredOffset_-offset_)<.12f &&
                speed_<3.f && room_>15.f && distance_+30.f<pavementEnd_ && !brakeEarly &&
                std::ranges::none_of(traffic_,[&](const PassTraffic& n) {
                    return !(n.aligned && n.s< -n.length) &&
                        n.intersects(offset_,offset_,0.f,2.f,2.4f,3.5f);
                });
            target_=roll?std::min(target_,2.4f):0.f;
        }
        // A vehicle turning across us can close the gap much faster than
        // a stopped lead car. Reserve room to steer around a stopped nose
        // before the short swept-box prediction starts overlapping.
        emergency_=yieldCrossing || (!meeting_ && home.id && !home.aligned && home.velocity<-.5f &&
            home.metres<3.6f+speed_*speed_/15.8f+std::min(-home.velocity,8.f)*1.25f);
        if (brakeEarly || emergency_) target_=std::min(target_,std::max(0.f,speed_-4.f));
        if (meeting_) {
            // Creep only into measured free space. Re-test the near side
            // and stop again if the approaching vehicle cuts the corner.
            const auto closest=gapAt(offset_);
            room_=std::min(room_,closest.metres);
            const bool movingAside=closest.id==meeting_ && displacement<.96f*std::abs(desiredOffset_);
            if (movingAside && !brakeEarly && !yielding && std::abs(closest.velocity)<.65f && room_>.55f)
                target_=std::min(1.05f,(room_-.5f)*1.5f);
            else target_=std::min(target_,2.2f);
        }
        if (room_<(meeting_?.55f:1.55f)) target_=0.f;
        wait_=speed_<.25f?wait_+8.f*step:0.f;
        // A short handbrake application breaks rear traction on a clear
        // tight bend. Use local curvature, not steering from a lane change.
        // Preserve the velocity tangent while the nose points into the turn.
        const auto before=route_.at(std::max(0.f,distance_-3.f));
        const auto after=route_.at(distance_+7.f);
        const float arc=std::atan2(rf::dot(after.heading,left(before.heading)),
                                   rf::dot(before.heading,after.heading));
        const bool occupied=std::ranges::any_of(traffic_,[&](const PassTraffic& n) {
            return n.s> -10.f && n.s<12.f+1.6f*speed_ && std::abs(n.x)<n.width+2.6f;
        });
        const bool clear=!passing_ && !meeting_ && !brakeEarly && !emergency_ && !occupied &&
            displacement<.08f && room_>10.f+speed_*1.1f;
        const float demand=std::abs(arc)*speed_*speed_*.1f;
        const bool eligible=clear && speed_>5.5f && speed_<24.f && std::abs(arc)>.23f &&
            std::abs(arc)<1.9f && demand>2.65f;
        if (eligible && !sliding_ && rearm_<=0.f && std::abs(slipYaw_)<.02f) {
            sliding_=true;
            entryBrake_=.16f;
            rearm_=1.45f;
            driftCounted_=false;
        }
        if (!eligible || arc*slipYaw_<-.001f) {
            sliding_=false;
            entryBrake_=0.f;
        }
        slipGoal_=sliding_?std::copysign(std::clamp(.05f+.022f*demand,.10f,.215f),arc):0.f;
    }

    void align(Race& race,const Pose& p) const {
        auto& car=race.racers.front().vehicle;
        const auto dir=p.heading;
        const float yaw=.5f*(std::atan2(dir.x,dir.z)+slipYaw_),pitch=-.5f*std::asin(std::clamp(dir.y,-1.f,1.f));
        auto body=car.state;
        body.rotation={std::cos(yaw)*std::sin(pitch),std::sin(yaw)*std::cos(pitch),
                       -std::sin(yaw)*std::sin(pitch),std::cos(yaw)*std::cos(pitch)};
        body.position=p.position+V3{0,car.spec().ride+car.setup.rideOffset,0};
        body.velocity=dir*speed_;
        body.angularVelocity={0,yawRate_+std::tan(lastSteer_*car.steerRange())*speed_/car.spec().wheelbase,0};
        car.restoreMotion(race.world(),body);
        if (distance_<.1f) {
            car.settleWheelContacts(race.terrain());
            for (unsigned j=0;j<4;++j) car.wheels[j].omega=speed_/car.spec().radius(j<2);
        }
        car.bodyWetness=.95f*rf::clamp(race.weather().wetness);
    }
public:
    unsigned resets{};
    float recoveryMetres{};
    unsigned drifts{},overtakes{},passAttempts{},blockedOvertakes{},blockedPassAttempts{},contacts{},brakingTicks{};
    unsigned multiLaneOvertakes{},opposingOvertakes{},turnLaneOvertakes{};
    Control input{};
    explicit Driver(const Itinerary& route):route_(route),speed_(route.frames.front().speed) {
        traffic_.reserve(96);
        auto path=std::make_shared<std::vector<V3>>();
        for (float s=0.f;s<route_.ends.back();s+=3.f) path->push_back(route_.at(s).position);
        centreline_=std::move(path);
    }
    std::span<const V3> reserveAhead() const {
        const auto i=std::min(centreline_->size(),std::size_t(distance_/3.f));
        return std::span<const V3>(*centreline_).subspan(i,std::min<std::size_t>(155,centreline_->size()-i));
    }
    // A user seek starts a fresh traffic neighbourhood on the route centreline.
    // Keep wear, damage and cumulative driving counters for the measured run.
    void seek(Race& race,float fraction) {
        const float s=rf::clamp(fraction)*route_.ends.back();
        const bool enabled=race.trafficEnabled();
        race.setTrafficEnabled(false);
        traffic_.clear();
        reposition(race,s,route_.at(s).speed);
        race.setArrivalHeading(route_.at(s).heading);
        race.setTrafficEnabled(enabled);
    }
    bool done() const { return distance_>=route_.ends.back(); }
    Pose pose() const {
        auto p=shifted(distance_,offset_);
        p.heading=rf::normalized(p.heading+left(p.heading)*(lateral_/std::max(3.f,speed_)));
        // A short recovery must not replay samples, move the clock backwards
        // or reset the active navigation leg.
        p.metres=std::max(furthest_,p.metres);
        p.leg=route_.legAt(p.metres);
        p.speed=std::abs(speed_);
        return p;
    }
    void tick(Race& race) { tick(race,race.traffic()); }
    void tick(Race& race,std::span<const TrafficCar> vehicles) {
        recoverIfBlocked(race,vehicles);
        if (substep_++%8==0) {
            choose(race,vehicles);
            maxLeft_=std::numeric_limits<float>::infinity();
            if (passing_ && divided_ && (offset_>0.f || desiredOffset_>0.f)) {
                const auto& spec=race.racers.front().vehicle.spec();
                maxLeft_=medianLimit(route_.at(distance_),spec,(speed_+.5f)*8.f*step);
                if (offset_>maxLeft_) {
                    offset_=maxLeft_;
                    lateral_=std::min(0.f,lateral_);
                }
            }
            align(race,pose());
        }
        if (backing_) {
            speed_=target_==0.f?0.f:std::max(target_,std::min(0.f,speed_)-step*2.2f);
            progress_+=double(speed_)*step;
            distance_=float(progress_);
            accel_=0.f;
            input={};
            input.reverse=true;
            input.throttle=target_==0.f?0.f:.10f;
            input.brake=target_==0.f?.72f:0.f;
            input.holdAtRest=target_==0.f;
            return;
        }
        const float request=std::clamp((target_-speed_)*2.1f,-8.25f,6.65f);
        const float jerk=room_<3.f+speed_*.67f?58.f:15.f;
        accel_+=std::clamp(request-accel_,-jerk*step,jerk*step);
        if (emergency_ || room_<(meeting_?.55f:1.55f)) accel_=-10.5f;
        speed_=std::max(0.f,speed_+accel_*step);
        if (room_<.65f || (speed_<.01f && target_<=0.f)) speed_=0.f;
        lateral_=lateralStep(offset_,lateral_,std::min(desiredOffset_,maxLeft_),speed_,step);
        lateral_=std::min(lateral_,(maxLeft_-offset_)/step);
        offset_+=lateral_*step;
        progress_+=double(speed_)*step;
        distance_=std::min(route_.ends.back(),float(progress_));
        furthest_=std::max(furthest_,distance_);
        input.brake=rf::clamp((-accel_-.13f)/7.6f);
        if (speed_<.5f && target_<.5f) input.brake=.72f;
        input.throttle=input.brake>.01f?0.f:rf::clamp(.13f+.000082f*speed_*speed_+.17f*accel_);
        rearm_=std::max(0.f,rearm_-step);
        entryBrake_=std::max(0.f,entryBrake_-step);
        yawRate_=std::clamp((slipGoal_-slipYaw_)*8.5f,-.89f,.89f);
        slipYaw_+=yawRate_*step;
        // Ignore one-step steering corrections in the run statistics.
        if (sliding_ && !driftCounted_ && std::abs(slipYaw_)>.08f) {
            ++drifts;
            driftCounted_=true;
        }
        input.handbrake=.55f*rf::clamp(entryBrake_*16.f);
        input.steer=std::clamp(lastSteer_-slipYaw_*2.6f,-1.f,1.f);
        input.holdAtRest=speed_<.1f && target_<.1f;
        if (input.brake>.05f) ++brakingTicks;
    }
};
}
