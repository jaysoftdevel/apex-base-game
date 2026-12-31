#pragma once

#include "open_world.hpp"
#include "drive_scenario.hpp"
#include "city/stadium.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <stdexcept>
#include <vector>

namespace relay::app::drive {

struct Pose {
    V3 position,heading;
    float metres,speed;
    unsigned leg;
    std::string_view sector;
};

// The same directed lane centreline supplies the preview and speed envelope.
// The live driver owns progress, gap selection and lateral movement.
struct Itinerary {
    static constexpr unsigned hz=30;
    enum Stop : unsigned { Ridge, Centre, TunnelEntry, TunnelExit, Beltway, Airport, Count };
    std::array<Waypoint,Count> stops;
    std::array<float,Count> ends{};
    float tunnelPass{},stadiumPass{};
    Time time;

    unsigned legAt(float metres) const {
        return unsigned(std::upper_bound(ends.begin(),ends.end()-1,metres)-ends.begin());
    }

    std::string_view sectorAt(float d) const {
        if (d<1000.f) return "Southhaven";
        if (d<ends[Ridge]-1800.f) return "South motorway";
        if (d<ends[Ridge]+1800.f) return "Hills";
        if (d<ends[Centre]-1200.f) return "East approach";
        if (d<ends[Centre]+1200.f) return "City centre";
        if (d>=ends[TunnelEntry] && d<ends[TunnelExit]) return "M45 tunnel";
        if (d<stadiumPass-690.f) return "Motorway links";
        if (d<stadiumPass+270.f) return time==Time::Day?"Stadium by day":"Stadium at night";
        return "Airport";
    }

    // Distance anchors keep the light identical for a slow traffic queue,
    // a fast pass, and a sampled run. There is no clock jump at a waypoint.
    float hourAt(float metres) const {
        if (time==Time::Day) return 12.f;
        if (time==Time::Night) return 0.f;
        if (metres<ends[Ridge]) return 16.f+2.f*rf::clamp(metres/ends[Ridge]);
        if (metres<ends[Centre]) return 18.f+2.f*(metres-ends[Ridge])/(ends[Centre]-ends[Ridge]);
        if (metres<stadiumPass) return 20.f+(metres-ends[Centre])/(stadiumPass-ends[Centre]);
        return 21.f+rf::clamp((metres-stadiumPass)/(ends.back()-stadiumPass));
    }
    std::vector<Pose> frames;

    // Ease toward the lit bowl while it is ahead, then return to the
    // carriageway. Sampled and continuous runs use the same camera path.
    float stadiumYaw(const Pose& pose) const {
        const float d=pose.metres-stadiumPass;
        if (d<=-690.f || d>=185.f) return 0.f;
        const auto ease=[](float x) { x=rf::clamp(x); return x*x*(3.f-2.f*x); };
        const auto delta=stadium::origin-pose.position;
        const float heading=std::atan2(pose.heading.x,pose.heading.z);
        const float azimuth=std::remainder(std::atan2(delta.x,delta.z)-heading,2.f*rf::pi);
        return std::clamp(azimuth*.82f,-1.13f,1.13f)*ease((d+690.f)/330.f)*ease((185.f-d)/230.f);
    }

    explicit Itinerary(const OpenWorld& world,Time clock=Time::Route):time(clock) {
        const auto& city=cityLayout();
        const auto pin=[&](DestinationKind kind) {
            for (const auto& dest:world.waypoints()) if (dest.destination==kind) return dest;
            throw std::runtime_error("Missing drive benchmark destination");
        };
        // Pin both portals to the same M40 -> M5 carriageway. A surface map
        // pin can snap to a road above it or enter halfway via Stadium Way.
        const auto& roads=city.highway().sections();
        const auto bore=std::find_if(roads.begin(),roads.end(),[&](const HighwaySection& r){
            return r.stadiumBranch() && r.connector() && roads[r.sourceHighway].ring();
        });
        if (bore==roads.end() || bore->portalEnd<=bore->portalStart || bore->lanes()!=Highway::stadiumLanes)
            throw std::runtime_error("Missing northbound M45 tunnel");
        const auto portal=[&](float station) {
            const auto lane=bore->at(station).at(-bore->outerLinkLane());
            Waypoint target{bore->name,city.nearestRoad(lane,true),lane};
            target.motorway=MotorwayPoint{unsigned(bore-roads.begin()),station,-1.f};
            return target;
        };
        // Keep the exterior flyby on the return from M5. This is a separate
        // leg, so the chase camera will never pan toward the bowl underground.
        const auto& ring=roads[bore->sourceHighway];
        const auto nearest=std::min_element(ring.stations.begin(),ring.stations.end(),[](auto& a,auto& b){
            return rf::flatDistance(a.center,stadium::origin)<rf::flatDistance(b.center,stadium::origin);
        });
        const auto marker=ring.atRouteDistance(nearest->distance+155.f);
        const auto through=world.mapWaypoint(marker.at(-Highway::laneCenter(Highway::lanesPerDirection-1u)),.5f);
        if (!through.motorway || through.motorway->section!=bore->sourceHighway || through.motorway->side>=0.f)
            throw std::runtime_error("Stadium benchmark marker is off the outer carriageway");
        stops={pin(DestinationKind::RidgeSign),world.roadWaypoint({0,0,0}),
               portal(bore->portalStart),portal(bore->portalEnd),through,pin(DestinationKind::Airport)};
        // Approach the overlook from the south and take Riverside Steps
        // into Station Approach. Both stops are on the onward carriageway.
        stops[Ridge].arrivalDirection=-1;
        stops[Centre].arrivalDirection=1;
        V3 start=pin(DestinationKind::Port).position;
        struct Point { V3 position; float metres,limit; };
        std::vector<Point> line;
        for (unsigned leg=0;leg<stops.size();++leg) {
            Navigation route;
            route.select(city,start,stops[leg]);
            const auto path=route.plannedPath();
            if (path.size()<2 || rf::distance(start,path.front())>6.f ||
                rf::distance(stops[leg].position,path.back())>6.f)
                throw std::runtime_error("Benchmark route does not reach its waypoint");
            if (leg && line.size()>=2) {
                const auto inbound=start-line[line.size()-2].position;
                const auto outbound=path[1]-path[0];
                if (rf::dot(inbound,outbound)<0.f)
                    throw std::runtime_error("Benchmark checkpoint reverses driving direction");
            }
            for (const auto point:path) {
                const float gap=line.empty()?0.f:rf::distance(point,line.back().position);
                if (gap>6.f || !std::isfinite(gap)) throw std::runtime_error("Gap in benchmark route");
                if (!line.empty() && gap<.01f) continue;
                line.push_back({point,line.empty()?0.f:line.back().metres+gap,0});
            }
            start=line.back().position;
            ends[leg]=line.back().metres;
        }
        const auto closest=[&](Stop from,Stop to) {
            const Point* best=nullptr;
            for (const auto& p:line) if (p.metres>ends[from] && p.metres<=ends[to]) {
                if (!best || rf::flatDistance(p.position,stadium::origin)<rf::flatDistance(best->position,stadium::origin))
                    best=&p;
            }
            if (!best) throw std::runtime_error("Empty stadium benchmark leg");
            return *best;
        };
        const auto under=closest(TunnelEntry,TunnelExit);
        if (rf::flatDistance(under.position,stadium::origin)>stadium::shellX ||
            under.position.y>=stadium::origin.y || ends[TunnelExit]-ends[TunnelEntry]<1750.f)
            throw std::runtime_error("Missing M45 crossing below the stadium");
        tunnelPass=under.metres;
        const auto above=closest(TunnelExit,Beltway);
        stadiumPass=above.metres;
        if (rf::flatDistance(above.position,stadium::origin)>360.f ||
            stadiumPass<=ends[TunnelExit]+690.f || stadiumPass>=ends.back()-1500.f)
            throw std::runtime_error("Missing stadium flyby on M40");
        const auto pointAt=[&](float s) {
            const auto next=std::upper_bound(line.begin(),line.end(),s,[](float d,const Point& p){return d<p.metres;});
            if (next==line.begin()) return next->position;
            if (next==line.end()) return line.back().position;
            const auto& prev=*(next-1);
            return rf::mix(prev.position,next->position,(s-prev.metres)/(next->metres-prev.metres));
        };
        // Slow for bends, then enforce acceleration and braking constraints in
        // both directions. Keep motorway speeds on the airport approach.
        for (auto& p:line) {
            const auto s=sectorAt(p.metres);
            const bool local=s=="City centre" || s=="Southhaven" || p.metres>=ends.back()-1100.f;
            const float top=local?37.f:s=="Hills" || s.starts_with("Stadium ")?50.f:76.f;
            const auto bend=rf::length(pointAt(p.metres-10.f)+pointAt(p.metres+10.f)-p.position*2.f);
            p.limit=std::clamp(std::sqrt(1000.f/std::max(bend,.01f)),6.f,top);
        }
        line.front().limit=12.f;
        line.back().limit=10.f;
        for (auto i=line.size()-1;i>0;--i) {
            const auto& next=line[i];
            auto& p=line[i-1];
            p.limit=std::min(p.limit,std::sqrt(next.limit*next.limit+20.f*(next.metres-p.metres)));
        }
        for (std::size_t i=1;i<line.size();++i) {
            const auto& prev=line[i-1];
            auto& p=line[i];
            p.limit=std::min(p.limit,std::sqrt(prev.limit*prev.limit+13.f*(p.metres-prev.metres)));
        }
        std::size_t next=1;
        for (float d=0.f;;) {
            while (next+1<line.size() && line[next].metres<d) ++next;
            const auto& a=line[next-1];
            const auto& b=line[next];
            const auto speed=rf::mix(a.limit,b.limit,(d-a.metres)/(b.metres-a.metres));
            const auto heading=rf::normalized(pointAt(d+2.f)-pointAt(d-2.f));
            frames.push_back({pointAt(d),heading,d,speed,legAt(d),sectorAt(d)});
            if (d>=ends.back()) break;
            d=std::min(ends.back(),d+speed/float(hz));
        }
    }

    std::size_t indexAt(float metres) const {
        const auto it=std::lower_bound(frames.begin(),frames.end(),metres,
            [](const Pose& p,float s){return p.metres<s;});
        return std::min(frames.size()-1,std::size_t(it-frames.begin()));
    }
    Pose at(float metres) const {
        const auto i=indexAt(metres);
        if (!i || metres>=ends.back()) return frames[i];
        const float u=rf::clamp((metres-frames[i-1].metres)/(frames[i].metres-frames[i-1].metres));
        return poseAt((double(i-1)+u)/hz);
    }

    double duration() const { return double(frames.size()-1)/hz; }
    Pose poseAt(double seconds) const {
        const double frame=std::max(0.,seconds)*hz;
        if (frame>=double(frames.size()-1)) return frames.back();
        const auto i=std::size_t(frame);
        const float u=float(frame-double(i));
        const auto& a=frames[i];
        const auto& b=frames[i+1];
        const float d=rf::mix(a.metres,b.metres,u);
        return {rf::mix(a.position,b.position,u),rf::normalized(rf::mix(a.heading,b.heading,u)),
                d,rf::mix(a.speed,b.speed,u),legAt(d),sectorAt(d)};
    }

    enum class Kind { Skip, Lead, Timed };
    std::vector<Kind> schedule(bool sampled) const {
        std::vector<Kind> plan(frames.size(),sampled?Kind::Skip:Kind::Timed);
        if (!sampled) return plan;
        // Transfer draws feed the streamer. Only consecutive 30 Hz windows
        // after four lead-in draws contribute to the sampled frame distribution.
        float nextDraw=0.f;
        for (std::size_t i=0;i<frames.size();++i) if (frames[i].metres>=nextDraw) {
            plan[i]=Kind::Lead;
            nextDraw+=160.f;
        }
        constexpr std::size_t lead=4,count=18;
        if (frames.size()<lead+count) throw std::runtime_error("Benchmark route too short");
        for (float station:std::array{70.f,780.f,2380.f,4750.f,ends[Ridge]-985.f,ends[Ridge]-90.f,
                ends[Ridge]+1040.f,ends[Centre]-2740.f,ends[Centre]-620.f,ends[Centre]-10.f,ends[Centre]+475.f,
                ends[Centre]+2580.f,ends[TunnelEntry]-12.f,ends[TunnelEntry]+130.f,
                tunnelPass-10.f,ends[TunnelExit]-24.f,
                stadiumPass-570.f,stadiumPass-310.f,stadiumPass-45.f,
                stadiumPass+175.f,ends.back()-720.f,ends.back()}) {
            const auto start=std::lower_bound(frames.begin(),frames.end(),station,
                [](const Pose& p,float s){return p.metres<s;});
            auto i=std::clamp(std::size_t(start-frames.begin()),lead,frames.size()-count);
            std::fill_n(plan.data()+(i-lead),lead,Kind::Lead);
            std::fill_n(plan.data()+i,count,Kind::Timed);
        }
        return plan;
    }
};
}
