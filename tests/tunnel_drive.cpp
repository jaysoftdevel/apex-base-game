#include "app/drive_passing.hpp"
#include "audio.hpp"
#include "city/tunnels.hpp"
#include "road_rules.hpp"
#include "scene/navigation_art.hpp"
#include "vehicle.hpp"
#include "vehicle_audio.hpp"
#include <array>
#include <cmath>
#include <iostream>
#include <stdexcept>

namespace {
void require(bool ok,const char* why) {
    if (!ok) throw std::runtime_error(why);
}
void checkTrafficAudio() {
    using namespace relay;
    constexpr auto minimal=TrafficVoiceBudget::forPreset(GraphicsPreset::Minimal);
    constexpr auto performance=TrafficVoiceBudget::forPreset(GraphicsPreset::Performance);
    static_assert(minimal.slots(1)==2 && performance.slots(1)==4);
    static_assert(minimal.slots(vehicleAudioCars)==0 && performance.slots(vehicleAudioCars-1)==1);
    static_assert(minimal.range>=trafficRoadAudioRange && performance.range>minimal.range);
    for (auto budget:{minimal,performance})
        require(budget.engineGain(35.f)==1.f && budget.engineGain(budget.range-16.f)==.5f &&
                budget.engineGain(budget.range)==0.f,"Abrupt traffic engine cutoff");
    for (auto preset:{GraphicsPreset::High,GraphicsPreset::Max,GraphicsPreset::Custom}) {
        const auto full=TrafficVoiceBudget::forPreset(preset);
        require(full.slots(1)==vehicleAudioCars-1 && full.range==150.f && full.engineGain(140.f)==1.f,
                "Full traffic audio was limited");
    }
}
}

int main() try {
    using namespace relay;
    checkTrafficAudio();
    const auto& city=cityLayout();
    unsigned junctions=0;
    for (const auto& node:city.junctions()) {
        if (node.streets.size()<3u || node.motorwayFork || node.islandRadius) continue;
        unsigned best=0;
        for (auto id:node.streets) best=std::max(best,streetApproachPriority(city.streets()[id]));
        for (auto id:node.streets) {
            const auto& s=city.streets()[id];
            if (s.travelDirection() || streetApproachPriority(s)>=best) continue;
            const auto& marks=approachMarkings(city,id,&city.junctions()[s.junctions[0]]==&node);
            if (marks.signalled) continue;
            require(marks.giveWay,"Uncontrolled side road needs a yield marking");
            ++junctions;
        }
    }
    require(junctions>0,"No side roads checked");
    for (const auto& plan:tunnels::routes) {
        const auto& s=city.streetBetween(plan.from,plan.to);
        require(s.tunnel && &tunnels::plan(s)==&plan && !s.travelDirection(),"Missing two-way tunnel");
        require(s.length>plan.portal*2.f+100.f,"Insufficient covered run");
        for (const float side:{-3.f,0.f,3.f}) {
            float last=0;
            for (float t=0;t<s.length;t+=1.f) {
                auto p=s.at(t,side);
                p.y=city.elevation(p.x,p.z);
                require(std::isfinite(p.y) && (!t || std::abs(last-p.y)<.14f),"Excessive tunnel grade");
                last=p.y;
                if (std::min(t,s.length-t)>plan.portal+12.f) {
                    const float clearance=plan.cut-tunnels::slab-.34f;
                    require(clearance>5.f,"Insufficient lamp clearance");
                    require(tunnels::enclosure(city,p+V3{0,2,0})>.99f,"Acoustic hole inside tunnel");
                    require(tunnels::enclosure(city,p+V3{0,10,0})==0.f,"Enclosure leaked onto roof");
                }
            }
        }
        require(tunnels::enclosure(city,s.start)==0.f,"Tunnel reflections at open junction");
    }
    const auto& hw=city.highway();
    const auto& roads=hw.sections();
    unsigned bores=0,entries=0,exits=0;
    for (const auto& road:roads) if (road.stadiumBranch()) {
        require(road.regionalLink()==road.connector(),"Invalid express route");
        if (road.connector()) {
            ++bores;
            require(road.lanes()==3 && road.portalEnd-road.portalStart>1750.f,"Missing highway bore");
            require(roads[road.sourceHighway].ring()!=roads[road.mergeHighway].ring(),"No ring connection");
            const auto middle=road.at((road.portalStart+road.portalEnd)*.5f);
            const auto heading=rf::normalized(rf::cross(middle.right,V3{0,1,0}));
            for (int lane:{-1,0,1}) {
                const auto point=middle.at(float(lane)*Highway::rampLaneWidth);
                const auto pass=app::drive::passRoad({point,heading,0.f,25.f,0u,{}});
                require(pass.road==&road && pass.parallelConnector && pass.count==2u,
                        "Wrong number of passing lanes in M45");
                for (int other:{-1,0,1}) if (lane!=other) {
                    const auto kind=std::abs(other-lane)==1?app::drive::PassKind::Regular:app::drive::PassKind::Multiple;
                    require(pass.supports({float(other-lane)*Highway::rampLaneWidth,kind}),"Invalid M45 passing lane");
                }
            }
            unsigned connections=0;
            for (const auto& ramp:roads) if (!ramp.connector() && ramp.stadiumBranch() &&
                &roads[ramp.mergeHighway]==&road) {
                require(ramp.mergeSide<0 && road.covered(ramp.mergeDistance),"Wrong stadium split");
                connections|=ramp.entrance?1u:2u;
            }
            require(connections==3u,"Missing stadium entry or exit");
        } else {
            if (road.entrance) ++entries;
            else ++exits;
            require(road.lanes()==1 && roads[road.mergeHighway].regionalLink(),"Invalid slip");
        }
        const float h=road.at((road.portalStart+road.portalEnd)*.5f).center.y;
        for (float d=1.f;d<road.length();d+=1.f) {
            const auto at=road.at(d);
            require(std::abs(at.center.y-road.at(d-1.f).center.y)<.101f,"Excessive expressway grade");
            if (road.connector() && at.center.z>1435.f && at.center.z<2440.f)
                require(road.covered(d) && std::abs(at.center.y-h)<.002f,"District crossing is not level");
            for (unsigned lane=0;lane<road.lanes();++lane) {
                auto p=at.at((float(lane)+.5f)*Highway::rampLaneWidth-road.laneHalfWidth());
                const auto hit=hw.contact(p+V3{0,.4f,0});
                require(hit && std::abs(hit->height-p.y)<.055f,"Lost expressway deck");
                const float surface=city.elevation(p.x,p.z);
                const V3 top{p.x,surface+.012f,p.z};
                if (d>road.portalStart+10.f && d<road.portalEnd-10.f) {
                    require(surface-p.y>7.44f,"Tunnel intersects ground");
                    require(hw.cutDistance(top)>0.f,"Opening inside tunnel");
                    require(tunnels::enclosure(city,p+V3{0,2,0})>.99f,"Acoustic hole in expressway");
                    require(tunnels::enclosure(city,top)==0.f,"Tunnel audio on upper street");
                    const auto above=hw.contact(top);
                    require(!above || !roads[above->section].stadiumBranch(),"Tunnel contact at street level");
                } else if (!road.covered(d) && surface>p.y+.2f)
                    require(hw.cutDistance(top)<0.f,"Blocked portal");
            }
        }
    }
    require(bores==2 && entries==2 && exits==2,"Stadium highway layout incomplete");
    // A passing bumper sees one vertical contact surface, including
    // around the ends of the separating walls at all four ramp joins.
    float guarded=0.f;
    unsigned cityRails=0;
    for (const auto& wall:hw.walls()) {
        if (wall.joints.empty()) continue;
        if (wall.joints.front().guard==1.f && wall.joints.front().heightScale<.1f) ++cityRails;
        for (std::size_t i=1;i<wall.joints.size();++i) {
            if (wall.joints[i].guard!=1.f || wall.joints[i-1].guard!=1.f) continue;
            const auto face=wall.span(i-1)[6];
            const auto& [a,b,c,d]=face.corners;
            require(rf::flatDistance(a,d)<.001f && rf::flatDistance(b,c)<.001f,
                    "Tunnel guard face slopes into traffic");
            require(rf::flatDistance(a,b)>.005f && rf::dot(face.normal,wall.joints[i].across)>0.f,
                    "Collapsed or reversed guardrail");
            if (i>1 && wall.joints[i-2].guard==1.f) {
                const auto previous=wall.span(i-2)[6];
                require(rf::distance(b,previous.corners[0])<.001f && rf::distance(c,previous.corners[3])<.001f,
                        "Open guardrail joint");
                require(rf::dot(face.normal,previous.normal)>.98f,"Sharp tunnel barrier edge");
            }
            guarded+=rf::flatDistance(a,b);
        }
    }
    require(cityRails==2*std::size(tunnels::routes) && guarded>12500.f,"Incomplete tunnel rails");
    // Visit both portals in sequence and stay on the northbound through
    // carriageway. The overlying streets have nearly the same map positions.
    using Route=app::drive::Itinerary;
    const Route route(OpenWorld{});
    const auto entry=route.stops[Route::TunnelEntry].motorway;
    const auto exitPin=route.stops[Route::TunnelExit].motorway;
    require(entry && exitPin && entry->section==exitPin->section,"M45 portals are on different bores");
    const auto& bore=roads[entry->section];
    require(bore.stadiumBranch() && bore.connector() && roads[bore.sourceHighway].ring() &&
            entry->station==bore.portalStart && exitPin->station==bore.portalEnd,"Missing M45 northbound traverse");
    // At the downhill portal a corner of a flat guide arrow can lie below
    // the deck. It must still match the carriageway, even with a road above.
    Navigation guide;
    guide.select(city,route.stops[Route::TunnelEntry].position,route.stops[Route::TunnelExit]);
    require(!guide.marks().empty(),"Missing M45 guide arrows");
    for (const auto& mark:guide.marks()) {
        const auto across=rf::cross(mark.heading,{0,1,0});
        for (float end:{-.83f,.83f}) for (float side:{-.65f,.65f}) {
            const auto corner=mark.position+mark.heading*end+across*side;
            const auto deck=hw.contact(corner);
            const float height=scene_detail::guideSurfaceHeight(hw,corner,[&](V3 p){ return city.elevation(p.x,p.z); });
            require(deck && deck->section==entry->section && std::abs(deck->height-height)<.001f,
                    "M45 guide corner projected away from the tunnel deck");
        }
    }
    bool cityStraight=false,airportStraight=false;
    for (const auto& frame:route.frames) {
        if (frame.speed<=40.f) continue;
        if (std::abs(frame.metres-route.ends[Route::Centre])<1000.f) cityStraight=true;
        if (frame.metres>route.ends.back()-1000.f) airportStraight=true;
    }
    require(cityStraight && airportStraight,"Unexpected city or airport speed cap on the guided route");
    // The full-width collector uses 4 m lanes. At the throat the route
    // transitions to the narrower connector, then stays in its right lane.
    const auto& ring=roads[bore.sourceHighway];
    unsigned collectorSamples=0;
    for (auto i=route.indexAt(route.ends[Route::Centre]);i<route.indexAt(route.ends[Route::TunnelEntry]);++i) {
        const auto hit=hw.contact(route.frames[i].position);
        if (!hit || hit->section!=bore.sourceHighway) continue;
        const float gap=ring.station((bore.sourceMergeDistance-hit->distance)*Highway::travelSign(bore.sourceMergeSide));
        if (gap<80.f || gap>300.f) continue;
        const float lane=Highway::auxiliaryLaneCenter+2.f*Highway::auxiliaryLaneWidth;
        require(std::abs(hit->offset-bore.sourceMergeSide*lane)<.025f,"Benchmark drifts in the M45 approach lane");
        const auto pass=app::drive::passRoad(route.frames[i]);
        require(pass.road==&ring && pass.supports({Highway::auxiliaryLaneWidth,app::drive::PassKind::Regular}) &&
                pass.supports({2.f*Highway::auxiliaryLaneWidth,app::drive::PassKind::Multiple}),
                "M45 collector lacks two inward passing lanes");
        ++collectorSamples;
    }
    require(collectorSamples>60,"Missing outer collector before M45");
    const auto sampled=route.schedule(true);
    unsigned timed=0;
    const auto end=route.indexAt(route.ends[Route::TunnelExit]);
    for (auto i=route.indexAt(route.ends[Route::TunnelEntry]);i<end;++i) {
        const auto& pose=route.frames[i];
        const auto hit=hw.contact(pose.position);
        require(hit && hit->section==entry->section && std::abs(hit->height-pose.position.y)<.06f &&
                rf::dot(hit->direction,pose.heading)>.98f,"Benchmark leaves the M45 tunnel");
        require(std::abs(hit->offset+Highway::rampLaneWidth)<.025f,"Benchmark drifts in the M45 bore");
        require(pose.sector=="M45 tunnel" && route.stadiumYaw(pose)==0.f,"Invalid tunnel overview");
        if (sampled[i]==Route::Kind::Timed) ++timed;
    }
    require(timed>=36 && route.tunnelPass<route.stadiumPass && route.hourAt(route.stadiumPass)==21.f,
            "Missing tunnel sample windows or stadium flyby");
    for (unsigned i=0;i<carModelCount;++i) {
        const auto model=CarClass(i);
        if (!playableCar(model) && !installedTraffic(model)) continue;
        const auto family=engineCalibration(model);
        require(unsigned(family)<carCount && factoryCarIndex(family)<factoryCarCount,"Invalid audio profile");
        if (playableCar(model))
            require(family==model,"A player car lost its own engine profile");
        const auto generated=loadCarEngineAudioProfile({},model);
        require(generated.synth.active && generated.layers.empty() && generated.neutral.pcm.samples.empty() &&
            generated.lift.pcm.samples.empty(),"Game audio still requires engine recordings");
        const auto& spec=carSpec(model);
        const auto pulses=spec.stats && spec.stats->rotors?spec.stats->rotors*2:spec.cylinders;
        require(generated.synth.electric==spec.electric &&
            (spec.electric || generated.voicing.firingOrder==unsigned(pulses)),"Mismatched powertrain");
    }
    std::cout<<junctions<<" yield approaches, three street tunnels, two motorway bores and synthesized engine profiles verified\n";
} catch (const std::exception& e) {
    std::cerr<<e.what()<<'\n';
    return 1;
}
