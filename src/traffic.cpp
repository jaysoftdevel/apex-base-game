#include "city/parkway.hpp"
#include "city/port.hpp"
#include "city/tunnels.hpp"
#include "traffic.hpp"
#include "traffic_window.hpp"
#include "car_rating.hpp"
#include "driver_fit.hpp"
#include "road_rules.hpp"
#include "traffic_spacing.hpp"
#include "drive_clearance.hpp"
#include "vehicle_clearance.hpp"
#include "world_weather.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <iostream>
#include <map>
#include <tuple>
#include <type_traits>

namespace relay {

namespace {
constexpr unsigned noLane=std::numeric_limits<unsigned>::max();
constexpr V3 up{0,1,0};
constexpr float spawnCell=64.f;
constexpr float brakeResponse=.45f;
enum class Travel { Street, Junction, ExpressFork, Highway, Ramp, Accelerate, Decelerate, MergeIn, MergeOut };
struct LanePoint { V3 position; float station; };
struct SpeedLimitChange { float station, speed; };
struct Lane {
    Travel travel;
    float limit;
    std::vector<LanePoint> points;
    std::vector<unsigned> next,publicNext;
    unsigned maxTruck=2u;
    std::array<std::vector<unsigned>,2> truckNext;
    std::vector<unsigned> deliveryNext;
    const auto& choices(bool freight,unsigned size) const {
        if (freight && size==1u) return deliveryNext;
        if (size) return truckNext[size-1u];
        return freight?next:publicNext;
    }
    std::array<unsigned,2> adjacent{noLane,noLane};
    unsigned previous=noLane, junction=noLane;
    float stopLineAhead{},openFrom{};
    // Signed lateral limits in the direction of travel. During a legal
    // change the driver can use the whole carriageway, never its other half.
    float inside=1.94f,outside=1.94f;
    struct Edge { V3 origin{},inward{}; };
    std::array<Edge,2> turnEdges{};
    bool signalled{},alternate{},overnightFlash{};
    unsigned stage{},stageCount{2};
    unsigned priority{};
    int turnSignal{};
    bool spawnable=true,freightOnly{};
    const CityStreet* street{};
    // One identity across all through segments between the two M45 portals.
    // The opposite tube and the short slip roads have their own alignment.
    const HighwaySection* bore{};
    float turnSpeedCap=std::numeric_limits<float>::max();
    std::vector<SpeedLimitChange> speedChanges;

    float length() const { return points.back().station; }
    float roomToStopLine(float remaining,const CarSpec& car) const {
        return remaining+stopLineAhead-(car.length*.5f-car.massCenter());
    }
    bool motorway() const {
        return travel==Travel::Highway || travel==Travel::Ramp || travel==Travel::Accelerate ||
            travel==Travel::Decelerate || travel==Travel::MergeIn || travel==Travel::MergeOut ||
            (travel==Travel::Street && street && street->rampDirection);
    }
    bool ordinary() const {
        return (travel==Travel::Street && street && !street->rampDirection && !street->airportExpress) ||
            travel==Travel::Junction;
    }
    float limitAt(float station,float driverFactor,CarClass model=careerStarterCar) const {
        const auto nextChange=std::upper_bound(speedChanges.begin(),speedChanges.end(),station,
            [](float distance,const SpeedLimitChange& change){return distance<change.station;});
        const float posted=nextChange==speedChanges.begin()?limit:(nextChange-1)->speed;
        // Keep posted speeds and routing weights independent of ambient traffic.
        // Narrow the pace spread as drivers accelerate to match a through lane.
        const float legalSpeed=motorway()?std::min(posted,AmbientTraffic::motorwayLimit(model))*
            (.60f+.40f*driverFactor):ordinary()?AmbientTraffic::streetCruise(posted,driverFactor):posted*driverFactor;
        if (travel==Travel::Accelerate)
            return std::min(legalSpeed,std::sqrt(20.8f*20.8f+4.4f*std::clamp(station,0.f,length())));
        if (travel==Travel::Decelerate)
            return std::min(legalSpeed,std::sqrt(18.9f*18.9f+4.8f*std::clamp(length()-station,0.f,length())));
        return std::min(legalSpeed,turnSpeedCap);
    }
    void add(V3 p) {
        const float delta=points.empty()?0.f:rf::flatDistance(points.back().position,p);
        if (points.empty() || delta>.01f) points.push_back({p,points.empty()?0.f:length()+delta});
    }
    V3 at(float station) const {
        const auto after=std::upper_bound(points.begin(),points.end(),station,
            [](float value,const LanePoint& p){return value<p.station;});
        if (after==points.begin()) return points.front().position;
        if (after==points.end()) return points.back().position;
        const auto& before=*(after-1);
        return rf::mix(before.position,after->position,(station-before.station)/(after->station-before.station));
    }
    V3 heading(float station) const {
        // Keep a valid tangent when the speed planner looks beyond either end.
        // Subtracting two copies of the endpoint made a straight exit look like a 90° turn.
        const float atLane=std::clamp(station,0.f,length());
        return rf::normalized(at(atLane+1.4f)-at(atLane-1.4f));
    }
    float project(V3 position,float hint) const {
        const auto first=std::upper_bound(points.begin(),points.end(),hint-12.f,
            [](float value,const LanePoint& p){return value<p.station;});
        auto a=first==points.begin()?first:first-1;
        float chosen=hint,best=std::numeric_limits<float>::max();
        for (auto b=a+1;b!=points.end() && a->station<hint+34.f;++a,++b) {
            const auto leg=b->position-a->position;
            const float fraction=rf::clamp(rf::dot(position-a->position,leg)/rf::dot(leg,leg));
            const auto distance=position-(a->position+leg*fraction);
            const float squared=rf::dot(distance,distance);
            if (squared>=best) continue;
            best=squared;
            chosen=rf::mix(a->station,b->station,fraction);
        }
        return chosen;
    }

    // On a bend the current tangent can run straight through the opposite
    // lane. Only reject a possible blockage when the neighbour is parallel
    // to the actual path and its full width and overhang will stay clear.
    bool clearAlongside(const drive_clearance::Envelope& other,float hint,float halfWidth) const {
        const float s=project(other.center,hint);
        const float reach=other.length*.5f;
        if (s<=reach || s+reach>=length()) return false;
        const auto axis=heading(s);
        if (std::abs(rf::dot(other.forward,axis))<.96f) return false;
        const auto across=rf::normalized(rf::cross(axis,up));
        const float lateral=rf::dot(other.center-at(s),across);
        const float drift=rf::dot(other.velocity,across);
        const float room=halfWidth+other.radius(across)+.46f;
        if (std::abs(drift)>.6f || std::abs(lateral)<=room+.8f*std::abs(drift)) return false;
        // The middle may be clear while the chord of a long box crosses
        // the stripe. Check both ends against the curving road too.
        for (const float end:{-reach,reach}) {
            const auto corner=other.center+other.forward*end;
            const auto p=project(corner,s);
            const auto side=rf::normalized(rf::cross(heading(p),up));
            const float edge=rf::dot(corner-at(p),side);
            if (edge*lateral<=0.f || std::abs(edge)<halfWidth+other.width*.5f+.46f) return false;
        }
        return true;
    }
};

// Restrict the extra demand to the actual roadway. A surface car above
// the stadium must not fill underground slots or consume the bore's reserve.
struct TunnelTraffic {
    const HighwaySection* bore{};
    const CityStreet* street{};

    bool matches(const Lane& lane) const {
        return (bore && bore==lane.bore) || (street && street==lane.street);
    }
    unsigned extra() const { return bore?6u:street?4u:0u; }
    static TunnelTraffic at(const CityLayout& city,V3 observer,const HighwayContact* highway) {
        if (highway) {
            const auto& road=city.highway().sections()[highway->section];
            if (road.stadiumBranch() && road.connector() &&
                highway->distance>=road.portalStart-400.f && highway->distance<=road.portalEnd+60.f)
                return {&road,nullptr};
            if (road.stadiumBranch() && road.entrance && !road.connector())
                return {&city.highway().sections()[road.mergeHighway],nullptr};
            return {};
        }
        const auto* road=city.paving(observer.x,observer.z).street;
        if (road && road->tunnel) {
            const auto [along,across]=road->project(observer);
            if (along>=0.f && along<=road->length && std::abs(across)<=road->halfWidth &&
                std::abs(observer.y-city.streetElevation(*road,along,across))<2.1f)
                return {nullptr,road};
        }
        return {};
    }
};

struct SpawnPoint { unsigned lane; float station; V3 position; };
using SpawnCell=std::pair<int,int>;
SpawnCell cell(V3 p) { return {int(std::floor(p.x/spawnCell)),int(std::floor(p.z/spawnCell))}; }
uint32_t mixBits(uint32_t value) {
    value=(value^(value>>16u))*0x7feb352du;
    value=(value^(value>>15u))*0x846ca68bu;
    return value^(value>>16u);
}
float unit(unsigned seed) { return float(mixBits(seed)&0xffffu)/65535.f; }
// Select the vehicle category before the model. Adding ten sports cars
// should not make traffic ten times more likely to contain a sports car.
struct Fleet {
    std::array<std::vector<CarClass>,3> groups;
    std::vector<CarClass> occasional;
    Fleet() {
        for (unsigned i=firstNpc;i<carModelCount;++i)
            if (!publicTransport(CarClass(i))) groups[AmbientTraffic::freightClass(CarClass(i))].push_back(CarClass(i));
        const auto dedicated=std::array{!groups[0].empty(),!groups[1].empty(),!groups[2].empty()};
        for (unsigned i=unsigned(CarClass::GritlineCompact);i<firstNpc;++i) {
            const auto model=CarClass(i);
            const auto group=AmbientTraffic::freightClass(model);
            if (installedTraffic(model) && !dedicated[group]) groups[group].push_back(model);
        }
        for (const auto model:playableCars) {
            const unsigned weight=1u+maximumRaceClass-careerCarRating(model).raceClass;
            occasional.insert(occasional.end(),weight*weight,model);
        }
    }
    CarClass select(unsigned seed,unsigned size,std::span<const CarClass> visitors={}) const {
        const auto& models=groups[size];
        const bool guest=size==0u && unit(seed^0x760adfb1u)<.02f;
        const auto index=mixBits(seed);
        if (!models.empty() && !guest) return models[index%models.size()];
        if (visitors.empty()) return occasional[index%occasional.size()];
        if (models.empty() && size==0u && !guest) {
            // No dedicated cars installed. Parking models are also prepared.
            const auto stock=AmbientTraffic::parkingModels();
            return stock[index%stock.size()];
        }
        return visitors[index%visitors.size()];
    }
};

const Fleet& trafficFleet() {
    static const Fleet fleet;
    return fleet;
}

unsigned truckAccess(const CityStreet& street) {
    if (street.rampDirection || street.airportExpress) return 2u;
    if (street.access==CityStreet::AirportAccess::Freight) return 1u;
    if (street.kind==StreetKind::Orchard || (street.outskirts && !street.plannedNeighborhood)) return 0u;
    if (street.kind==StreetKind::Avenue || street.kind==StreetKind::Bridge) return 2u;
    return street.outskirts || street.halfWidth<4.f?0u:1u;
}

float blend(float t) { return t*t*(3.f-2.f*t); }
float rightTurn(V3 incoming,V3 outgoing) { return rf::dot(rf::cross(incoming,up),outgoing); }
int turnDirection(V3 incoming,V3 outgoing) {
    const float angle=std::atan2(rightTurn(incoming,outgoing),rf::dot(incoming,outgoing));
    if (std::abs(angle)<.32f) return 0;
    return angle>0.f?1:-1;
}

struct TrafficNetwork {
    std::vector<Lane> lanes;
    std::map<SpawnCell,std::vector<SpawnPoint>> spawns;
    using StreetLanes=std::array<std::vector<unsigned>,2>;
    explicit TrafficNetwork(const CityLayout& city) {
        std::vector<StreetLanes> streets(city.streets().size());
        for (unsigned i=0;i<streets.size();++i) addStreet(city,i,streets[i]);
        for (unsigned i=0;i<city.junctions().size();++i) addJunction(city,i,streets);
        addHighways(city.highway(),streets);
        limitTruckTurns();
        removeRoutesToDeadEnds(0);
        removeRoutesToDeadEnds(1);
        removeRoutesToDeadEnds(2);
        removeRoutesToDeadEnds(1,true);
        for (unsigned i=0;i<lanes.size();++i) {
            auto& lane=lanes[i];
            for (const auto next:lane.next)
                if (!lanes[next].freightOnly) lane.publicNext.push_back(next);
            if (!lane.spawnable || lane.next.empty()) continue;
            // Sample the short tunnel portals more finely. This only adds
            // candidate positions. Cars still need 38 m of lane separation.
            const float stride=lane.travel==Travel::Highway?34.f:lane.street && lane.street->tunnel?13.f:20.f;
            for (float station=10.f+unit(i)*6.f;station<lane.length()-9.f;station+=stride) {
                if (station<lane.openFrom) continue;
                const auto p=lane.at(station);
                spawns[cell(p)].push_back({i,station,p});
            }
        }
    }

    unsigned add(Travel travel,float speed) {
        auto& lane=lanes.emplace_back();
        lane.travel=travel;
        lane.limit=speed;
        return unsigned(lanes.size()-1);
    }

    template<class Position>
    void sample(unsigned lane,float start,float end,float spacing,Position position) {
        const unsigned steps=std::max(1u,unsigned(std::ceil(std::abs(end-start)/spacing)));
        lanes[lane].points.reserve(lanes[lane].points.size()+steps+1u);
        for (unsigned i=0;i<=steps;++i) lanes[lane].add(position(rf::mix(start,end,float(i)/float(steps))));
    }

    // A legal street may still require a turn tighter than the steering
    // rack allows. Compute once for each shared freight route class, then
    // prune unreachable approaches before choosing spawns or reroutes.
    void limitTruckTurns() {
        std::array<float,3> radius{};
        for (unsigned size=1;size<=2;++size) {
            radius[size]=radius[size-1];
            for (const auto model:trafficFleet().groups[size]) {
                const auto& spec=carSpec(model);
                const float rear=spec.wheelbase/std::tan(spec.steeringLockDegrees*rf::pi/180.f);
                radius[size]=std::max(radius[size],std::hypot(rear,spec.massCenter()-spec.axlePosition(false)));
            }
        }
        for (auto& lane:lanes) {
            if (lane.travel!=Travel::Junction && lane.travel!=Travel::ExpressFork) continue;
            // Circumradius in the road plane, using the same samples as steering.
            for (size_t i=1;i+1<lane.points.size() && lane.maxTruck;++i) {
                const auto& a=lane.points[i-1];
                const auto& b=lane.points[i];
                const auto& c=lane.points[i+1];
                const float area=std::abs(rightTurn(b.position-a.position,c.position-a.position));
                const float chords=(b.station-a.station)*(c.station-b.station)*rf::flatDistance(a.position,c.position);
                while (lane.maxTruck && 2.f*area*radius[lane.maxTruck]>chords) --lane.maxTruck;
            }
        }
    }

    // Prune backwards through turns and ramps too. A legal first turn
    // must not commit a truck to a prohibited road two junctions later.
    void removeRoutesToDeadEnds(unsigned size,bool delivery=false) {
        const auto outgoing=[size,delivery](Lane& lane)->auto& {
            if (delivery) return lane.deliveryNext;
            return size?lane.truckNext[size-1u]:lane.next;
        };
        std::vector<std::vector<unsigned>> approaches(lanes.size());
        std::vector<unsigned> connections(lanes.size());
        std::vector<unsigned> deadEnds;
        for (unsigned i=0;i<lanes.size();++i) {
            auto& lane=lanes[i];
            auto& routes=outgoing(lane);
            if (size && lane.maxTruck>=size && (delivery || !lane.freightOnly))
                for (const auto next:lane.next)
                    if (lanes[next].maxTruck>=size && (delivery || !lanes[next].freightOnly)) routes.push_back(next);
            for (const auto next:routes) approaches[next].push_back(i);
            connections[i]=static_cast<unsigned>(routes.size());
            if (!connections[i]) deadEnds.push_back(i);
        }
        while (!deadEnds.empty()) {
            const auto closed=deadEnds.back();
            deadEnds.pop_back();
            for (const auto before:approaches[closed])
                if (--connections[before]==0u) deadEnds.push_back(before);
        }
        for (auto& lane:lanes)
            std::erase_if(outgoing(lane),[&](unsigned next){return !connections[next];});
    }

    void addStreet(const CityLayout& city,unsigned id,StreetLanes& directions) {
        const auto& street=city.streets()[id];
        if (street.access==CityStreet::AirportAccess::Closed) return;
        for (const bool forward:{false,true}) {
            if (street.travelDirection() && forward!=(street.travelDirection()>0)) continue;
            const unsigned origin=street.junctions[!forward],destination=street.junctions[forward];
            const auto& marks=approachMarkings(city,id,!forward);
            const auto& target=city.junctions()[destination];
            const bool startOnRamp=street.rampDirection && !forward;
            const bool endOnRamp=street.rampDirection && forward;
            const auto& source=city.junctions()[origin];
            const float start=startOnRamp?0.f:source.motorwayFork?airport::forkTrim(source):std::min(source.radius+.7f,street.length*.40f);
            const float stop=marks.stop>0.f?marks.stop+ApproachMarkings::barWidth:target.radius+.8f;
            const float end=street.length-(endOnRamp?0.f:target.motorwayFork?airport::forkTrim(target):std::min(stop+2.55f,std::max(street.length*.48f,street.length-start-1.6f)));
            const float entryStation=forward?start:street.length-start;
            const float limit=float(street.rampDirection?65u:streetSpeedLimitKph(city,street.at(entryStation)))/3.6f;
            for (unsigned track=0;track<street.lanesPerDirection();++track) {
                const unsigned lane=add(Travel::Street,limit);
                auto& spec=lanes[lane];
                spec.street=&street;
                spec.maxTruck=truckAccess(street);
                spec.junction=endOnRamp?noLane:destination;
                spec.signalled=marks.signalled;
                spec.alternate=marks.alternate;
                spec.stage=marks.stage;
                spec.stageCount=marks.stageCount;
                spec.overnightFlash=marks.overnightFlash;
                // Use the same right of way as the painted teeth and yield sign,
                // including equal-width approaches at a skewed T intersection.
                spec.priority=streetApproachPriority(street)*2u;
                if (marks.giveWay && spec.priority>0u) --spec.priority;
                spec.freightOnly=street.access==CityStreet::AirportAccess::Freight;
                spec.spawnable=!spec.freightOnly && (track==street.lanesPerDirection()-1 || (id+track)%3u==0u);
                const float offset=street.laneCenter(forward,track);
                spec.inside=street.travelDirection()?street.halfWidth:std::abs(offset);
                spec.outside=street.halfWidth-std::abs(offset);
                sample(lane,start,end,street.curved()?1.05f:2.1f,[&](float distance) {
                    const float station=forward?distance:street.length-distance;
                    auto p=street.at(station,offset);
                    p.y=city.streetElevation(street,station,offset);
                    return p;
                });
                // The airport Y fork has only one running lane at its mouth.
                // Keep spawns and passing out of the painted shoulder until
                // the outer lanes have opened, including room for the tail.
                if (track && forward && street.airportExpress && source.motorwayFork &&
                    !airport::throughParkway(city,source)) {
                    const float full=approachMarkings(city,id,true).start+140.f;
                    spec.openFrom=spec.project(street.at(full,offset),full-start)+9.f;
                }
                if (!street.rampDirection) {
                    // Store the limit at lane samples. This also covers streets that cross the beltway boundary.
                    spec.limit=float(streetSpeedLimitKph(city,spec.points.front().position))/3.6f;
                    float current=spec.limit;
                    for (const auto& point:spec.points) {
                        const float posted=float(streetSpeedLimitKph(city,point.position))/3.6f;
                        if (posted==current) continue;
                        spec.speedChanges.push_back({point.station,posted});
                        current=posted;
                    }
                }
                if (spec.signalled) {
                    const auto line=street.at(forward?street.length-stop:stop,offset);
                    const auto delta=line-spec.points.back().position;
                    const auto heading=spec.heading(spec.length());
                    spec.stopLineAhead=rf::dot(V3{delta.x,0.f,delta.z},rf::normalized(V3{heading.x,0.f,heading.z}));
                }
                directions[forward].push_back(lane);
                if (track>0u && !street.rampDirection) {
                    const auto inside=directions[forward][track-1u];
                    lanes[inside].adjacent[1]=lane;
                    spec.adjacent[0]=inside;
                }
            }
        }
    }

    void addJunction(const CityLayout& city,unsigned index,const std::vector<StreetLanes>& streetLanes) {
        const auto& node=city.junctions()[index];
        for (unsigned entry:node.streets) {
            const bool incoming=city.streets()[entry].junctions[1]==index;
            const auto& approaches=streetLanes[entry][incoming];
            for (unsigned i=0;i<approaches.size();++i) {
                const unsigned approach=approaches[i];
                const auto& from=lanes[approach];
                if (from.junction!=index) continue;
                const V3 start=from.at(from.length()),forward=from.heading(from.length());
                const float speed=from.limitAt(from.length(),1.f);
                const bool overnightFlash=from.overnightFlash;
                const bool freightOnly=from.freightOnly;
                for (unsigned exit:node.streets) {
                    // Ambient routes follow through streets. A dead-end stub has no guaranteed turning bulb.
                    if (exit==entry) continue;
                    if (node.motorwayFork) {
                        const bool incomingExpress=city.streets()[entry].dividedParkway();
                        const bool outgoingExpress=city.streets()[exit].dividedParkway();
                        if ((!incomingExpress && !outgoingExpress) || (incomingExpress!=outgoingExpress && i>0u))
                            continue;
                    }
                    const bool outgoing=city.streets()[exit].junctions[0]==index;
                    const auto& departures=streetLanes[exit][outgoing];
                    if (departures.empty()) continue;
                    const V3 exitHeading=lanes[departures.front()].heading(0.f);
                    const auto last=unsigned(departures.size()-1);
                    // The freight parkway bends across several old T junctions.
                    // Carry both lanes through those bends, keeping lane order.
                    const bool parkway=port::freightThrough(index,city.streets()[entry].junctions,
                        city.streets()[exit].junctions);
                    const int turn=!parkway && node.streets.size()>2u && !node.motorwayFork?turnDirection(forward,exitHeading):0;
                    const bool right=turn>0,left=turn<0;
                    if ((left && i>0) || (right && i+1<approaches.size())) continue;
                    const auto target=departures[right?last:left?0u:std::min(i,last)];
                    const V3 end=lanes[target].at(0.f);
                    const float span=rf::flatDistance(start,end);
                    const bool turning=rf::dot(forward,exitHeading)<.9f;
                    // The stop bar and the receiving lane are trimmed at
                    // different distances. Fit both tangents independently
                    // so a long approach cannot swing the exit across the line.
                    const float control=node.motorwayFork?airport::forkControl(span,forward,exitHeading):span*.32f;
                    float enter=control,leave=control;
                    const float sine=rightTurn(forward,exitHeading);
                    if (turning && !node.motorwayFork && std::abs(sine)>.25f) {
                        const float in=rightTurn(end-start,exitHeading)/sine;
                        const float out=rightTurn(forward,end-start)/sine;
                        const float gain=sine>0.f?.56f:.63f;
                        if (in>0.f && out>0.f) {
                            enter=std::clamp(in*gain,.16f*span,.55f*span);
                            leave=std::clamp(out*gain,.16f*span,.55f*span);
                        }
                    }
                    // The westbound slips cross running lanes. Only the through
                    // movement and the separate Y fork have a free-flowing link.
                    const bool crosses=node.motorwayFork && (city.streets()[entry].rampDirection ||
                        city.streets()[exit].rampDirection) && airport::throughParkway(city,node);
                    const unsigned link=add(node.motorwayFork && !crosses?Travel::ExpressFork:Travel::Junction,
                        std::min(speed,lanes[target].limit));
                    lanes[link].freightOnly=freightOnly || lanes[target].freightOnly;
                    if (crosses) lanes[link].turnSpeedCap=7.6f;
                    else if (node.motorwayFork) lanes[link].turnSpeedCap=13.1f;
                    else if (turning) lanes[link].turnSpeedCap=right?10.f:12.4f;
                    lanes[link].junction=index;
                    lanes[link].overnightFlash=overnightFlash;
                    lanes[link].turnSignal=crosses?turnDirection(forward,exitHeading):turn;
                    lanes[link].spawnable=false;
                    lanes[link].next.push_back(target);
                    if (sine>.34f && !node.motorwayFork && node.islandRadius<=0.f) {
                        const auto edge=[](V3 point,V3 heading,float inside) {
                            const V3 right=rf::normalized(rf::cross(heading,up));
                            return Lane::Edge{point-right*inside,right};
                        };
                        lanes[link].turnEdges={edge(start,forward,lanes[approach].inside),
                                               edge(end,exitHeading,lanes[target].inside)};
                    }
                    if (node.islandRadius>0.f) {
                        auto& arc=lanes[link];
                        const int ringLane=right || (!left && (i>0u || approaches.size()==1u))?1:-1;
                        arc.turnSpeedCap=std::sqrt(node.circulatingRadius(ringLane)*4.75f);
                        for (auto p:node.circulation(start,end,ringLane)) {
                            p.y=city.elevation(p.x,p.z);
                            arc.add(p);
                        }
                    } else sample(link,0.f,1.f,1.f/std::max(8.f,std::ceil((span+control)/(turning?.62f:1.15f))),[&](float t) {
                        const float u=1.f-t;
                        const V3 a=start+forward*enter,b=end-exitHeading*leave;
                        auto p=start*(u*u*u)+a*(3.f*u*u*t)+b*(3.f*u*t*t)+end*(t*t*t);
                        const float surface=city.elevation(p.x,p.z);
                        p.y=rf::mix(p.y,surface,blend(std::min(1.f,std::min(t,1.f-t)*8.f)));
                        return p;
                    });
                    lanes[approach].next.push_back(link);
                }
            }
        }
    }

    void addHighways(const Highway& highway,const std::vector<StreetLanes>& streets) {
        const auto& sections=highway.sections();
        constexpr unsigned curb=Highway::lanesPerDirection-1u;
        static_assert(Highway::stadiumLanes<=Highway::lanesPerDirection);
        struct RampLinks {
            std::array<unsigned,Highway::lanesPerDirection> departure,arrival;
            RampLinks() {
                departure.fill(noLane);
                arrival.fill(noLane);
            }
        };
        struct Access { unsigned ramp; float cut; bool arrival, terminal; };
        struct Boundary {
            float station;
            std::array<unsigned,Highway::lanesPerDirection> before, after;
            explicit Boundary(float distance):station(distance) {
                before.fill(noLane);
                after.fill(noLane);
            }
        };
        std::vector<RampLinks> links(sections.size());
        const auto travelStation=[](const HighwaySection& road,float station,float side) {
            return side<0.f?station:road.length()-station;
        };
        const auto roadStation=[](const HighwaySection& road,float travelled,float side) {
            return road.station(side<0.f?travelled:road.length()-travelled);
        };
        for (unsigned index=0;index<sections.size();++index) {
            const auto& road=sections[index];
            if (!road.mainline()) continue;
            const float motorwaySpeed=float(motorwaySpeedLimitKph(road))/3.6f;
            const float approachLength=Highway::accelerationLength(index)+Highway::taperLength(index);
            for (float side:{-1.f,1.f}) {
                std::vector<Access> accesses;
                const auto attach=[&](unsigned ramp,float station,bool arrival,bool terminal) {
                    const float cut=travelStation(road,station,side)+(terminal?0.f:arrival?approachLength:-approachLength);
                    if (road.ring()) accesses.push_back({ramp,road.station(cut),arrival,terminal});
                    else if (cut>=0.f && cut<=road.length()) accesses.push_back({ramp,cut,arrival,terminal});
                };
                for (unsigned i=0;i<sections.size();++i) {
                    const auto& ramp=sections[i];
                    if (ramp.mainline()) continue;
                    if (ramp.mergeHighway==index && ramp.mergeSide==side)
                        attach(i,ramp.mergeDistance,ramp.entrance,ramp.mergeTerminal);
                    if (ramp.connector() && ramp.sourceHighway==index && ramp.sourceMergeSide==side)
                        attach(i,ramp.sourceMergeDistance,false,ramp.sourceTerminal);
                }
                std::ranges::sort(accesses,{},&Access::cut);
                // Stop the ambient route at the final legal exit on a non-circular motorway.
                if (!road.ring()) {
                    const auto last=std::find_if(accesses.rbegin(),accesses.rend(),[](const Access& a){return !a.arrival;});
                    if (last==accesses.rend()) continue;
                    accesses.erase(last.base(),accesses.end());
                }
                std::vector<Boundary> cuts;
                const auto arrival=std::ranges::find_if(accesses,[](const Access& a) { return a.arrival && a.terminal; });
                const auto departure=std::ranges::find_if(accesses,[](const Access& a) { return !a.arrival && a.terminal; });
                if ((!road.ring() && arrival==accesses.end()) || accesses.empty()) cuts.emplace_back(0.f);
                for (const auto& a:accesses)
                    if (cuts.empty() || a.cut-cuts.back().station>.05f) cuts.emplace_back(a.cut);
                const unsigned count=static_cast<unsigned>(cuts.size());
                for (unsigned i=0;i<(road.ring()?count:count-1u);++i) {
                    auto& start=cuts[i];
                    auto& end=cuts[(i+1u)%count];
                    const float to=end.station+(i+1u==count?road.length():0.f);
                    const float taper=Highway::terminalTaperLength;
                    const bool leavesTerminal=arrival!=accesses.end() && start.station<arrival->cut+taper;
                    const bool approachesTerminal=departure!=accesses.end() && to>departure->cut-taper;
                    for (unsigned track=0;track<=curb;++track) {
                        if (track==curb && (leavesTerminal || approachesTerminal)) continue;
                        const unsigned lane=add(Travel::Highway,motorwaySpeed);
                        lanes[lane].spawnable=track+1u>=curb;
                        const unsigned rightmost=curb-unsigned(leavesTerminal || approachesTerminal);
                        lanes[lane].maxTruck=track==rightmost?2u:0u;
                        lanes[lane].inside=Highway::laneCenter(track)-Highway::innerLaneEdge;
                        lanes[lane].outside=Highway::outerLaneEdge-Highway::laneCenter(track);
                        sample(lane,start.station,to,2.8f,[&](float station) {
                            float offset=Highway::laneCenter(track);
                            if (track<curb && (leavesTerminal || approachesTerminal)) {
                                const float remaining=leavesTerminal?station-arrival->cut:departure->cut-station;
                                const float atThroat=Highway::terminalLaneCenter+(float(track)-.5f)*Highway::rampLaneWidth;
                                offset=rf::mix(atThroat,offset,blend(rf::clamp(remaining/taper)));
                            }
                            return road.at(roadStation(road,station,side)).at(side*offset);
                        });
                        start.after[track]=end.before[track]=lane;
                        if (track>0u && !leavesTerminal && !approachesTerminal) {
                            const auto inside=start.after[track-1u];
                            lanes[inside].adjacent[1]=lane;
                            lanes[lane].adjacent[0]=inside;
                        }
                    }
                }
                for (const auto& cut:cuts) for (unsigned track=0;track<=curb;++track) {
                    const unsigned before=cut.before[track],after=cut.after[track];
                    if (before==noLane || after==noLane) continue;
                    lanes[before].next.push_back(after);
                    lanes[after].previous=before;
                }
                for (const auto& a:accesses) {
                    const auto cut=std::lower_bound(cuts.begin(),cuts.end(),a.cut-.05f,
                        [](const Boundary& value,float station){return value.station<station;});
                    if (cut==cuts.end()) continue;
                    auto& connections=a.arrival?links[a.ramp].arrival:links[a.ramp].departure;
                    const auto laneCount=sections[a.ramp].lanes();
                    for (unsigned lane=0;lane<laneCount;++lane) {
                        const unsigned track=a.terminal?lane:curb+1u-laneCount+lane;
                        connections[lane]=a.arrival?cut->after[track]:cut->before[track];
                    }
                }
            }
        }
        const auto accessLane=[&](unsigned roadIndex,float at,float side,bool entering,float offset,unsigned track) {
            const auto& road=sections[roadIndex];
            const float motorwaySpeed=float(motorwaySpeedLimitKph(road))/3.6f;
            const float station=travelStation(road,at,side);
            const float auxiliaryLength=Highway::accelerationLength(roadIndex);
            const float taperLength=Highway::taperLength(roadIndex);
            const unsigned change=add(entering?Travel::MergeIn:Travel::MergeOut,motorwaySpeed);
            const unsigned auxiliary=add(entering?Travel::Accelerate:Travel::Decelerate,motorwaySpeed);
            lanes[change].spawnable=lanes[auxiliary].spawnable=false;
            lanes[change].turnSignal=entering?-1:1;
            const float taperStart=entering?auxiliaryLength:-(auxiliaryLength+taperLength);
            const float carriageway=road.regionalLink()?road.outerLinkLane():Highway::laneCenter(track);
            const float collector=Highway::auxiliaryCenterAt(offset,auxiliaryLength);
            sample(change,0.f,taperLength,2.f,[&](float distance) {
                const float f=blend(distance/taperLength);
                const float across=entering?rf::mix(collector,carriageway,f):rf::mix(carriageway,collector,f);
                return road.at(roadStation(road,station+taperStart+distance,side)).at(side*across);
            });
            const float fullStart=entering?0.f:-auxiliaryLength;
            sample(auxiliary,fullStart,fullStart+auxiliaryLength,2.8f,[&](float distance) {
                const float across=Highway::auxiliaryCenterAt(offset,std::abs(distance));
                return road.at(roadStation(road,station+distance,side)).at(side*across);
            });
            const auto sequence=entering?std::pair{auxiliary,change}:std::pair{change,auxiliary};
            lanes[sequence.first].next.push_back(sequence.second);
            return sequence;
        };
        for (unsigned i=0;i<sections.size();++i) {
            const auto& section=sections[i];
            if (section.mainline()) continue;
            const bool connector=section.connector();
            const bool goesOntoHighway=connector || section.entrance;
            const bool leavesHighway=connector || !section.entrance;
            for (unsigned lane=0;lane<section.lanes();++lane) {
                unsigned before=links[i].departure[lane],after=links[i].arrival[lane];
                if (!connector) {
                    if (section.street>=streets.size() || streets[section.street][section.entrance].empty()) continue;
                    const unsigned street=streets[section.street][section.entrance].front();
                    if (section.entrance) before=street;
                    else after=street;
                }
                if (before==noLane || after==noLane) continue;
                const unsigned ramp=add(Travel::Ramp,connector?25.f:section.entrance?20.8f:18.9f);
                lanes[ramp].turnSpeedCap=lanes[ramp].limit;
                if (connector && section.stadiumBranch()) lanes[ramp].bore=&section;
                const unsigned track=curb+1u-section.lanes()+lane;
                lanes[ramp].maxTruck=track==curb?2u:0u;
                const float offset=section.laneHalfWidth()-(float(lane)+.5f)*Highway::rampLaneWidth;
                const float startStation=goesOntoHighway?0.f:section.length();
                const float endStation=goesOntoHighway?section.length():0.f;
                unsigned last=ramp;
                float from=startStation;
                const auto point=[&](float s){return section.at(s).at(offset);};
                if (section.regionalLink() && lane+1u==section.lanes()) {
                    std::vector<std::pair<float,unsigned>> stops;
                    const float taper=Highway::accelerationLength(i)+Highway::taperLength(i);
                    for (unsigned j=0;j<sections.size();++j) {
                        const auto& slip=sections[j];
                        if (!slip.connector() && slip.mergeHighway==i)
                            stops.emplace_back(slip.mergeDistance+(slip.entrance?taper:-taper),j);
                    }
                    std::ranges::sort(stops);
                    for (const auto& [station,j]:stops) {
                        sample(last,from,station,1.8f,point);
                        const auto next=add(Travel::Ramp,25.f);
                        lanes[next].turnSpeedCap=lanes[next].limit;
                        lanes[next].bore=lanes[ramp].bore;
                        lanes[last].next.push_back(next);
                        lanes[next].previous=last;
                        if (sections[j].entrance) links[j].arrival[0]=next;
                        else links[j].departure[0]=last;
                        last=next;
                        from=station;
                    }
                }
                sample(last,from,endStation,1.8f,point);
                const auto attach=[&](unsigned roadIndex,float merge,float side,bool entering) {
                    const auto host=sections[roadIndex].at(merge);
                    const auto end=section.at(entering?endStation:startStation).at(offset);
                    const auto across=rf::dot(end-host.center,host.right)*side;
                    return accessLane(roadIndex,merge,side,entering,across,track);
                };
                if (leavesHighway && !section.sourceTerminal) {
                    const auto [start,end]=connector?
                        attach(section.sourceHighway,section.sourceMergeDistance,section.sourceMergeSide,false):
                        attach(section.mergeHighway,section.mergeDistance,section.mergeSide,false);
                    lanes[before].next.push_back(start);
                    before=end;
                }
                if (goesOntoHighway && !section.mergeTerminal) {
                    const auto [start,end]=attach(section.mergeHighway,section.mergeDistance,section.mergeSide,true);
                    lanes[end].next.push_back(after);
                    after=start;
                }
                lanes[before].next.push_back(ramp);
                lanes[last].next.push_back(after);
            }
        }
    }

};

const TrafficNetwork& network() {
    static const TrafficNetwork model(cityLayout());
    return model;
}

unsigned destination(const TrafficNetwork& graph,const Lane& lane,unsigned serial,bool freight,unsigned size) {
    const auto& choices=lane.choices(freight,size);
    if (choices.empty()) return noLane;
    const unsigned chance=mixBits(serial);
    if (lane.travel==Travel::Highway && choices.size()>1)
        return choices[chance%5u==0u?1u+(chance/5u)%(choices.size()-1u):0u];
    // Prefer a through movement for the long rigid when one is available.
    if (size==2u && choices.size()>1u && chance%4u!=0u)
        for (const auto next:choices)
            if (graph.lanes[next].travel==Travel::Junction && !graph.lanes[next].turnSignal) return next;
    if (freight && !lane.freightOnly && chance%4u!=0u)
        for (const auto next:choices)
            if (graph.lanes[next].freightOnly) return next;
    return choices[chance%choices.size()];
}

Quat rotation(V3 direction) {
    const float yaw=std::atan2(direction.x,direction.z)*.5f;
    const float pitch=-std::atan2(direction.y,std::hypot(direction.x,direction.z))*.5f;
    const float sx=std::sin(pitch),cx=std::cos(pitch),sy=std::sin(yaw),cy=std::cos(yaw);
    return {cy*sx,sy*cx,-sy*sx,cy*cx};
}

float stoppingSpeed(float distance,float braking) {
    // Reserve room while the vehicle builds braking force, even at low speed near the stop line.
    const float response=braking*brakeResponse;
    return std::sqrt(response*response+2.f*std::max(0.f,distance)*braking)-response;
}

#include "transit_routes.inc"
#include "transit_service.inc"

float wetRoadFactor(const WeatherFrame& weather) {
    return std::clamp(weather.wetness*.47f+weather.rain*.46f+weather.fog*.82f,0.f,.85f);
}

float approachBrake(float wet) {
    return rf::mix(4.2f,3.05f,wet);
}

bool signalActive(const Lane& lane,const WeatherFrame& weather) {
    return lane.signalled && !signalFlashes(weather,lane.overnightFlash);
}

// Use the same bumper clearance at spawn and during a signal approach.
// Long trucks need a little more room for their mass and brake build-up.
float approachRoom(const Lane& lane,float remaining,const CarSpec& car,const WeatherFrame& weather) {
    const float room=remaining-.24f;
    if (!signalActive(lane,weather)) return room;
    const float margin=.59f+.52f*rf::clamp((car.length-4.9f)*.38f);
    return std::min(room,lane.roomToStopLine(remaining,car)-margin);
}

bool mustStopAtSignal(const Lane& lane,const CarSpec& car,float remaining,float speed,float braking,
                      const WeatherFrame& weather,bool stopping) {
    if (!signalActive(lane,weather)) return false;
    const auto aspect=signalAspect(weather,lane.junction,lane.stage,lane.stageCount,lane.overnightFlash);
    if (aspect==SignalAspect::Green) return false;
    // Once committed to stopping on amber, do not reconsider it as a
    // last-second opportunity to go while the brakes are building up.
    if (aspect!=SignalAspect::Amber || stopping || speed<2.f) return true;
    return lane.roomToStopLine(remaining,car)>=speed*brakeResponse+speed*speed/(2.f*braking)+.28f;
}
}

std::span<const CarClass> AmbientTraffic::parkingModels() {
    // Limit the fallback working set when no ordinary traffic cars ship.
    const auto& models=trafficFleet().groups[0];
    if (!models.empty()) return models;
    return std::span<const CarClass>(playableCars).first(std::min(std::size_t(7),playableCars.size()));
}

std::array<CarClass,3> AmbientTraffic::visitingModels(CarClass player) {
    const auto& tickets=trafficFleet().occasional;
    const unsigned seed=mixBits(unsigned(player)^0x38bf207du);
    std::array<CarClass,3> result{};
    for (unsigned i=0;i<result.size();++i)
        result[i]=tickets[traffic_detail::visitorTicket(tickets.size(),seed,i,unsigned(result.size()))];
    return result;
}

CarClass AmbientTraffic::modelFor(unsigned seed) {
    return trafficFleet().select(seed,0u);
}

static CarClass chooseTraffic(unsigned seed,V3 position,unsigned capacity,std::span<const CarClass> visitors={}) {
    // Smoothly return to the ordinary traffic mix on the port approaches.
    float distance=350.f;
    for (const auto& yard:port::yards) {
        const float dx=std::max({0.f,yard.x0-position.x,position.x-yard.x1});
        const float dz=std::max({0.f,yard.z0-position.z,position.z-yard.z1});
        distance=std::min(distance,std::max(dx,dz));
    }
    const float weight=1.f-distance/350.f;
    const float freight=unit(seed^0x96a20b7du);
    const auto& fleet=trafficFleet();
    const float extra=capacity>=2u && !fleet.groups[2].empty()?.03f+.15f*weight:0.f;
    if (freight<extra) return fleet.select(seed,2u);
    if (capacity && !fleet.groups[1].empty() && freight<extra+.075f+.18f*weight)
        return fleet.select(seed,1u);
    return fleet.select(seed,0u,visitors);
}

CarClass AmbientTraffic::modelAt(unsigned seed,V3 position,bool carrierFits) {
    return chooseTraffic(seed,position,carrierFits?2u:0u);
}

float AmbientTraffic::cruiseFactor(unsigned driver) {
    return rf::mix(.8f,1.f,unit(driver*19u));
}

unsigned AmbientTraffic::occupantsFor(CarClass model,unsigned seed) {
    if (publicTransport(model)) return 1u;
    const unsigned seats=vehicleSeatCount(model);
    unsigned occupied=1u;
    if (unit(seed^0x9ca5e2d9u)<.37f) occupied|=2u;
    for (unsigned seat=2u;seat<seats;++seat)
        if (unit(seed^(0xa7d31495u*seat))<(occupied==1u?.11f:.27f)) occupied|=1u<<seat;
    return occupied;
}

TrafficCar::TrafficCar(jsd::PhysicsWorld& world,CarClass model,Color color,unsigned serial):
    vehicle(world,model,{},color,carSpec(model).tank*.58f),id(serial),
    occupiedSeats(AmbientTraffic::occupantsFor(model,serial)),
    airportDelivery((model==CarClass::GritlineVan || AmbientTraffic::freightClass(model)==1u) &&
        unit(serial^0x5c680fb3u)<(AmbientTraffic::freightClass(model)==1u?.67f:.32f)) {
    if (airportDelivery && !npcGlb(model)) vehicle.color={.075f,.265f,.329f,1.f};
}

unsigned TrafficCar::litIndicators() const {
    // The car faces +Z. Driver's right is the negative-X optic bank.
    return turnSignal && indicatorPhase<.41f?1u<<unsigned(turnSignal<0):0u;
}

void TrafficCar::respondToImpact(float severity) {
    recovering=std::max(recovering,rf::mix(.42f,2.1f,rf::clamp(severity)));
}
void TrafficCar::requestHorn(bool impact) {
    queueHorn(impact,unit(id*719u)<=(impact?.78f:.54f));
}
void TrafficCar::queueHorn(bool impact,bool sound) {
    if (hornCooldown>0.f || hornPending || vehicle.disabled()) return;
    hornCooldown=rf::mix(4.f,8.f,unit(id*8039u));
    if (!sound) return;
    hornPending=true;
    impactHorn=impact;
}
void TrafficCar::updatePlayerHorn(float dt) {
    if (!blockedByPlayer || recovering>0.f || vehicle.disabled()) {
        playerWait=0.f;
        playerHornTime=0.f;
        return;
    }
    const auto sample=[&] { return unit(id*30493u+(++hornSequence)*8273u); };
    if (playerHornTime==0.f) playerHornTime=rf::mix(2.f,4.8f,sample());
    playerWait+=dt;
    if (playerWait<playerHornTime || hornCooldown>0.f || hornPending) return;
    queueHorn(false,true);
    playerHornTime=playerWait+rf::mix(9.f,17.f,sample());
}
TrafficCar* AmbientTraffic::find(jsd::Body body) {
    const auto found=std::find_if(cars_.begin(),cars_.end(),[&](const auto& car){return car.vehicle.body==body;});
    return found==cars_.end()?nullptr:&*found;
}

std::vector<TrafficHorn> AmbientTraffic::takeHorns() {
    std::vector<TrafficHorn> events;
    for (auto& car:cars_) {
        if (!car.hornPending) continue;
        events.push_back({car.id,car.vehicle.state.position,car.impactHorn});
        car.hornPending=false;
    }
    return events;
}

void AmbientTraffic::prepareNetwork() {
    (void)transit();
}

unsigned AmbientTraffic::publicTransportRoutes(CarClass model) {
    if (!publicTransport(model)) return 0u;
    return unsigned(std::ranges::count_if(transit().lines,[=](const auto& line) {
        return std::ranges::find(line.models,model)!=line.models.end();
    }));
}

unsigned AmbientTraffic::targetPopulation(bool motorway,float urbanDensity,float hours) {
    const auto peak=[=](float start,float end) {
        const float ramp=rf::clamp((hours-start+.25f)*4.f);
        const float fall=rf::clamp((end+.25f-hours)*4.f);
        return ramp*ramp*(3.f-2.f*ramp)*fall*fall*(3.f-2.f*fall);
    };
    const float demand=std::max(peak(7.f,9.f),peak(17.f,19.f));
    const float density=rf::clamp(urbanDensity);
    const float day=rf::clamp(std::min(hours-4.f,24.f-hours)*.5f);
    const unsigned baseline=unsigned(std::lround((motorway?36.f:rf::mix(12.f,34.f,density))*rf::mix(.65f,1.f,day)));
    const unsigned extra=unsigned(std::lround((motorway?10.f:rf::mix(3.f,10.f,density))*demand));
    return std::min(maxCars,baseline+extra);
}

bool AmbientTraffic::passObstruction(jsd::PhysicsWorld& world,TrafficCar& car,const Vehicle& player,
                                    const WeatherFrame& weather) {
    const auto& graph=network();
    const auto& lane=graph.lanes[car.lane];
    if (car.inService()) return false;
    if (car.station<8.f || lane.length()-car.station<20.f || car.laneError>1.1f) return false;
    if (car.changeCooldown>0.f || car.signalStop || car.redQueue) return false;
    const auto ground=lane.at(car.station);
    const auto forward=lane.heading(car.station);
    const auto& vehicle=car.vehicle;
    const float wet=wetRoadFactor(weather);
    for (const auto id:lane.adjacent) {
        if (id==noLane) continue;
        const auto& other=graph.lanes[id];
        const auto size=freightClass(vehicle.model);
        if (size && other.choices(car.airportDelivery,size).empty()) continue;
        const float station=other.project(ground,car.station*other.length()/lane.length());
        if (station<other.openFrom || other.length()-station<22.f || (other.freightOnly && !car.airportDelivery)) continue;
        // A previous decision in this same planning pass has already claimed
        // the adjacent lane. It may still be physically in its old lane.
        if (std::ranges::any_of(cars_,[&](const auto& n) {
            return n.lane==id && n.laneChangeSeconds>0.f && std::abs(n.station-station)<22.f;
        })) continue;
        const auto entry=other.at(station);
        const auto offset=entry-ground;
        const float separation=rf::flatDistance(entry,ground);
        if (separation<2.f || separation>5.6f || std::abs(offset.y)>.62f ||
            rf::dot(forward,other.heading(station))<.96f) continue;
        const auto gapOpen=[&](const Vehicle& neighbor) {
            const auto delta=neighbor.state.position-entry;
            if (std::abs(delta.y)>2.35f || rf::flatDistance(entry,neighbor.state.position)>125.f) return true;
            const float tangentStation=other.project(neighbor.state.position,station+std::clamp(rf::dot(delta,forward),-100.f,100.f));
            const auto distance=neighbor.state.position-other.at(tangentStation);
            const auto right=rf::cross(other.heading(tangentStation),up);
            const float along=tangentStation-station+rf::dot(distance,other.heading(tangentStation));
            const float room=(neighbor.spec().width+vehicle.spec().width)*.5f+.45f;
            const float lateral=rf::dot(distance,right);
            const float lateralAtJoin=lateral+rf::dot(neighbor.state.velocity,right)*1.8f;
            if (lateral*lateralAtJoin>0.f && std::min(std::abs(lateral),std::abs(lateralAtJoin))>room) return true;
            const float mergingSpeed=std::max(5.f,vehicle.longitudinalSpeed()+1.2f);
            const float speed=rf::dot(neighbor.state.velocity,forward);
            const float early=along+(speed-mergingSpeed)*.55f,late=along+(speed-mergingSpeed)*1.8f;
            const float length=(vehicle.spec().length+neighbor.spec().length)*.5f;
            return early*late>0.f &&
                trafficSpacing::mergeGapOpen(along-mergingSpeed*.55f,speed,mergingSpeed,.55f,length,wet) &&
                trafficSpacing::mergeGapOpen(along-mergingSpeed*1.8f,speed,mergingSpeed,1.8f,length,wet);
        };
        if (!gapOpen(player) || std::ranges::any_of(cars_,[&](const auto& neighbor) {
            return neighbor.id!=car.id && !gapOpen(neighbor.vehicle);
        })) continue;
        const auto destinationGround=other.at(station+3.1f);
        const jsd::QueryFilter filter{.ignore=vehicle.body};
        if (world.sweep(vehicle.body,destinationGround-ground,filter)) continue;
        const auto next=destination(graph,other,car.id*61u+id*2131u,car.airportDelivery,freightClass(vehicle.model));
        if (next==noLane) continue;
        car.lane=id;
        car.station=car.progressMark=station;
        car.next=next;
        car.enterNext=car.junctionGrant=car.obstruction=car.blockedByPlayer=false;
        car.stuckSeconds=car.wait=0.f;
        car.laneChangeSignal=rightTurn(forward,offset)>0.f?1:-1;
        car.laneChangeSeconds=2.6f;
        car.changeCooldown=6.5f;
        car.queueSeconds=0.f;
        car.queued=false;
        car.targetSpeed=std::max(4.2f,vehicle.longitudinalSpeed());
        planTime_=0.f;
        return true;
    }
    return false;
}

bool AmbientTraffic::recoverLane(jsd::PhysicsWorld& world,TrafficCar& car,const Vehicle& player) {
    const auto& lane=network().lanes[car.lane];
    if (lane.travel!=Travel::Street && lane.travel!=Travel::Highway && lane.travel!=Travel::Ramp) return false;
    const float margin=car.vehicle.spec().length*.65f+2.f;
    if (lane.length()<margin*2.f) return false;
    const float station=std::clamp(car.station,margin,lane.length()-margin);
    // Reseat a spun-out vehicle near the scene of the impact. Leave it at rest and
    // give approaching traffic space to brake before trying to move again.
    RecoveryProbe probe(world,car.vehicle);
    for (const float shift:{0.f,-7.f,7.f,-13.f,13.f}) {
        const float candidate=station+shift;
        if (candidate<margin || candidate>lane.length()-margin) continue;
        const auto ground=lane.at(candidate);
        const auto forward=lane.heading(candidate);
        if (rf::flatDistance(ground,car.vehicle.state.position)>22.f ||
            !airport::vehicleAccess(ground,car.airportDelivery)) continue;
        const auto approaching=[&](const Vehicle& vehicle) {
            const auto offset=vehicle.state.position-ground;
            if (std::abs(offset.y)>2.6f) return false;
            const auto approach=vehicle.state.velocity;
            const float speed=rf::length(approach);
            if (rf::flatDistance(ground,vehicle.state.position)>11.f+speed*2.35f) return false;
            const float look=speed>.6f?std::clamp(-rf::dot(approach,offset)/(speed*speed),0.f,2.1f):0.f;
            const auto nearest=offset+approach*look;
            return std::abs(rf::dot(nearest,forward))<(vehicle.spec().length+car.vehicle.spec().length)*.5f+3.8f &&
                std::abs(rf::dot(nearest,rf::cross(forward,up)))<(vehicle.spec().width+car.vehicle.spec().width)*.5f+.66f;
        };
        if (approaching(player) || std::ranges::any_of(cars_,[&](const auto& neighbor) {
            return neighbor.id!=car.id && approaching(neighbor.vehicle);
        }) || !probe.clear(ground,forward)) continue;
        car.vehicle.place(world,ground,forward);
        car.station=car.progressMark=candidate;
        car.enterNext=car.junctionGrant=car.obstruction=car.blockedByPlayer=false;
        car.targetSpeed=car.wait=car.stuckSeconds=car.laneChangeSeconds=0.f;
        car.turnSignal=0;
        car.recovering=.35f;
        car.lightFadeSeconds=0.f;
        planTime_=0.f;
        return true;
    }
    return false;
}

void AmbientTraffic::clear(jsd::PhysicsWorld& world) {
    // Remove colliders before dropping their owners and queued horns. Retain
    // capacity and the identity counter so resumed traffic cannot inherit
    // previous motion vectors, tire trails or sound sources.
    while (!cars_.empty()) {
        world.remove(cars_.back().vehicle.body);
        cars_.pop_back();
    }
    spawnTime_=planTime_=0.f;
    initialPopulation_=true;
    bodyVisibilityReach_=182.f;
    tailVisibilityReach_=309.f;
}

void AmbientTraffic::apply(jsd::PhysicsWorld& world,const TerrainSurface& terrain,const Vehicle& player,
                           const WeatherFrame& weather,float dt,std::span<const V3> reservedLane) {
    if (dt<=0.f) return;
    const auto& city=cityLayout();
    const auto& graph=network();
    const V3 observer=player.state.position;
    spawnTime_-=dt;
    if (spawnTime_<=0.f) {
        const bool initial=initialPopulation_;
        if (initial) {
            cars_.reserve(maxCars);
            initialPopulation_=false;
        }
        const auto highway=city.highway().contact(observer,.35f);
        const bool onHighway=highway && observer.y-highway->height<2.1f;
        const auto tunnel=TunnelTraffic::at(city,observer,onHighway?&*highway:nullptr);
        const auto window=traffic_detail::window(onHighway,rf::flatDistance({},player.state.velocity),bodyVisibilityReach_);
        const auto visitors=visitingModels(player.model);
        const auto playerNose=rf::transformVector(player.pose(1.f),{0,0,1});
        const auto observerHeading=rf::normalized(V3{playerNose.x,0.f,playerNose.z});
        const float localReach=window.local;
        bodyVisibilityReach_=window.body;
        tailVisibilityReach_=window.retire-18.f;
        unsigned horizonCars=0u;
        std::erase_if(cars_,[&](const auto& car) {
            const auto position=car.vehicle.state.position;
            if (position.y>-21.f) {
                const float distance=rf::flatDistance(position,observer);
                const float along=rf::dot(position-observer,observerHeading);
                if (distance<localReach) return false;
                // Cars on the receding carriageway must not occupy the
                // entire forward reserve. Never retire one inside the
                // approaching body range just because it comes last.
                const bool ahead=along>.32f*distance;
                if (distance<window.body+32.f ||
                    (distance<window.retire && ahead && horizonCars<window.reserved)) {
                    if (ahead) ++horizonCars;
                    return false;
                }
            }
            world.remove(car.vehicle.body);
            return true;
        });
        spawnTime_=window.interval;
        const unsigned baseline=targetPopulation(onHighway,city.urbanDensity(observer),weather.hours);
        const unsigned population=std::min(maxCars-window.reserved,baseline+tunnel.extra());
        constexpr std::array<Color,7> colors{{{.82f,.83f,.84f,1},{.12f,.15f,.19f,1},{.20f,.30f,.44f,1},
            {.48f,.11f,.08f,1},{.56f,.59f,.61f,1},{.26f,.37f,.32f,1},{.60f,.53f,.43f,1}}};
        // Use the same proximity, reserved-route and overlap checks for
        // both pools. No extra physics slots or near-camera bus pop-in.
        const auto chooseSpawn=[&](const auto& cells,unsigned serial,bool horizon) {
            using Candidate=typename std::remove_cvref_t<decltype(cells)>::mapped_type::value_type;
            constexpr bool service=std::is_same_v<Candidate,ServiceSpawn>;
            const float outer=horizon?window.forwardEnd:(onHighway?257.f:226.f);
            const float inner=horizon?window.forwardStart:(initial?(onHighway?43.f:38.f):161.f);
            const auto [lowX,lowZ]=cell(observer-V3{outer,0,outer});
            const auto [highX,highZ]=cell(observer+V3{outer,0,outer});
            const Candidate* choice=nullptr;
            float best=-1.f;
            for (int x=lowX;x<=highX;++x) for (int z=lowZ;z<=highZ;++z) {
                const auto found=cells.find({x,z});
                if (found==cells.end()) continue;
                for (const auto& candidate:found->second) {
                    const SpawnPoint& spawn=pointOf(candidate);
                    const auto relative=spawn.position-observer;
                    const auto& path=graph.lanes[spawn.lane];
                    const auto travel=path.travel;
                    const bool sameTunnel=tunnel.matches(path);
                    if (std::abs(relative.y)>12.f && !sameTunnel) continue;
                    // The M45 is an expressway encoded as a connector.
                    // Exclude other ramps, but let the forecast see its through lanes.
                    if (horizon && !sameTunnel && travel!=(onHighway?Travel::Highway:Travel::Street)) continue;
                    if (tunnel.extra() && !sameTunnel && cars_.size()>=baseline && !horizon) continue;
                    const float squared=relative.x*relative.x+relative.z*relative.z;
                    if (squared<inner*inner || squared>outer*outer) continue;
                    const float distance=std::sqrt(squared);
                    const float cosine=rf::dot(relative,observerHeading)/distance;
                    if (horizon && cosine<.43f) continue;
                    // Replenish the visible carriageway at range, not by
                    // inserting a body into the centre of the current view.
                    if (!initial && !horizon && cosine>.62f && distance<window.body+24.f) continue;
                    const bool highwaySpawn=travel==Travel::Highway || travel==Travel::Ramp;
                    unsigned salt=0u;
                    if constexpr (service) salt=mixBits(candidate.line);
                    // On the shorter tunnels the two open approaches can
                    // outweigh the entire covered part. Fill the bore first.
                    float priority=0.f;
                    if (sameTunnel) {
                        priority=1.20f+.42f*std::max(0.f,cosine);
                        if (tunnel.street) {
                            const float along=tunnel.street->project(spawn.position).along;
                            if (std::min(along,tunnel.street->length-along)>=tunnels::plan(*tunnel.street).portal)
                                priority+=.8f;
                        }
                    }
                    const float score=unit(salt+serial*431u+spawn.lane*103u+unsigned(spawn.station)*83u)*.88f+
                        (horizon?.95f*cosine*cosine*cosine*cosine:0.f)+
                        (highwaySpawn==onHighway?.24f:0.f)+(initial?1.f-distance/outer:0.f)+priority;
                    if (score<=best) continue;
                    // During a guided drive do not generate a queue in the only
                    // usable lane ahead of a blind bend. Side and crossing lanes
                    // still populate normally. Existing cars remain physical.
                    if (!reservedLane.empty() && travel!=Travel::Highway) {
                        const auto& lane=graph.lanes[spawn.lane];
                        const auto future=lane.at(std::min(lane.length(),spawn.station+32.f));
                        const auto occupiedPath=[&](V3 p) {
                            const auto now=p-spawn.position,ahead=p-future;
                            return rf::dot(now,now)<9.f || rf::dot(ahead,ahead)<9.f;
                        };
                        if (std::ranges::any_of(reservedLane,occupiedPath)) continue;
                    }
                    float frontRoom=5.25f;
                    if constexpr (service)
                        frontRoom=.5f*carSpec(transit().lines[candidate.line].models.front()).length+3.f;
                    const auto occupied=std::any_of(cars_.begin(),cars_.end(),[&](const auto& car) {
                        if constexpr (service) if (car.serviceLine==candidate.line) return true;
                        if (car.lane==spawn.lane && std::abs(car.station-spawn.station)<38.f) return true;
                        const auto separation=car.vehicle.state.position-spawn.position;
                        const float clearance=std::max(8.6f,car.vehicle.spec().length*.5f+frontRoom);
                        return rf::dot(separation,separation)<clearance*clearance;
                    });
                    if (!occupied) { choice=&candidate; best=score; }
                }
            }
            return choice;
        };
        // Reuse the fixed physics pool. A full local population cannot
        // starve the highway ahead. At most one forecast query per tick.
        const unsigned limit=std::min(maxCars,population+window.reserved);
        for (unsigned i=0;i<(initial?19u:4u) && cars_.size()<limit;++i) {
            const bool forecast=i==0u && !initial && horizonCars<window.reserved;
            if (!forecast && cars_.size()>=population) break;
            const unsigned serial=++spawnSerial_;
            const auto& buses=transit();
            const ServiceSpawn* service=nullptr;
            if (i==0u && cars_.size()<population && !buses.spawns.empty() && !onHighway &&
                std::ranges::count_if(cars_,[](const auto& c){return c.inService();})<2)
                service=chooseSpawn(buses.spawns,serial,false);
            const auto* line=service?&buses.lines[service->line]:nullptr;
            const SpawnPoint* choice=service?&service->point:nullptr;
            if (!choice && forecast) choice=chooseSpawn(graph.spawns,serial,true);
            if (!choice && cars_.size()<population) choice=chooseSpawn(graph.spawns,serial,false);
            if (!choice) break;
            const auto& lane=graph.lanes[choice->lane];
            const bool longBay=(lane.travel==Travel::Street || lane.travel==Travel::Highway) &&
                choice->station>10.f && lane.length()-choice->station>16.f &&
                rf::dot(lane.heading(choice->station-6.f),lane.heading(choice->station+6.f))>.97f;
            const unsigned capacity=!longBay?0u:!lane.truckNext[1].empty()?2u:!lane.truckNext[0].empty()?1u:0u;
            const auto model=line?line->models[mixBits(serial)%line->models.size()]:
                chooseTraffic(serial*1291u+choice->lane*9871u,choice->position,capacity,visitors);
            if (freightClass(model)) {
                const float half=carSpec(model).length*.5f;
                const auto tooClose=[&](const Vehicle& v) {
                    return rf::flatDistance(v.state.position,choice->position)<half+v.spec().length*.5f+2.5f;
                };
                if (tooClose(player) || std::ranges::any_of(cars_,[&](const auto& c){return tooClose(c.vehicle);})) continue;
            }
            const auto color=service?Color{1,1,1,1}:colors[mixBits(serial*679u)%colors.size()];
            auto& car=cars_.emplace_back(world,model,color,serial);
            car.lane=choice->lane;
            car.station=car.progressMark=choice->station;
            if (service) {
                car.serviceLine=service->line;
                car.serviceSegment=service->segment;
                car.stopServed=car.station>line->route.stops[service->segment]+.8f;
                car.next=line->next(service->segment);
            } else car.next=destination(graph,lane,serial,car.airportDelivery,freightClass(model));
            auto& vehicle=car.vehicle;
            const auto heading=lane.heading(car.station);
            vehicle.place(world,choice->position,heading);
            const auto initialLimit=lane.limitAt(car.station,cruiseFactor(serial),model);
            const float wet=wetRoadFactor(weather);
            // Join at cruising pace in the bore. The 8 m/s ramp start
            // creates a closing-speed spike in front of flowing traffic.
            float speed=lane.travel==Travel::Highway || lane.bore?initialLimit*(.93f-.075f*wet):
                lane.ordinary()?std::min(initialLimit*.92f,12.65f):std::min(initialLimit*.70f,8.f);
            if (lane.ordinary() && signalActive(lane,weather) &&
                signalAspect(weather,lane.junction,lane.stage,lane.stageCount,lane.overnightFlash)!=SignalAspect::Green) {
                const float room=approachRoom(lane,lane.length()-car.station,vehicle.spec(),weather);
                speed=std::min(speed,stoppingSpeed(room,approachBrake(wet)*.75f));
            }
            if (service) speed=std::min(speed,serviceSpeed(*line,car.serviceSegment,car.station,car.stopServed));
            auto motion=vehicle.state;
            motion.rotation=rotation(heading);
            motion.velocity=heading*speed;
            for (unsigned wheel=0;wheel<vehicle.wheels.size();++wheel)
                vehicle.wheels[wheel].omega=speed/vehicle.spec().radius(wheel<2);
            vehicle.restoreMotion(world,motion);
            vehicle.settleWheelContacts(terrain);
            planTime_=0.f;
        }
    }

    const float signalBrake=approachBrake(wetRoadFactor(weather))*.75f;
    for (auto& car:cars_) {
        car.lightFadeSeconds=std::min(.7f,car.lightFadeSeconds+dt);
        const auto& vehicle=car.vehicle;
        auto position=vehicle.state.position;
        position.y-=vehicle.spec().ride+vehicle.setup.rideOffset;
        const auto& lane=graph.lanes[car.lane];
        car.station=lane.project(position,car.station);
        const float speed=std::max(0.f,vehicle.longitudinalSpeed());
        const bool stop=mustStopAtSignal(lane,vehicle.spec(),lane.length()-car.station,speed,signalBrake,
            weather,car.signalStop);
        if (stop!=car.signalStop) {
            car.signalStop=stop;
            if (stop) car.enterNext=false;
            planTime_=0.f;
        }
        if (car.enterNext && lane.length()-car.station<.85f &&
            rf::dot(position-lane.at(lane.length()),lane.heading(lane.length()))>=-.12f) {
            car.lane=car.next;
            const auto& next=graph.lanes[car.lane];
            car.station=car.progressMark=next.project(position,0.f);
            car.stuckSeconds=car.queueSeconds=0.f;
            car.queued=car.redQueue=false;
            if (car.inService()) {
                const auto& line=transit().lines[car.serviceLine];
                car.serviceSegment=(car.serviceSegment+1u)%unsigned(line.route.lanes.size());
                car.stopServed=false;
                car.serviceDwell=0.f;
                car.next=line.next(car.serviceSegment);
            } else car.next=destination(graph,next,car.id*61u+car.lane*2131u,car.airportDelivery,freightClass(vehicle.model));
            car.wait=0.f;
            car.junctionGrant=false;
            planTime_=0.f;
        }
        const auto& active=graph.lanes[car.lane];
        car.routeStreet=active.street;
        car.laneError=rf::flatDistance(position,active.at(car.station));
        if (!car.enterNext && active.length()-car.station<9.f && speed<.65f) car.wait+=dt;
        else if (speed>.8f) car.wait=0.f;
        car.impactCooldown=std::max(0.f,car.impactCooldown-dt);
        car.scrapeCooldown=std::max(0.f,car.scrapeCooldown-dt);
        car.hornCooldown=std::max(0.f,car.hornCooldown-dt);
        car.recovering=std::max(0.f,car.recovering-dt);
        car.laneChangeSeconds=std::max(0.f,car.laneChangeSeconds-dt);
        car.changeCooldown=std::max(0.f,car.changeCooldown-dt);
        car.queueSeconds=car.queued && !car.redQueue?car.queueSeconds+dt:0.f;
    }

    // Route and gap decisions change more slowly than suspension and tire forces.
    planTime_-=dt;
    const bool refresh=planTime_<=0.f;
    if (refresh) {
        plan(world,player,weather,reservedLane);
        planTime_=.0625f;
    }
    // Erase after the controller loop so pass and recovery checks always see the
    // other vehicles' current bounds.
    std::array<unsigned,maxCars> retired{};
    unsigned retiredCount=0u;
    for (auto& car:cars_) {
        car.updatePlayerHorn(dt);
        auto& vehicle=car.vehicle;
        const auto& lane=graph.lanes[car.lane];
        const float speed=std::max(0.f,vehicle.longitudinalSpeed());
        const float remaining=lane.length()-car.station;
        const auto pose=vehicle.pose(1.f);
        const auto side=rf::transformVector(pose,{1,0,0});
        const auto forward=rf::transformVector(pose,{0,0,1});
        const auto upVector=rf::transformVector(pose,up);
        const auto reference=lane.heading(car.station);
        const float alignment=rf::dot(forward,reference);
        const bool circle=lane.travel==Travel::Junction && cityLayout().junctions()[lane.junction].islandRadius>0.f;
        const bool turning=lane.travel==Travel::Junction ||
            (remaining<9.f && car.enterNext && car.next!=noLane &&
             graph.lanes[car.next].travel==Travel::Junction);
        const bool nimble=turning && vehicle.spec().wheelbase<3.6f;
        const float look=circle?std::clamp(1.65f+speed*.21f,2.05f,3.45f):
            nimble?std::clamp(1.46f+speed*.229f,2.32f,3.95f):
            turning?std::clamp(1.08f+.32f*vehicle.spec().wheelbase+.20f*speed,2.8f,4.35f):
            std::clamp(3.1f+speed*.43f,3.8f,15.f);
        const V3 target=look>remaining && car.enterNext?
            graph.lanes[car.next].at(look-remaining):lane.at(car.station+look);
        const auto rearAxle=vehicle.state.position-forward*(vehicle.spec().wheelbase*vehicle.spec().frontWeight);
        const auto aim=target-rearAxle;
        const float turn=std::atan2(2.f*vehicle.spec().wheelbase*rf::dot(aim,side),
            std::max(3.f,aim.x*aim.x+aim.z*aim.z));
        // Track the bend itself instead of damping all yaw to zero. On
        // steady curves a rear-axle pursuit alone leaves a permanent bias
        // toward the outer edge, especially on long-wheelbase vehicles.
        const bool tracking=!turning && car.laneChangeSeconds<=0.f && alignment>.94f && car.laneError<.85f;
        float correction=0.f,targetYaw=0.f;
        if (tracking) {
            const auto chord=target-lane.at(car.station);
            const float curvature=2.f*rf::dot(rf::cross(reference,chord),up)/
                std::max(3.f,chord.x*chord.x+chord.z*chord.z);
            targetYaw=speed*curvature;
            const float lead=vehicle.spec().wheelbase*vehicle.spec().frontWeight;
            const float gain=1.f-look*look/((look+lead)*(look+lead));
            correction=gain*std::atan(curvature*vehicle.spec().wheelbase);
        } else if (turning) {
            // Unwind toward the receiving tangent before a rigid lorry's
            // front overhang can cross the centre line.
            const float lead=vehicle.spec().wheelbase*(1.f-vehicle.spec().frontWeight)+.48f;
            const auto tangent=lead>remaining && car.enterNext?
                graph.lanes[car.next].heading(lead-remaining):lane.heading(car.station+lead);
            correction=std::clamp(rf::dot(tangent,side)*(nimble?.28f:.53f),-.26f,.26f);
        }
        const float yawDamping=(turning?.40f:1.f)*rf::mix(.13f,.052f,rf::clamp(speed/17.f))*
            (vehicle.state.angularVelocity.y-targetYaw);
        const float steer=rf::clamp((turn+correction-yawDamping-vehicle.steeringBias())/vehicle.steerRange(),-1.f,1.f);
        const bool obstructed=vehicle.disabled() || upVector.y<.56f || alignment<-.26f ||
            car.laneError>(car.recovering>0.f?8.f:10.f);
        float desired=car.targetSpeed;
        if (car.inService()) {
            const auto& line=transit().lines[car.serviceLine];
            const float stop=line.route.stops[car.serviceSegment];
            car.serviceDwell=std::max(0.f,car.serviceDwell-dt);
            if (!car.stopServed && stop>=0.f && stop-car.station<=.8f && speed<.35f) {
                car.stopServed=true;
                car.serviceDwell=4.f+unit(car.id*173u+car.serviceSegment)*2.f;
                car.stuckSeconds=0.f;
            }
            desired=car.atBusStop()?0.f:std::min(desired,serviceSpeed(line,car.serviceSegment,car.station,car.stopServed));
        }
        if (car.laneError>1.3f || alignment<.75f) desired=std::min(desired,4.2f);
        if (car.recovering>0.f || obstructed) desired=0.f;
        const bool stationary=rf::dot(vehicle.state.velocity,vehicle.state.velocity)<.72f*.72f;
        const bool stranded=obstructed || car.next==noLane;
        // A stopped queue behind a red light is normal. A blocked crossing,
        // deadlock or stalled leader needs a way out in free roam as well.
        const bool blocked=!car.atBusStop() && !car.redQueue && (car.obstruction || (car.blockedByPlayer && car.targetSpeed<1.6f) ||
            (stationary && (car.wait>5.f || car.queueSeconds>6.f)));
        const bool failingToMove=car.recovering<=0.f && desired>1.25f;
        if (!stranded && car.station-car.progressMark>1.3f) {
            car.progressMark=car.station;
            car.stuckSeconds=0.f;
        } else if (stranded || blocked || failingToMove) car.stuckSeconds+=dt;
        else car.stuckSeconds=std::max(0.f,car.stuckSeconds-3.f*dt);
        const bool bypass=(stationary && car.stuckSeconds>1.45f) ||
            (car.queueSeconds>1.15f && speed<4.2f && remaining>28.f);
        if (refresh && bypass && !stranded && car.recovering<=0.f &&
            passObstruction(world,car,player,weather)) continue;
        const bool across=lane.travel==Travel::Junction || lane.travel==Travel::MergeIn;
        const float timeout=vehicle.disabled()?3.4f:stranded?4.7f:across?4.3f:8.f;
        if (car.stuckSeconds>timeout) {
            if (stranded && car.next!=noLane && !vehicle.disabled() && stationary && recoverLane(world,car,player))
                continue;
            // A disabled car or a persistent closure with no safe route must
            // release the lane. The normal population controller replaces it.
            retired[retiredCount++]=car.id;
            continue;
        }
        // Catch a sudden player lane change between decisions, also in free roam.
        if (speed>.35f &&
            rf::flatDistance(vehicle.state.position,observer)<65.f) {
            const auto lead=drive_clearance::envelope(player,rf::transformVector(player.pose(1.f),{0,0,1}));
            if (drive_clearance::closing(drive_clearance::envelope(vehicle,forward),lead,
                    1.05f+.52f*rf::clamp(weather.wetness))) desired=0.f;
        }
        const bool stopping=desired<.22f;
        const float limit=lane.limitAt(car.station,1.f,vehicle.model);
        const float brake=stopping?1.f:rf::clamp(std::max((speed-desired-.20f)*.38f,(speed-limit)*.5f));
        const float throttle=stopping || speed>=limit-.15f?0.f:
            rf::clamp((desired-speed)*(nimble?.31f:lane.motorway()?.29f:.34f)+(lane.ordinary()?.18f:.13f),
                      0.f,nimble?.96f:lane.motorway()?.90f:.78f)*(1.f-brake);
        const auto relative=vehicle.state.position-observer;
        const unsigned phase=unsigned(std::max(0.f,planTime_)*240.f+.5f)+car.id;
        const bool coast=rf::dot(relative,relative)>72.f*72.f && !turning && !obstructed &&
            car.lightFadeSeconds>.2f && car.laneError<.7f && car.recovering<=0.f &&
            (lane.travel==Travel::Street || lane.travel==Travel::Highway) &&
            std::abs(steer)<.15f && brake<.25f && dt<=.0043f && speed*dt<.12f;
        vehicle.apply(world,terrain,{.throttle=throttle,.brake=brake,
            .steer=obstructed || car.recovering>0.f?0.f:steer,.holdAtRest=stopping,
            .reuseDistantPatch=coast && !refresh && phase%3u!=0u},dt,weather.wind);

        int signal=lane.turnSignal;
        if (!signal && car.next!=noLane && remaining<std::max(16.f,speed*2.15f))
            signal=graph.lanes[car.next].turnSignal;
        if (car.laneChangeSeconds>0.f) signal=car.laneChangeSignal;
        if (obstructed || car.recovering>0.f) signal=0;
        car.indicatorPhase=signal==car.turnSignal && signal?std::fmod(car.indicatorPhase+dt,.80f):0.f;
        car.turnSignal=signal;
    }
    if (retiredCount) {
        std::erase_if(cars_,[&](const auto& car) {
            const auto end=retired.begin()+retiredCount;
            if (std::find(retired.begin(),end,car.id)==end) return false;
            world.remove(car.vehicle.body);
            return true;
        });
        planTime_=0.f;
    }
}

namespace {
// The steering rack tracks the centreline. Limit accumulated lateral slip in
// the lane frame after the tyre forces have run. Limit correction by actual
// forward travel so a stopped, spun or displaced car never snaps sideways.
void guideLane(jsd::PhysicsWorld& world,Vehicle& car,const Lane& lane,float hint,bool inService) {
    auto& motion=car.state;
    const auto heading=rf::transformVector(car.pose(1.f),{0,0,1});
    const auto step=motion.position-car.previous.position;
    const float advance=rf::dot(step,heading);
    if (!(advance>.0001f && advance<1.f)) return;
    // A bus route is certified using its mass centre and full overhang.
    // Other vehicles track the centre of their visible body, including a
    // truck with the centre of mass well ahead of the middle of its box.
    const float origin=inService?0.f:car.spec().massCenter();
    const auto centre=motion.position-heading*origin-V3{0,car.spec().ride+car.setup.rideOffset,0};
    const float s=lane.project(centre,hint-origin);
    const auto offset=centre-lane.at(s);
    // Reacquire the centre from anywhere inside a wide local lane after
    // a turn. A displaced vehicle in a neighbouring lane must steer back.
    const float capture=lane.travel==Travel::Street && lane.street && !inService?
        std::clamp(lane.street->laneWidth()*.5f,1.3f,2.25f):1.3f;
    if (offset.x*offset.x+offset.z*offset.z>capture*capture || std::abs(offset.y)>.65f) return;
    const auto tangent=lane.heading(s);
    const auto across=rf::normalized(rf::cross(tangent,up));
    const float along=rf::dot(tangent,heading);
    if (along<.93f) return;
    const float delta=rf::dot(offset,across);
    const float error=rf::dot(heading,across);
    // The small deadband lets suspension and tyre movement settle naturally
    // without continuously correcting a straight convoy on level pavement.
    if (std::abs(delta)<=.015f && std::abs(error)<=.004f) return;
    const float limit=std::min(.055f,.24f*advance);
    const float correction=std::clamp(std::clamp(delta,-.015f,.015f)-delta,-limit,limit);
    const float angle=std::atan2(error,along);
    const float yawLimit=std::min(.028f,.52f*advance/car.spec().wheelbase);
    const float yaw=std::clamp(angle-std::clamp(angle,-.004f,.004f),-yawLimit,yawLimit);
    if (std::abs(yaw)<.00001f && std::abs(correction)<.00001f) return;
    if (correction!=0.f) {
        motion.position+=across*correction;
        const float lateral=rf::dot(motion.velocity,across);
        if (lateral*correction<0.f) {
            motion.velocity=motion.velocity-across*lateral;
            world.velocity(car.body,motion.velocity);
        }
    }
    if (yaw!=0.f) {
        const float a=std::sin(yaw*.5f),b=std::cos(yaw*.5f);
        const auto q=motion.rotation;
        motion.rotation=rf::normalize(Quat{b*q.x+a*q.z,b*q.y+a*q.w,b*q.z-a*q.x,b*q.w-a*q.y});
        // Rotate about the visual centre to avoid swinging the tail of
        // a long truck with every small correction at an off-centre axle.
        const auto aligned=rf::transformVector(car.pose(1.f),{0,0,1});
        motion.position+=(aligned-heading)*origin;
    }
    world.teleport(car.body,motion.position,motion.rotation,false);
}

// Apply only the part of a physics step that would carry a tyre, nose or
// rear corner beyond the usable road. Preserve suspension, yaw, longitudinal
// motion and the previous render pose. No centreline snaps during a pass.
void constrainTraffic(jsd::PhysicsWorld& world,Vehicle& car,const Lane& lane,float station) {
    auto& motion=car.state;
    const auto nose=rf::transformVector(car.pose(1.f),{0,0,1});
    const auto box=drive_clearance::envelope(car,nose);
    const auto at=lane.at(station);
    const auto right=rf::normalized(rf::cross(lane.heading(station),up));
    const auto delta=box.center-at;
    // A collision or an external relocation can take a car off its current
    // link entirely. Never pull a disconnected body across the map or
    // suppress impact impulses. The recovery controller owns those cars.
    const float capture=std::max(lane.inside,lane.outside)+2.5f;
    if (delta.x*delta.x+delta.z*delta.z>capture*capture || std::abs(delta.y)>3.f) return;
    const float lateral=rf::dot(delta,right);
    const float radius=box.radius(right)+.08f;
    const bool junction=lane.travel==Travel::Junction || lane.travel==Travel::ExpressFork;
    const bool boundedTurn=rf::dot(lane.turnEdges[0].inward,lane.turnEdges[0].inward)>.5f;
    // Use the physical carriageway between junctions. Inside an intersection
    // allow rear off-tracking while restricting the centre to its own arc.
    const float margin=junction?std::min(radius,1.35f):radius;
    // A long chassis can be wider in projection than a whole receiving
    // carriageway. Clip the footprint at the mouth of that street. Only
    // the part that has reached the street can cross its centre stripe.
    const auto insideExtent=[&](const Lane& street,V3 across,V3 centre,float full) {
        const float width=street.inside+street.outside-.16f;
        if (box.length*box.length+box.width*box.width<=width*width ||
            rf::dot(box.forward,across)<=0.f) return full;
        const auto axis=rf::cross(up,across);
        const float s=rf::dot(centre-street.at(0.f),axis)+.16f;
        if (s>=box.radius(axis)) return full;
        const auto a=box.forward*(box.length*.5f),b=box.right()*(box.width*.5f);
        const std::array<V3,4> corners{a+b,a-b,(a+b)*-1.f,b-a};
        float reach=0.f;
        for (unsigned i=0;i<4;++i) {
            const auto v=corners[i],w=corners[(i+1)%4];
            const float p=s+rf::dot(v,axis),q=s+rf::dot(w,axis);
            if (p>=0.f) reach=std::max(reach,-rf::dot(v,across));
            if ((p<0.f)!=(q<0.f))
                reach=std::max(reach,-rf::dot(rf::mix(v,w,p/(p-q)),across));
        }
        return reach+.08f;
    };
    const float inner=lane.travel==Travel::Street && station<box.length?
        insideExtent(lane,right,box.center,margin):margin;
    const float upper=lane.outside-margin;
    // Keep an elevated merge on the through side of the ramp boundary.
    // Only the receiving street has space for the rear in the crossing.
    const float lower=lane.travel==Travel::Street && !lane.motorway()?
        std::min(upper,inner-lane.inside):inner-lane.inside;
    if (!junction && lateral>=lower && lateral<=upper) return;
    V3 shift{};
    const auto move=[&](V3 inward,float distance) {
        if (distance<=.0001f) return;
        shift+=inward*distance;
        const float outward=rf::dot(motion.velocity,inward);
        if (outward<0.f) motion.velocity=motion.velocity-inward*outward;
    };
    move(right,lower-lateral);
    if (lower<=upper) move(right*-1.f,lateral-upper);
    if (boundedTurn) {
        // A long chassis can straddle both arms. Applying an infinite
        // extension of the outgoing stripe as well as the progressive
        // exit constraint below pins its nose against the opposite arc.
        const unsigned edges=car.spec().wheelbase>=3.6f?1u:2u;
        for (unsigned i=0;i<edges;++i) {
            const auto& edge=lane.turnEdges[i];
            const float edgeDistance=rf::dot(box.center+shift-edge.origin,edge.inward);
            move(edge.inward,box.radius(edge.inward)+.10f-edgeDistance);
        }
    }
    if (junction) {
        // Fit the exit progressively, before the lane index changes. The
        // inside rear corner of a long body can still be in the crossing
        // after its front axle has entered the receiving street.
        const float remaining=lane.length()-station;
        if (!lane.next.empty() && remaining<box.length*.65f+1.5f) {
            const auto& exit=network().lanes[lane.next.front()];
            const auto across=rf::normalized(rf::cross(exit.heading(0.f),up));
            const float distance=rf::dot(box.center+shift-exit.at(0.f),across);
            const float width=box.radius(across)+.08f;
            const float open=std::max(0.f,remaining-.32f)*.54f;
            const float hi=exit.outside-width+open;
            const float lo=insideExtent(exit,across,box.center+shift,width)-exit.inside-open;
            move(across,std::min(lo,hi)-distance);
            move(across*-1.f,distance-hi);
        }
        // A junction is the union of the paved circle and its street arms.
        // Test the corners near its rim, including left turns and roundabouts.
        const auto& city=cityLayout();
        const auto& node=city.junctions()[lane.junction];
        if (!node.motorwayFork && rf::flatDistance(box.center+shift,node.position)+
                .5f*(box.length+box.width)>node.radius-.08f) {
            const auto along=box.forward*(box.length*.5f),across=box.right()*(box.width*.5f);
            for (auto corner:{along+across,along-across,across-along,(along+across)*-1.f}) {
                const auto point=box.center+shift+corner;
                const auto deltaToNode=node.position-point;
                const float radial=rf::flatDistance(point,node.position);
                float excess=radial-node.radius+.06f;
                if (excess<=0.f || radial<.001f) continue;
                V3 inward=V3{deltaToNode.x,0.f,deltaToNode.z}*(1.f/radial);
                for (auto id:node.streets) {
                    const auto& street=city.streets()[id];
                    const auto [s,d]=street.project(point);
                    if (s<0.f || s>street.length) continue;
                    const float edge=std::abs(d)-street.halfWidth+.06f;
                    if (edge>=excess) continue;
                    excess=edge;
                    if (edge<=0.f) break;
                    inward=street.lateral(s)*std::copysign(1.f,-d);
                }
                move(inward,excess);
            }
        }
    }
    const float distance2=rf::dot(shift,shift);
    if (distance2<1.e-10f) return;
    // Large errors arise only after a route reassignment or recovery.
    // Rejoin smoothly instead of applying a multi-metre jump in one tick.
    if (distance2>.09f*.09f) shift=shift*(.09f/std::sqrt(distance2));
    // Sliding against the boundary must still allow the front axle to
    // finish the turn. Match the sign of the steering rack and limit the
    // correction to a low-speed turning rate, preserving pitch and roll.
    if (boundedTurn && car.throttle>.05f && car.brake<.25f) {
        const auto tangent=lane.heading(station+car.spec().wheelbase*.55f);
        const float yaw=std::clamp(rf::dot(rf::cross(nose,tangent),up)*2.1f,-.46f,.46f);
        if (yaw*car.steering>0.f && std::abs(yaw)>std::abs(motion.angularVelocity.y)) {
            motion.angularVelocity.y=yaw;
            world.angularVelocity(car.body,motion.angularVelocity);
        }
    }
    motion.position+=shift;
    world.teleport(car.body,motion.position,motion.rotation,false);
    world.velocity(car.body,motion.velocity);
}
} // namespace

void AmbientTraffic::finishTick(jsd::PhysicsWorld& world) {
    const auto& graph=network();
    const auto contacts=world.contactMotion();
    for (auto& car:cars_) {
        car.vehicle.finishTick(world);
        if (car.recovering>0.f || car.vehicle.disabled()) continue;
        const auto& lane=graph.lanes[car.lane];
        // Preserve the swept gap that passObstruction reserved, and do
        // not steer through the response to a new or sustained collision.
        if ((car.laneChangeSeconds<=0.f || car.laneError<.35f) && car.impactCooldown<=0.f &&
            !std::ranges::any_of(contacts,[&](const auto& contact) {
                return contact.separationMetres<=0.f &&
                    (contact.a==car.vehicle.body || contact.b==car.vehicle.body);
            })) guideLane(world,car.vehicle,lane,car.station,car.inService());
        if (!car.inService()) constrainTraffic(world,car.vehicle,lane,car.station);
    }
    const auto trespassing=[](const TrafficCar& car,V3 position) {
        return !airport::vehicleAccess(position,car.airportDelivery);
    };
    for (auto& car:cars_) {
        if (!trespassing(car,car.vehicle.state.position)) continue;
        auto prior=car.vehicle.previous;
        if (trespassing(car,prior.position)) continue;
        prior.velocity={};
        prior.angularVelocity={};
        car.vehicle.restoreMotion(world,prior);
    }
    std::erase_if(cars_,[&](const auto& car) {
        if (!trespassing(car,car.vehicle.state.position)) return false;
        world.remove(car.vehicle.body);
        return true;
    });
}

void AmbientTraffic::plan(jsd::PhysicsWorld& world,const Vehicle& player,const WeatherFrame& weather,
                          std::span<const V3> reservedLane) {
    const auto& graph=network();
    const auto observer=player.state.position;
    const bool playerStopped=rf::dot(player.state.velocity,player.state.velocity)<1.21f;
    const auto playerPose=player.pose(1.f);
    const auto playerForward=rf::transformVector(playerPose,{0,0,1});
    const auto playerSide=rf::transformVector(playerPose,{1,0,0});
    const auto playerGround=observer-playerForward*player.spec().massCenter()-
        up*(player.spec().ride+player.setup.rideOffset);
    const unsigned count=unsigned(cars_.size());
    std::array<V3,maxCars> positions{};
    std::array<float,maxCars> oldSpeeds{};
    std::array<unsigned,maxCars> leaders;
    leaders.fill(count);
    for (unsigned i=0;i<count;++i) {
        const auto& vehicle=cars_[i].vehicle;
        positions[i]=vehicle.state.position;
        oldSpeeds[i]=std::max(0.f,vehicle.longitudinalSpeed());
    }
    const float wet=wetRoadFactor(weather);
    const float gripBrake=approachBrake(wet);
    const auto entranceClear=[&](unsigned merge,unsigned i,float remaining) {
        const auto& connector=graph.lanes[merge];
        const unsigned target=connector.next.front();
        const auto& lane=graph.lanes[target];
        const float mergingSpeed=std::max(7.5f,std::min(lane.limitAt(0.f,cruiseFactor(cars_[i].id),cars_[i].vehicle.model),oldSpeeds[i]+3.4f));
        const float joinTime=std::clamp((remaining+connector.length())/mergingSpeed,.22f,7.5f);
        const float halfLength=cars_[i].vehicle.spec().length*.5f;
        for (unsigned j=0;j<count;++j) {
            if (j==i) continue;
            const auto& neighbor=cars_[j];
            if (neighbor.lane==merge) return false;
            const float clearance=halfLength+neighbor.vehicle.spec().length*.5f;
            if (neighbor.lane==target) {
                if (!trafficSpacing::mergeGapOpen(neighbor.station,oldSpeeds[j],mergingSpeed,joinTime,clearance,wet))
                    return false;
                continue;
            }
            const float reach=oldSpeeds[j]*(joinTime+1.6f)+clearance+5.f;
            float distance=0.f;
            for (unsigned before=lane.previous;before!=noLane && distance<reach;before=graph.lanes[before].previous) {
                const auto& previous=graph.lanes[before];
                distance+=previous.length();
                if (before!=neighbor.lane) continue;
                if (!trafficSpacing::mergeGapOpen(neighbor.station-distance,oldSpeeds[j],mergingSpeed,joinTime,clearance,wet))
                    return false;
                break;
            }
        }
        const auto delta=observer-lane.at(0.f),forward=lane.heading(0.f);
        const float along=rf::dot(delta,forward), speed=std::max(0.f,rf::dot(player.state.velocity,forward));
        return std::abs(delta.y)>2.6f || std::abs(rf::dot(delta,rf::cross(forward,up)))>2.65f ||
            trafficSpacing::mergeGapOpen(along,speed,mergingSpeed,joinTime,halfLength+player.spec().length*.5f,wet);
    };
    // Connectors are sampled at about a metre. Compare their complete
    // swept widths, including off-tracking in turns, not merely the junction ID.
    const auto conflicts=[&](unsigned i,const Lane& a,unsigned j,const Lane& b) {
        if (&a==&b || a.next.empty() || b.next.empty() || a.next.front()==b.next.front()) return true;
        const auto& one=cars_[i].vehicle.spec();
        const auto& two=cars_[j].vehicle.spec();
        const float sweep=.5f*(one.width+two.width)+.82f+
            (a.turnSignal || b.turnSignal?.55f:0.f)+
            (one.wheelbase>3.6f || two.wheelbase>3.6f?.85f:0.f);
        for (const auto& p:a.points) for (const auto& q:b.points) {
            const auto delta=p.position-q.position;
            if (rf::dot(delta,delta)<sweep*sweep) return true;
        }
        return false;
    };
    // Look up the player's approaching arm once per traffic tick. Do
    // not reserve a parallel carriageway or the deck of an overpass.
    const auto& roadMap=cityLayout();
    const auto underPlayer=roadMap.paving(playerGround.x,playerGround.z);
    const auto* playerStreet=underPlayer.street;
    unsigned playerJunction=~0u,playerRank=0;
    if (playerStreet && underPlayer.road<=0.f && std::abs(playerGround.y-underPlayer.elevation)<2.1f) {
        const auto station=playerStreet->project(playerGround);
        const bool towardFirst=rf::dot(playerStreet->tangent(station.along),player.state.velocity)<0.f;
        const auto index=unsigned(playerStreet-roadMap.streets().data());
        playerJunction=playerStreet->junctions[towardFirst?0:1];
        playerRank=2u*streetApproachPriority(*playerStreet);
        if (playerRank && approachMarkings(roadMap,index,towardFirst).giveWay) --playerRank;
    }
    const auto junctionClear=[&](unsigned i,const Lane& incoming,const Lane& connector,float remaining,bool& blockedByPlayer) {
        const auto& car=cars_[i];
        if (car.signalStop) return false;
        if (remaining>28.f) return true;
        const auto forward=incoming.heading(incoming.length());
        if (connector.next.empty()) return false;
        const auto& outbound=graph.lanes[connector.next.front()];
        const auto exit=outbound.at(0.f),exitDir=outbound.heading(0.f);
        const float storage=car.vehicle.spec().length+2.6f;
        // Keep the box open if the player is queued just beyond the exit.
        const auto exitGap=playerGround-exit;
        if (std::abs(exitGap.y)<2.1f && rf::dot(exitGap,exitDir)>=0.f &&
            rf::dot(exitGap,exitDir)<storage+player.spec().length*.5f &&
            std::abs(rf::dot(exitGap,rf::cross(exitDir,up)))<.5f*(player.spec().width+car.vehicle.spec().width)+.34f) {
            blockedByPlayer=true;
            return false;
        }
        const bool turnsAcrossTraffic=connector.turnSignal<0;
        for (unsigned j=0;j<count;++j) {
            if (j==i) continue;
            const auto& other=cars_[j];
            const auto& otherLane=graph.lanes[other.lane];
            if (otherLane.junction==incoming.junction &&
                (otherLane.travel==Travel::Junction || otherLane.travel==Travel::ExpressFork)) {
                if (conflicts(i,connector,j,otherLane)) return false;
                continue;
            }
            if (other.lane==connector.next.front() &&
                other.station<storage+other.vehicle.spec().length*.5f) return false;
            if (otherLane.junction!=incoming.junction || other.lane==car.lane || other.next==noLane) continue;
            const float distance=otherLane.length()-other.station;
            const bool priorityArm=!signalActive(incoming,weather) && otherLane.priority>incoming.priority;
            if (distance>std::max(7.5f,oldSpeeds[j]*(priorityArm?2.45f:1.55f))) continue;
            if (other.signalStop) continue;
            const auto otherHeading=otherLane.heading(otherLane.length());
            const bool oncoming=rf::dot(forward,otherHeading)<-.78f;
            const auto& otherRoute=graph.lanes[other.next];
            if (!conflicts(i,connector,j,otherRoute)) continue;
            if (otherRoute.travel==Travel::ExpressFork) return false;
            // Time spent waiting must not trump a moving main-road vehicle.
            // Keep the deadlock escape below when both arms are stationary.
            if (priorityArm && oldSpeeds[j]>=.55f) return false;
            // A stable tie-break breaks circular waits at unsignalled junctions.
            if (oldSpeeds[i]<.55f && oldSpeeds[j]<.55f && car.wait>1.65f && other.wait>1.65f) {
                if (other.wait>car.wait+.03f || (std::abs(other.wait-car.wait)<=.03f && other.id<car.id)) return false;
                continue;
            }
            const bool otherCrosses=otherRoute.turnSignal<0;
            if (oncoming && turnsAcrossTraffic && !otherCrosses) return false;
            if (oncoming && !turnsAcrossTraffic && otherCrosses) continue;
            if (!signalActive(incoming,weather)) {
                if (otherLane.priority<incoming.priority) continue;
                if (otherLane.priority>incoming.priority) {
                    const bool stationary=oldSpeeds[j]<.5f && other.wait>2.f;
                    if (!stationary || car.wait<7.f) return false;
                    continue;
                }
                if (!oncoming) {
                    const float fromSide=rightTurn(forward,otherHeading*-1.f);
                    if (fromSide>.38f) return false;
                    if (fromSide<-.38f) continue;
                }
            }
            if (distance<4.2f && (other.wait>car.wait+.03f ||
                (std::abs(other.wait-car.wait)<.03f && other.id<car.id))) return false;
        }
        const V3 future=playerGround+player.state.velocity*.77f;
        const float length=connector.length();
        const auto obstructs=[&](V3 position) {
            const float station=connector.project(position,length*.5f);
            const auto gap=position-connector.at(station);
            return std::abs(gap.y)<2.1f && rf::dot(gap,gap)<13.f;
        };
        blockedByPlayer=obstructs(playerGround) || obstructs(future);
        if (!blockedByPlayer && playerRank>incoming.priority && incoming.junction==playerJunction &&
            incoming.street!=playerStreet && !signalActive(incoming,weather)) {
            // Sweep across the conflict area rather than testing one future
            // position. A fast car can pass between two point samples.
            const float speed=rf::length(player.state.velocity);
            const float horizon=std::min(2.45f,115.f/std::max(1.f,speed));
            for (float t=.0f;speed>1.f && t<=horizon;t+=3.f/speed)
                if (obstructs(playerGround+player.state.velocity*t)) { blockedByPlayer=true; break; }
        }
        return !blockedByPlayer;
    };
    // A guided car supplies its upcoming lane. Prefer a different legal
    // exit before committing to a turn onto that lane. Cross traffic and
    // adjacent through lanes still run, including the normal signal checks.
    const auto joinsRoute=[&](unsigned link) {
        const auto& turn=graph.lanes[link];
        if (turn.travel!=Travel::Junction || turn.next.empty()) return false;
        const auto& lane=graph.lanes[turn.next.front()];
        const auto point=lane.at(std::min(6.f,lane.length()*.5f));
        const auto dir=lane.heading(0.f);
        for (std::size_t k=1;k<reservedLane.size() && k<56;++k) {
            const auto delta=point-reservedLane[k];
            if (rf::dot(delta,delta)<6.25f && rf::dot(dir,reservedLane[k]-reservedLane[k-1])>2.4f)
                return true;
        }
        return false;
    };
    // Rank once per planning tick. Keep committed movements and permit
    // simultaneous through lanes only when their swept paths are disjoint.
    constexpr float junctionApproach=28.f;
    std::array<bool,maxCars> clearToCross{},playerInCrossing{},junctionGrant{};
    std::array<unsigned,maxCars> candidates{};
    unsigned candidateCount=0;
    for (unsigned i=0;i<count;++i) {
        auto& car=cars_[i];
        if (car.next==noLane || graph.lanes[car.next].travel!=Travel::Junction) continue;
        const auto& approach=graph.lanes[car.lane];
        const float remaining=approach.length()-car.station;
        if (!car.inService() && !reservedLane.empty() && remaining>18.f && remaining<45.f &&
            !car.junctionGrant && joinsRoute(car.next)) {
            const auto& allowed=approach.choices(car.airportDelivery,freightClass(car.vehicle.model));
            for (const auto option:allowed) {
                if (option!=car.next && graph.lanes[option].travel==Travel::Junction && !joinsRoute(option)) {
                    car.next=option;
                    break;
                }
            }
        }
        clearToCross[i]=junctionClear(i,approach,graph.lanes[car.next],remaining,playerInCrossing[i]);
        if (!car.inService() && !clearToCross[i] && !car.signalStop && car.wait>1.5f && remaining<9.f) {
            const auto& allowed=approach.choices(car.airportDelivery,freightClass(car.vehicle.model));
            for (const auto alternate:allowed) {
                if (alternate==car.next || graph.lanes[alternate].travel!=Travel::Junction) continue;
                bool blocked=false;
                if (!junctionClear(i,approach,graph.lanes[alternate],remaining,blocked)) continue;
                car.next=alternate;
                clearToCross[i]=true;
                playerInCrossing[i]=false;
                break;
            }
        }
        if (!clearToCross[i] || remaining>junctionApproach) continue;
        candidates[candidateCount++]=i;
    }
    const auto rank=[&](unsigned i) {
        const auto& car=cars_[i];
        const auto& lane=graph.lanes[car.lane];
        const float arrival=(lane.length()-car.station)/std::max(2.f,oldSpeeds[i]);
        const int rightOfWay=signalActive(lane,weather)?0:-int(lane.priority);
        return std::tuple{!car.junctionGrant,rightOfWay,arrival-std::min(car.wait,4.f),car.id};
    };
    std::sort(candidates.begin(),candidates.begin()+candidateCount,
        [&](unsigned a,unsigned b){ return rank(a)<rank(b); });
    for (unsigned k=0;k<candidateCount;++k) {
        const auto i=candidates[k];
        const auto& a=graph.lanes[cars_[i].next];
        bool allowed=true;
        for (unsigned n=0;n<k;++n) {
            const auto j=candidates[n];
            if (!junctionGrant[j]) continue;
            const auto& b=graph.lanes[cars_[j].next];
            if (a.junction==b.junction && conflicts(i,a,j,b)) { allowed=false; break; }
        }
        junctionGrant[i]=allowed;
    }
    const auto pathSpeed=[&](const Lane& lane,float station,float driverFactor,CarClass model,bool heavy) {
        const float look=5.f;
        const auto in=lane.heading(station-look),out=lane.heading(station+look);
        const float turn=std::acos(std::clamp(rf::dot(in,out),-1.f,1.f));
        const float posted=lane.limitAt(station,driverFactor,model);
        const float limit=lane.travel==Travel::Junction && signalFlashes(weather,lane.overnightFlash)?
            std::min(posted,7.f):posted;
        const bool bend=lane.travel==Travel::Junction && (lane.turnSignal || turn>.12f);
        const bool agile=bend && !heavy && cityLayout().junctions()[lane.junction].islandRadius==0.f;
        // Wet grip already limits lateral acceleration. Do not penalise that limit
        // a second time on the way into or out of a junction.
        const float weatherLoss=lane.motorway()?.095f:agile?.13f:bend?.23f:lane.ordinary()?.024f:.095f;
        const float cruise=limit*(1.f-wet*weatherLoss);
        if (turn<=.015f) return cruise;
        const float lateral=agile?rf::mix(5.5f,4.15f,wet):
            bend?rf::mix(4.05f,2.65f,wet):lane.motorway()?rf::mix(3.55f,2.74f,wet):rf::mix(2.6f,1.65f,wet);
        // Use the sampled arc length at the ends of a short connector.
        // Clamping both stations but assuming ten metres understated curvature.
        const float arc=std::clamp(station+look,0.f,lane.length())-
                        std::clamp(station-look,0.f,lane.length());
        const float corner=std::sqrt(lateral*(heavy?.76f:1.f)*std::max(1.f,arc)/turn);
        return std::min(cruise,corner);
    };
    for (unsigned i=0;i<count;++i) {
        auto& car=cars_[i];
        const auto& vehicle=car.vehicle;
        const auto& lane=graph.lanes[car.lane];
        const float remaining=lane.length()-car.station;
        const auto forward=lane.heading(car.station);
        const V3 right=rf::cross(forward,up);
        const float carLength=vehicle.spec().length;
        const float pace=cruiseFactor(car.id);
        float headway=lane.limitAt(car.station,pace,vehicle.model);
        bool crossing=false;
        bool queue=false;
        float nearest=std::numeric_limits<float>::max();
        const auto follow=[&](float gap,float leaderSpeed) {
            if (gap<0.f) return;
            headway=std::min(headway,trafficSpacing::followingSpeed(gap,oldSpeeds[i],leaderSpeed,gripBrake,wet));
        };
        const auto checkCrossing=[&](const Vehicle& other,bool followingRoad) {
            const auto delta=other.state.position-positions[i];
            const float lateral=rf::dot(delta,right),along=rf::dot(delta,forward);
            if (std::abs(delta.y)>2.1f || std::abs(lateral)>11.f || along<0.f || along>75.f) return;
            const auto velocity=other.state.velocity;
            const float clear=(other.spec().length+carLength)*.53f;
            const float lateralSpeed=rf::dot(velocity,right);
            const float leaderSpeed=rf::dot(velocity,forward);
            const bool mayFollow=std::abs(lateral)<2.05f && std::abs(lateral+lateralSpeed*.50f)<2.55f;
            const float closing=oldSpeeds[i]-leaderSpeed;
            const bool mayCross=std::abs(lateral)>=1.9f && std::abs(lateralSpeed)>=1.05f &&
                lateral*lateralSpeed<0.f && closing>=2.8f &&
                std::abs(lateral)-1.4f<=.80f*std::abs(lateralSpeed);
            if (!mayFollow && !mayCross) return;
            if (followingRoad && car.laneError<.35f && car.laneChangeSeconds<=0.f &&
                (lane.travel==Travel::Street || lane.travel==Travel::Highway || lane.travel==Travel::Ramp)) {
                const auto nose=rf::transformVector(other.pose(1.f),{0,0,1});
                if (lane.clearAlongside(drive_clearance::envelope(other,nose),car.station+along,
                        vehicle.spec().width*.5f+car.laneError)) return;
            }
            if (mayFollow) follow(std::max(0.f,along-clear),std::max(0.f,leaderSpeed));
            if (!mayCross) return;
            const float enter=(std::abs(lateral)-1.4f)/std::abs(lateralSpeed);
            const float gap=along-closing*enter-clear;
            if (gap>=-1.2f && gap<2.5f+oldSpeeds[i]*.50f) {
                crossing=true;
                follow(std::max(0.f,gap),std::max(0.f,leaderSpeed));
            }
        };
        for (unsigned j=0;j<count;++j) {
            if (i==j) continue;
            const auto& other=cars_[j];
            const float gap=other.lane==car.lane?other.station-car.station:
                other.lane==car.next?remaining+other.station:-1.f;
            if (gap>0.f && gap<80.f && other.laneError<3.6f) {
                const float clearance=(carLength+other.vehicle.spec().length)*.5f;
                follow(std::max(0.f,gap-clearance),oldSpeeds[j]);
                if (gap<clearance+15.f && oldSpeeds[j]<3.f) {
                    queue=true;
                    if (gap<nearest) {
                        nearest=gap;
                        leaders[i]=j;
                    }
                }
            } else {
                const float before=headway;
                const bool parallel=(lane.street && lane.street==graph.lanes[other.lane].street) ||
                    lane.adjacent[0]==other.lane || lane.adjacent[1]==other.lane;
                checkCrossing(other.vehicle,parallel && other.laneChangeSeconds<=0.f && other.laneError<.35f);
                if (headway<before && headway<2.f && oldSpeeds[j]<1.f) queue=true;
            }
        }
        car.enterNext=car.next!=noLane;
        const bool playerAtJunction=playerInCrossing[i];
        car.junctionGrant=junctionGrant[i];
        bool waitingAtSignal=false;
        const bool heavy=vehicle.spec().wheelbase>=3.6f;
        float speed=pathSpeed(lane,car.station+3.4f,pace,vehicle.model,heavy);
        // See enough of the bend to brake from the higher motorway and perimeter limits.
        const float brakingLook=std::max(33.f,oldSpeeds[i]*oldSpeeds[i]/(2.f*gripBrake));
        for (const float look:{9.f,19.f,31.f,brakingLook*.62f+24.f,brakingLook+14.f}) {
            if (look>=remaining) break;
            const float corner=pathSpeed(lane,car.station+look,pace,vehicle.model,heavy);
            speed=std::min(speed,std::sqrt(corner*corner+2.f*gripBrake*look));
        }
        if (car.next!=noLane) {
            const auto& next=graph.lanes[car.next];
            float nextSpeed=pathSpeed(next,2.4f,pace,vehicle.model,heavy);
            if (next.travel==Travel::Junction) {
                // Brake for the actual apex when the connector starts nearly straight.
                if (next.turnSignal && next.length()>5.f) {
                    const float probe=std::min(next.length()*.5f,9.f);
                    const float apex=pathSpeed(next,probe,pace,vehicle.model,heavy);
                    nextSpeed=std::min(nextSpeed,std::sqrt(apex*apex+2.f*gripBrake*std::max(0.f,probe-4.f)));
                }
                car.enterNext=clearToCross[i] && (remaining>junctionApproach || car.junctionGrant);
                waitingAtSignal=signalActive(lane,weather) && remaining<18.f &&
                    signalAspect(weather,lane.junction,lane.stage,lane.stageCount,lane.overnightFlash)!=SignalAspect::Green;
            }
            if (next.travel==Travel::MergeIn && remaining<92.f) car.enterNext=entranceClear(car.next,i,remaining);
            if (nextSpeed<speed)
                speed=std::min(speed,std::sqrt(nextSpeed*nextSpeed+2.f*gripBrake*std::max(0.f,remaining-2.f)));
        }
        if (heavy) speed=governedSpeed(speed,vehicle.spec().upgrades.speedLimit);
        float freeSpeed=std::min(headway,speed);
        if (!car.enterNext) {
            const float room=approachRoom(lane,remaining,vehicle.spec(),weather);
            headway=std::min(headway,stoppingSpeed(room,gripBrake*.75f));
            if (!playerAtJunction) freeSpeed=std::min(freeSpeed,headway);
        }
        // On a bend the tangent can point straight at a waiting car across
        // the centreline. Use the curved lane footprint below in that case.
        // Moving cross traffic still uses the time-to-intersection test.
        const bool stationaryNearby=playerStopped && rf::flatDistance(playerGround,positions[i])<15.f && car.laneError<1.6f;
        const bool turningPast=stationaryNearby && lane.travel==Travel::Junction && lane.turnSignal &&
            rf::dot(forward,playerForward)<-.65f && oldSpeeds[i]<1.f;
        if (!turningPast) checkCrossing(player,playerStopped);
        if (crossing && !car.sawCrossing) car.requestHorn(false);
        car.sawCrossing=crossing;

        car.blockedByPlayer=false;
        if (stationaryNearby) {
            // Project the stopped player's car onto this actual route, including bends and turning lanes.
            const auto gapOn=[&](const Lane& path,float start,float distanceBefore) {
                const float station=path.project(playerGround,start+5.f);
                const V3 heading=path.heading(station);
                const V3 tangent=rf::normalized(V3{heading.x,0.f,heading.z});
                const V3 side=rf::cross(tangent,up);
                const V3 delta=playerGround-path.at(station);
                const auto playerExtent=[&](V3 axis) {
                    return .5f*(player.spec().length*std::abs(rf::dot(playerForward,axis))+
                                 player.spec().width*std::abs(rf::dot(playerSide,axis)));
                };
                const float along=rf::dot(delta,tangent);
                const float reach=playerExtent(tangent);
                const float distance=distanceBefore+station-start+along;
                if (std::abs(delta.y)>1.35f || std::abs(along)>reach+.35f || distance<=0.f ||
                    std::abs(rf::dot(delta,side))>playerExtent(side)+vehicle.spec().width*.5f+.18f)
                    return std::numeric_limits<float>::max();
                return std::max(0.f,distance-reach-carLength*.5f);
            };
            float gap=gapOn(lane,car.station,0.f);
            if ((car.enterNext || playerAtJunction) && remaining<13.f)
                gap=std::min(gap,gapOn(graph.lanes[car.next],0.f,remaining));
            if (gap<6.5f) {
                follow(gap,0.f);
                car.blockedByPlayer=!waitingAtSignal && oldSpeeds[i]<2.2f &&
                    freeSpeed>trafficSpacing::followingSpeed(gap,oldSpeeds[i],0.f,gripBrake,wet)+.55f;
            }
        }
        car.redQueue=waitingAtSignal;
        car.queued=queue && oldSpeeds[i]<4.2f && headway<5.f;
        car.obstruction=!waitingAtSignal && !car.enterNext && playerAtJunction && oldSpeeds[i]<1.1f;
        // Check for displaced street furniture and wrecks that aren't in the lane
        // graph. Limit casts to slow moving cars with room to proceed.
        if (!waitingAtSignal && std::min(headway,speed)>1.25f && car.laneError<1.6f &&
            oldSpeeds[i]<4.f && car.recovering<=0.f && !vehicle.disabled()) {
            const float distance=1.65f+oldSpeeds[i]*.52f;
            const auto hit=world.sweep(vehicle.body,forward*distance,{.ignore=vehicle.body});
            if (hit && std::abs(hit->normal.y)<.69f) {
                follow(std::max(0.f,distance*hit->fraction-.42f),0.f);
                car.obstruction=std::min(headway,speed)<1.6f;
            }
        }
        car.targetSpeed=std::min(headway,speed);
    }
    // Resolve each line of cars from this tick's signal state. Do not copy
    // stale red flags around a cycle of mutually waiting vehicles.
    for (unsigned i=0;i<count;++i) {
        unsigned next=leaders[i];
        for (unsigned hops=0;next<count && hops<count;++hops) {
            if (cars_[next].redQueue) {
                cars_[i].redQueue=true;
                break;
            }
            next=leaders[next];
        }
    }
}
}
