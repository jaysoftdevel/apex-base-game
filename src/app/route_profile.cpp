#include "load_progress.hpp"
#include "game.hpp"
#include "verify_junction_lighting.hpp"
#include "performance_trace.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <jsd/engine.hpp>
#include <locale>
#include <span>
#include <stdexcept>
#include <vector>

namespace relay::app {
namespace {

constexpr unsigned warmupFrames=24, measuredFrames=120, physicsSteps=drivingHz/30;
constexpr float stepSeconds=float(drivingStep), frameSeconds=physicsSteps*stepSeconds;
using Milliseconds=std::chrono::duration<double,std::milli>;

// Measure successive returns from Present. The deadline includes event
// handling and trace collection, even when GPU timings arrive later.
struct Max30Timing {
    std::vector<double> intervals;
    unsigned misses{},streak{},longest{};
    void beginScenario() { streak=0; }
    void add(double ms) {
        intervals.push_back(ms);
        if (ms>1000./30.) {
            ++misses;
            longest=std::max(longest,++streak);
        } else streak=0;
    }
    void sort() {
        if (intervals.empty()) throw std::runtime_error("No Max 30 intervals were captured");
        std::sort(intervals.begin(),intervals.end());
    }
    double percentile(std::size_t p) const {
        return intervals[(p*intervals.size()+99u)/100u-1u];
    }
    const char* result() const { return misses?"FAIL":"PASS"; }
    void describe(std::ostream& out) const {
        out<<"30 FPS | "<<result()<<" | "<<misses<<" of "<<intervals.size()
            <<" missed | longest streak "<<longest<<" | P95 "<<percentile(95)
            <<" ms | P99 "<<percentile(99)<<" ms | worst "<<intervals.back()<<" ms\n";
    }
};

struct RouteMark { V3 position; float metres; };

class Route {
public:
    std::string_view name, roads;
    std::vector<RouteMark> marks;

    void add(V3 position) {
        marks.push_back({position,marks.empty()?0.f:marks.back().metres+rf::distance(marks.back().position,position)});
    }

    V3 at(float metres) const {
        const auto next=std::upper_bound(marks.begin(),marks.end(),metres,
            [](float distance,const RouteMark& mark) { return distance<mark.metres; });
        if (next==marks.begin()) return next->position;
        if (next==marks.end()) return marks.back().position;
        const auto& a=*(next-1);
        return rf::mix(a.position,next->position,(metres-a.metres)/(next->metres-a.metres));
    }

    V3 heading(float metres) const { return rf::normalized(at(metres+2.2f)-at(metres-2.2f)); }
    float length() const { return marks.back().metres; }
};

Route motorwayRoute(const CityLayout& city) {
    const auto& motorway=city.highway().sections().at(2);
    const auto& entry=*std::ranges::min_element(motorway.stations,{},[](const HighwayStation& station) {
        return std::abs(station.center.x-110.f);
    });
    Route route{"motorway","M2 East-West Motorway, westbound through the Exchange",{}};
    for (unsigned i=0;i<=120;++i)
        route.add(motorway.at(entry.distance-2.f*float(i)).at(Highway::laneCenter(1)));
    return route;
}

Route wetBeltwayRoute(const CityLayout& city) {
    // A long view over the city from a busy stretch of the elevated ring.
    // Increasing station numbers use the negative carriageway.
    const auto& ring=city.highway().sections().front();
    if (!ring.ring()) throw std::runtime_error("The Max 30 route needs the Glassport Beltway");
    Route route{"beltway","Glassport Beltway, wet daytime high-speed run",{}};
    const float start=ring.length()*(15.f/48.f);
    for (unsigned i=0;i<=164;++i)
        route.add(ring.atRouteDistance(start+2.f*float(i)).at(-Highway::laneCenter(1)));
    return route;
}

void appendCityLeg(Route& route,const CityLayout& city,unsigned from,unsigned to,float first,float last) {
    const auto& street=city.streetBetween(from,to);
    const bool forward=street.junctions[0]==from;
    const float lane=street.laneCenter(forward,0);
    const auto sample=[&](float along) {
        const float station=forward?along:street.length-along;
        auto position=street.at(station,lane);
        position.y=city.streetElevation(street,station,lane);
        return position;
    };
    if (!route.marks.empty()) {
        const auto start=route.marks.back().position;
        const auto end=sample(first);
        auto junction=city.junctions()[from].position;
        junction.y=(start.y+end.y)*.5f;
        if (city.junctions()[from].islandRadius>0.f) {
            for (const auto p:city.junctions()[from].circulation(start,end)) {
                if (rf::flatDistance(p,start)>.05f && rf::flatDistance(p,end)>.05f) route.add(p);
            }
        } else for (unsigned index=1;index<12;++index) {
            const float t=float(index)/12.f;
            route.add(rf::mix(rf::mix(start,junction,t),rf::mix(junction,end,t),t));
        }
    }
    for (unsigned index=0;index<=32;++index)
        route.add(sample(rf::mix(first,last,float(index)/32.f)));
}

Route cityRoute(const CityLayout& city) {
    Route route{"city","Sluice Bridge to North Quayside",{}};
    constexpr std::array junctions{19u,62u,61u};
    for (unsigned i=0;i+1<junctions.size();++i) {
        const float length=city.streetBetween(junctions[i],junctions[i+1]).length;
        const float reach=std::min(length*.90f,65.f);
        appendCityLeg(route,city,junctions[i],junctions[i+1],i==0?length-reach:9.f,i==0?length-9.f:reach);
    }
    return route;
}

Route nightReferenceRoute(const CityLayout& city) {
    Route route{"downtown-night","West Quayside, Sluice Bridge, North Quayside",{}};
    constexpr std::array junctions{18u,19u,62u,61u,60u};
    for (unsigned i=0;i+1<junctions.size();++i) {
        const float length=city.streetBetween(junctions[i],junctions[i+1]).length;
        appendCityLeg(route,city,junctions[i],junctions[i+1],i==0?length-55.f:9.f,length-9.f);
    }
    if (route.length()<300.f || route.length()>500.f) throw std::runtime_error("Downtown reference route is outside its expected length");
    return route;
}

void positionPlayer(Race& race,const Route& route,float metres,float speed) {
    auto& car=race.racers.front().vehicle;
    const auto heading=route.heading(metres);
    const float yaw=std::atan2(heading.x,heading.z)*.5f;
    auto body=car.state;
    body.position=route.at(metres)+V3{0,car.spec().ride+car.setup.rideOffset,0};
    body.rotation={0,std::sin(yaw),0,std::cos(yaw)};
    body.velocity=heading*speed;
    body.angularVelocity={};
    car.restoreMotion(race.world(),body);
    car.settleWheelContacts(race.terrain());
    car.gear=speed<0.f?-1:speed>48.f?5:speed>1.f?3:1;
    car.rpm=speed>1.f?car.spec().redline*.57f:car.spec().idle;
}

} // namespace

void Game::captureNightReference(const std::filesystem::path& out,bool daylight,bool roads,bool architecture,bool streetscape) {
    std::filesystem::create_directories(out);
    if (!std::filesystem::is_empty(out)) throw std::runtime_error("Choose a fresh downtown reference output folder");
    const auto route=nightReferenceRoute(cityLayout());
    constexpr auto preset=GraphicsPreset::High;
    constexpr float fov=70.f;
    const auto driver=platform_.graphicsDriver();
    const unsigned settleFrames=driver.isSoftware()?3u:12u;
    const unsigned preloadLimit=driver.isSoftware()?16u:64u;
    auto options=graphics(preset,menu_.graphicsTier);
    options.fieldOfView=fov;
    options.renderer.renderScale=1.f;
    options.renderer.gpuTargetHz=0;
    options.renderer.frameInterpolation=false;
    if (driver.isSoftware()) {
        // Keep geometry and materials comparable while avoiding the most
        // expensive screen-space passes on a software rasterizer.
        options.renderer.reflections=gfx::Quality::Low;
        options.renderer.globalIllumination=gfx::GlobalIllumination::AmbientProbe;
        options.renderer.shadows=gfx::Quality::Low;
        options.renderer.volumetricFog=streetscape?gfx::Quality::Medium:gfx::Quality::Off;
        options.renderer.stochasticLighting=false;
        options.renderer.reservoirLighting=false;
        options.renderer.autoExposure=false;
    }
    scene_.setGraphics(options);
    renderer_.setSettings(options.renderer);
    scene_.setViewport(platform_.width,platform_.height);
    scene_.prepare({},route.at(0.f));

    std::ofstream metadata(out/"reference.txt");
    metadata.exceptions(std::ios::failbit|std::ios::badbit);
    metadata.imbue(std::locale::classic());
    metadata<<(streetscape?"recipe=6\n":architecture?"recipe=5\n":roads?"recipe=4\n":daylight?"recipe=3\n":"recipe=2\n")<<"game_version=" APEX_RELAY_VERSION "\n"
        <<"engine_version="<<jsd_game_engine_version()<<'\n'
        <<"backend="<<rf::graphicsPathName(driver.path)<<'\n'<<"adapter="<<driver.renderer<<'\n'
        <<"route="<<(streetscape?"Glassport streetscape":architecture?"Glassport architecture":roads?"Glassport roads":route.roads)<<'\n'<<"route_metres="<<(roads || architecture || streetscape?0.f:route.length())<<'\n'
        <<"preset="<<(driver.isSoftware()?"High (software reference)":"High")<<'\n'
        <<"fov="<<fov<<'\n'<<"width="<<platform_.width<<'\n'<<"height="<<platform_.height<<'\n'
        <<"preload_limit="<<preloadLimit<<'\n'<<"settle_frames="<<settleFrames<<'\n';
    metadata.close();
    Race actor(layout_,productionCar,{},route.at(0.f),route.heading(0.f));
    actor.addCityScenery(scene_.cityArt());
    scene_.prepareDrivingVehicles(actor,{});
    actor.carLights=true;
    if (roads || architecture || streetscape) {
        const auto& city=cityLayout();
        const auto& world=scene_.cityArt();
        const auto& highway=city.highway();
        const auto& sections=highway.sections();
        std::ofstream inventory(out/((architecture || streetscape)?"views.csv":"roads.csv"));
        inventory.exceptions(std::ios::badbit|std::ios::failbit);
        inventory.imbue(std::locale::classic());
        inventory<<"frame,eye_x,eye_y,eye_z,target_x,target_y,target_z,fov_deg,missing_structures,pending_mips\n";
        std::cout<<world.signalHeads.size()<<" signal heads, "<<world.countdowns.size()<<" exit warnings, "
            <<world.distanceBoards.size()<<" distance boards and "<<world.advanceSigns.size()<<" street guides"<<std::endl;
        verifyMotorwaySigns(city,world);
        verifyAdvanceSigns(city,world);
        const auto shot=[&](std::string name,V3 eye,V3 target,bool night=false,float lens=56.f) {
            const gfx::Camera cam{eye,rf::normalized(target-eye),lens,.10f,{},5500.f};
            const BenchmarkPass pass{preset,night,night?BenchmarkSurface::Wet:BenchmarkSurface::Dry};
            actor.setWeather(pass.weather(122.));
            actor.carLights=night;
            scene_.warmCity(eye,150.f);
            scene_.cameraCut();
            benchmarkEffects_.clear();
            benchmarkEffects_.configure(options.particles,options.decals,preset==GraphicsPreset::Minimal);
            for (unsigned i=0;i<preloadLimit;++i) {
                scene_.race(actor,benchmarkEffects_,CameraView::Chase,1.f,0.f,{},&cam,false,nullptr,std::nullopt,true);
                renderer_.preloadSceneResources();
                const auto& s=renderer_.statistics();
                if (i>=2 && !s.pendingVisibleTextures && !s.meshUploadBytes && !scene_.missingProfiledCityMeshes()) break;
                if (i>=5 && !s.mipUploadBytes && !s.meshUploadBytes) break;
            }
            for (unsigned i=0;i<settleFrames;++i) {
                scene_.race(actor,benchmarkEffects_,CameraView::Chase,1.f,1.f/60.f,{},&cam);
                renderer_.end();
                platform_.present();
            }
            renderer_.waitForGpu();
            renderer_.screenshot(out/(name+".ppm"));
            inventory<<name<<','<<eye.x<<','<<eye.y<<','<<eye.z<<','<<target.x<<','<<target.y<<','<<target.z<<','<<lens
                <<','<<scene_.missingProfiledCityMeshes()<<','<<scene_.cityStreamingStats().visibleMipsPending<<std::endl;
            std::cout<<name<<std::endl;
        };
        if (streetscape) {
            const auto& audit=world.fixtureAudit;
            std::cout<<audit.sampled<<" placement checks, "<<audit.avoided<<" rejected, "<<audit.checked
                <<" reserved volumes checked, "<<audit.conflicts<<" deck conflicts\n"
                <<world.hydrants<<" hydrants, "<<world.recyclingStations<<" recycling stations, "
                <<world.foodCourts.size()<<" food courts and "<<world.downtownTrees<<" street trees"<<std::endl;
            std::cout<<world.airportGuideSigns<<" airport guides"<<std::endl;
            verifyJunctionFixtures(city,world);
            if (!audit.checked || audit.conflicts || !world.hydrants || !world.recyclingStations ||
                world.foodCourts.empty() || world.airportGuideSigns<10u)
                throw std::runtime_error("Incomplete streetscape or unresolved structural clearance");
            constexpr V3 up{0,1,0};
            const auto eyeAt=[&](V3 p,float height) {
                return V3{p.x,city.elevation(p.x,p.z)+height,p.z};
            };
            // Exclude the last metre occupied by the subject itself, including
            // a sign's breakable posts or the front face of a reception desk.
            const auto visible=[&](V3 eye,V3 target) {
                const auto ray=target-eye;
                const float end=1.f-1.f/std::max(rf::distance(eye,target),1.f);
                return std::ranges::none_of(world.obstacles,[&](const auto& ob) {
                    const auto e=ob.halfExtent+V3{.24f,.15f,.24f};
                    const auto d=rf::rotate(eye-ob.position,-ob.yaw);
                    if (std::abs(d.x)<e.x && std::abs(d.y)<e.y && std::abs(d.z)<e.z) return true;
                    const float t=rf::rayBox(d,rf::rotate(ray,-ob.yaw),{e*-1.f,e});
                    return t>=0.f && t<end;
                });
            };
            const auto tower=std::ranges::find_if(world.mapBuildings,[&](const auto& plot) {
                return plot.tower && plot.streetAccess && plot.sourceStreet && plot.facadeFamily==FacadeFamily::Glass &&
                    plot.roofHeight>130.f && plot.halfWidth>11.f;
            });
            if (tower==world.mapBuildings.end()) throw std::runtime_error("Missing glass tower lobby");
            const auto door=tower->streetAccess->door;
            const auto foyer=door+tower->front*10.f+tower->right*3.f+up*1.65f;
            shot("reception",foyer,door+up*2.65f,false,56.f);
            shot("facade",eyeAt(door+tower->front*20.f-tower->right*8.f,2.4f),door+up*8.6f,false,63.f);
            const auto& court=world.foodCourts.front();
            auto marketEye=eyeAt(court.center+court.front*9.f,1.94f);
            auto marketTarget=court.center+up*1.29f;
            for (const auto& patio:world.foodCourts) {
                const auto eye=eyeAt(patio.center+patio.front*9.5f+rf::cross(up,patio.front)*2.1f,2.08f);
                if (!visible(eye,patio.center+up*1.3f)) continue;
                marketEye=eye;
                marketTarget=patio.center+up*1.3f;
                break;
            }
            shot("market",marketEye,marketTarget,false,51.f);
            bool signSeen=false;
            for (const auto& board:world.advanceSigns) {
                const auto across=rf::cross(up,board.normal);
                const auto focus=board.position+up*3.13f;
                const auto eye=eyeAt(board.position-board.normal*4.8f-across*2.55f,1.83f);
                if (!visible(eye,focus) || !visible(eye,focus+across) || !visible(eye,focus-across)) continue;
                shot("reverse",eye,focus,false,35.f);
                signSeen=true;
                break;
            }
            if (!signSeen) throw std::runtime_error("No clear rear view of a street guide");
            for (const auto& guide:world.highwayGuideSigns) if (guide.kind==HighwayGuideKind::Entrance) {
                const auto board=motorwayEntryBoard(highway,guide.exitRamp,guide.station);
                if (!board) continue;
                const auto eye=sections[guide.exitRamp].at(std::max(0.f,guide.station-13.f)).center+up*1.65f;
                shot("on-ramp",eye,board->center,false,36.f);
                break;
            }
            shot("lobby-night",foyer,door+up*2.65f,true,56.f);
            const auto& road=city.streets().at(*tower->sourceStreet);
            const float s=road.project(door).along;
            const bool along=s<road.length*.5f;
            const auto lane=road.laneCenter(along,0);
            const float step=along?1.f:-1.f;
            const auto pos=eyeAt(road.at(s,lane),1.55f);
            const auto look=eyeAt(road.at(std::clamp(s+step*30.f,0.f,road.length),lane),4.3f);
            shot("streetlights",pos,look,true,61.f);
            return;
        }
        if (architecture) {
            unsigned glass=0,cast=0,heritage=0,towers=0,assigned=0,stationScreens=0;
            float peak=0.f;
            std::vector<unsigned> seeds;
            const MapBuilding* showcase=nullptr;
            std::ofstream survey(out/"buildings.csv");
            survey.exceptions(std::ios::failbit|std::ios::badbit);
            survey.imbue(std::locale::classic());
            survey<<"x,y,z,front_x,front_z,width,depth,height,major,tower,family,finish,seed,street\n";
            for (const auto& plot:world.mapBuildings) {
                const auto family=plot.facadeFamily;
                if (family==FacadeFamily::Unassigned) continue;
                ++assigned;
                seeds.push_back(plot.facadeSeed);
                if (!plot.streetAccess || !plot.sourceStreet || *plot.sourceStreet>=city.streets().size())
                    throw std::runtime_error("A building has no connection to its street");
                for (float x:{-1.f,-.5f,0.f,.5f,1.f}) for (float z:{-1.f,0.f,1.f}) {
                    const auto p=plot.center+plot.right*(x*plot.halfWidth)+plot.front*(z*plot.halfDepth);
                    if (city.roadClearance(p)<0.f || city.sidewalkClearance(p)<0.f || city.waterDistance(p.x,p.z)<0.f)
                        throw std::runtime_error("A generated building crosses a street, public walk or shoreline");
                }
                towers+=plot.tower;
                heritage+=family==FacadeFamily::Historic;
                peak=std::max(peak,plot.roofHeight);
                survey<<plot.center.x<<','<<plot.center.y<<','<<plot.center.z<<','<<plot.front.x<<','<<plot.front.z
                    <<','<<2*plot.halfWidth<<','<<2*plot.halfDepth<<','<<plot.roofHeight<<','<<plot.innerCityMajor
                    <<','<<plot.tower<<','<<unsigned(family)<<','<<plot.facadeFinish<<','<<plot.facadeSeed<<','
                    <<plot.sourceStreet.value_or(~0u)<<'\n';
                if (!plot.innerCityMajor) continue;
                if (family==FacadeFamily::Glass) ++glass;
                else if (family==FacadeFamily::Concrete) ++cast;
                else throw std::runtime_error("Masonry or unclassified cladding on a major building");
                if (!showcase && plot.tower && plot.streetAccess && family==FacadeFamily::Glass &&
                    plot.roofHeight>130.f && plot.halfWidth>11.f) showcase=&plot;
            }
            survey.close();
            std::ranges::sort(seeds);
            if (seeds.empty() || !seeds.front() || std::ranges::adjacent_find(seeds)!=seeds.end())
                throw std::runtime_error("Missing or duplicate facade identity");
            if (!glass || std::abs(int(glass)-int(cast))>3 || !towers)
                throw std::runtime_error("Large building facade balance is outside the downtown brief");
            for (const auto& panel:world.plazaScreens) stationScreens+=panel.station;
            if (world.metroAccess.size()!=city.railway().stations().size() ||
                stationScreens!=world.metroAccess.size() || world.plazaScreens.size()<=stationScreens)
                throw std::runtime_error("Incomplete station or plaza coverage");
            std::size_t next=0;
            for (std::size_t n=0;n<world.metroAccess.size();++n) {
                const auto& lobby=world.metroAccess[n];
                const auto& stop=city.railway().stations()[n];
                if (lobby.stairWidth<1.65f || !lobby.flights || lobby.run<1.85f*lobby.rise ||
                    lobby.rise>3.17f || std::abs(rf::dot(lobby.axis,stop.forward))<.999f ||
                    rf::length(lobby.platform-stop.access.top)>.012f ||
                    std::abs(lobby.platform.y-lobby.entrance.y-lobby.rise*float(lobby.flights))>.01f ||
                    rf::flatDistance(lobby.lift,lobby.liftTop)>.01f ||
                    std::abs(lobby.liftTop.y-lobby.platform.y)>.01f ||
                    std::abs(lobby.lift.y-lobby.entrance.y)>.01f)
                    throw std::runtime_error("Metro transfer misses the island or street landing");
                for (unsigned i=0;i<lobby.flights;++i) for (unsigned j=0;j<2;++j) {
                    const auto& belt=world.escalators.at(next++);
                    const float y=lobby.entrance.y+float(i)*lobby.rise;
                    const float start=float(i)*(lobby.run+RailAccess::landing);
                    if (std::abs(belt.bottom.y-y)>.01f || std::abs(belt.top.y-(y+lobby.rise))>.01f ||
                        std::abs(rf::dot(belt.bottom-lobby.entrance,lobby.axis)-start)>.01f ||
                        std::abs(rf::dot(belt.top-belt.bottom,lobby.axis)-lobby.run)>.01f ||
                        std::abs(rf::flatDistance(belt.bottom,belt.top)-lobby.run)>.01f ||
                        !belt.steps || belt.ascending!=(j==0u)) throw std::runtime_error("Disconnected escalator");
                }
            }
            if (next!=world.escalators.size()) throw std::runtime_error("Unexpected escalator count");
            std::cout<<assigned<<" buildings, "<<towers<<" towers, "<<peak<<" m peak, "<<heritage<<" historic, "
                <<glass<<" large glass, "<<cast<<" large concrete, "<<world.metroAccess.size()<<" station entrances, "
                <<next<<" escalators, "<<world.plazaScreens.size()<<" screens"<<std::endl;
            for (unsigned index:{0u,2u}) {
                const auto& stop=city.railway().stations()[index];
                const auto toRoad=rf::normalized(V3{stop.approach.x-stop.entrance.x,0.f,stop.approach.z-stop.entrance.z});
                const auto side=rf::cross(V3{0,1,0},stop.forward);
                const auto eye=stop.center+side*std::copysign(43.f,rf::dot(side,stop.entrance-stop.center))-
                    stop.access.axis*26.f-V3{0,4.8f,0};
                shot(index?"airport":"central",eye,stop.center-V3{0,2.4f,0},false,51.f);
                if (index) {
                    const auto& entry=stop.access;
                    // Keep the inspection camera across the track from the street pavilion.
                    const auto sideAxis=rf::cross(V3{0,1,0},entry.axis);
                    const auto away=sideAxis*std::copysign(1.f,rf::dot(sideAxis,entry.foot-stop.entrance));
                    const auto closeEye=entry.foot+away*14.f+entry.axis*2.f;
                    shot("airport-access",{closeEye.x,city.elevation(closeEye.x,closeEye.z)+1.85f,closeEye.z},
                        entry.foot+entry.axis*5.f+V3{0,3.55f,0},false,60.f);
                }
                if (!index) shot("transfer",stop.entrance+toRoad*10.f+V3{0,1.67f,0},stop.entrance+V3{0,2.1f,0},true,65.f);
            }
            shot("river",{-280.f,108.f,437.f},{68.f,58.f,-25.f},false,54.f);
            shot("eastbank",{545.f,128.f,244.f},{8.f,58.f,-22.f},false,48.f);
            shot("westbank",{-460.f,117.f,-175.f},{10.f,54.f,0.f},false,50.f);
            shot("city",{-25.f,64.f,-154.f},{88.f,61.f,75.f},false,58.f);
            shot("glassport",{-134.f,165.f,-454.f},{14.f,71.f,54.f},false,44.f);
            shot("core",{180.f,96.f,260.f},{315.f,56.f,368.f},false,54.f);
            if (showcase) {
                const auto& site=*showcase;
                auto eye=site.streetAccess->sidewalk+site.front*11.f;
                eye.y=city.elevation(eye.x,eye.z)+2.25f;
                shot("boulevard",eye,site.center+V3{0,14.f,0},false,64.f);
                shot("boulevard-night",eye,site.center+V3{0,10.f,0},true,66.f);
            }
            for (const auto& panel:world.plazaScreens) if (!panel.station) {
                // Look out from the reserved square. The opposite approach
                // can land inside the next building on narrow frontages.
                const auto right=rf::cross(V3{0,1,0},panel.normal);
                const auto eye=panel.position-panel.normal*8.25f+right*1.5f-V3{0,.50f,0};
                shot("plaza",eye,panel.position,true,46.f);
                break;
            }
            shot("blue-hour",{545.f,128.f,244.f},{8.f,58.f,-22.f},true,48.f);
            return;
        }
        const auto cross=[&](std::string name,unsigned id,unsigned arm,float setback,float height,bool night=false) {
            const auto& j=city.junctions().at(id);
            const auto& street=city.streets().at(arm);
            const bool first=street.junctions[0]==id;
            const float across=height>10.f?0.f:street.laneCenter(!first,0);
            auto view=street.at(first?setback:street.length-setback,across);
            view.y=city.elevation(view.x,view.z)+height;
            shot(name,view,j.position+V3{0,height>10.f?0.f:.78f,0},night);
        };
        const auto& nodes=city.junctions();
        const auto ring=std::ranges::find_if(nodes,[](const auto& j){return j.ringDivider()>0.f;});
        if (ring==nodes.end()) throw std::runtime_error("No circulating reference site");
        const auto site=unsigned(ring-nodes.begin()),approach=ring->streets.front();
        cross("garden",site,approach,25.f,34.f);
        cross("garden-street",site,approach,19.f,3.98f);
        cross("crossing",285,494,21.f,36.f);
        cross("approach",285,494,38.f,2.25f);
        const auto viewSign=[&](unsigned section,float station,float side,float range,V3 target,std::string name,bool night=false) {
            const auto& r=sections[section];
            const auto before=r.atRouteDistance(station-range*Highway::travelSign(side));
            const auto eye=before.at(side*Highway::laneCenter(2))+V3{0,1.81f,0};
            shot(name,eye,target,night,42.f);
        };
        for (const auto& board:world.countdowns) {
            const auto& p=board.plan;
            if (p.exitRamp!=6u) continue;
            const auto target=board.support+V3{0,3.31f,0};
            viewSign(p.section,p.station,p.side,16.f,target,"countdown-"+std::to_string(p.metres));
        }
        for (const auto& sign:world.highwayGuideSigns) if (sign.exitRamp==6u && sign.kind==HighwayGuideKind::Departure) {
            const auto& r=sections[sign.exitRamp];
            auto target=sections[r.mergeHighway].at(sign.station).at(r.mergeSide*Highway::laneCenter(2));
            viewSign(r.mergeHighway,sign.station,r.mergeSide,24.f,target+V3{0,5.4f,0},"departure");
        }
        if (!world.distanceBoards.empty()) {
            const auto& p=world.distanceBoards.front();
            const auto at=sections[p.section].at(p.station);
            viewSign(p.section,p.station,p.side,18.f,at.at(sections[p.section].edge(at,p.side))+V3{0,3.f,0},"distances");
        }
        for (const auto& board:world.advanceSigns) if (board.entrance!=~0u && board.entrance!=board.branches[0]) {
            const auto& road=city.streets().at(board.approach);
            const bool forward=road.junctions[1]==board.junction;
            const float s=road.project(board.position).along+(forward?-14.f:14.f);
            const auto lane=road.laneCenter(forward,road.lanesPerDirection()-1u);
            shot("motorway-entry",road.at(s,lane)+V3{0,1.8f,0},board.position+V3{0,3.15f,0},false,32.f);
            break;
        }
        cross("garden-night",site,approach,30.f,5.15f,true);
        return;
    }
    std::ofstream frameLog(out/"reference.csv");
    frameLog.exceptions(std::ios::failbit|std::ios::badbit);
    frameLog.imbue(std::locale::classic());
    frameLog<<std::fixed<<std::setprecision(3);
    frameLog<<"condition,station_m,camera_x,camera_y,camera_z,target_x,target_y,target_z,fov_deg,width,height,"
        "visible_textures,visible_mips_pending,detailed_building_tiles,waiting_building_tiles,missing_structures,image\n";

    const std::array sampleDistances{14.f,112.f,226.f,route.length()-24.f};
    std::ofstream timing;
    if (daylight) {
        timing.exceptions(std::ios::failbit|std::ios::badbit);
        timing.open(out/"settled-times.csv");
        timing.imbue(std::locale::classic());
        timing<<"condition,station_m,settling_frames,total_wall_ms,wall_ms_per_frame\n";
    }
    for (unsigned sample=0;sample<sampleDistances.size();++sample) {
        const float metres=sampleDistances[sample];
        const auto position=route.at(metres);
        auto heading=route.heading(metres);
        heading=rf::normalized(V3{heading.x,0.f,heading.z});
        const auto eye=position-heading*8.15f+V3{0,3.82f,0};
        const auto target=position+heading*18.f+V3{0,1.93f,0};
        const gfx::Camera camera{eye,rf::normalized(target-eye),fov,.1f,{},6200.f};
        scene_.warmCity(position,145.f);
        positionPlayer(actor,route,metres,0.f);
        actor.setWeather(BenchmarkPass{preset,true,BenchmarkSurface::Rain}.weather(122.));
        // Request the window, water and façade resources from this exact view
        // before any of the requested conditions is rendered.
        unsigned still=0u;
        for (unsigned i=0;i<preloadLimit;++i) {
            scene_.race(actor,benchmarkEffects_,CameraView::Chase,1.f,0.f,{},&camera,false,nullptr,std::nullopt,true);
            renderer_.preloadSceneResources();
            const auto& uploads=renderer_.statistics();
            if (!uploads.pendingVisibleTextures && !uploads.meshUploadBytes && !scene_.missingProfiledCityMeshes()) break;
            if (uploads.mipUploadBytes || uploads.meshUploadBytes) still=0u;
            else if (++still==4u) break;
        }
        renderer_.waitForGpu();
        constexpr std::array conditions{BenchmarkSurface::Dry,BenchmarkSurface::Dry,BenchmarkSurface::Wet,BenchmarkSurface::Rain};
        for (unsigned k=daylight?0u:1u;k<conditions.size();++k) {
            const BenchmarkPass pass{preset,k!=0u,conditions[k]};
            actor.carLights=pass.night;
            const auto condition=pass.fileStem();
            const auto image="downtown-"+std::to_string(sample+1u)+'-'+condition+".ppm";
            scene_.cameraCut();
            benchmarkEffects_.clear();
            benchmarkEffects_.configure(options.particles,options.decals,preset==GraphicsPreset::Minimal);
            const auto start=Clock::now();
            for (unsigned i=0;i<settleFrames;++i) {
                constexpr float dt=1.f/60.f;
                const auto weather=pass.weather(122.+double(i)*dt);
                actor.setWeather(weather);
                positionPlayer(actor,route,metres,0.f);
                actor.racers.front().vehicle.bodyWetness=weather.wetness*.68f;
                benchmarkEffects_.update(actor,{},dt,{});
                scene_.race(actor,benchmarkEffects_,CameraView::Chase,1.f,dt,{},&camera);
                renderer_.end();
                platform_.present();
            }
            renderer_.waitForGpu();
            if (daylight) {
                const auto elapsed=Milliseconds(Clock::now()-start).count();
                timing<<condition<<','<<metres<<','<<settleFrames<<','<<elapsed<<','<<elapsed/double(settleFrames)<<'\n';
            }
            const auto& stats=renderer_.statistics();
            if (stats.renderWidth!=unsigned(platform_.width) || stats.renderHeight!=unsigned(platform_.height))
                throw std::runtime_error("The downtown reference requires a fixed internal resolution");
            renderer_.screenshot(out/image);
            const auto& world=scene_.cityStreamingStats();
            frameLog<<condition<<','<<metres<<','<<camera.position.x<<','<<camera.position.y<<','<<camera.position.z<<','
                <<target.x<<','<<target.y<<','<<target.z<<','<<fov<<','
                <<stats.renderWidth<<','<<stats.renderHeight<<','<<world.visibleTextureRequests<<','<<world.visibleMipsPending
                <<','<<world.buildingTilesDetailed<<','<<world.buildingTilesWaiting<<','<<scene_.missingProfiledCityMeshes()
                <<','<<image<<'\n';
            frameLog.flush();
            std::cout<<image<<std::endl;
        }
    }
    if (!daylight) return;
    timing.close();

    // A deterministic residency stress test. The changes of pose and speed
    // are scripted, deliberately sharper than a normal physical manoeuvre.
    // Keep the chase camera and the previous frame alive through the turn.
    struct MotionSample { float station, speed; };
    constexpr std::array<MotionSample,29> actions{{
        {39.f,32.f},{41.5f,30.f},{44.f,27.f},{46.f,24.f},{48.f,23.f},{49.8f,21.f},
        {51.5f,19.f},{53.f,17.f},{54.25f,13.f},{55.1f,7.f},{55.4f,0.f},{55.4f,0.f},
        {55.4f,0.f},{55.25f,-3.6f},{54.8f,-7.f},{54.1f,-9.f},{53.3f,-10.f},
        {52.43f,-11.f},{51.47f,-12.f},{50.43f,-13.f},{49.35f,-13.f},
        {48.27f,-13.f},{47.19f,-13.f},{46.11f,-13.f},{45.03f,-13.f},
        {43.99f,-12.f},{43.03f,-11.f},{42.16f,-10.f},{41.33f,-10.f}
    }};
    std::ofstream manoeuvre(out/"turn.csv");
    manoeuvre.exceptions(std::ios::failbit|std::ios::badbit);
    manoeuvre.imbue(std::locale::classic());
    manoeuvre<<"sample,station_m,speed_m_s,heading_deg,wall_ms,visible_mips_pending,missing_structures,"
        "waiting_building_tiles,corner_structures_retained,route_structures_retained,camera_heading_deg,image\n";
    scene_.warmCity(route.at(actions.front().station),145.f);
    scene_.cameraCut();
    benchmarkEffects_.clear();
    ui_.setCompactDrivingHud(true);
    actor.carLights=true;
    constexpr float step=1.f/12.f;
    for (int i=-3;i<int(actions.size());++i) {
        const auto [station,speed]=actions[std::size_t(std::max(i,0))];
        const float delta=i<0?1.f/60.f:step;
        const auto started=Clock::now();
        const auto weather=BenchmarkPass{preset,true,BenchmarkSurface::Wet}.weather(122.+double(i)*step);
        actor.setWeather(weather);
        positionPlayer(actor,route,station,speed);
        actor.racers.front().vehicle.bodyWetness=weather.wetness*.68f;
        benchmarkEffects_.update(actor,{},delta,{});
        const auto chase=scene_.race(actor,benchmarkEffects_,CameraView::Chase,1.f,delta);
        ui_.driving(actor,layout_,scene_.vehicleArt(actor.racers.front().vehicle.model).fitment(),CameraView::Chase,false,false,1u,{}, {},nullptr,
            scene_.cityArt().mapBuildings,nullptr,delta);
        renderer_.end();
        scene_.streamCity(delta);
        platform_.present();
        renderer_.waitForGpu();
        const auto elapsed=Milliseconds(Clock::now()-started).count();
        if (i<0) continue;
        const auto image="turn-"+std::to_string(i)+".ppm";
        renderer_.screenshot(out/image);
        const auto dir=route.heading(station);
        const auto& world=scene_.cityStreamingStats();
        manoeuvre<<i<<','<<station<<','<<speed<<','<<std::atan2(dir.x,dir.z)*180.f/rf::pi<<','<<elapsed
            <<','<<world.visibleMipsPending<<','<<scene_.missingProfiledCityMeshes()<<','<<world.buildingTilesWaiting
            <<','<<world.cornerStructuresRetained<<','<<world.routeStructuresRetained
            <<','<<std::atan2(chase.direction.x,chase.direction.z)*180.f/rf::pi<<','<<image<<'\n';
        manoeuvre.flush();
        std::cout<<image<<std::endl;
    }
}

void Game::captureRouteProfile(const std::filesystem::path& out,RouteProfile mode) {
    const bool minimal=mode==RouteProfile::Minimal;
    const bool accelerated=mode==RouteProfile::Rtx;
    const bool raster=mode==RouteProfile::Raster;
    const bool adaptive=mode==RouteProfile::Max30;
    const bool maximum=mode==RouteProfile::Max || accelerated || raster || adaptive;
    const auto& caps=renderer_.capabilities();
    if ((adaptive || accelerated) && !supportsRtxProfile(caps))
        throw std::invalid_argument("The RTX route requires Max on a Direct3D 12 NVIDIA DXR 1.1 adapter");
    if (platform_.window && !platform_.setVSync(false))
        throw std::runtime_error("Could not disable VSync for the route profile");
    const unsigned outputWidth=unsigned(platform_.width),outputHeight=unsigned(platform_.height);
    const bool quality=accelerated && caps.vendorUpscaling;
    const float fixedScale=quality?dlssQualityScale:1.f;
    const auto fixedExtent=[fixedScale](unsigned pixels) {
        return static_cast<unsigned>(std::lround(double(pixels)*fixedScale));
    };
    const unsigned renderWidth=fixedExtent(outputWidth),renderHeight=fixedExtent(outputHeight);
    const auto driver=platform_.graphicsDriver();
    const auto preset=maximum?GraphicsPreset::Max:
        minimal || driver.isSoftware()?GraphicsPreset::Minimal:GraphicsPreset::High;
    auto options=graphics(preset,menu_.graphicsTier);
    MinimalFrameBudget budget;
    TemporalScaleBudget maxBudget;
    const auto scaleMode=configureMaxBudget(options.renderer,caps,preset,adaptive);
    const auto resetMax=[&] {
        options.renderer.renderScale=maxBudget.reset(1.f,scaleMode,outputWidth,outputHeight,
            caps.dedicatedVideoMemoryBytes);
    };
    if (raster) options.renderer.worldRayReflections=options.renderer.worldRayShadows=false;
    options.renderer.renderScale=minimal?budget.reset(platform_.height):fixedScale;
    if (adaptive) resetMax();
    else if (!minimal) options.renderer.gpuTargetHz=0;
    options.renderer.frameInterpolation=false;
    options.renderer.gpuProfiling=true;
    scene_.setGraphics(options);
    renderer_.setSettings(options.renderer);
    scene_.setViewport(platform_.width,platform_.height);
    const auto& city=cityLayout();
    std::vector<Route> routes{motorwayRoute(city),cityRoute(city)};
    // Keep the first six conditions in their original order with their
    // original warm-up history. Only adaptive Max adds the stress run.
    if (adaptive) routes.push_back(wetBeltwayRoute(city));
    const std::array passes{BenchmarkPass{preset,false,BenchmarkSurface::Dry},
        BenchmarkPass{preset,true,BenchmarkSurface::Dry},BenchmarkPass{preset,true,BenchmarkSurface::Wet},
        BenchmarkPass{preset,false,BenchmarkSurface::Wet}};
    LoadingProgress pump;
    if ((minimal || maximum) && platform_.window) pump=[this](std::string_view,float) {
        if (pollLoadEvents(platform_,true)) throw jsd::shell::StartupCancelled{};
    };
    scene_.prepare(pump,routes.front().at(0.f));

    PerformanceTrace trace(platform_,out);
    {
        std::ofstream metadata(trace.directory()/"route-profile.txt");
        metadata.exceptions(std::ios::failbit|std::ios::badbit);
        metadata.imbue(std::locale::classic());
        metadata<<(adaptive?"route_recipe=5\nframe_budget_hz=30\nwet_beltway=1\n":accelerated?"route_recipe=4\nreference_hz=60\n":
            minimal?"route_recipe=3\nframe_budget_hz=30\n":"route_recipe=2\n")
            <<"game_version=" APEX_RELAY_VERSION "\n"
            <<"engine_version="<<jsd_game_engine_version()<<'\n'
            <<"backend="<<rf::graphicsPathName(driver.path)<<'\n'
            <<"adapter="<<driver.renderer<<'\n'
            <<"driver="<<driver.version<<'\n'
            <<"dedicated_adapter_bytes="<<renderer_.capabilities().dedicatedVideoMemoryBytes<<'\n'
            <<"presentation="<<(platform_.window?"windowed":"offscreen")<<'\n'
            <<"width="<<outputWidth<<'\n'
            <<"height="<<outputHeight<<'\n'
            <<"preset="<<presetName(preset)<<'\n'
            <<"fov="<<options.fieldOfView<<'\n'
            <<"frames_per_scenario="<<measuredFrames<<'\n'
            <<"warmup_frames="<<warmupFrames<<'\n'
            <<"physics_hz="<<drivingHz<<'\n'
            <<"physics_steps="<<physicsSteps<<'\n';
        if (maximum) {
            const auto& report=renderer_.settings();
            const auto& actual=report.effective;
            std::string error;
            if (!gfx::saveSettings(trace.directory()/"requested.ini",report.requested,error) ||
                !gfx::saveSettings(trace.directory()/"effective.ini",actual,error))
                throw std::runtime_error("Could not save Max profile graphics settings: "+error);
            metadata<<"profile_mode="<<(adaptive?"max30":accelerated?"rtx":raster?"raster":"max")<<'\n'
                <<"nvidia_adapter="<<caps.nvidiaAdapter<<'\n'
                <<"dxr_tier="<<caps.rayTracingTier<<'\n'
                <<"dxr_available="<<caps.hardwareRayTracing<<'\n'
                <<"fsr2_available="<<caps.fsr2Available<<'\n'
                <<"hdr10_output="<<caps.hdr10Output<<'\n'
                <<"variable_refresh_presentation="<<caps.variableRefreshPresentation<<'\n'
                <<"dlss_available="<<caps.vendorUpscaling<<'\n'
                <<"dlss_quality_requested="<<(quality || scaleMode==MaxScaleMode::DlssQuality)<<'\n'
                <<"local_startup_budget_bytes="<<caps.localVideoMemoryBudgetBytes<<'\n'
                <<"maximum_frame_latency="<<caps.maximumFrameLatency<<'\n'
                <<"low_latency_presentation="<<caps.lowLatencyPresentation<<'\n'
                <<"effective_world_ray_reflections="<<actual.worldRayReflections<<'\n'
                <<"effective_world_ray_shadows="<<actual.worldRayShadows<<'\n'
                <<"effective_anti_aliasing="<<gfx::name(actual.antiAliasing)<<'\n'
                <<"effective_texture_quality="<<gfx::name(actual.textureQuality)<<'\n'
                <<"effective_shadows="<<gfx::name(actual.shadows)<<'\n'
                <<"effective_reflections="<<gfx::name(actual.reflections)<<'\n'
                <<"effective_global_illumination="<<gfx::name(actual.globalIllumination)<<'\n'
                <<"effective_ambient_occlusion="<<gfx::name(actual.ambientOcclusion)<<'\n'
                <<"effective_volumetric_fog="<<gfx::name(actual.volumetricFog)<<'\n'
                <<"effective_render_scale="<<actual.renderScale<<'\n'
                <<"effective_frame_interpolation="<<actual.frameInterpolation<<'\n'
                <<"effective_gpu_target_hz="<<actual.gpuTargetHz<<'\n'
                <<"adjustment_count="<<report.adjustments.size()<<'\n';
            for (std::size_t i=0;i<report.adjustments.size();++i)
                metadata<<"adjustment_"<<i<<'='<<report.adjustments[i]<<'\n';
        }
        metadata.close();
    }
    std::ofstream details(trace.directory()/"routes.txt");
    details.exceptions(std::ios::failbit|std::ios::badbit);
    std::ofstream slow(trace.directory()/"slowest-frames.csv");
    slow.exceptions(std::ios::failbit|std::ios::badbit);
    slow.imbue(std::locale::classic());
    slow<<"scenario,rank,frame,station_m,frame_ms,visible_mips_pending,missing_structures,corner_retained\n";
    struct Peak { double elapsed; uint64_t frame; float station; unsigned mips,missing,corner; };
    std::ofstream streaming(trace.directory()/"streaming.csv");
    streaming.exceptions(std::ios::failbit|std::ios::badbit);
    std::ofstream residency(trace.directory()/"residency.csv");
    residency.exceptions(std::ios::failbit|std::ios::badbit);
    details.imbue(std::locale::classic());
    streaming.imbue(std::locale::classic());
    residency.imbue(std::locale::classic());
    streaming<<"scenario,frame,horizon_m,prediction_m,city_clusters_pending,visible_textures,visible_mips_pending,"
        "look_ahead_textures,look_ahead_upload_bytes,visible_upload_queue,look_ahead_upload_queue,"
        "oldest_texture_request_frames,building_tiles_detailed,building_tiles_waiting,building_look_ahead_meshes,"
        "prepared_texture_ram_bytes,prepared_texture_jobs_pending,prepared_texture_upload_bytes,visible_structures_pending,"
        "visible_structures_missing_after_upload,route_sample,route_metres,route_structures_retained,"
        "cpu_lead_m,upload_lead_m,mesh_cache_limit_bytes,refined_mip_bytes,mip_cache_limit_bytes,"
        "copy_queue_ready,copy_queue_upload_bytes,copy_queue_inflight_bytes,copy_queue_inflight_textures,copy_queue_published,"
        "route_surface_maps_requested,route_building_meshes_retained,route_structures_queued,frame_ms,scene_ms,city_ms,"
        "tile_workers,visibility_workers\n";
    residency<<"scenario,scope,centre_x,centre_z,clusters_pending,mesh_handles,mesh_handles_ready,mesh_ready_bytes,"
        "mesh_target_bytes,texture_handles,textures_at_target,texture_ready_bytes,texture_target_bytes,"
        "process_local_bytes,process_local_budget_bytes\n";
    const auto describeResidency=[&](std::string_view scenario,V3 centre) {
        constexpr float radius=500.f;
        const auto data=scene_.cityResidency(centre,radius);
        const auto& gpu=renderer_.statistics();
        const auto write=[&](std::string_view scope,const Scene::Residency& item) {
            residency<<scenario<<','<<scope<<','<<centre.x<<','<<centre.z<<','<<scene_.pendingCityClusters()<<','
                <<item.meshCount<<','<<item.readyMeshes<<','<<item.meshes.readyBytes<<','<<item.meshes.targetBytes<<','
                <<item.textureCount<<','<<item.textureAtTarget<<','<<item.textures.readyBytes<<','<<item.textures.targetBytes<<',';
            if (gpu.gpuMemoryBudgetBytes) residency<<gpu.gpuMemoryUsageBytes<<','<<gpu.gpuMemoryBudgetBytes;
            else residency<<',';
            residency<<'\n';
        };
        write("registered_world",data.registered);
        write("within_500m",data.nearby);
        write("predicted_route",data.ahead);
        residency.flush();
    };
    const double deadline=1000./(accelerated?60.:30.);
    std::uint64_t measured{},dxrReflections{},dxrShadows{},dlssFrames{},fsr2Frames{},dxrPeakBytes{},localPeakBytes{};
    unsigned dxrPeakInstances{},waveDepthFrames{},nativeFrames{},taaUpscaledFrames{};
    Max30Timing overall;
    if (adaptive) overall.intervals.reserve(7u*measuredFrames);
    details<<"Apex Relay " APEX_RELAY_VERSION " | "<<driver.renderer<<" | "<<presetName(preset)<<'\n'
        <<platform_.width<<" x "<<platform_.height
        <<(minimal || adaptive?" adaptive internal scale, 30 fps target, VSync off.\n":
            quality?" fixed at DLSS Quality input size, VSync off.\n":" fixed at 100% internal scale, VSync off.\n")
        <<warmupFrames<<" warm-up frames and "<<measuredFrames<<" measured frames per condition. "
        <<physicsSteps<<" simulation steps per frame at "<<drivingHz<<" Hz.\n"
        <<"The player follows fixed lane positions over the named roads. Traffic, physics and effects run normally.\n"
        <<"City uploads are scheduled between rendering and presentation, as in gameplay.\n"
        <<"Residency snapshots are outside the timed loop. Ready bytes count world asset payloads available to the renderer. "
          "Target bytes count all mesh levels and the texture quality ceiling. DXGI local bytes are for the whole process.\n"
        <<"Registered, nearby and predicted areas can share asset handles. Each area counts a handle once.\n";
    describeResidency("startup",routes.front().at(0.f));
    if (adaptive)
        details<<"Max 30 uses the interactive renderer budget, without frame interpolation. "
                 "The saved settings record the initial scale. Measured dimensions appear in frames.csv. "
                 "PASS requires every measured interval to be at most 1000/30 ms. "
                 "Consecutive misses reset between conditions.\n";
    else if (maximum)
        details<<"Max requested. See requested.ini, effective.ini and route-profile.txt for backend adjustments. "
                 "Interpolation and adaptive scaling are off. "
            <<(accelerated?"16.67":"33.33")<<" ms is a reference deadline.\n";
    if (driver.isSoftware()) details<<"Software rendering. GPU timings describe the software driver.\n";
    else if (driver.isDirect3D12() || driver.path==rf::GraphicsPath::Direct3D11)
        details<<"Direct lighting is included in the opaque geometry GPU pass.\n";
    for (const auto& route:routes) {
        const float speed=route.length()/(float(measuredFrames)*frameSeconds);
        details<<route.name<<" | "<<route.roads<<" | "<<route.length()<<" m | "<<speed*3.6f<<" km/h\n";
        scene_.warmCity(route.at(0.f),145.f,pump);
        const auto all=std::span<const BenchmarkPass>(passes);
        for (const auto& conditions:route.name=="beltway"?all.last(1):all.first(3)) {
            if (minimal) {
                options.renderer.renderScale=budget.reset(platform_.height);
                renderer_.setSettings(options.renderer);
            }
            Max30Timing condition;
            if (adaptive) {
                resetMax();
                renderer_.setSettings(options.renderer);
                overall.beginScenario();
                condition.intervals.reserve(measuredFrames);
            }
            auto previousPresent=Clock::time_point{};
            std::vector<Peak> peaks;
            peaks.reserve(measuredFrames);
            const auto scenario=std::string(route.name)+'-'+conditions.fileStem();
            std::cout<<scenario<<std::endl;
            Race actor(layout_,productionCar,{},route.at(0.f),route.heading(0.f));
            actor.addCityScenery(scene_.cityArt());
            scene_.prepareDrivingVehicles(actor,pump);
            actor.carLights=conditions.night;
            scene_.cameraCut();
            benchmarkEffects_.clear();
            benchmarkEffects_.configure(options.particles,options.decals,preset==GraphicsPreset::Minimal);
            // A short rendering tail lets timestamp queries from the last measured frames retire.
            for (unsigned i=0;i<warmupFrames+measuredFrames+6u;++i) {
                if (pump) pump({},0.f);
                const bool moving=i>=warmupFrames;
                const unsigned sample=moving?std::min(i-warmupFrames,measuredFrames-1u):0u;
                const float metres=route.length()*float(sample)/float(measuredFrames);
                const bool measure=moving && i<warmupFrames+measuredFrames;
                FramePhases phases;
                FrameMeasurement measurement(phases);
                const auto started=Clock::now();
                if ((minimal || adaptive) && options.renderer.renderScale!=renderer_.settings().requested.renderScale)
                    renderer_.setSettings(options.renderer);
                const auto weather=conditions.weather(120.+double(i)*frameSeconds);
                actor.setWeather(weather);
                positionPlayer(actor,route,metres,moving?speed:0.f);
                actor.racers.front().vehicle.bodyWetness=weather.wetness*.68f;
                for (unsigned tick=0;tick<physicsSteps;++tick) actor.tick(stepSeconds,{});
                benchmarkEffects_.update(actor,actor.takeImpacts(),frameSeconds,actor.takeRoadsideImpacts());
                const auto beforeScene=Clock::now();
                scene_.race(actor,benchmarkEffects_,CameraView::Chase,1.f,frameSeconds);
                const auto beforeRender=Clock::now();
                renderer_.end();
                const auto beforeStream=Clock::now();
                scene_.streamCity(frameSeconds);
                const auto beforePresent=Clock::now();
                platform_.present();
                const auto finished=Clock::now();
                measurement.finish();
                const auto& stats=renderer_.statistics();
                const double workMs=Milliseconds(finished-started).count();
                const double interval=adaptive && i?std::chrono::duration<double>(finished-previousPresent).count():
                    workMs*.001;
                previousPresent=finished;
                if (minimal) options.renderer.renderScale=budget.observe(platform_.height,workMs);
                // Keep the untimed readback tail at the last measured scale.
                if (adaptive && i+1u<warmupFrames+measuredFrames)
                    options.renderer.renderScale=maxBudget.observe(stats,interval*1000.);
                if (!measure) {
                    trace.collectGpu(stats);
                    continue;
                }
                if (adaptive) {
                    if (stats.outputWidth!=outputWidth || stats.outputHeight!=outputHeight)
                        throw std::runtime_error("The Max 30 profile requires a fixed display size");
                    if (!stats.dlssActive && !stats.fsr2Active) {
                        if (stats.renderWidth==outputWidth && stats.renderHeight==outputHeight) ++nativeFrames;
                        else ++taaUpscaledFrames;
                    }
                    condition.add(interval*1000.);
                    overall.add(interval*1000.);
                } else if (!minimal && (stats.renderWidth!=renderWidth || stats.renderHeight!=renderHeight))
                    throw std::runtime_error("The route profile requires a fixed internal resolution");
                if (maximum) {
                    ++measured;
                    if (raster && (stats.dxrReflections || stats.dxrShadows || stats.dlssActive || stats.fsr2Active))
                        throw std::runtime_error("The raster reference must keep DXR and vendor upscaling off");
                    // Three passes mean one compute dispatch plus reflection trace and composite.
                    waveDepthFrames+=stats.dxrReflections && stats.screenReflectionPasses==3u;
                    dxrReflections+=stats.dxrReflections;
                    dxrShadows+=stats.dxrShadows;
                    dlssFrames+=stats.dlssActive;
                    fsr2Frames+=stats.fsr2Active;
                    dxrPeakBytes=std::max(dxrPeakBytes,stats.dxrBytes);
                    dxrPeakInstances=std::max(dxrPeakInstances,stats.dxrInstances);
                    if (stats.gpuMemoryBudgetBytes) localPeakBytes=std::max(localPeakBytes,stats.gpuMemoryUsageBytes);
                }
                phases.simulationMs=Milliseconds(beforeScene-started).count();
                phases.sceneMs=Milliseconds(beforeRender-beforeScene).count();
                phases.presentMs=Milliseconds(finished-beforePresent).count();
                phases.cityMs=Milliseconds(beforePresent-beforeStream).count();
                phases.renderMs=Milliseconds(beforeStream-beforeScene).count()+phases.presentMs;
                phases.frameMs=workMs;
                trace.record(phases,stats,actor.racers.front().vehicle.speed,false,scenario);
                if (adaptive) trace.observeInterval(interval);
                const double elapsed=adaptive?interval*1000.:workMs;
                const auto& world=scene_.cityStreamingStats();
                peaks.push_back({elapsed,stats.frameId,metres,world.visibleMipsPending,
                    scene_.missingProfiledCityMeshes(),world.cornerStructuresRetained});
                streaming<<scenario<<','<<stats.frameId<<','<<world.horizonMetres<<','<<world.predictionMetres
                    <<','<<scene_.pendingCityClusters()<<','<<world.visibleTextureRequests<<','<<world.visibleMipsPending
                    <<','<<world.lookAheadTextureRequests<<','<<stats.lookAheadMipUploadBytes
                    <<','<<stats.pendingVisibleTextures<<','<<stats.pendingLookAheadTextures
                    <<','<<stats.oldestTextureRequestFrames<<','<<world.buildingTilesDetailed
                    <<','<<world.buildingTilesWaiting<<','<<world.buildingLookAheadMeshes
                    <<','<<stats.texturePreparedRamBytes<<','<<stats.texturePreparedPending
                    <<','<<stats.texturePreparedUploadBytes<<','<<world.visibleStructuresPending
                    <<','<<scene_.missingProfiledCityMeshes()<<','<<sample<<','<<metres
                    <<','<<world.routeStructuresRetained<<','<<world.cpuLeadMetres<<','<<world.uploadLeadMetres
                    <<','<<stats.streamMeshLimitBytes<<','<<stats.refinedMipBytes<<','<<stats.streamMipLimitBytes
                    <<','<<stats.textureCopyQueueReady<<','<<stats.copyMipUploadBytes<<','<<stats.copyMipInFlightBytes
                    <<','<<stats.copyMipInFlightTextures<<','<<stats.copyMipPublished
                    <<','<<world.routeMaterialsPrepared<<','<<world.routeBuildingMeshesRetained
                    <<','<<world.routeStructuresQueued<<','<<elapsed<<','<<phases.sceneMs<<','<<phases.cityMs
                    <<','<<world.tileWorkers<<','<<world.visibilityWorkers<<'\n';
            }
            if (minimal || maximum) {
                // Capture after the untimed query tail. Readback must never
                // influence adaptive scaling or any measured frame.
                renderer_.screenshot(trace.directory()/(scenario+".ppm"));
                double total=0.;
                unsigned late=0;
                for (const auto& peak:peaks) {
                    total+=peak.elapsed;
                    if (peak.elapsed>deadline) ++late;
                }
                const auto fps=total>0.?1000.*double(peaks.size())/total:0.;
                const auto& stats=renderer_.statistics();
                const auto deadlineLabel=accelerated?"16.67":"33.33";
                details<<scenario<<" | "<<fps<<" fps | "<<late<<" of "<<peaks.size()
                    <<" frames over "<<deadlineLabel<<" ms | final scene "<<stats.renderWidth<<" x "<<stats.renderHeight<<'\n';
                std::cout<<fps<<" fps, "<<late<<" of "<<peaks.size()<<" frames over "<<deadlineLabel<<" ms"<<std::endl;
                if (adaptive) {
                    condition.sort();
                    condition.describe(details);
                    condition.describe(std::cout);
                }
            }
            std::stable_sort(peaks.begin(),peaks.end(),[](const Peak& a,const Peak& b) { return a.elapsed>b.elapsed; });
            for (std::size_t i=0;i<5u && i<peaks.size();++i) {
                const auto& f=peaks[i];
                slow<<scenario<<','<<i+1u<<','<<f.frame<<','<<f.station<<','<<f.elapsed
                    <<','<<f.mips<<','<<f.missing<<','<<f.corner<<'\n';
            }
            describeResidency(scenario,route.at(route.length()*float(measuredFrames-1u)/float(measuredFrames)));
        }
    }
    renderer_.waitForGpu();
    trace.collectGpu(renderer_.statistics());
    if (maximum) {
        // A runtime can decline an evaluation even after a successful SDK
        // initialization. Count completed passes separately from support.
        const auto reconstruction=fsr2Frames==measured?"FSR 2":
            fsr2Frames?(adaptive?"adaptive mixed":"mixed FSR 2 and temporal upscaling"):adaptive?
            (nativeFrames==measured?"native":dlssFrames==measured?"DLSS Quality":
                taaUpscaledFrames==measured?"engine TAA upscaling":"adaptive mixed"):
            !quality?"native":dlssFrames==measured?"DLSS Quality":
            dlssFrames?"mixed DLSS Quality and engine TAA upscaling":"engine TAA upscaling";
        std::ofstream metadata(trace.directory()/"route-profile.txt",std::ios::app);
        metadata.exceptions(std::ios::failbit|std::ios::badbit);
        metadata.imbue(std::locale::classic());
        metadata<<"effective_reconstruction="<<reconstruction<<'\n'
            <<"measured_frames="<<measured<<'\n'
            <<"wave_depth_frames="<<waveDepthFrames<<'\n'
            <<"dxr_reflection_frames="<<dxrReflections<<'\n'
            <<"dxr_shadow_frames="<<dxrShadows<<'\n'
            <<"fsr2_frames="<<fsr2Frames<<'\n'
            <<"dlss_frames="<<dlssFrames<<'\n'
            <<"peak_dxr_instances="<<dxrPeakInstances<<'\n'
            <<"peak_dxr_bytes="<<dxrPeakBytes<<'\n';
        if (adaptive) {
            overall.sort();
            metadata<<std::fixed<<std::setprecision(9)
                <<"native_frames="<<nativeFrames<<'\n'
                <<"taa_upscaled_frames="<<taaUpscaledFrames<<'\n'
                <<"frame_p95_ms="<<overall.percentile(95)<<'\n'
                <<"frame_p99_ms="<<overall.percentile(99)<<'\n'
                <<"worst_frame_ms="<<overall.intervals.back()<<'\n'
                <<"missed_frames="<<overall.misses<<'\n'
                <<"longest_missed_streak="<<overall.longest<<'\n'
                <<"budget_result="<<overall.result()<<'\n';
            details<<"All scenarios | ";
            overall.describe(details);
            std::cout<<"All scenarios | ";
            overall.describe(std::cout);
        }
        if (localPeakBytes) metadata<<"peak_local_bytes="<<localPeakBytes<<'\n';
        metadata.close();
        details<<"Reconstruction | "<<reconstruction<<" | "<<measured<<" measured frames\n"
            <<"DXR reflections | "<<dxrReflections<<" frames | DXR shadows | "<<dxrShadows
            <<" frames | DLSS | "<<dlssFrames<<" frames | FSR 2 | "<<fsr2Frames<<" frames\n"
            <<"Wave depth reduction | "<<waveDepthFrames<<" frames\n"
            <<"Peak DXR allocation | "<<dxrPeakBytes<<" bytes | peak instances | "<<dxrPeakInstances<<'\n';
        std::cout<<reconstruction<<", "<<dlssFrames<<" DLSS frames, "<<dxrReflections<<" DXR reflection frames, "
            <<dxrShadows<<" DXR shadow frames out of "<<measured<<std::endl;
    }
    details.close();
    slow.close();
    streaming.close();
    residency.close();
    trace.finish();
}

} // namespace relay::app
