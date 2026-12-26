// Included inside traffic.cpp after TrafficNetwork. Routes are closed chains
// of existing directed lanes, alternating streets and their actual turn arcs.
struct TransitRoute {
    std::vector<unsigned> lanes;
    std::vector<float> stops; // Along each lane, measured at the mass centre. Negative means pass through.
};

std::vector<TransitRoute> transitRoutes(const TrafficNetwork& graph,const CityLayout& city,const CarSpec& bus) {
    std::vector<TransitRoute> routes;
    if (!(bus.length>0.f && bus.width>0.f && bus.height>0.f && bus.height+.25f<=Highway::streetClearance &&
          bus.wheelbase>0.f && bus.frontOverhang>=0.f && bus.wheelbase+bus.frontOverhang<=bus.length &&
          bus.frontWeight>0.f && bus.frontWeight<1.f && bus.steeringLockDegrees>0.f && bus.steeringLockDegrees<90.f))
        return routes;
    const auto& lanes=graph.lanes;
    const float minRadius=std::hypot(bus.wheelbase/std::tan(bus.steeringLockDegrees*rf::pi/180.f),
                                     bus.massCenter()-bus.axlePosition(false));
    const float half=bus.width*.5f+.20f;
    const float reach=bus.length*.5f+.10f;
    const float sweep=std::hypot(reach+std::abs(bus.massCenter()),half);
    const auto streetFits=[&](const Lane& lane) {
        return lane.travel==Travel::Street && lane.ordinary() && !lane.freightOnly && lane.maxTruck>0u &&
            lane.street->circuit==CircuitSection::None && lane.street->kind!=StreetKind::Drag &&
            lane.adjacent[1]==noLane && lane.street->laneWidth()>=2.f*half && lane.street->length>=2.f*reach &&
            std::min(lane.inside,lane.outside)>=half;
    };
    const auto candidate=[&](unsigned id) {
        const auto& lane=lanes[id];
        if (lane.travel==Travel::Junction) {
            if (lane.next.size()!=1u || !streetFits(lanes[lane.next.front()])) return false;
        } else if (!streetFits(lane)) return false;
        if (lane.junction==noLane || city.junctions()[lane.junction].motorwayFork) return false;
        if (lane.travel==Travel::Junction || lane.street->curved()) {
            // Circumradius of three samples in the ground plane. Their
            // station differences already give the two shorter chords.
            for (size_t i=1;i+1<lane.points.size();++i) {
                const auto& a=lane.points[i-1];
                const auto& b=lane.points[i];
                const auto& c=lane.points[i+1];
                const float area=std::abs(rightTurn(b.position-a.position,c.position-a.position));
                if (2.f*area*minRadius>(b.station-a.station)*(c.station-b.station)*
                        rf::flatDistance(a.position,c.position)) return false;
            }
        }
        return true;
    };
    const auto fits=[&](unsigned id,unsigned from) {
        const auto& lane=lanes[id];
        const bool turn=lane.travel==Travel::Junction;
        const auto& node=city.junctions()[lane.junction];
        const auto& entry=turn?lanes[from]:lane;
        const auto& exit=turn?lanes[lane.next.front()]:lane;
        const auto connected=[](const Lane& a,const Lane& b) {
            return rf::flatDistance(a.points.back().position,b.points.front().position)<.05f &&
                rf::dot(a.heading(a.length()),b.heading(0.f))>.98f;
        };
        if (turn && (!connected(entry,lane) || !connected(lane,exit))) return false;
        const float approach=entry.street->project(entry.points.back().position).offset;
        const float departure=exit.street->project(exit.points.front().position).offset;
        const auto inLane=[&](const CityStreet& street,float track,V3 point) {
            const auto [along,offset]=street.project(point);
            if (along<0.f || along>street.length || std::abs(offset)>street.halfWidth) return false;
            if (std::abs(offset-track)<=street.laneWidth()*.5f) return true;
            if (!turn) return false;
            // Local single lanes carry no painted edge line. The overhang
            // may swing towards the kerb, never across the centre stripe.
            if (street.lanesPerDirection()==1u && offset*track>=0.f) return true;
            const bool first=street.junctions[0]==lane.junction;
            const auto index=unsigned(&street-city.streets().data());
            const float distance=first?along:street.length-along;
            return distance<approachMarkings(city,index,first).start;
        };
        // At crossings the paved disk joins exactly the two lanes used by
        // this movement. Keep the nose and tail inside the painted street
        // lanes outside that disk and behind the turn's median boundaries.
        const auto paved=[&](V3 point) {
            if (!turn) return inLane(*entry.street,approach,point);
            for (const auto& edge:lane.turnEdges)
                if (rf::dot(point-edge.origin,edge.inward)<-.001f) return false;
            return rf::flatDistance(point,node.position)<node.radius ||
                inLane(*entry.street,approach,point) || inLane(*exit.street,departure,point);
        };
        const bool curved=turn || lane.street->curved();
        const float spacing=curved?.6f:5.f;
        const int steps=std::max(1,int(std::ceil(lane.length()/spacing)));
        const int sections=int(std::ceil(reach*2.f));
        for (int step=0;step<=steps;++step) {
            const float s=lane.length()*float(step)/float(steps);
            const auto p=lane.at(s),forward=lane.heading(s);
            if (std::abs(forward.y)>.10f) return false;
            // Avoid rail structures. Highway crossings are possible where
            // both the roof and the longitudinal overhangs clear the deck.
            if (city.railway().reserves(p,sweep+spacing*.5f)) return false;
            const bool crossing=city.highway().reserves(p,sweep+spacing*.5f);
            if (!curved && !crossing) continue;
            const auto side=rf::normalized(rf::cross(forward,up))*half;
            const auto center=p-forward*bus.massCenter();
            for (int i=0;i<=sections;++i) {
                const auto axis=center+forward*(reach*(2.f*float(i)/float(sections)-1.f));
                if (turn && node.islandRadius>0.f &&
                    rf::flatDistance(axis,node.position)<=node.islandRadius+half) return false;
                if (curved && (!paved(axis+side) || !paved(axis-side))) return false;
                if (crossing) for (const auto point:{axis,axis-side,axis+side}) {
                    const auto deck=city.highway().contact(point,bus.height+.35f+Highway::deckThickness);
                    if (deck && deck->height>point.y-.5f) return false;
                }
            }
        }
        return true;
    };
    // Cache steering checks during search. Inspect the full swept volume
    // only for complete loops and retry when a link fails clearance.
    enum class Fit { Unknown, Blocked, Candidate, Verified };
    std::vector<Fit> clearance(lanes.size(),Fit::Unknown);
    const auto available=[&](unsigned id) {
        if (clearance[id]==Fit::Unknown) clearance[id]=candidate(id)?Fit::Candidate:Fit::Blocked;
        return clearance[id]!=Fit::Blocked;
    };
    const auto stopSite=[&](const Lane& lane) {
        return lane.travel==Travel::Street && lane.street->kind!=StreetKind::Bridge &&
            lane.street->sidewalk>0.f && lane.length()>=std::max(55.f,bus.length+30.f);
    };
    std::vector<unsigned> seen(lanes.size(),noLane),prev(lanes.size()),queue;
    unsigned search=0;
    for (unsigned seed=0;seed<lanes.size();) {
        const unsigned start=seed++;
        if (!stopSite(lanes[start]) || !available(start)) continue;
        ++search;
        queue.clear();
        queue.push_back(start);
        for (size_t head=0;head<queue.size() && seen[start]!=search;++head) {
            const auto from=queue[head];
            for (const unsigned next:lanes[from].choices(false,1u)) {
                if (seen[next]==search || !available(next)) continue;
                seen[next]=search;
                prev[next]=from;
                queue.push_back(next);
            }
        }
        if (seen[start]!=search) continue;
        TransitRoute line;
        for (unsigned i=prev[start];i!=start;i=prev[i]) line.lanes.push_back(i);
        line.lanes.push_back(start);
        std::reverse(line.lanes.begin(),line.lanes.end());
        float distance=0.f;
        for (auto i:line.lanes) distance+=lanes[i].length();
        if (distance<500.f) continue;
        unsigned stops=0;
        const float first=lanes[start].length()*.5f;
        float offset=0.f,last=first-150.f;
        for (const auto i:line.lanes) {
            const float station=lanes[i].length()*.5f;
            const float at=offset+station;
            const bool stop=stopSite(lanes[i]) && (!stops || at-last>=150.f) && distance+first-at>=150.f;
            line.stops.push_back(stop?station:-1.f);
            if (stop) { ++stops; last=at; }
            offset+=lanes[i].length();
        }
        if (stops<2u) continue;
        bool valid=true;
        for (const auto i:line.lanes) {
            if (clearance[i]==Fit::Verified) continue;
            if (!fits(i,prev[i])) { clearance[i]=Fit::Blocked; valid=false; break; }
            clearance[i]=Fit::Verified;
        }
        if (!valid) { seed=start; continue; }
        // Prefer coverage over duplicating the same route at other stops.
        for (const auto i:line.lanes) clearance[i]=Fit::Blocked;
        routes.push_back(std::move(line));
    }
    return routes;
}
