// Immutable after traffic warmup. A bus keeps a line index and a segment
// index, so benchmark rewind never needs to rebind pointers into a route.
struct ServiceLine {
    TransitRoute route;
    std::vector<CarClass> models;
    unsigned next(unsigned segment) const {
        return route.lanes[(segment+1u)%route.lanes.size()];
    }
};
struct ServiceSpawn {
    SpawnPoint point;
    unsigned line,segment;
};
struct BusNetwork {
    std::vector<ServiceLine> lines;
    std::map<SpawnCell,std::vector<ServiceSpawn>> spawns;

    BusNetwork(const TrafficNetwork& graph,const CityLayout& city) {
        // Paint or trim variants can share the same clearance calculation.
        using Shape=std::tuple<float,float,float,float,float,float,float>;
        std::map<Shape,std::vector<unsigned>> compatible;
        for (unsigned index=firstNpc;index<carModelCount;++index) {
            const auto model=CarClass(index);
            if (!publicTransport(model)) continue;
            const auto& spec=carSpec(model);
            const Shape key{spec.length,spec.width,spec.height,spec.wheelbase,spec.frontOverhang,
                            spec.frontWeight,spec.steeringLockDegrees};
            auto [entry,first]=compatible.try_emplace(key);
            if (first) for (auto& path:transitRoutes(graph,city,spec)) {
                const unsigned line=unsigned(lines.size());
                entry->second.push_back(line);
                for (unsigned segment=0;segment<path.lanes.size();++segment) {
                    const auto id=path.lanes[segment];
                    const auto& lane=graph.lanes[id];
                    const float margin=std::max(16.f,spec.length*.5f+6.f);
                    if (lane.travel!=Travel::Street || lane.length()<2.f*margin) continue;
                    for (float s=margin;s<=lane.length()-margin;s+=33.f) {
                        const V3 position=lane.at(s);
                        spawns[cell(position)].push_back({{id,s,position},line,segment});
                    }
                }
                lines.push_back({std::move(path),{}});
            }
            for (const auto line:entry->second) lines[line].models.push_back(model);
            if (entry->second.empty()) {
                std::clog<<"Apex Relay PT: "<<spec.name<<" ("<<spec.length<<" x "<<spec.width
                         <<" x "<<spec.height<<" m) has no compatible city loop. Check dimensions, "
                           "axle positions and units. Vehicle kept out of service.\n";
            }
        }
    }
};

const BusNetwork& transit() {
    static const BusNetwork busNetwork(network(),cityLayout());
    return busNetwork;
}

// Respect both traffic limits and braking distance to the next service stop.
// Do not insert a bus mid-turn or at full speed a few metres before a stop.
float serviceSpeed(const ServiceLine& line,unsigned segment,float station,bool served) {
    const auto& lanes=network().lanes;
    const auto& lane=lanes[line.route.lanes[segment]];
    const auto& after=lanes[line.next(segment)];
    constexpr float cruise=40.f/3.6f,bend=4.8f;
    float speed=lane.turnSignal?bend:cruise;
    if (after.turnSignal) speed=std::min(speed,std::sqrt(bend*bend+3.4f*std::max(0.f,lane.length()-station-3.f)));
    const float stop=line.route.stops[segment];
    if (!served && stop>=0.f) {
        const float gap=stop-station;
        speed=std::min(speed,gap<=.8f?0.f:stoppingSpeed(gap-.35f,1.8f));
    }
    return speed;
}

const SpawnPoint& pointOf(const SpawnPoint& p) { return p; }
const SpawnPoint& pointOf(const ServiceSpawn& p) { return p.point; }
