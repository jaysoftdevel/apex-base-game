#include "wet_wake.hpp"
#include "drive_clearance.hpp"
#include "race/ring.hpp"
#include "app/drive_driver.hpp"
#include "hud/drive_timeline.hpp"
#include "city/stadium.hpp"
#include <algorithm>
#include <string>
#include "app/temporal_scale_budget.hpp"
#include "scene/driving_optics.hpp"
#include "race.hpp"
#include "race/grid.hpp"
#include "race_records.hpp"
#include "road_rules.hpp"
#include "city/parkway.hpp"
#include "city/port.hpp"
#include "highway_guidance.hpp"
#include "traffic_spacing.hpp"
#include "car_rating.hpp"
#include "career_workshops.hpp"
#include "career_access.hpp"
#include "hud/map_district.hpp"
#include "hud/minimap_compass.hpp"
#include "hud/speed_display.hpp"
#include "loading_cinema.hpp"
#include "hud/world_map_projection.hpp"
#include "scene/city_environment.hpp"
#include "scene/window_light.hpp"
#include "scenery/skyline_windows.hpp"
#include "scenery/building_design.hpp"
#include "scenery/roof_profiles.hpp"
#include "scene/city_detail.hpp"
#include "city_lod_tests.hpp"
#include "southhaven_tests.hpp"
#include "window_room_tests.hpp"
#include "facade_palette_tests.hpp"
#include "scene/metro_lift.hpp"
#include "rain_cover.hpp"
#include "scene/city_preparation.hpp"
#include "scene/city_shadows.hpp"
#include "scene/street_lighting.hpp"
#include "scene/view_bounds.hpp"
#include "scene/minimal_rain.hpp"
#include "scene/vehicle_rear_optics.hpp"
#include "vehicle_lamps.hpp"
#include "scene/vehicle_headlighting.hpp"
#include "scenery/residential_yards.hpp"
#include "scenery/deck_irradiance.hpp"
#include "scenery/road_surface.hpp"
#include "scenery/paving_material.hpp"
#include "scenery/highway_concrete.hpp"
#include "scenery/highway_groves.hpp"
#include "../apex-world/tests/bridge_seams.hpp"
#include "../apex-world/tests/fixture_clearance.hpp"
#include "../apex-world/tests/manhole_vents.hpp"
#include "../apex-world/tests/workshop_floors.hpp"
#include "scene/wet_reflections.hpp"
#include "city_survey.hpp"
#include "driver_fit.hpp"
#include "legacy_vehicle_limits.hpp"
#include "navigation.hpp"
#include "navigation/road_routes.hpp"
#include "occlusion_grid.hpp"
#include "paint_finishes.hpp"
#include "vehicle/tire_contact.hpp"
#include "vehicle/tire_wear.hpp"
#include "hud/seed_times.hpp"
#include "hud/hud_detail.hpp"
#include "scenery/materials.hpp"
#include "workshop.hpp"
#include "tire_smoke_tests.hpp"
#include "wall_grind_tests.hpp"
#include "manhole_steam_tests.hpp"
#include "speed_optics_tests.hpp"
#include "clock_toggle_tests.hpp"
#include "wet_persistence.hpp"
#include "foliage_tests.hpp"
#include "registration_tests.hpp"
#include "vehicle_shadow_tests.hpp"
#include "career_autosave.hpp"
#include "wheel_support_tests.hpp"
#include "stream_roots.hpp"
#include "northstar_tests.hpp"

#include <chrono>
#include <bit>
#include <cmath>
#include <fstream>
#include <iostream>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <unordered_set>

namespace {
using namespace relay;
void require(bool result,const char* message) {
    if (!result)
        throw std::runtime_error(message);
}
void speedwayServiceAndWear() {
    using namespace hud_detail;
    const auto close=[](float a,float b){return std::abs(a-b)<.0001f;};
    require(close(std::cos(nosStart),-std::sqrt(.75f)) && close(std::sin(nosStart),-.5f)
        && close(nosAngle(1.f/3.f),rf::pi*1.5f) && close(nosAngle(1.f),rf::pi*13.f/6.f)
        && nosAngle(-1.f)==nosStart && nosAngle(1.5f)==nosAngle(1.f),"NOS sweep missed 10, 12 or 4 o'clock");
    const auto clean=damageInk(0),light=damageInk(.01f),severe=damageInk(1.f);
    require(clean.r==1 && clean.g==1 && clean.b==1 && light.g>.80f && light.b<.2f &&
            light.g>damageInk(.50f).g && damageInk(.50f).g>severe.g && severe.g<.12f,
            "Car diagram ink must progress from white through yellow to red");
    VehicleDiagram::Stroke side{};
    side.sample={-.85f,0,.7f};
    side.part=CrashPart::LeftMirror;
    Damage hit{};
    require(side.damage(hit)==0.f,"Clean silhouette was tinted");
    hit.addScar({side.sample,{.09f,0,0},{0,0,1},.33f,.7f});
    require(side.damage(hit)>.55f && side.damage(hit)<1.f,"Local scrape lost severity");
    side.sample.x*=-1.f;
    require(side.damage(hit)==0.f,"One-sided damage spread to the opposite side");
    hit.detached=crashPart(side.part);
    require(side.damage(hit)==1.f,"Detached component did not turn red");
    const auto cameraRight=rf::cross(V3{0,0,1},V3{0,1,0});
    for (unsigned slot=0;slot<4;++slot) {
        const auto corner=hud_detail::driverWheelOrder[slot];
        const auto mount=carSpec(productionCar).wheelMount(corner);
        require((mount.z>0.f)==(slot<2) && (rf::dot(mount,cameraRight)>0.f)==bool(slot%2),
                "Car schematic does not match the chase view");
    }
    for (auto name:{"cut-lawn","bank-grass","orchard-grass","park-soil","sandy-loam",
                    "orchard-soil","riparian-silt","gravel-edge"})
        require(scenery::residentTurf(name),"A lawn finish lost its permanent pixel upload");
    require(!scenery::residentTurf("curtain-glass"),"Turf handling should not affect facades");
    static_assert(hud_detail::referenceBoards.size()==venueCount*driverSkillCount);
    std::unordered_set<std::string_view> names;
    std::array<bool,rivalCount+1> seen{};
    for (unsigned id=1;id<=rivalCount;++id) {
        const auto& npc=driver(id);
        require(npc.identity==id && npc.rating==2*id && !npc.name.empty() && names.insert(npc.name).second,
                "Invalid or duplicate rival");
        if (id>1) require(npc.pace>driver(id-1).pace && npc.power>driver(id-1).power,"Skill curve reversed");
    }
    unsigned ceiling=0;
    for (unsigned tier=0;tier<driverSkillCount;++tier) {
        unsigned highest=0;
        for (unsigned i=0;i<venueCount;++i) {
            const auto& board=hud_detail::referenceBoards[tier*venueCount+i];
            require(board.laps==raceEventLaps(raceEventKey(Venue(i),RaceFormat::CityEvent)),"Leaderboard lap mismatch");
            std::array<bool,rivalCount+1> grid{};
            for (unsigned slot=1;slot<fieldSize;++slot) {
                const auto& npc=gridDriver(Venue(i),DriverSkill(tier),slot);
                require(npc.rating>ceiling && !grid.at(npc.identity),"Incorrect grid or skill band");
                grid[npc.identity]=seen[npc.identity]=true;
                highest=std::max(highest,npc.rating);
                require(gridDriver(Venue(i),DriverSkill(tier),slot,true).identity==
                        gridDriver(Venue(0),DriverSkill(tier),slot,true).identity,"Championship grid changed");
            }
            unsigned previous=0;
            for (const auto& run:board.top) {
                require(grid.at(run.driver) && run.model<carModelCount && run.time && run.time>=previous,
                        "Leaderboard entry missing from event or out of order");
                grid[run.driver]=false;
                previous=run.time;
            }
        }
        ceiling=highest;
    }
    require(std::all_of(seen.begin()+1,seen.end(),[](bool used){return used;}),"Unused roster entry");
    RaceRecords pb;
    const auto key=raceEventKey(Venue::NorthstarOval,RaceFormat::CityEvent);
    require(!pb.courseBest(key.venue,4),"AI times leaked into personal records");
    pb.record(key,{255001,60000,productionCar,1,8});
    require(pb.courseBest(key.venue,4)==255001 && !pb.courseBest(key.venue,3),"Personal record mixed lap counts");

    Wheel wheel{};
    wheel.normalLoad=4000.f;
    wheel.groundSpeed=50.f;
    require(tread::loss(wheel,4000.f,1.f)==0.f,"Airborne wear");
    wheel.grounded=true;
    const float roll=tread::loss(wheel,4000.f,1.f);
    require(roll>0 && std::abs(roll*20.f-.003f)<.00001f,"Wrong rolling wear per km");
    wheel.groundSpeed=0.f;
    require(tread::loss(wheel,4000.f,1.f)==0.f,"Parked tire wear");
    wheel.longitudinalForce=3000.f;
    wheel.longitudinalSlipSpeed=8.f;
    const auto spin=tread::loss(wheel,4000.f,1.f);
    require(std::abs(spin-.001044f)<.000001f,"Slip wear did not halve");
    wheel.temperature=1.f;
    require(spin>roll && tread::loss(wheel,4000.f,1.f)>spin,"Wheelspin or heat failed to increase wear");
    require(tread::grip(0,true)==1.f && tread::grip(1,true)<tread::grip(1,false) &&
            tread::grip(.25f,true)>tread::grip(.75f,true),"Tread failed to affect wet grip");
    require(tread::color(1).b>.95f && tread::color(2.f/3.f).g>.80f &&
            tread::color(1.f/3.f).r>.97f && tread::color(0).g<.2f,"Incorrect tire status stops");
    Race pit(Venue::NorthstarOval,productionCar,{},1,initialGrid(),true,RaceGrid::Solo);
    auto& car=pit.racers.front().vehicle;
    const auto park=[&](V3 p) {
        car.place(pit.world(),p,{1,0,0});
        car.settleWheelContacts(pit.terrain());
    };
    const auto hold=[&](unsigned frames) {
        for (unsigned tick=0;tick<frames;++tick) pit.tick(1.f/240.f,{0,1.f,0});
    };
    park(northstar::pitBox);
    car.damage.tires={.15f,.23f,.69f,.82f};
    car.damage.engine=.20f;
    car.damage.detached=crashPart(CrashPart::RightMirror);
    require(std::abs(tread::remaining(car.damage)-.18f)<.001f,"Tire bar failed to warn on weakest tire");
    hold(480);
    require(pit.pitProgress()>.40f && pit.pitProgress()<.51f && car.damage.engine>.19f,"Premature pit service");
    park(northstar::pitBox+V3{0,0,6});
    hold(30);
    require(pit.pitProgress()==0.f && car.damage.detached,"Leaving the service box did not cancel repairs");
    park(northstar::pitBox);
    const auto fuel=car.fuel;
    hold(1060);
    require(pit.pitProgress()==1.f && !car.damage.detached && car.damage.engine==0.f &&
            tread::remaining(car.damage)>.999f && car.fuel<=fuel,"Pit service did not finish cleanly");
}
void suburbanYardsAndTrafficLights() {
    using namespace scene_detail;
    {
        using namespace scenery;
        for (const auto kind:{BuildingKind::House,BuildingKind::Workshop}) {
            for (unsigned i=0;i<512;++i) {
                const float w=i%2u?7.f:15.f,d=i%2u?15.f:7.f;
                const auto roof=planRoof(kind,w,d,i*11939u,true);
                require(roof.across==(w>d) && roof.rise>=1.12f && roof.rise<=3.55f &&
                    roof.form!=RoofForm::Sawtooth && slopedRoof(roof),
                    "Rural homes and sheds need a positive roof pitch over the short span");
                if (roof.form==RoofForm::Gable || roof.form==RoofForm::Hip)
                    require(roof.offset==0.f,"Centred ridge moved off its midline");
            }
        }
        constexpr auto ridge=raisedRidge(4.f,2.f);
        for (unsigned i=1;i<ridge.size();++i)
            require(ridge[i].first>ridge[i-1].first && (i<=2u?ridge[i].second>ridge[i-1].second:
                ridge[i].second<ridge[i-1].second),"The hillside ridge must drain toward both eaves");
    }
    // The true mirror point is halfway between equal-height endpoints
    // and lies nearer a low-mounted lamp for a high chase camera.
    for (auto normal:{V3{0,1,0},rf::normalized(V3{.1f,1,.18f})}) {
        const auto across=rf::normalized(rf::cross(normal,V3{0,0,1}));
        const V3 ground{25,8,-30},lamp=ground+normal*.7f;
        const auto eye=ground+normal*2.1f+across*60.f;
        const auto m=rearMirror(lamp,eye,ground,normal);
        require(rf::length(m.point-(ground+across*15.f))<.001f && m.range>15.f &&
            rf::length(rearMirror(lamp,ground+normal*.7f+across*60.f,ground,normal).point-
                (ground+across*30.f))<.001f,"Wet tail reflection does not follow eye height or slope");
        require(rearMirror(lamp,ground-normal,ground,normal).range==0.f,
            "An eye below the road cannot see its upper reflection");
    }
    // A real strip, a gap, a vertical lamp and a bumper stop light. The
    // reverse element sharing the same housing must never be sampled.
    jsd::SceneAsset asset;
    asset.materials.resize(2);
    asset.materials[0].name="Tail lens";
    asset.materials[1].name="Reverse lens";
    const auto lens=[&](std::string name,float x,float y,float w,float h,int material=0) {
        auto& node=asset.nodes.emplace_back();
        node.name=name;
        node.meshes.push_back(int(asset.meshes.size()));
        auto& mesh=asset.meshes.emplace_back();
        mesh.material=material;
        for (const V3 point:{V3{x,y,-2},V3{x+w,y,-2},V3{x+w,y+h,-2},V3{x,y+h,-2}}) {
            mesh.vertices.emplace_back().p=point;
        }
        mesh.indices={0,1,2,2,3,0};
    };
    lens("LOD0/taillamp_pos",.2f,.25f,.2f,.04f);
    lens("LOD0/taillamp_pos",.5f,.25f,.2f,.04f);
    lens("LOD0/taillamp_pos",.4f,.25f,.1f,.04f,1);
    lens("LOD0/taillamp_neg",-.7f,.1f,.04f,.25f);
    lens("LOD0/bumper_rear",-.1f,.03f,.2f,.01f);
    const auto lights=readBrakeLenses(asset,.15f);
    const auto& strip=lights[0].side[1];
    require(strip.count>10u && strip.sections[0].point.x<.23f &&
        strip.sections[strip.count-1].point.x>.67f && lights[0].side[0].span.y>.12f &&
        lights[0].stop.count>0 && lights[0].onBumper && !lights[1].side[1].count,
        "Brake geometry missed an end, a vertical cluster, a centre stop or LOD isolation");
    for (unsigned j=0;j<strip.count;++j) {
        const auto q=strip.sections[j].point;
        require((q.x<=.4f || q.x>=.5f) && std::abs(q.z+2.15f)<.001f,
                "Brake glow escaped the red lens or covered the reverse element");
    }
    require(rearReflectionReach(0.f)==93.f && rearReflectionReach(.5f)==123.75f &&
        rearReflectionReach(1.f)==154.5f,"Tail spill distance should increase by half in any weather");
    for (const float film:{0.f,.25f,.5f,.75f,1.f}) {
        const float reach=rearReflectionReach(film);
        float previous=0.f;
        for (int step=0;step<=100;++step) {
            const float distance=reach-step*(reach/300.f);
            const float fade=rearReflectionFade(distance,reach,1.e6f);
            require(fade>=previous && fade-previous<.016f &&
                std::abs(fade-rearReflectionFade(distance,reach,reach))<.00001f,
                "Rear reflection fade jumped on approach or when the spare slot was filled");
            previous=fade;
        }
        require(previous>.99999f && rearReflectionFade(reach,reach,reach)==0.f &&
            rearReflectionFade(41.f,reach,41.f)==0.f && rearReflectionFade(32.f,reach,41.f)==.5f &&
            rearReflectionFade(23.f,reach,41.f)==1.f,"Rear spill slot handoff is not continuous");
    }
    constexpr float highwayReach=470.f,streetReach=369.f,visibilityDistance=200.f;
    for (const float rainFog:{.024f,.12f,.24f,.56f}) {
        for (const float reach:{streetReach,highwayReach}) {
            const auto day=npcRearIntensity(visibilityDistance,0.f,rainFog,reach,0.f);
            const auto night=npcRearIntensity(visibilityDistance,1.f,rainFog,reach,0.f);
            require(day>.57f && night>day && night==npcRearIntensity(visibilityDistance,1.f,0.f,reach,0.f),
                "NPC tail markers faded below the required near-field range in clear or rainy weather");
            require(npcRearIntensity(visibilityDistance,1.f,rainFog,reach,1.f)>night,
                "A brake lamp must remain brighter than a running lamp");
        }
    }
    require(npcRearIntensity(visibilityDistance,1.f,.93f,highwayReach,0.f)==0.f &&
        npcRearIntensity(78.f,1.f,.93f,streetReach,0.f)>.6f,
        "Sea fog must obscure distant taillights while keeping nearby lamps visible");
    const auto house=scenery::Parcel{{92,12,120},{.6f,0,.8f},{.8f,0,-.6f},9.4f,11.8f};
    const auto lot=scenery::reserveYards(house,3.8f,6.1f);
    const auto front=lot.property.at(0.f,lot.property.depth*.5f)-house.at(0.f,house.depth*.5f);
    const auto back=house.at(0.f,-house.depth*.5f)-lot.property.at(0.f,-lot.property.depth*.5f);
    require(std::abs(rf::dot(front,house.front)-lot.frontDepth)<.001f &&
        std::abs(rf::dot(back,house.front)-lot.backDepth)<.001f &&
        lot.property.width>house.width,
        "Front and back yards must follow the actual footprint and street orientation");
    // Use the real driveway alignment with a controlled patch of terrain.
    // The survey endpoint must stay inside the public sidewalk for routing.
    const auto& layout=cityLayout();
    unsigned checkedHomes=0;
    for (const auto& home:layout.garages()) if (home.residence()) {
        const auto& street=layout.streets()[home.approach.street];
        auto sill=home.at(GarageSite::cottageX,GarageSite::cottageZ+GarageSite::cottageHalfDepth+1.44f);
        const auto along=street.project(sill).along;
        auto foot=street.at(along,home.streetSide*(street.halfWidth+street.vergeWidth(along,home.streetSide)-.24f));
        sill.y=foot.y=.021f;
        const auto direction=rf::normalized(foot-sill);
        const scenery::Parcel path{(sill+foot)*.5f,direction,rf::cross(V3{0,1,0},direction),1.3f,rf::flatDistance(foot,sill)};
        PavingGrid flat{sill.x-16.f,sill.z-16.f,32.f,32.f,2,2,{0,0,0,0}};
        const auto fits=[&](float height) {
            sill.y=height;
            return scenery::fitsResidentialApproach(layout,flat,{{sill,foot},path},home.outward);
        };
        require(fits(.021f) && fits(.30f) && !fits(-.15f) && !fits(path.depth+1.f),
                "Home entrance must admit flat and raised walks and reject buried or unreachable thresholds");
        ++checkedHomes;
    }
    require(checkedHomes>0,"No residential garage access tested");
}

void temporalScaleUnderLoad() {
    using scene_detail::shutterTravel;
    using scene_detail::travelFov;
    const auto gain=[](float speed) {
        return scene_detail::drivingShutterGain(scene_detail::shutterTravel(speed,.20f,0.f,true),0.f);
    };
    require(gain(12.f)==1.f && gain(28.f)>1.65f && gain(28.f)<gain(41.f) &&
            gain(41.f)<gain(66.f) && gain(66.f)==gain(92.f),
            "Driving shutter did not progressively strengthen through motorway speeds");
    {
        gfx::CameraOptics lens;
        const double before=lens.blurRadiusPixels(4100.,8.,1080);
        const double exposure=lens.exposureMultiplier();
        lens.defocusScale=scene_detail::gameDefocusScale;
        require(std::abs(lens.blurRadiusPixels(4100.,8.,1080)/before-.70)<.00001 &&
                lens.exposureMultiplier()==exposure && lens.blurRadiusPixels(8.,8.,1080)==0.,
                "Reduced defocus changed exposure, focus or the requested 70 percent radius");
    }
    const float highSpeed=shutterTravel(78.f,.20f,0.f,true);
    require(highSpeed==1.f && shutterTravel(16.f,.20f,0.f,true)==0.f &&
            shutterTravel(41.f,.20f,0.f,true)==.5f && shutterTravel(78.f,0.f,0.f,true)==0.f &&
            shutterTravel(78.f,.20f,1.f,true)==0.f && shutterTravel(78.f,.20f,0.f,false)==0.f,
            "Speed optics must respect inspection, camera type and disabled blur");
    require(scene_detail::drivingShutterGain(0.f,0.f)==1.f &&
            scene_detail::drivingShutterGain(highSpeed,0.f)>3.3f &&
            scene_detail::drivingShutterGain(.5f,0.f)>2.f &&
            scene_detail::boostShutter(.2f,1.f,.5f,0.f)>.55f &&
            scene_detail::boostShutter(.2f,1.f,1.f,1.f)<=.90f &&
            scene_detail::boostShutter(0.f,1.f,1.f,1.f)==0.f &&
            scene_detail::boostShutter(1.f,0.f,1.f,0.f)==0.f,
            "The road shutter must build at speed and keep NOS bounded and optional");
    require(travelFov(59.f,0.f,false)==59.f &&
            travelFov(59.f,highSpeed,false)<travelFov(55.f,.24f,false) &&
            travelFov(59.f,highSpeed,true)>travelFov(59.f,highSpeed,false),
            "High-speed lens should zoom in smoothly and protect cockpit visibility");
    {
        app::SixtyHzBudget target;
        gfx::Statistics sample{};
        auto run=[&](unsigned count,double ms) {
            float scale=0.f;
            while (count--) {
                sample.gpuTimingFrameId=++sample.frameId;
                sample.gpuMilliseconds=ms;
                scale=target.observe(3840,2160,sample,17.);
            }
            return scale;
        };
        require(target.reset(3840,2160,app::FrameTarget::P2160_60)==1.f && run(1,32.)==1.f,
            "One slow frame caused a resolution change");
        require(run(16,24.)<1.f && run(120,32.)==.5f,"60 Hz controller failed to reduce scale or enforce floor");
        require(run(42,8.)==.5f && run(550,6.)==1.f,"60 Hz recovery did not require sustained headroom");
        require(std::abs(target.reset(3840,2160,app::FrameTarget::P1440_60)-2.f/3.f)<.001f &&
            target.observe(2560,1440,sample,17.)==1.f,"Output resize lost 1440p ceiling");
        sample.gpuTimingFrameId=0;
        float fallbackScale=1.f;
        for (int i=0;i<24;i++) { ++sample.frameId; fallbackScale=target.observe(2560,1440,sample,24.); }
        require(fallbackScale<1.f,"Missing GPU timestamps disabled the 60 Hz frame budget");
    }
    app::MinimalFrameBudget low;
    const auto minimal=graphics(GraphicsPreset::Minimal);
    require(minimal.renderer.anisotropy==4 && minimal.materialDetail==1 && minimal.terrainDetail==1 &&
            minimal.geometry==0 && minimal.renderer.motionBlur==rf::gfx::Quality::Off,
            "Minimal lost nearby detail or enabled the speed shutter");
    require(minimal.renderer.gpuTargetHz==30 && low.reset(1080)==.75f,"Minimal lost its frame budget");
    require(low.observe(1080,225.)==.75f,"An isolated loading stall resized the scene");
    for (int i=0;i<15;++i) require(low.observe(1080,26.)==.75f,"Minimal did not tolerate a spike");
    for (int i=0;i<16;++i) low.observe(1080,45.);
    require(low.observe(1080,35.)==.675f,"Sustained slow frames did not reduce the viewport");
    for (int i=0;i<100;++i) low.observe(1080,55.);
    require(low.observe(1080,42.)==.60f,"Minimal went below its resolution floor");
    for (int i=0;i<400;++i) low.observe(1080,15.);
    require(low.observe(1080,16.)==.75f,"Minimal did not recover when load fell");
    require(low.observe(2160,18.)==.375f && low.observe(720,18.)==1.f,"Minimal ignored display resizing");
    auto settings=minimal.renderer;
    settings.renderScale=.25f;
    require(gfx::resolveSettings(settings,{}).effective.renderScale==.25f,"Engine clipped adaptive resolution");
    settings.gpuTargetHz=0;
    require(gfx::resolveSettings(settings,{}).effective.renderScale==.50f,"Manual scale floor changed");
    settings.gpuProfiling=true;
    settings.renderScale=low.reset(2160);
    require(gfx::resolveSettings(settings,{}).effective.renderScale==.375f,
            "The 4K Minimal trace must retain the 1440 by 810 gameplay viewport");

    app::TemporalScaleBudget budget;
    const auto native=graphics(GraphicsPreset::Max).renderer.renderScale;
    require(native==1.f,"Max must start at native resolution");
    budget.reset(native);
    require(budget.observe(10,8,110.)==1.f && budget.observe(11,8,110.)==1.f,
        "Max must ignore repeated measurements and isolated spikes");
    for (std::uint64_t frame=9;frame<31;++frame)
        require(budget.observe(frame+2,frame,34.)==1.f,"Max reduced resolution before GPU pressure persisted");
    require(budget.observe(33,31,34.)==.95f && budget.observe(34,32,34.)==.95f,
        "Max must reduce resolution by one step and discard old frame timings");
    for (std::uint64_t frame=34;frame<213;++frame)
        require(budget.observe(frame+2,frame,15.)==.95f,"Max restored resolution before the GPU had stable headroom");
    require(budget.observe(215,213,15.)==1.f,"Max must recover up to the requested internal scale");
    budget.reset(native);
    float scale=native;
    for (std::uint64_t frame=1;frame<=200;++frame)
        scale=budget.observe(frame,frame,42.);
    require(scale==.70f,"The automatic quality budget must keep its minimum internal scale");

    using app::MaxScaleMode;
    gfx::Capabilities caps;
    caps.nativeDirect3D12=caps.nvidiaAdapter=caps.hardwareRayTracing=caps.vendorUpscaling=true;
    caps.rayTracingTier=11;
    const auto maximum=graphics(GraphicsPreset::Max).renderer;
    require(!maximum.visibilityBuffer,"Max unexpectedly allocates an unused object picking buffer");
    auto active=maximum;
    const auto mode=app::configureMaxBudget(active,caps,GraphicsPreset::Max,true);
    require(mode==MaxScaleMode::DlssQuality && active.gpuTargetHz==30 && active.gpuProfiling &&
        active.renderScale==1.f,"NVIDIA DXR Max did not retain the requested quality ceiling");
    constexpr auto quality=app::dlssQualityScale;
    require(budget.reset(1.f,mode,3838,2158,12ull<<30)==quality &&
        budget.reset(1.f,mode,3840,2160,6ull<<30)==quality &&
        budget.reset(1.f,mode,3840,2160,24ull<<30)==1.f &&
        budget.reset(1.f,mode,2560,1440,12ull<<30)==1.f,"Max used the wrong opening resolution");
    for (std::uint64_t f=1;f<=120;++f)
        require(budget.observe(f+2,f,f==119?140.:22.,55.)==1.f,
            "CPU stalls or one upload reduced resolution despite ample GPU headroom");
    budget.reset(active.renderScale,mode);
    for (std::uint64_t f=1;f<5;++f)
        require(budget.observe(f+2,f,50.)==1.f,"A short GPU burst selected DLSS");
    require(budget.observe(7,5,50.)==quality && budget.observe(8,6,6.)==quality,
        "DLSS Quality needs one fixed input size and fresh timings after a resize");
    for (std::uint64_t f=8;f<208;++f)
        require(budget.observe(f+2,f,12.)==quality,"Insufficient native headroom resized DLSS");
    for (std::uint64_t f=208;f<267;++f)
        require(budget.observe(f+2,f,5.)==quality,"DLSS exited before sustained headroom");
    for (std::uint64_t f=267;f<=275;++f) scale=budget.observe(f+2,f,5.);
    require(scale==1.f,"Native Max did not return after GPU pressure ended");

    // Replay the reported 15–20 FPS sustained GPU load at 4K with two
    // frames in flight. DLSS must not prevent further savings if needed.
    budget.reset(1.f,mode,3838,2158,12ull<<30);
    for (std::uint64_t f=1;f<=5;++f) scale=budget.observe(f+2,f,36.);
    require(scale==.60f,"Sustained overload at DLSS Quality never switched to temporal fallback");
    for (std::uint64_t f=6;f<=150;++f) scale=budget.observe(f+2,f,67.);
    require(scale==.50f,"RTX recovery went below the temporal floor or never reached it");
    for (std::uint64_t f=151;f<=500;++f) scale=budget.observe(f+2,f,7.);
    require(scale==1.f,"A 4K launch permanently lowered the user's quality ceiling");

    gfx::Statistics fallbackStats;
    fallbackStats.temporalUpscaling=true;
    fallbackStats.gpuMilliseconds=17.;
    budget.reset(1.f,mode,3840,2160,8ull<<30);
    for (unsigned f=1;f<80;++f) {
        fallbackStats.frameId=f+2;
        fallbackStats.gpuTimingFrameId=f;
        scale=budget.observe(fallbackStats,18.);
    }
    require(scale==.75f,"A failed NGX evaluation left the TAA fallback locked to DLSS input sizes");
    auto custom=maximum;
    custom.renderScale=.81f;
    custom.gpuTargetHz=90;
    const auto saved=custom;
    require(app::configureMaxBudget(custom,caps,GraphicsPreset::Custom,true)==MaxScaleMode::Fixed &&
        custom==saved,"Automatic RTX tuning changed custom settings");
    active=maximum;
    require(app::configureMaxBudget(active,caps,GraphicsPreset::Max,false)==MaxScaleMode::Fixed &&
        active==maximum,"The interactive RTX budget leaked into a benchmark");
    caps.vendorUpscaling=false;
    const auto fallback=app::configureMaxBudget(active,caps,GraphicsPreset::Max,true);
    require(fallback==MaxScaleMode::RtxTemporal && active.gpuTargetHz==30,"DXR without DLSS lost its timing budget");
    for (const auto& sample:std::array{std::pair{38.,.85f},std::pair{50.,.75f},std::pair{67.,quality}}) {
        budget.reset(1.f,fallback);
        for (std::uint64_t f=1;f<=5;++f) scale=budget.observe(f+2,f,sample.first);
        require(scale==sample.second,"RTX did not select a useful scale within five measured frames");
        for (std::uint64_t f=6;f<=100;++f)
            require(budget.observe(f+2,5,65.)==scale,"Repeated GPU timing triggered a second cut");
    }
    budget.reset(1.f,fallback);
    for (std::uint64_t f=1;f<=100;++f)
        require(budget.observe(f,0,0.,1000./30.)==1.f,"A paced 30 FPS interval lost detail without timestamps");
    for (std::uint64_t f=101;f<=140;++f) scale=budget.observe(f,0,0.,58.);
    require(scale==quality,"Missing GPU queries prevented recovery or forced extreme scaling");
    for (std::uint64_t f=141;f<=360;++f) scale=budget.observe(f,f-2,14.,48.);
    require(scale==1.f,"Fresh GPU timing did not replace the wall-clock fallback");
    require(budget.reset(1.f,MaxScaleMode::Fixed,3840,2160,8ull<<30)==1.f,
        "The 4K launch policy changed a fixed benchmark");
    for (std::uint64_t f=1;f<=64;++f)
        require(budget.observe(f,f,60.,75.)==1.f,"Fixed benchmarks must not resize under pressure");
    caps.vendorUpscaling=true;
    caps.rayTracingTier=10;
    active=maximum;
    require(app::configureMaxBudget(active,caps,GraphicsPreset::Max,true)==MaxScaleMode::Temporal &&
        active.gpuTargetHz==maximum.gpuTargetHz,"DXR 1.0 triggered the RTX profile");
    caps.rayTracingTier=11;
    caps.nvidiaAdapter=false;
    require(app::configureMaxBudget(active,caps,GraphicsPreset::Max,true)==MaxScaleMode::Temporal,
        "A non-NVIDIA DXR adapter selected the NVIDIA upscaler");
    caps.nativeDirect3D12=false;
    caps.nvidiaAdapter=true;
    require(!app::supportsRtxProfile(caps),"A non-Direct3D 12 adapter was accepted for RTX profiling");
}
void sceneryVisibility() {
    using rf::CullingFrustum;
    constexpr V3 eye{},forward{0,0,1};
    const auto projection=rf::cameraVisibilityMatrix(eye,forward,90.f,1.f,.05f,100.f);
    const CullingFrustum guard(projection);
    const CullingFrustum screen(rf::cameraVisibilityMatrix(eye,forward,90.f,1.f,.05f,100.f,1.f));
    const rf::VisibilityBounds margin{{22,0,20},{.2f,.2f,.2f}};
    require(guard.intersects(margin) && !screen.intersects(margin) &&
        guard.intersects({{24.5f,0,20},{.7f,.5f,.5f}}) &&
        !guard.intersects({{25.5f,0,20},{.2f,.2f,.2f}}) &&
        !guard.intersects({{0,0,-12},{1,1,1}}),
        "The camera prefetch margin failed to cover 20 percent of the viewport extent");
    const int mask=guard.clip({{0,0,20},{2,2,2}});
    require(mask==0 && guard.clip({{0,0,20},{1,1,1}},mask)==0,
        "A contained visibility node did not pass its plane mask on to its children");

    OcclusionGrid occlusion(projection);
    occlusion.add({{-7,-6,12},{14,0,0},{0,12,0},{0,0,-1}},eye,100.f);
    require(occlusion.hides({{0,0,24},{1,1,1}}) &&
        !occlusion.hides({{0,0,8},{1,1,1}}) &&
        !occlusion.hides({{12,0,24},{3,2,1}}) &&
        !occlusion.hides({{0,0,4},{1,1,4}}),
        "A solid facade failed to hide rear geometry or clipped a partly visible box");
    OcclusionGrid turned(rf::cameraVisibilityMatrix(eye,{1,0,0},90.f,1.f,.05f,100.f));
    turned.add({{-7,-6,12},{14,0,0},{0,12,0},{0,0,-1}},eye,100.f);
    require(!turned.hides({{24,0,0},{1,1,1}}),"A camera turn left an occluder in the viewport");

    OcclusionGrid diagonal(projection);
    diagonal.add({{-8,-10,8},{28,0,42},{0,20,0},{.832f,0,-.555f}},eye,100.f);
    require(diagonal.hides({{-3,0,20},{1,1,1}}) &&
        !diagonal.hides({{4,0,20},{1,1,1}}) &&
        !diagonal.hides({{-3,12,20},{1,9,1}}),
        "A diagonal façade must hide its own rear cells while preserving near-side and exposed geometry");

    gfx::Camera camera;
    camera.position={0,2,0};
    camera.direction=forward;
    camera.fovDegrees=60.f;
    camera.farPlane=500.f;
    for (const float ratio:{4.f/3.f,16.f/9.f,32.f/9.f}) {
        const scene_detail::ViewBounds view(camera,ratio);
        const auto textureGuard=view.textureGuard(camera,ratio,scene_detail::buildingTextureReach);
        const float side=std::min(std::atan(view.horizontal)+30.f*rf::pi/180.f,89.5f*rf::pi/180.f);
        const auto at=[&](float angle,float distance) {
            return rf::VisibilityBounds{camera.position+
                V3{distance*std::sin(angle),0.f,distance*std::cos(angle)},{.01f,.01f,.01f}};
        };
        const float reach=scene_detail::buildingTextureReach;
        require(textureGuard.intersects(at(side-.009f,reach-2.f)) &&
            textureGuard.intersects(at(-side+.009f,reach-2.f)) &&
            textureGuard.intersects(at(0.f,reach-2.f)) &&
            !textureGuard.intersects(at(side+.009f,900.f)) &&
            !textureGuard.intersects(at(0.f,reach+10.f)) &&
            !textureGuard.intersects({{0.f,604.f,900.f},{1.f,1.f,1.f}}) &&
            !view.frustum.intersects(at(0.f,1499.f)),
            "City texture read-ahead failed its range or widened the rendered camera");
    }
    constexpr int ultra=4096,low=256;
    using scene_detail::buildingTextureEdge;
    using scene_detail::textureDetailScale;
    const auto hd=textureDetailScale(70.f,1080),uhd=textureDetailScale(70.f,2160);
    require(buildingTextureEdge(18.f,ultra,hd)==ultra &&
        buildingTextureEdge(80.f,ultra,hd)==1024 &&
        buildingTextureEdge(80.f,ultra,uhd)==2048 &&
        buildingTextureEdge(1000.f,ultra,uhd)==128 &&
        buildingTextureEdge(40.f,low,hd)==low &&
        scene_detail::buildingStreetDistanceSquared({5.f,1.f,0.f},{{0.f,142.f,0.f},{1.f,4.f,1.f}})==16.f,
        "Building textures must resolve up to the preset limit on close facades and roofs");
    using scene_detail::architectureDetailRange;
    using scene_detail::roadsideDetailRange;
    require(architectureDetailRange(0)<architectureDetailRange(1) &&
        architectureDetailRange(2)==145.f && architectureDetailRange(3)==145.f &&
        roadsideDetailRange(RoadsideLod::Bench,0)<roadsideDetailRange(RoadsideLod::Bench,3) &&
        roadsideDetailRange(RoadsideLod::Bin,0)<roadsideDetailRange(RoadsideLod::Bench,0) &&
        roadsideDetailRange(RoadsideLod::Mast,3)==215.f,
        "Roadside and facade detail distances must retain their preset and object ordering");
    {
        const std::array path{V3{0,2,0},V3{560,8,90},V3{110,2,120}};
        const scene_detail::ForecastBounds corridor(path,38.f);
        require(corridor.overlaps({616,50,100},{18,1,1}) && !corridor.overlaps({660,0,20},{4,8,12}) &&
            corridor.overlaps({20,0,-42},{1,1,4}),"Forecast broad phase dropped a bend or a wide tile");
        WorldArt art;
        art.roadsideSigns.emplace_back();
        StaticBatch part{};
        part.roadsideSign=0u;
        require(!scene_detail::distantCityBatch(art,part) &&
            scene_detail::streetFurnitureRange(68.f,2160)>scene_detail::streetFurnitureRange(68.f,1080),
            "Subpixel street props must respect output resolution");
        art.roadsideSigns[0].supportsHighwayPanel=true;
        require(scene_detail::distantCityBatch(art,part),"Motorway panel support was culled before its panel");
        part.roadsideSign=~0u;
        part.roadMarking=true;
        require(!scene_detail::distantCityBatch(art,part),"Unresolved city paint survived distant filtering");
        part.motorwayPaint=true;
        require(scene_detail::distantCityBatch(art,part),"Motorway lane paint must preserve long approaches");
    }
    gfx::Material dryPaving{{.64f,.60f,.53f,1.f}};
    dryPaving.wetness=.70f;
    auto wetPaving=dryPaving;
    scene_detail::WetSurfaceFilm(0.f,0.f).coatPaving(dryPaving,StreetReflections::Off,true,12.f);
    scene_detail::WetSurfaceFilm(.81f,0.f).coatPaving(wetPaving,StreetReflections::Off,true,12.f);
    require(wetPaving.albedo.r<dryPaving.albedo.r && wetPaving.roughness<dryPaving.roughness &&
        wetPaving.clearcoat==0.f && wetPaving.indirectSpecular==0.f,
        "Wet paving must render as damp with reflection passes disabled");
    gfx::Material dryAsphalt;
    dryAsphalt.wetness=.91f;
    dryAsphalt.clearcoatRoughness=.39f;
    auto flooded=dryAsphalt;
    scene_detail::WetSurfaceFilm(0.f,0.f).coatAsphalt(dryAsphalt,StreetReflections::Hybrid,1.f,16.f);
    scene_detail::WetSurfaceFilm(.93f,.84f).coatAsphalt(flooded,StreetReflections::Hybrid,1.f,16.f);
    require(dryAsphalt.wetness==0.f && flooded.surfaceWaterFilm && flooded.wetness>.70f &&
        flooded.clearcoatRoughness<dryAsphalt.clearcoatRoughness && flooded.indirectSpecular>dryAsphalt.indirectSpecular &&
        flooded.indirectSpecular<=1.f,
        "Rain must keep a separate continuous water coat while dry pavement stays rough");
    gfx::Material dryMax;
    dryMax.wetness=.91f;
    dryMax.detail={36.f,.13f,.24f,.27f};
    auto wetMax=dryMax,wetHigh=dryMax;
    scene_detail::WetSurfaceFilm(0.f,0.f,true).coatAsphalt(dryMax,StreetReflections::Hybrid,1.f,16.f);
    scene_detail::WetSurfaceFilm(.93f,.84f,true).coatAsphalt(wetMax,StreetReflections::Hybrid,1.f,16.f);
    scene_detail::WetSurfaceFilm(.93f,.84f).coatAsphalt(wetHigh,StreetReflections::Hybrid,1.f,16.f);
    require(dryMax.wetness==0.f && dryMax.clearcoat==0.f && wetMax.wetness>.7f && wetMax.wetness<=1.f &&
        wetMax.detail.relief>wetHigh.detail.relief && wetMax.detail.roughness>wetHigh.detail.roughness &&
        wetMax.detail.relief<dryMax.detail.relief && wetMax.normalScale>wetHigh.normalScale,
        "Max wet roads must retain aggregate relief under a bounded water film");
    constexpr float aspect=16.f/9.f;
    const gfx::Camera lampCamera{{0.f,1.3f,0.f},{0.f,0.f,1.f},60.f,.08f,std::nullopt};
    const scene_detail::ViewBounds guarded(lampCamera,aspect);
    const V3 overhead{0.f,13.f,6.f};
    const auto lamp=gfx::spotLightLumens(overhead,{0,-1,.3f},1800.f,40.f,.4f,.9f);
    require(!guarded.frustum.intersects({overhead,{.25f,.25f,.25f}}) &&
        guarded.frustum.intersects(scene_detail::streetLampBounds(lamp)),
        "A lamp above the viewport must still light the visible road");
    require(scene_detail::lightDistanceSquared({5.f,1.f,7.f},{0.f,1.f,4.f})==34.f &&
        scene_detail::lightDistanceSquared({5.f,140.f,7.f},{0.f,1.f,4.f})==34.f &&
        scene_detail::lightBoundsDistanceSquared({5.f,140.f,0.f},{{0.f,1.f,0.f},{1.f,1.f,1.f}})==16.f,
        "Street light activation changed with elevation");
    {
        rf::Jobs jobs(2);
        scene_detail::CityPreparation prep;
        using Selection=scene_detail::CityPreparation::Selection;
        const auto owner=std::this_thread::get_id();
        for (unsigned i=0;i<53u;++i) prep.work.push_back({i,{7,19},i%3u==0u,true});
        const auto classify=[](const auto& task,Selection& out) {
            if (task.shadow) out.props.push_back({task.index,true});
            for (unsigned i=0;i<task.index%7u;++i)
                out.candidates.push_back({task.index*8u+i,0,0,0,true,task.reflection,false,false,false,false});
        };
        unsigned emitted=0;
        const auto verify=[&](const Selection& out) {
            require(owner==std::this_thread::get_id() && out.candidates.size()==emitted%7u &&
                out.props.size()==unsigned(emitted%3u==0u),"City results lost tree order or owner thread");
            unsigned first=emitted*8u;
            for (const auto& c:out.candidates)
                require(c.index==first++ && c.reflected,"City culling changed batch order or mirror eligibility");
            ++emitted;
        };
        const auto lanes=prep.dispatch(jobs,classify,verify);
        require(emitted==prep.work.size() && lanes==std::min(3u,rf::availableHardwareThreads()),
            "Large BVH traversal did not schedule every branch across the available workers");
        prep.work.resize(3);
        emitted=0;
        require(prep.dispatch(jobs,classify,verify)==1 && emitted==3u,
            "Small city view should reuse scratch without stale draws or worker jobs");
    }
    const auto lowSun=rf::normalized(V3{.96f,.28f,0});
    const auto highSun=rf::normalized(V3{.2f,.98f,0});
    const rf::VisibilityBounds tower{{245.f,50.f,45.f},{8.f,50.f,8.f}};
    const CullingFrustum cityCamera(rf::cameraVisibilityMatrix(camera.position,forward,60.f,aspect,
        camera.nearPlane,camera.farPlane));
    const scene_detail::CityShadowView highQuality(camera,aspect,lowSun,195.f,0.f,0.f);
    require(!cityCamera.intersects(tower) && highQuality.intersects(tower) &&
        highQuality.intersects({tower.center,tower.halfExtent+V3{4,3,4}}) &&
        !scene_detail::CityShadowView(camera,aspect,highSun,195.f,0.f,0.f).intersects(tower) &&
        !scene_detail::CityShadowView(camera,aspect,lowSun,78.f,0.f,0.f).intersects(tower),
        "Tall off-camera buildings must cast low-sun shadows onto visible streets within the shadow range");
    const rf::VisibilityBounds overpass{{92.f,12.f,52.f},{7.f,1.f,6.f}};
    require(!cityCamera.intersects(overpass) && highQuality.intersects(overpass) &&
        !scene_detail::CityShadowView(camera,aspect,highSun,195.f,0.f,0.f).intersects(overpass) &&
        scene_detail::structuralLayer(SceneryLayer::Infrastructure) &&
        scene_detail::structuralLayer(SceneryLayer::Main) && !scene_detail::structuralLayer(SceneryLayer::CloseDetail),
        "Off-screen spans must shade the street at a low sun angle without extending the clutter pass");
    const rf::VisibilityBounds approaching{{100.f,40.f,185.f},{1.f,30.f,1.f}};
    require(!scene_detail::CityShadowView(camera,aspect,lowSun,150.f,0.f,0.f).intersects(approaching) &&
        scene_detail::CityShadowView(camera,aspect,lowSun,150.f,26.f,0.f).intersects(approaching),
        "The driving shadow receiver margin must stage the caster before it enters the map range");
    const auto diagonalSun=rf::normalized(V3{.87f,.21f,.54f});
    const rf::VisibilityBounds besideView{{-340.f,31.f,275.f},{5.f,29.f,5.f}};
    require(!scene_detail::CityShadowView(camera,aspect,diagonalSun,195.f,0.f,0.f).intersects(besideView),
        "A caster outside the receiver must not qualify through unrelated points on its sun sweep");
}
void geometry() {
    const OpenWorld world;
    const auto& city=cityLayout();
    for (const auto venue:seriesVenues) {
        const auto& track=world.track(venue);
        const auto streets=city.route(venue);
        // The River series visits many new islands. Bound the course by its
        // surveyed street length plus the circular distance reserved for each.
        float routeBudget=0.f;
        for (std::size_t k=0;k<streets.size();++k) {
            const auto& junction=city.junctions()[streets[k]];
            routeBudget+=city.streetBetween(streets[k],streets[(k+1)%streets.size()]).length;
            if (junction.islandRadius>0.f) routeBudget+=junction.circulatingRadius()*rf::pi;
        }
        require(track.length()>1900.f && track.length()<routeBudget+.5f && track.gateCount()==int(streets.size()),
            "A race lost its route or a street checkpoint");
        for (std::size_t i=0;i<streets.size();++i) {
            const auto& street=city.streetBetween(streets[i],streets[(i+1)%streets.size()]);
            const auto gate=track.at(track.gateDistance(int(i)));
            const auto road=street.project(gate.position);
            require(std::abs(road.offset)<.03f &&
                std::abs(rf::dot(gate.tangent,rf::normalized(street.tangent(road.along))))>.998f,
                "A race gate is out of line with its street");
        }
        for (float s=0;s<track.length();s+=5.39f) {
            const auto point=track.at(s);
            for (float side:{-2.2f,0.f,2.2f}) {
                const auto p=track.lane(s,side);
                const auto hit=track.project(p);
                require(city.roadClearance(p)<-.30f && std::abs(p.y-world.elevation(p.x,p.z))<.0002f,
                    "The racing lanes leave the paved road or disagree with open world terrain");
                if (std::abs(point.curvature)<.01f)
                    require(std::abs(track.gap(s,hit.s))<.82f && std::abs(hit.offset-side)<.10f,
                        "Straight lane projection drifted");
            }
        }
        for (float s:{-32.f,-24.f,-16.f,-8.f}) {
            for (float lane:{-2.17f,2.17f}) {
                const auto p=track.lane(s,lane);
                require(city.roadClearance(p)<-1.f && std::abs(track.curvatureAt(s))<.001f,
                    "A grid position is in a corner or on the curb");
            }
        }
        require(!track.turns().empty(),"Course has no upcoming turn cues");
        const auto first=track.turns().front();
        const auto forward=track.nextTurn(first.apex,20.f),reverse=track.nextTurn(first.apex,20.f,true);
        require(forward && reverse && forward->distance==0.f && reverse->distance==0.f &&
            std::abs(forward->curvature+reverse->curvature)<1e-6f,"Turn cue did not reverse with direction");
        require(std::abs(track.gap(track.length()-2.5f,1.5f)-4.f)<.01f,"Start-line wrap");
    }
}
void terrainResponses() {
    const auto& city=cityLayout();
    const Track orchard(Venue::Orchard);
    for (float offset:{-4.f,-1.f,0.f,1.f,4.f}) {
        require(std::abs(orchard.lane(orchard.length()-.003f,offset).y-orchard.lane(.003f,offset).y)<.01f,
            "Road profile jumps at the lap seam");
    }
    const auto road=std::find_if(city.streets().begin(),city.streets().end(),[](const CityStreet& s) {
        return s.kind==StreetKind::Orchard && s.length>45.f;
    });
    const auto p=road->at(road->length*.5f,road->halfWidth+.73f);
    const auto middle=road->at(road->length*.5f);
    const auto shoulder=city.ground(p.x,p.z).material,asphalt=city.ground(middle.x,middle.z).material;
    require(asphalt.surface==Surface::Asphalt && shoulder.surface==Surface::Gravel &&
        shoulder.roughness>asphalt.roughness && shoulder.rolling>asphalt.rolling && shoulder.grip<asphalt.grip,
        "Paved streets and loose shoulders lost their separate contact behavior");
    const auto& bank=city.streetBetween(183,184);
    const float s=bank.length*.49f;
    const auto groundAt=[&](float offset) {
        const auto point=bank.at(s,offset);
        return city.ground(point.x,point.z,true);
    };
    const auto apex=groundAt(0.f),inside=groundAt(-4.f),outside=groundAt(4.f);
    require(apex.material.surface==Surface::Asphalt && apex.normal.y>.99f &&
        outside.height-inside.height>.30f && rf::dot(apex.normal,bank.lateral(s))<-.038f,
        "Orchard's bank did not reach the driving surface");
    const auto lip=groundAt(bank.halfWidth+.015f),kerb=groundAt(bank.halfWidth+.48f);
    const auto runoff=groundAt(bank.halfWidth+2.4f);
    require(kerb.material.surface==Surface::Kerb && kerb.height-lip.height>.055f &&
        runoff.material.surface==Surface::Concrete && runoff.material.loose<.02f,
        "Orchard's raised kerb and paved runoff lost their tire contact surfaces");
    const auto pool=std::find_if(city.pools().begin(),city.pools().end(),[&](const CityPool& pool) {
        const V3 outside=pool.position+pool.side*(pool.width+.25f);
        return pool.depth>.009f && pool.width>.85f && city.ground(pool.position.x,pool.position.z).material.waterDepth>.009f &&
            city.ground(outside.x,outside.z).material.waterDepth<.0015f;
    });
    require(pool!=city.pools().end(),"No deep puddle has a matching tire-contact footprint");
    const auto play=[&](V3 wheelPosition) {
        jsd::PhysicsWorld world(V3{0,-9.80665f,0},1);
        const auto type=CarClass::Boss302;
        Vehicle car(world,type,{},carSpec(type).color,8.f);
        const auto forward=rf::normalized(V3{pool->forward.x,0,pool->forward.z});
        const auto right=rf::cross({0,1,0},forward);
        V3 spawn=wheelPosition-forward*car.localWheel(1).z-right*car.localWheel(1).x;
        spawn.y=city.elevation(spawn.x,spawn.z);
        car.place(world,spawn,forward);
        world.velocity(car.body,forward*43.f);
        car.finishTick(world);
        for (unsigned i=0;i<car.wheels.size();++i) car.wheels[i].omega=43.f/car.spec().radius(i<2);
        for (int i=0;i<20;++i) {
            world.clearForces(car.body);
            car.apply(world,city,{},1.f/120.f);
        }
        return car.wheels[1];
    };
    const auto intoPool=play(pool->position),besidePool=play(pool->position+pool->side*(pool->width+.25f));
    require(intoPool.grounded && besidePool.grounded && intoPool.surface.waterDepth>besidePool.surface.waterDepth+.004f &&
        intoPool.hydroplaning>besidePool.hydroplaning+.18f && intoPool.gripLimit<besidePool.gripLimit*.90f,
        "A wheel hitting standing water did not lose enough grip");
    require(intoPool.normalLoad>0.f && intoPool.deflection>.003f && intoPool.deflection<.042f,
        "Loaded tire compliance was lost");
}
void worldConnections() {
    const OpenWorld world;
    const auto& city=cityLayout();
    for (const auto& pin:world.waypoints()) {
        const auto arrival=world.travelArrival(pin);
        if (pin.ramp) {
            require(!arrival,"Hidden legacy ramps should remain route-only");
            continue;
        }
        require(bool(arrival),"A map pin has no arrival");
        const auto& [p,forward]=*arrival;
        const auto surface=city.ground(p.x,p.z,true);
        require(std::abs(rf::length(forward)-1.f)<.01f && std::abs(surface.height-p.y)<.15f &&
                surface.normal.y>.88f && surface.material.surface!=Surface::Grass &&
                city.islandClearance(p)>2.5f && rf::flatDistance(p,pin.position)<14.f,
                "Fast travel did not land near the destination on level pavement");
        if (pin.event) require(world.nearbyEvent(p)==pin.event,"Fast travel missed the race ring");
        if (pin.fuel) require(std::ranges::any_of(city.fuelSites(),[&](const FuelSite& site) {
            return site.name==pin.name && site.parked(p) && rf::dot(site.heading(),forward)>.99f;
        }),"Fast travel selected the wrong fuel bay or heading");
        if (pin.garage) require(std::ranges::any_of(city.garages(),[&](const GarageSite& garage) {
            return garage.label()==pin.name && garage.parked(p) && rf::dot(garage.outward,forward)>.99f;
        }),"Fast travel selected the wrong garage branch or heading");
    }
    const auto custom=world.roadWaypoint(city.facility(Facility::Safehouse).door);
    require(world.travelArrival(custom).has_value(),"A hand-placed road pin has no arrival");
    for (const auto& event:world.events()) {
        require(world.nearbyEvent(event.position)==event.venue &&
            !world.nearbyEvent(event.position+V3{0,7.f,0}) &&
            !world.nearbyEvent(event.position+V3{0,0,27.f}),"The race has an invalid approach zone");
        const auto entry=[&](unsigned rank,unsigned level,float speed=0.f) {
            const auto prompt=raceRing(world,event.position,{speed,0,0},rank,level);
            require(prompt && prompt->venue==event.venue,"Race ring lost its event panel");
            return prompt->action;
        };
        const auto& info=trackInfo(event.venue);
        const auto level=raceRequiredLevel(event.venue);
        // Sample the painted edge with a typical vehicle-centre height as
        // well as the ground-level spawn. The gate can be approached sideways.
        for (unsigned side=0;side<8;++side) {
            const float angle=float(side)*rf::pi*.25f;
            const auto point=event.position+V3{5.26f*std::cos(angle),.8f,5.26f*std::sin(angle)};
            const auto prompt=raceRing(world,point,{},info.minimumClass,level);
            require(prompt && prompt->venue==event.venue && prompt->action==RingAction::Ready,
                    "Event prompt disappeared inside the painted ring");
        }
        require(!raceRing(world,event.position+V3{0,7.f,0},{},info.minimumClass,level),
                "Race ring leaked onto another road deck");
        require(entry(info.minimumClass,level,OpenWorld::entrySpeed)==RingAction::Ready &&
                entry(info.maximumClass,level,OpenWorld::entrySpeed+.01f)==RingAction::SlowDown,
                "Race ring speed and eligibility disagree");
        if (level>1u) require(entry(info.minimumClass,level-1u)==RingAction::LevelLocked,"Hidden driver restriction");
        for (unsigned rank=1;rank<=maximumRaceClass;++rank) {
            if (raceAllows(event.venue,rank)) continue;
            require(entry(rank,level)==RingAction::ClassLocked,"Hidden car restriction");
            if (level>1u) require(entry(rank,level-1u)==RingAction::BothLocked,"Hidden class and level restrictions");
        }
        const auto& course=world.track(event.venue);
        const auto approach=course.at(-10.f);
        if (northstarRace(event.venue)) {
            const auto paving=city.paving(event.position.x,event.position.z);
            require(paving.street && paving.street->name==northstar::loop && paving.road<-2.5f &&
                northstar::pavementEdge(approach.position)<-9.f,
                "Northstar event needs a public arrival lane and a grid on the main straight");
            continue;
        }
        if (airportRace(event.venue)) {
            const auto paving=city.paving(event.position.x,event.position.z);
            require(paving.street==&city.streets()[city.airportEventLane()] && paving.road<-2.5f &&
                airport::pavementAt(approach.position)==airport::Pavement::Asphalt,
                "An airport event lacks its public staging lane or airfield grid");
            continue;
        }
        if (course.motorway() && !course.mixedCourse()) {
            const auto paving=city.paving(event.position.x,event.position.z);
            require(paving.street && paving.street->rampDirection>0 && paving.road<-1.f &&
                city.highway().contact(approach.position+V3{0,.23f,0},.20f),
                "A motorway event is missing its surface meetup or its elevated grid");
            continue;
        }
        const auto [start,heading]=world.recoveryPoint(approach.position,approach.tangent);
        require(rf::distance(start,event.position)<.001f && rf::dot(heading,event.forward)>.999f &&
            city.roadClearance(start)<-2.5f,
            "A race launch does not line up with its open world street");
    }
    const auto deck=std::find_if(city.streets().begin(),city.streets().end(),[](const CityStreet& s) {
        return s.kind==StreetKind::Bridge && s.length>85.f;
    });
    require(deck!=city.streets().end(),"No full river bridge");
    auto spawn=deck->at(4.f);
    spawn.y=world.elevation(spawn.x,spawn.z);
    Race drive(world,CarClass::Boss302,{},spawn,deck->direction);
    auto& car=drive.racers.front().vehicle;
    bool crossedWater=false;
    for (unsigned i=0;i<2300;++i) {
        const auto p=car.state.position;
        const float s=rf::clamp(rf::dot(p-deck->start,deck->direction),0.f,deck->length);
        if (s>deck->length-9.f) break;
        crossedWater|=city.waterDistance(p.x,p.z)<-10.f;
        const auto local=rf::transformPoint(rf::inverse(car.pose(1.f)),deck->at(s+11.f));
        const float angle=std::atan2(2.f*car.spec().wheelbase*local.x,std::max(5.f,local.x*local.x+local.z*local.z));
        const float speed=car.longitudinalSpeed();
        drive.tick(1.f/120.f,{rf::clamp((14.f-speed)/6.f),rf::clamp((speed-14.f)/6.f),
            rf::clamp((angle-car.state.angularVelocity.y*.08f)/car.steerRange(),-1.f,1.f)});
    }
    require(crossedWater && car.speed>7.f && drive.racers.front().recoveries==0 &&
        rf::flatDistance(car.state.position,deck->at(deck->length))<13.f,"A bridge does not support a driveable river crossing");
}
void waterfrontRecovery() {
    const OpenWorld map;
    const auto& city=cityLayout();
    V3 river{};
    for (std::size_t i=1;i+1<city.river().size();++i) {
        const auto& station=city.river()[i];
        // The channel extends beyond the drivable boundary. Exercise a deck on the playable river.
        if (station.position.z>city.bounds().hi.z-300.f) continue;
        if (!city.waterAt(station.position.x,station.position.z) || city.roadClearance(station.position)<12.f) continue;
        river=station.position;
        break;
    }
    V3 lake{};
    for (const auto point:city.lake()) lake+=point;
    lake=lake/float(city.lake().size());
    require(city.waterAt(river.x,river.z) && city.waterAt(lake.x,lake.z),"The rendered river and lake have no water footprint");
    const auto [spawn,forward]=city.recoveryPoint(river);
    Race drive(map,CarClass::Boss302,{},spawn,forward);
    auto& car=drive.racers.front().vehicle;
    unsigned resets=0;
    for (const auto water:{river,lake}) {
        auto incoming=water;
        incoming.y=CityLayout::waterLevel+.50f;
        car.place(drive.world(),incoming,forward);
        const float fuel=car.fuel;
        drive.tick(1.f/120.f,{});
        const auto expected=city.closestStreetRecovery(water,forward).first;
        const auto landed=car.state.position;
        require(drive.waterRecoveries()==++resets && drive.racers.front().recoveries==resets &&
            city.roadClearance(landed)<-1.f && rf::flatDistance(landed,expected)<.12f && car.speed<.01f &&
            std::abs(car.fuel-fuel)<.001f,
            "The car did not return to the nearest legal lane as soon as it reached open water");
    }

    {
        const auto [shore,normal]=city.closestStreetRecovery(river,forward);
        const auto& road=city.streets()[city.nearestRoad(shore,true).street];
        const auto desired=road.travelDirection()?normal:normal*(-1.f);
        const std::array route{shore,shore+desired*14.f};
        car.place(drive.world(),{river.x,CityLayout::waterLevel+.50f,river.z},normal);
        car.damage.tires[2]=.57f;
        drive.tick(1.f/120.f,{},false,route);
        require(drive.waterRecoveries()==++resets && rf::dot(desired,rf::transformVector(car.pose(1.f),{0,0,1}))>.7f &&
            car.damage.tires[2]>=.57f,"Automatic water recovery ignored guidance or serviced the tires");
    }

    PromenadeGround deck;
    const float low=CityLayout::waterLevel+2.f;
    deck.addQuad({river.x-4.f,low,river.z-7.f},{river.x-4.f,low+.70f,river.z+7.f},
        {river.x+4.f,low+.70f,river.z+7.f},{river.x+4.f,low,river.z-7.f});
    const auto top=deck.top(river.x,river.z);
    require(top && std::abs(top->height-low-.35f)<.001f && top->normal.y>.99f && top->normal.z<-.035f,
        "The promenade height and slope disagree with its triangles");
    drive.addPromenade(deck);
    const auto hit=drive.world().rayCast({river.x,low+4.f,river.z},{river.x,low-1.f,river.z});
    require(hit && std::abs(hit->position.y-top->height)<.002f,"The promenade deck does not also block the chassis");
    car.place(drive.world(),{river.x,top->height,river.z},{0,0,1});
    drive.setWeather({Weather::Showers,0.,12.f,.80f,.48f,.1f,.91f});
    for (int i=0;i<60;++i) drive.tick(1.f/120.f,{0.f,.74f});
    require(drive.waterRecoveries()==resets && std::all_of(car.wheels.begin(),car.wheels.end(),[](const Wheel& wheel) {
        return wheel.grounded && wheel.surface.surface==Surface::WetConcrete;
    }),"The sloped promenade lost tire support or flooded a car on the deck");
}
void waypointRouting() {
    const OpenWorld world;
    const auto& city=cityLayout();
    const auto& garage=city.garage();
    const auto& canal=city.streets()[garage.approach.street];
    const V3 start=canal.at(38.f);
    const auto marker=world.roadWaypoint(canal.at(72.f,3.1f));
    require(marker.road.street==garage.approach.street && std::abs(marker.road.along-72.f)<.01f &&
        marker.name==canal.name,"map pins do not snap to the selected street");
    Navigation route;
    route.select(city,start,marker);
    require(route.path().size()>2 && std::abs(route.remaining()-34.f)<.01f && !route.cue().turn &&
        rf::dot(route.cue().incoming,canal.direction)>.98f,"a destination on the same street uses the wrong path");
    const auto plannedRevision=route.revision();
    const std::vector<RouteMark> anchors(route.marks().begin(),route.marks().end());
    for (int i=1;i<=20;++i) {
        const float distance=.73f*float(i);
        route.update(city,canal.at(38.f+distance,canal.laneCenter(true,0)+.2f*std::sin(float(i))));
        require(route.revision()==plannedRevision && route.marks().size()==anchors.size() &&
            std::abs(route.progress()-distance)<.015f,"tracking a route rebuilt its stationary arrows");
        for (unsigned m=0;m<anchors.size();++m) {
            require(rf::distance(anchors[m].position,route.marks()[m].position)<.0001f &&
                rf::distance(anchors[m].heading,route.marks()[m].heading)<.0001f,"a waypoint arrow moved with the car");
        }
    }
    route.update(city,canal.at(55.f));
    require(std::abs(route.remaining()-17.f)<.01f,"the remaining route did not advance");
    route.update(city,marker.position);
    require(route.arrived() && route.path().empty(),"arriving did not end route guidance");
    route.update(city,canal.at(24.f));
    require(!route.target(),"guidance stayed active after leaving the destination");

    const auto& north=city.streetBetween(65,66);
    const auto crossRiver=world.roadWaypoint(north.at(north.length*.55f));
    route.select(city,start,crossRiver);
    bool crossed=false,markedIntersection=false;
    for (std::size_t i=1;i<route.path().size();++i) {
        const auto a=route.path()[i-1],b=route.path()[i];
        const auto p=rf::mix(a,b,.5f);
        require(rf::flatDistance(a,b)<3.3f && city.roadClearance(p)<.01f,"guidance left the pavement or broke at a junction");
        crossed|=city.waterDistance(p.x,p.z)<-8.f;
    }
    for (const auto& mark:route.marks()) {
        markedIntersection|=std::any_of(city.junctions().begin(),city.junctions().end(),[&](const CityJunction& node) {
            return node.streets.size()>=3 && rf::flatDistance(mark.position,node.position)<node.radius*.80f;
        });
    }
    const auto revision=route.revision(), count=route.marks().size();
    for (int i=0;i<240;++i) route.update(city,start);
    require(markedIntersection && count>5 && route.marks().size()==count && route.revision()==revision,
        "lane markings did not survive a stop or cross an intersection");
    require(crossed && route.cue().turn && route.remaining()>120.f,"a cross-city route did not use a river crossing");
    require(route.remaining()>route.cue().distance+25.f &&
        std::abs(route.remaining()-(route.stations().back()-route.progress()))<.05f,
        "Destination distance ended at the next intersection instead of following the full route");
    auto drive=route;
    for (std::size_t i=1;i+8<route.plannedPath().size();++i) {
        drive.update(city,route.plannedPath()[i]+V3{0,.41f,0});
        require(drive.revision()==revision && std::abs(drive.progress()-route.stations()[i])<1.1f,
            "driving through an intersection shifted the planned guide");
    }
    const auto fork=city.streetBetween(5,39).at(37.f);
    route.update(city,fork);
    require(!route.path().empty() && rf::flatDistance(route.path().front(),fork)<2.1f,
        "a wrong turn did not route from the new street");
    route.select(city,start,world.waypoints().front());
    require(route.path().size()>=3 && rf::flatDistance(route.path().back(),garage.stall())<.1f &&
        route.cue().turn,"garage route must extend from the road into the bay");
    route.update(city,garage.at(0.f,garage.apron+3.3f));
    require(route.path().size()>=2 && !route.cue().turn && rf::dot(route.cue().incoming,garage.outward)<-.99f,
        "the route sent a car lined up with the garage back to the road center");
    require(!garage.parked(garage.door) && garage.parked(garage.stall()) &&
        !garage.parked(garage.stall()+V3{0,5.5f,0}) &&
        city.ground(garage.stall().x,garage.stall().z,true).material.surface==Surface::Concrete,
        "the workshop's parking and pavement do not agree");
}

void motorwayRoutingGraph() {
    const auto& city=cityLayout();
    const auto& highway=city.highway();
    const auto& sections=highway.sections();
    const auto start=city.streets()[city.garage().approach.street].at(38.f);
    std::vector<std::array<bool,2>> verified(sections.size());
    for (unsigned index=0;index<sections.size();++index) {
        const auto& ramp=sections[index];
        if (ramp.mainline() || ramp.connector() || ramp.entrance) continue;
        auto& checked=verified.at(ramp.mergeHighway)[ramp.mergeSide>0.f];
        if (checked) continue;
        checked=true;
        const RoadPoint exitArm{ramp.street,ramp.approach*.60f};
        const Waypoint destination{ramp.name,exitArm,city.roadPosition(exitArm)};
        Navigation route;
        route.select(city,start,destination);
        const auto path=route.path();
        require(!route.unavailable() && path.size()>20 && rf::flatDistance(path.back(),destination.position)<.1f,
            "A surface origin cannot legally reach the one-way exit arm");
        bool motorway=false,exit=false;
        for (std::size_t edge=1;edge<path.size();++edge) {
            const auto middle=rf::mix(path[edge-1],path[edge],.5f);
            const auto deck=highway.contact(middle+V3{0,.20f,0},.20f);
            require(rf::flatDistance(path[edge-1],path[edge])<7.f &&
                ((deck && std::abs(deck->height-middle.y)<.22f) || city.roadClearance(middle)<1.25f),
                "A motorway route cuts across off-road space");
            if (!deck || std::abs(deck->height-middle.y)>.22f) continue;
            motorway|=sections[deck->section].mainline();
            exit|=deck->section==index;
        }
        require(motorway && exit,"A route to an exit arm skips its motorway or ramp");
    }
    for (unsigned i=0;i<sections.size();++i) if (sections[i].mainline())
        require(verified[i][0] && verified[i][1],"The routing probe did not cover both directions of all motorways");
    Navigation unavailable;
    unavailable.select(city,start,{"Unknown destination",{unsigned(city.streets().size()),0.f},{-250.f,0.f,150.f}});
    const auto revision=unavailable.revision();
    unavailable.update(city,start);
    require(unavailable.target() && unavailable.unavailable() && unavailable.path().empty() && unavailable.marks().empty() &&
        unavailable.revision()==revision,"An unavailable route draws a straight line or recomputes when stationary");
}

void parkingAndFuel() {
    class Hill final : public TerrainSurface {
    public:
        float elevation(float,float z) const override { return z*.17f; }
        GroundSample ground(float x,float z,bool=false) const override {
            return {elevation(x,z),rf::normalized(V3{0,1,-.17f}),SurfaceContact{}};
        }
        GroundSample tirePatch(V3 p,V3,float,float) const override { return ground(p.x,p.z); }
    } hill;
    for (bool reverse:{false,true}) {
        constexpr float dt=1.f/120.f;
        jsd::PhysicsWorld physics({0,-9.80665f,0},1);
        Vehicle car(physics,CarClass::Boss302,{},carSpec(CarClass::Boss302).color,11.f);
        car.place(physics,{},rf::normalized(V3{0,.17f,1}));
        const auto tick=[&](Control input) {
            car.apply(physics,hill,input,dt);
            physics.step(dt);
            car.finishTick(physics);
        };
        for (unsigned i=0;i<110;++i) tick({.brake=1.f,.holdAtRest=true});
        const auto stopped=car.state.position;
        for (unsigned i=0;i<390;++i) tick({.holdAtRest=true});
        require(rf::flatDistance(stopped,car.state.position)<.10f && car.speed<.139f,
            "Stopping on a grade did not hold the car after releasing the brake");
        for (unsigned i=0;i<215;++i) tick({.throttle=.65f,.reverse=reverse,.holdAtRest=true});
        require(car.state.velocity.z*(reverse?-1.f:1.f)>1.4f,
            "Acceleration or reverse did not release the automatic hold");
    }

    const auto& city=cityLayout();
    const OpenWorld world;
    for (const auto& site:city.fuelSites()) {
        require(!site.name.empty() && site.parked(site.bay()) && !site.parked(site.mouth(false)) &&
                city.nearbyFuel(site.bay())==&site && city.waterDistance(site.bay().x,site.bay().z)>10.f,
            "A gas station was missing or put its pump bay off the grade");
        const auto& road=city.streets()[site.approach.street];
        const auto destination=world.fuelWaypoint(site);
        require(std::count_if(world.waypoints().begin(),world.waypoints().end(),[&](const Waypoint& waypoint) {
            return waypoint.fuel && waypoint.name==site.name;
        })==1,"A gas station was not selectable on the map");
        Navigation route;
        route.select(city,city.roadPosition({site.approach.street,site.approach.along-27.f}),destination);
        require(!route.arrived() && route.marks().size()>3 && rf::flatDistance(route.path().back(),site.bay())<.1f,
            "The fuel route did not connect the road to the pump");
        require(rf::flatDistance(site.mouth(false),site.mouth(true))>34.f && site.throatHalfWidth(site.apron)>5.7f &&
            rf::dot(site.heading(),road.heading(site.approach.along,site.streetSide>0.f))>.99f,
            "Fuel traffic cannot enter and leave on the station side of the street");
        jsd::PhysicsWorld pumpPhysics({0,-9.80665f,0},1);
        Vehicle pumpCar(pumpPhysics,CarClass::Boss302,{},carSpec(CarClass::Boss302).color,11.f);
        for (const bool exit:{false,true}) {
            for (unsigned pump=0;pump<FuelSite::pumpCount;++pump) {
                const auto point=site.bay(pump);
                require(site.parked(point,pump) && site.closestPump(point)==pump &&
                    !site.parked(point+site.right*(FuelSite::padRadius+.06f)),
                    "A pump's round active area missed the marked stop");
                pumpCar.place(pumpPhysics,point,site.heading());
                require(fuelBayReady(pumpCar,site),"A stopped car could not use a pump pad");
                require(city.ground(point.x,point.z).material.surface==Surface::Asphalt,
                    "A refuel stop did not use the same asphalt as the marked aisle");
                pumpPhysics.velocity(pumpCar.body,site.heading());
                pumpCar.finishTick(pumpPhysics);
                require(!fuelBayReady(pumpCar,site),"A moving car could use a pump pad");
                for (const auto p:site.lanePath(exit,pump)) {
                    const auto paving=city.paving(p.x,p.z);
                    require(std::abs(paving.elevation-site.forecourt.y)<.045f && paving.road<0.f && paving.verge<0.f,
                        "There was a gap in the paved path beside a fuel pump");
                }
            }
            float previous=site.forecourt.y;
            const unsigned steps=unsigned(std::ceil(site.apron/.32f));
            for (unsigned i=0;i<=steps;++i) {
                const auto p=site.mouth(exit)+site.outward*(site.apron*float(i)/float(steps));
                const auto paving=city.paving(p.x,p.z);
                require(std::abs(paving.elevation-previous)<.070f && paving.verge<0.f,
                    "One of the station's driveway aprons failed to meet the street");
                previous=paving.elevation;
            }
        }
        route.update(city,site.bay());
        require(route.arrived() && route.path().empty() && road.length>site.approach.along,
            "The marked fuel bay was not a valid route destination");
        const auto travel=site.departure.along+(site.streetSide>0.f?27.f:-27.f);
        route.select(city,site.bay(),world.roadWaypoint(road.at(travel)));
        require(std::any_of(route.path().begin(),route.path().end(),[&](V3 p) {
            return rf::flatDistance(p,site.mouth(true))<.16f;
        }),"Navigation leaving the pump bay did not use the separate exit");
    }
    const auto partial=quoteFuel(11.f,112,4), full=quoteFuel(10.f,112,2200);
    require(std::abs(partial.litres-400.f/112.f)<.001f && partial.cost==4 && full.litres==10.f && full.cost==12 &&
        quoteFuel(12.f,112,0).litres==0.f && quoteFuel(0.f,112,2200).cost==0 &&
        quoteFuel(6.f,0,0).litres==6.f && quoteFuel(6.f,0,0).cost==0,
        "Fuel purchases did not follow capacity, price and available cash");
}

void destinationRouting() {
    const auto& city=cityLayout();
    const OpenWorld world;
    const auto& sites=city.destinationSites();
    require(sites.size()>=8u && std::ranges::count(sites,DestinationKind::Hotel,&CityDestination::kind)>=2 &&
        std::ranges::count(sites,DestinationKind::Mall,&CityDestination::kind)>=2,
        "The city is missing its intended landmark, hotel or mall destinations");
    for (const auto& site:sites) {
        const auto& places=world.waypoints();
        const auto pin=std::ranges::find_if(places,[&](const Waypoint& place) { return place.name==site.name; });
        require(pin!=places.end() && pin->destination==site.kind && !pin->ramp,
            "A city landmark or commercial destination was missing from navigation");
        const float incoming=site.approach.along-36.f*site.streetSide;
        const auto start=city.roadPosition({site.approach.street,incoming});
        Navigation route;
        route.select(city,start,*pin);
        require(!route.unavailable() && route.plannedPath().size()>3u,
            "A city destination could not be reached from its approach road");
        if (site.commercial()) {
            require(rf::flatDistance(route.plannedPath().back(),site.entrance())<.12f,
                "The commercial route ended before the driveway entrance");
        }
        route.update(city,pin->position);
        require(route.arrived(),"The city destination did not register an arrival");
    }
}

void paintShopAndLegacyRoster() {
    const auto& city=cityLayout();
    const auto& body=city.bodyShop();
    OpenWorld world;
    const auto target=world.facilityWaypoint(Facility::BodyWorks);
    const auto approach=body.at(0,body.apron+3.3f);
    Navigation route;
    route.select(city,approach,target);
    require(target.name==GarageSite::bodyShopName && route.path().size()>=2 &&
        rf::dot(route.cue().incoming,body.outward)<-.99f,"the body shop route misses the drive-in bay");
    route.update(city,body.stall());
    require(route.arrived() && !city.garage().parked(body.stall()) &&
        city.ground(body.stall().x,body.stall().z).material.surface==Surface::Concrete,
        "the body shop must stop the route inside its own paved bay");
    constexpr std::array fictionalNames{
        std::string_view{"Rook Classic"},
        std::string_view{"Nightshift Coil"},
        std::string_view{"Ironwake 62"},
        std::string_view{"Rivet H6"},
        std::string_view{"Blackcap W"},
        std::string_view{"Switchyard Five"},
        std::string_view{"Cinderwake V8"},
        std::string_view{"Breakwater Six"},
        std::string_view{"Flint 35"},
        std::string_view{"Gritline 16"},
        std::string_view{"Overpass Eight"},
        std::string_view{"Daybreak 20"},
        std::string_view{"Ashline 18"},
        std::string_view{"Spurline T"},
        std::string_view{"Aftline Six"},
        std::string_view{"Weir S6"},
        std::string_view{"Glassline E"},
        std::string_view{"Lockgate V6"},
        std::string_view{"Moraine F6"},
        std::string_view{"Forgecrest 40"},
        std::string_view{"Slipwater Six"},
        std::string_view{"Quarry RS"},
        std::string_view{"Ironwood 57"},
        std::string_view{"Meridian R6"},
        std::string_view{"Velora GT"},
        std::string_view{"Cipher GT"},
        std::string_view{"Argent X10"},
        std::string_view{"Vesper R"},
        std::string_view{"Caldera R"},
        std::string_view{"Aster GTS"},
        std::string_view{"Lumen S4"},
        std::string_view{"Camaro V8"},
        std::string_view{"Solstice GT"},
        std::string_view{"Solstice R"},
    };
    require(factoryCarCount==fictionalNames.size() && unsigned(CarClass::AsterGts)==51u &&
        retiredConcept(28u) && !playableCar(CarClass(28u)) && !retiredConcept(29u) &&
        retiredConcept(31u) && retiredConcept(50u) && playableCars.size()==15u,"The fleet reused a retired save slot");
    for (unsigned slot=0;slot<fictionalNames.size();++slot)
        require(carSpec(factoryCarAt(slot)).name==fictionalNames[slot],"The fictional lineup changed its saved slot order");
    for (unsigned index=0;index<factoryCarCount;++index) {
        const auto car=factoryCarAt(index);
        for (unsigned p=0;p<upgradePartCount;++p) for (unsigned t=0;t<upgradeTiers.size();++t) {
            const auto part=static_cast<UpgradePart>(p);
            const auto tier=static_cast<UpgradeTier>(t);
            require((workshopPrice(car,part,tier)>0)==(t>0 && !workshopKit(car,part,tier).name.empty()),
                "an aftermarket performance part is missing a price");
        }
    }
}

void partTuning() {
    for (unsigned model=0;model<factoryCarCount;++model) {
        const auto car=factoryCarAt(model);
        const auto& spec=carSpec(car);
        const auto stock=setupFor(spec,{});
        require(stock.brakeTorque==spec.brakeTorque && stock.grip==spec.grip && stock.spring==spec.spring &&
            stock.shiftSeconds==spec.shiftSeconds && stock.torque==spec.torque,"Factory upgrades changed the stock car");
        Tune installed{};
        for (unsigned part=0;part<unsigned(UpgradePart::Nitrous);++part) {
            auto old=stock;
            for (unsigned tier=1;tier<upgradeTiers.size();++tier) {
                Tune tune{};
                tune.parts[part]=static_cast<UpgradeTier>(tier);
                const auto next=setupFor(spec,tune);
                const std::array progress{next.torque>old.torque,next.finalDrive>old.finalDrive && next.shiftSeconds<old.shiftSeconds,
                    next.brakeTorque>old.brakeTorque,next.grip>old.grip,next.spring>old.spring,next.aeroTrim>old.aeroTrim};
                require(progress[part],"an upgrade stage did not improve its rated part property");
                if (part!=unsigned(UpgradePart::Engine)) require(next.torque==stock.torque,"a different part changed engine power");
                old=next;
            }
            installed.parts[part]=static_cast<UpgradeTier>(part%upgradeTiers.size());
        }
        const auto nitrous=UpgradePart::Nitrous;
        auto used=Tune{};
        auto shop=WorkshopProgress{};
        const bool fitted=shop.apply(car,used,nitrous,UpgradeTier::Performance);
        require(fitted==!spec.electric && (setupFor(spec,used).nitrousCapacity>0.f)==fitted &&
            !shop.canApply(car,nitrous,UpgradeTier::Racing,16u) &&
            shop.canApply(car,nitrous,UpgradeTier::Racing,17u)==fitted,
            "Nitrous fitment or its career level gate is incorrect");
        if (fitted) {
            Tune smallTank=used,largeTank=used;
            smallTank.parts[unsigned(nitrous)]=UpgradeTier::Street;
            largeTank.parts[unsigned(nitrous)]=UpgradeTier::Racing;
            require(setupFor(spec,smallTank).nitrousCapacity<setupFor(spec,used).nitrousCapacity &&
                setupFor(spec,used).nitrousCapacity<setupFor(spec,largeTank).nitrousCapacity,
                "Nitrous tiers did not increase the available bottle capacity");
        }
        installed.parts[unsigned(nitrous)]=used.parts[unsigned(nitrous)];
        const auto charger=UpgradePart::Supercharger;
        const bool charged=shop.apply(car,used,charger,UpgradeTier::Performance);
        const auto chargedSetup=setupFor(spec,used);
        const bool stockCharger=spec.upgrades.superchargerBoostBar>0.f;
        require(charged==(!spec.electric && !stockCharger) &&
            (chargedSetup.superchargerBoostBar>0.f)==(charged || stockCharger) &&
            (tunedPowerKw(spec,chargedSetup)>tunedPowerKw(spec,stock))==charged &&
            !shop.canApply(car,charger,UpgradeTier::Racing,19u) &&
            shop.canApply(car,charger,UpgradeTier::Racing,20u)==charged,
            "The supercharger fitment did not change combustion engine output");
        if (charged) {
            Tune lowBoost=used,highBoost=used;
            lowBoost.parts[unsigned(charger)]=UpgradeTier::Street;
            highBoost.parts[unsigned(charger)]=UpgradeTier::Racing;
            require(setupFor(spec,lowBoost).superchargerBoostBar<chargedSetup.superchargerBoostBar &&
                chargedSetup.superchargerBoostBar<setupFor(spec,highBoost).superchargerBoostBar,
                "Supercharger stages do not raise charge pressure");
        }
        installed.parts[unsigned(charger)]=used.parts[unsigned(charger)];
        std::stringstream record;
        writeTune(record,installed);
        Tune restored;
        require(readTune(record,restored) && restored==installed,"part installations did not survive a save");
        std::istringstream legacy("2 0 2");
        require(readTune(legacy,restored,TuneFormat::Maps) && restored==Tune{2,0,2},
            "old tuning lost its calibration or gained new parts");
        std::istringstream previous("2 0 2 0 1 2 3 1 2 next");
        std::string next;
        require(readTune(previous,restored,TuneFormat::Parts) && restored.parts[unsigned(nitrous)]==UpgradeTier::Factory &&
            restored.parts[unsigned(UpgradePart::Aero)]==UpgradeTier::Performance && (previous>>next) && next=="next",
            "an existing six-part tune was misread after the nitrous slot was added");
        std::stringstream previousNitrous;
        writeTune(previousNitrous,installed,TuneFormat::Nitrous)<<" next";
        require(readTune(previousNitrous,restored,TuneFormat::Nitrous) &&
            restored.parts[unsigned(nitrous)]==installed.parts[unsigned(nitrous)] &&
            restored.parts[unsigned(charger)]==UpgradeTier::Factory && (previousNitrous>>next) && next=="next",
            "The new slot consumed data after a legacy nitrous tune");
    }
    const auto model=CarClass::Boss302;
    const auto brakes=UpgradePart::Brakes;
    WorkshopProgress progress;
    Tune tuned{};
    require(progress.shows(model,brakes,UpgradeTier::Street) &&
        !progress.canApply(model,brakes,UpgradeTier::Performance),"The brake upgrade tree skipped its prerequisite");
    require(!progress.apply(model,tuned,brakes,UpgradeTier::Racing) && tuned==Tune{},"An unavailable kit changed the tuning");
    require(progress.apply(model,tuned,brakes,UpgradeTier::Street) && progress.apply(model,tuned,brakes,UpgradeTier::Performance) && progress.apply(model,tuned,brakes,UpgradeTier::Racing) &&
        progress.apply(model,tuned,brakes,UpgradeTier::Factory) && progress.canApply(model,brakes,UpgradeTier::Racing),
        "Installing a factory kit lost previously unlocked parts");
    WorkshopProgress imported;
    tuned.parts[unsigned(brakes)]=UpgradeTier::Street;
    imported.includeInstalled(model,tuned);
    require(imported.has(brakes,UpgradeTier::Street) && imported.shows(model,brakes,UpgradeTier::Street),
        "A previously installed kit disappeared from an older profile");

    WorkshopProgress careerParts;
    Tune initial;
    require(careerParts.apply(model,initial,brakes,UpgradeTier::Street,1u) &&
        careerParts.apply(model,initial,UpgradePart::Tires,UpgradeTier::Street,1u) &&
        !careerParts.canApply(model,brakes,UpgradeTier::Performance,5u) &&
        careerParts.apply(model,initial,brakes,UpgradeTier::Performance,6u) &&
        careerParts.canApply(model,brakes,UpgradeTier::Performance,1u),
        "The career workshop did not restrict purchases while preserving owned upgrades");
    initial.parts[unsigned(UpgradePart::Nitrous)]=UpgradeTier::Street;
    initial.parts[unsigned(UpgradePart::Supercharger)]=UpgradeTier::Racing;
    std::stringstream boosted;
    writeTune(boosted,initial);
    Tune savedBoost;
    require(readTune(boosted,savedBoost) && savedBoost==initial,"A new boost tier was lost on save and reload");
    std::array<bool,21> releases{};
    for (unsigned part=0;part<upgradePartCount;++part) for (unsigned tier=1;tier<upgradeTiers.size();++tier) {
        const auto level=workshopUnlockLevel(UpgradePart(part),UpgradeTier(tier));
        require(level>0u && level<=20u,"A performance kit had an invalid career level");
        releases[level]=true;
    }
    BodyProgress body;
    for (const auto part:bodyKitParts) for (unsigned option=1;option<bodyOptionCount;++option) {
        const auto kit=bodyKit(part,option);
        const auto level=bodyUpgradeUnlockLevel(part,option);
        require(kit.price>0u && !kit.name.empty() && level>0u && level<=20u &&
            !body.canApply(part,option,level-1u) && body.apply(part,option,level) && body.has(part,option) &&
            body.installed[part]==option,"A body kit did not unlock at its listed career level");
        releases[level]=true;
    }
    for (unsigned finish=0;finish<paintFinishes.size();++finish) releases[paintUnlockLevel(finish)]=true;
    require(std::ranges::all_of(std::span(releases).subspan(1),[](bool unlock){return unlock;}),
        "The career upgrade tree has empty levels");
}

void careerCarRatings() {
    std::array<bool,maximumRaceClass+1u> reachable{};
    const auto starter=careerCarRating(careerStarterCar);
    require(starter.raceClass==1u && starter.classLimit==4u,"The Gritline lost its entry class or tuning limit");
    const auto nearBoundary=careerCarRating(CarClass::ArgentX10);
    BodyStyle crossingFinish;
    crossingFinish.paint=8u;
    crossingFinish.options[unsigned(BodyPart::Rims)]=3u;
    const auto ratedFinish=careerCarRating(CarClass::ArgentX10,{},crossingFinish);
    require(ratedFinish.score/ratingPointsPerClass>nearBoundary.score/ratingPointsPerClass &&
        ratedFinish.raceClass==nearBoundary.raceClass,"Cosmetics moved the car into a different race class");
    for (const auto model:playableCars) {
        const auto stock=careerCarRating(model);
        require(stock.raceClass==stock.stockClass && stock.raceClass>=1u && stock.raceClass<=maximumRaceClass &&
            stock.classLimit==std::min(maximumRaceClass,stock.stockClass+carClassUpgradeLimit),
            "The factory class and chassis cap disagree");
        reachable[stock.raceClass]=true;
        Tune tune;
        auto prior=stock;
        for (unsigned stage=1;stage<upgradeTiers.size();++stage) {
            const auto tier=UpgradeTier(stage);
            for (unsigned index=0;index<upgradePartCount;++index) {
                if (workshopKit(model,UpgradePart(index),tier).name.empty()) continue;
                tune.parts[index]=tier;
                const auto upgraded=careerCarRating(model,tune);
                require(upgraded.score>prior.score && upgraded.raceClass>=prior.raceClass &&
                    upgraded.raceClass<=stock.classLimit,"A fitted kit failed to raise score within the chassis limit");
                reachable[upgraded.raceClass]=true;
                prior=upgraded;
            }
        }
        require(prior.raceClass==stock.classLimit,"Fully fitted hardware could not reach its chassis limit");
        tune.power=2u;
        tune.efficiency=2u;
        tune.aero=0u;
        BodyStyle style;
        style.paint=5u;
        style.options[unsigned(BodyPart::Rims)]=3u;
        style.finishes[unsigned(BodyPart::Hood)]=4u;
        const auto cosmetic=careerCarRating(model,tune,style);
        require(careerCarRating(model,tune).score==prior.score && cosmetic.score==prior.score+12u &&
            cosmetic.raceClass==prior.raceClass && cosmetic.performanceScore==prior.performanceScore &&
            prior.performanceScore==prior.score,"Cosmetics or a quick setup changed car performance progress");
        std::stringstream saved;
        writeTune(saved,tune);
        Tune reloaded;
        require(readTune(saved,reloaded) && careerCarRating(model,reloaded,style).score==cosmetic.score,
            "A tune changed its score after being saved and loaded");
    }
    require(std::ranges::all_of(std::span(reachable).subspan(1),[](bool exists){return exists;}),
        "At least one race class is unreachable with the playable fleet");
}

void sameClassGrid() {
    Tune tune;
    tune.parts[unsigned(UpgradePart::Tires)]=UpgradeTier::Performance;
    tune.parts[unsigned(UpgradePart::Nitrous)]=UpgradeTier::Street;
    const auto division=performanceClass(careerStarterCar,tune);
    require(division==PerformanceClass::Street && careerCarRating(careerStarterCar,tune).raceClass==2u,
        "The grid fixture must cross the new class limit without leaving its legacy division");
    const Race race(Venue::Westbank,careerStarterCar,tune,1u,initialGrid(),false,RaceGrid::Full,
        RaceRules{division,DriverSkill::Rookie});
    require(race.racers.size()==fieldSize && race.racers.front().gridTune==tune &&
        race.racers.front().vehicle.model==careerStarterCar,"The player lost their installed setup");
    std::unordered_set<CarClass> models;
    for (const auto& entry:race.racers) {
        models.insert(entry.vehicle.model);
        require(careerCarRating(entry.vehicle.model,entry.gridTune).raceClass==2u &&
            entry.vehicle.setup.tireTier==entry.gridTune.parts[unsigned(UpgradePart::Tires)],
            "A rival was given hardware outside the player's numbered class");
    }
    require(models.size()>=4u,"The Gritline grid lacks different same-class models");

    std::array<bool,maximumRaceClass+1u> checked{};
    for (const auto model:playableCars) {
        const auto stock=careerCarRating(model);
        for (unsigned rank=stock.stockClass;rank<=stock.classLimit;++rank) {
            const auto target=CareerCarRating{(rank-1u)*ratingPointsPerClass,rank,stock.stockClass,stock.classLimit};
            const auto fitted=tuneForRaceClass(model,target);
            if (!fitted) continue;
            const auto lineup=race_detail::classGrid(Venue::Westbank,model,*fitted);
            require(std::ranges::all_of(lineup,[&](const auto& opponent) {
                return careerCarRating(opponent.model,opponent.tune).raceClass==rank;
            }),"A race had mixed classes after tuning");
            checked[rank]=true;
        }
    }
    require(std::ranges::all_of(std::span(checked).subspan(1),[](bool verified){return verified;}),
        "Race grid fixtures did not cover all twenty classes");
}

void cityNetwork() {
    const auto& city=cityLayout();
    const auto& streets=city.streets();
    const auto& nodes=city.junctions();
    require(streets.size()>=515 && nodes.size()>=292,"Glassport is missing streets or downtown blocks");
    for (unsigned intersection:{277u,278u,279u,280u})
        require(nodes[intersection].streets.size()>=4,"A new downtown intersection lost a street connection");
    const auto& boulevard=city.streetBetween(282,285);
    const auto& avenue=city.streetBetween(284,285);
    require(nodes[285].streets.size()>=4 && std::abs(rf::dot(boulevard.direction,avenue.direction))<.01f,
        "Harbor Boulevard and Market Avenue do not form a connected downtown grid");
    unsigned bridges=0,bends=0;
    for (const auto& street:streets) {
        const float middle=street.length*.5f;
        for (bool forward:{false,true}) {
            if (street.travelDirection() && forward!=(street.travelDirection()>0)) continue;
            const auto right=rf::cross(street.heading(middle,forward),{0,1,0});
            for (unsigned lane=0;lane<street.lanesPerDirection();++lane) {
                const auto p=street.at(middle,street.laneCenter(forward,lane));
                const float offset=rf::dot(p-street.at(middle),right);
                const bool aligned=street.travelDirection()?std::abs(offset)<.01f:offset>1.f;
                require(aligned && city.ground(p.x,p.z).material.surface==Surface::Asphalt,
                    "A right-side travel lane crosses the centerline or leaves the pavement");
            }
        }
        bridges+=unsigned(street.kind==StreetKind::Bridge);
        if (street.curved()) {
            ++bends;
            const float tangentDot=rf::dot(street.heading(0.f,true),street.heading(2.f,true));
            const bool smoothEntry=street.circleRadius>0.f?
                std::abs(tangentDot-std::cos(2.f/street.circleRadius))<.0001f:tangentDot>.99999f;
            require(street.length>street.chord && smoothEntry,
                "A road bend changed a junction approach or failed to add distance");
            for (float s=7.f;s<street.length-7.f;s+=6.1f) for (float side:{-1.f,1.f}) {
                const float offset=side*(street.halfWidth-.52f);
                const auto p=street.at(s,offset);
                const auto hit=street.project(p);
                const auto material=city.paving(p.x,p.z);
                require(std::abs(hit.along-s)<.035f && std::abs(hit.offset-offset)<.018f &&
                    material.road<-.40f && material.verge<-.40f && city.ground(p.x,p.z).material.surface==Surface::Asphalt,
                    "A swept lane disagrees with road projection, pavement or tire contact");
            }
        }
        if (street.kind==StreetKind::Avenue || street.kind==StreetKind::Bridge)
            require(street.halfWidth>=10.85f && street.lanesPerDirection()>=2 &&
                street.sidewalk>=(street.airportExpress?.5f:3.f),
                "A major road lost its travel lanes, shoulder or walkway");
        const auto limits=city.bounds();
        for (float s=0.f;s<=street.length;s+=2.45f) {
            const auto p=street.at(s);
            const auto sample=city.ground(p.x,p.z,true);
            require(city.roadClearance(p)<-3.f && sample.normal.y>.91f && sample.material.surface==Surface::Asphalt,
                "Glassport asphalt has a step, break or undriveable grade");
            require(street.kind==StreetKind::Bridge || city.waterDistance(p.x,p.z)>=-.9f,
                "An unbridged street crosses water");
            require(p.x>limits.lo.x+35.f && p.x<limits.hi.x-35.f && p.z>limits.lo.z+35.f && p.z<limits.hi.z-35.f,
                "A Glassport street meets the map border");
        }
    }
    require(bridges>=8,"The Glassport crossing network is incomplete");
    for (bool forward:{false,true}) {
        const float middle=avenue.length*.5f;
        const auto heading=avenue.heading(middle,forward);
        const auto [position,direction]=city.recoveryPoint(avenue.at(middle),heading);
        require(rf::distance(position,avenue.at(middle,avenue.laneCenter(forward,0)))<.22f && rf::dot(direction,heading)>.99f,
            "Free-drive recovery did not use the correct lane for the car's heading");
    }
    require(bends>=12,"Too few Glassport streets have continuous curves");
    for (const unsigned node:{5u,133u,277u,285u}) {
        const auto& junction=nodes[node];
        for (int i=-12;i<=12;++i) for (int j=-12;j<=12;++j) {
            const V3 p=junction.position+V3{2.38f*float(i),0,2.38f*float(j)};
            const auto paving=city.paving(p.x,p.z);
            require(paving.verge<=city.sidewalkClearance(p)+.002f &&
                std::abs(paving.elevation-city.elevation(p.x,p.z))<.002f,
                "A shared junction or sidewalk boundary disagrees with the city ground");
        }
    }
    const auto square=city.paving(162.f,351.f);
    require(square.verge<0.f && city.ground(162.f,351.f).material.surface==Surface::Concrete,
        "Civic Square lost its continuous paved surface");
    const auto& curve=*std::find_if(streets.begin(),streets.end(),[](const auto& street){return street.curved();});
    const auto index=unsigned(&curve-streets.data());
    const RoadPoint start{index,curve.length*.19f},finish{index,curve.length*.81f};
    Navigation navigation;
    navigation.select(city,city.roadPosition(start),{curve.name,finish,city.roadPosition(finish),false});
    require(navigation.path().size()>6 && std::abs(navigation.remaining()-(finish.along-start.along))<.6f,
        "Waypoint navigation shortcuts a curved street");
    for (const auto p:navigation.path()) require(city.roadClearance(p)<-2.f,"A navigation segment left its road");
    for (bool forward:{true,false}) {
        const auto from=forward?start:finish,to=forward?finish:start;
        navigation.select(city,city.roadPosition(from),{curve.name,to,city.roadPosition(to),false});
        require(navigation.marks().size()>=2,"Navigation did not paint an approach on the curved street");
        for (const auto& mark:navigation.marks()) {
            const auto point=curve.project(mark.position);
            require(std::abs(point.offset-curve.laneCenter(forward,0))<.06f &&
                rf::dot(mark.heading,curve.heading(point.along,forward))>.995f && city.roadClearance(mark.position)<-.82f,
                "A navigation arrow left its lane or pointed against the route");
        }
        navigation.update(city,city.roadPosition(to));
        require(navigation.arrived() && navigation.marks().empty(),"Lane arrows remained after arrival");
    }
    for (const auto* avenue:{&city.streetBetween(12,277),&city.streetBetween(83,279),&city.streetBetween(89,280)}) {
        require(avenue->lanesPerDirection()==3 && avenue->halfWidth>=13.35f && avenue->sidewalk>=4.f,
            "A downtown avenue must have six travel lanes and a wide sidewalk");
        const float middle=avenue->length*.5f;
        for (const float side:{-1.f,1.f}) {
            const auto lane=avenue->at(middle,side*(avenue->halfWidth-.82f));
            const auto walk=avenue->at(middle,side*(avenue->halfWidth+avenue->sidewalk*.70f));
            require(city.ground(lane.x,lane.z).material.surface==Surface::Asphalt && city.roadClearance(lane)<-.7f,
                "The outer lane is outside the simulated road surface");
            require(city.ground(walk.x,walk.z).material.surface==Surface::Concrete && city.sidewalkClearance(walk)<0.f,
                "The wide sidewalk has an inconsistent surface or clearance");
        }
    }
    const auto reachable=[&](unsigned omitted) {
        std::vector<bool> visited(nodes.size(),false);
        std::vector<unsigned> queue{0};
        queue.reserve(nodes.size());
        visited[0]=true;
        for (std::size_t at=0;at<queue.size();++at) {
            const auto& arms=nodes[queue[at]].streets;
            for (const unsigned id:arms) {
                if (id==omitted) continue;
                const auto ends=streets[id].junctions;
                const unsigned next=ends[0]==queue[at]?ends[1]:ends[0];
                if (!visited[next]) { visited[next]=true; queue.push_back(next); }
            }
        }
        return visited;
    };
    const auto connected=reachable(unsigned(streets.size()));
    require(std::ranges::all_of(connected,[](bool visited) { return visited; }),
        "A Glassport neighborhood is disconnected from the city");
    for (const auto& junction:nodes) {
        if (junction.streets.size()!=1) continue;
        const auto& street=streets[junction.streets.front()];
        require(street.rampDirection || street.plannedNeighborhood,
            "An original Glassport through street became a dead end");
    }

    // Keep alternative routes around the surveyed neighborhoods when a road closes.
    constexpr auto surveyedNodes=survey::CrownWest+std::size(survey::infillJunctions);
    constexpr auto surveyedRoads=std::size(survey::streets)+std::size(survey::outskirtsStreets)
        +survey::beltwayAccess.size()+std::size(survey::centerInfill)+std::size(survey::regionalInfill);
    for (unsigned omitted=0;omitted<surveyedRoads;++omitted) {
        const auto visited=reachable(omitted);
        const auto lost=std::count(visited.begin(),visited.begin()+surveyedNodes,false);
        require(lost==std::ptrdiff_t(streets[omitted].rampDirection!=0),
            "A Glassport street is the only way back from a surveyed neighborhood");
    }
}
void streetDetails() {
    const auto& city=cityLayout();
    const auto plan=scenery::planAsphaltRepairs(city);
    scenery::test::manholeVents(city,plan);
    const auto repeat=scenery::planAsphaltRepairs(city);
    require(plan.size()==repeat.size(),"Street repair plan changed on reload");
    std::array<unsigned,16> counts{};
    for (std::size_t i=0;i<plan.size();++i) {
        const auto& patch=plan[i];
        if (!patch.inlay()) continue;
        require(patch.atlasTile<counts.size() && patch.atlasTile==repeat[i].atlasTile &&
                rf::flatDistance(patch.corners[0],repeat[i].corners[0])<.0001f,
                "Street inlay moved or selected the wrong atlas tile");
        const auto centre=(patch.low+patch.high)*.5f;
        if (patch.manhole()) {
            const auto& street=city.streets()[city.nearestRoad(centre).street];
            require((street.kind==StreetKind::Avenue || street.kind==StreetKind::Local) &&
                !street.airportAccess && !street.airportExpress && !street.rampDirection && !street.outskirts &&
                city.landUse(centre)==LandUse::City && !city.highway().reserves(centre,.9f),
                "Utility cover outside an eligible city street");
            for (const auto& corner:patch.corners)
                require(!city.highway().reserves(corner,.07f),"Manhole reaches the motorway reservation");
        }
        if (++counts[patch.atlasTile]>1u) continue;
        // Project each type over two triangles on a grade with crossfall.
        const auto vertex=[&](float x,float z) {
            return gfx::Vertex{{centre.x+x,7.f+.03f*x+.06f*z,centre.z+z},{0,1,0},{1,1,1,1},0,0};
        };
        const Mesh surface{vertex(-5,-5),vertex(-5,5),vertex(5,5),vertex(5,5),vertex(5,-5),vertex(-5,-5)};
        Mesh out;
        scenery::projectAsphaltRepair(out,surface,patch);
        require(out.size()>=6u && out.size()%3u==0,"Street inlay did not span the road seam");
        for (const auto& v:out) {
            const auto relative=v.p-centre;
            const float u=v.u*4.f-float(patch.atlasTile%4u),w=v.v*4.f-float(patch.atlasTile/4u);
            const float height=7.f+.03f*relative.x+.06f*relative.z+(patch.manhole()?.009f:.007f);
            require(u>0.f && u<1.f && w>0.f && w<1.f && std::abs(v.p.y-height)<.00025f,
                "Floating street detail or bleeding atlas edges");
        }
    }
    for (auto count:counts) require(count>0u,"Unused street inlay design");
}

void motorwayLightingAndFinish() {
    // Look up an actual elevated mainline, with a small crop of the sky
    // aperture mask centred on one station and a cell clear of the verge.
    const auto& road=cityLayout().highway();
    {
        const auto& city=cityLayout();
        unsigned cityTrees=0,fieldTrees=0;
        std::optional<V3> reservation;
        scenery::planHighwayGroves(city,{},[&](scenery::GroveTree tree) {
            const auto p=tree.foot;
            const float reach=.60f*tree.height;
            require(!road.reserves(p,reach) && city.sidewalkClearance(p)>reach &&
                city.roadClearance(p)>reach && city.waterDistance(p.x,p.z)>reach &&
                !city.railway().reserves(p,reach) && !airport::contains(p,reach),
                "A highway grove intruded on a transport route or the water");
            if (city.landUse(p)==LandUse::City) ++cityTrees;
            else ++fieldTrees;
            if (!reservation) reservation=p;
            return true;
        });
        require(cityTrees>300 && fieldTrees>300 && cityTrees+fieldTrees<8000,
            "Highway planting lost its coverage or exceeded its scene budget");
        scenery::Parcels occupied;
        occupied.insert({*reservation,{0,0,1},{1,0,0},55.f,70.f});
        scenery::planHighwayGroves(city,occupied,[&](scenery::GroveTree tree) {
            const auto delta=tree.foot-*reservation;
            require(std::abs(delta.x)>27.5f || std::abs(delta.z)>35.f,
                "A highway tree was rooted in an occupied parcel");
            return true;
        });
    }
    const auto ring=std::ranges::find_if(road.sections(),[](const auto& s){return s.ring();});
    require(ring!=road.sections().end(),"Missing beltway for sky mask check");
    constexpr int side=41;
    constexpr float step=4.f,range=130.f;
    bool covered=false;
    for (float distance=80.f;distance<ring->length();distance+=400.f) {
        const auto station=ring->at(distance);
        const auto center=station.center;
        if (center.y-cityLayout().elevation(center.x,center.z)<5.f) continue;
        const V3 origin{center.x-.5f*side*step,-9.f,center.z-.5f*side*step};
        std::vector<unsigned char> data(side*side*4u);
        scenery::bakeDeckMask(data,side,origin,step,range,road);
        constexpr auto offset=(side*side/2)*4;
        if (data[offset+1]!=255) continue;
        const auto y=origin.y+range*float(data[offset])/255.f;
        if (std::abs(y-center.y)>.3f) continue; // a second crossing may be above this one
        bool clear=false;
        for (std::size_t i=1;i<data.size();i+=4) clear|=data[i]==0;
        if (!clear) continue;
        covered=true;
        break;
    }
    require(covered,"Overpass mask lost its ground shadow or projected over the entire street");
    {
        const std::array buildings{MapBuilding{.center={0,0,0},.front={1,0,0},.right={0,0,-1},
            .halfWidth=3.f,.halfDepth=15.f,.roofHeight=32.f}};
        std::vector<unsigned char> mask(side*side*4u);
        const auto pixel=[](int x,int z) { return ((side/2+z)*side+side/2+x)*4; };
        mask[pixel(0,0)]=19;
        mask[pixel(0,0)+1]=243;
        scenery::bakeBuildingMask(mask,side,{-.5f*side*step,-9.f,-.5f*side*step},step,range,buildings);
        const int centre=pixel(0,0);
        require(mask[centre]==19 && mask[centre+1]==243 && mask[centre+3]>100 &&
            mask[pixel(4,0)+3]>mask[pixel(0,4)+3] && mask[pixel(0,7)+3]==0 &&
            std::abs(float(mask[centre+2])*range/float(mask[centre+3])-39.f)<1.f,
            "Building sky cover lost wall orientation, height, edge falloff or the independent deck channels");
    }
    const scenery::CastCoordinates uv(ring->length(),.42f,true);
    const auto first=uv(0.f,.85f),last=uv(ring->length(),.85f);
    require(std::abs(std::remainder(last.u-first.u,1.f))<.001f &&
            std::abs(std::remainder(last.v-first.v,1.f))<.001f,"Concrete texture jumps at the beltway joint");
    const auto finish=scenery::highwayCastFinish({});
    require(finish.projection==gfx::TextureProjection::WeatheredUV,"Beltway material lost its curved, weathered UVs");
    require(finish.castShadow && finish.doubleSided,
        "A downward-facing deck must block light arriving from above");
    MeshBuilder casting,white,amber;
    const auto tangent=rf::normalized(V3{.33f,.061f,.9f});
    scenery::barrierReflector(casting,white,amber,{12,5,80},tangent);
    require(casting.vertices.size()<=48u && white.vertices.size()==6u && amber.vertices.size()==6u &&
        rf::dot(white.vertices.front().n,tangent)>.8f && rf::dot(amber.vertices.front().n,tangent)<-.8f,
        "Beltway reflector lenses must be visible from opposite directions on a graded span");
}

void pavementMaterials() {
    using namespace scenery;
    constexpr int n=256;
    const auto road=makePavingMaps(PavingMix::Asphalt,n);
    const auto repeat=makePavingMaps(PavingMix::Asphalt,n);
    const auto slab=makePavingMaps(PavingMix::Sidewalk,n);
    const auto kerb=makePavingMaps(PavingMix::Kerb,n);
    const auto cast=makePavingMaps(PavingMix::Cast,n);
    require(road.color.rgba==repeat.color.rgba && road.normal.rgba==repeat.normal.rgba &&
            road.orm.rgba==repeat.orm.rgba,"Pavement changed on reload");
    require(road.color.rgba!=slab.color.rgba && road.color.rgba!=cast.color.rgba &&
            cast.normal.rgba!=slab.normal.rgba,"Pavement finishes share identical maps");
    require(kerb.normal.rgba!=slab.normal.rgba && kerb.color.rgba!=cast.color.rgba,"Granite curb lost its relief");
    for (const auto* maps:{&road,&slab,&cast,&kerb}) {
        const auto& color=maps->color.rgba;
        const auto& orm=maps->orm.rgba;
        const auto& normal=maps->normal.rgba;
        int roughLo=255,roughHi=0,wetLo=255,wetHi=0;
        double edge=0.,inside=0.;
        bool valid=true;
        for (int y=0;y<n;++y) for (int x=0;x<n;++x) {
            const auto i=std::size_t(y*n+x)*4;
            const auto channel=[&](int c) { return float(normal[i+c])/127.5f-1.f; };
            const V3 v{channel(0),channel(1),channel(2)};
            valid=valid && std::abs(rf::dot(v,v)-1.f)<.016f && v.z>0.f && !orm[i+2] && color[i+3]==255;
            if (maps==&cast) {
                const auto [low,high]=std::minmax({color[i],color[i+1],color[i+2]});
                valid=valid && high-low<=6 && low>=48;
            }
            roughLo=std::min(roughLo,int(orm[i+1]));
            roughHi=std::max(roughHi,int(orm[i+1]));
            wetLo=std::min(wetLo,int(orm[i+3]));
            wetHi=std::max(wetHi,int(orm[i+3]));
            (x?inside:edge)+=std::abs(color[i+1]-color[4*(y*n+(x+n-1)%n)+1]);
            (y?inside:edge)+=std::abs(color[i+1]-color[4*(((y+n-1)%n)*n+x)+1]);
        }
        require(valid && roughHi-roughLo>20 && wetHi-wetLo>40,"Invalid pavement normals or material channels");
        require(edge*(n-1)<1.4*inside,"A visible brightness seam crosses the pavement tile boundary");
    }
    // Opposing slopes must diffuse a pinprick highlight, even after BC5
    // reconstructs a unit normal. Flat surfaces retain their own roughness.
    jsd::Image normals{2,2,4,{}},channels{2,2,4,{}};
    for (int i=0;i<4;++i) {
        normals.rgba.insert(normals.rgba.end(),{128,128,255,255});
        channels.rgba.insert(channels.rgba.end(),{240,56,0,158});
    }
    const auto flat=prepareSurfaceRelief(normals,channels);
    for (int i=0;i<4;++i) {
        normals.rgba[i*4]=(i%2)?20:235;
        normals.rgba[i*4+2]=196;
    }
    const auto rough=prepareSurfaceRelief(normals,channels);
    require(flat.orm.back()[1]==56 && rough.orm.back()[1]>70 && rough.orm.front()==channels.rgba &&
            rough.orm.back()[3]==158 && std::abs(int(rough.normal.back()[1])-128)<2,
            "Unresolved grain failed to broaden highlights independently of water retention");
    const auto fresh=asphaltFinish({-38.f,0.f,51.f},.5f,0.f,0.f,0.f,-.10f);
    const auto aged=asphaltFinish({-38.f,0.f,51.f},.5f,0.f,0.f,0.f,.10f);
    require(fresh.r<aged.r && fresh.a>aged.a,"Surface age lost its colour or water response");
}

void weatherAndSignals() {
    static_assert(scene_detail::trafficHeadlampGain(1.f)>2.f*scene_detail::trafficHeadlampGain(0.f));
    static_assert(scene_detail::playerRunningGain(1.f)>8.35f && scene_detail::trafficRunningGain(1.f)>2.64f);
    static_assert(scene_detail::playerRunningGain(0.f)==1.f && scene_detail::trafficRunningGain(0.f)==1.f);
    for (unsigned tier=0;tier<4u;++tier) {
        const auto pool=scene_detail::housePoolRange(tier);
        const auto reach=scene_detail::houseOpticRange(tier);
        require(pool>2.f*scene_detail::entranceRange(tier) && reach>scene_detail::opticRange(tier),
            "Residential lamp range regressed");
        for (float radius:{pool,reach}) {
            float last=1.f;
            for (int i=0;i<=100;++i) {
                const auto weight=scene_detail::houseApproach(radius*(float(i)/100.f),radius);
                require(weight<=last && last-weight<.02f,"Abrupt porch transition");
                last=weight;
            }
            require(last==0.f,"Porch energy leaked beyond its reach");
        }
    }
    for (unsigned tier=0;tier<4u;++tier) {
        const float reach=scene_detail::opticRange(tier);
        const float pool=scene_detail::entranceRange(tier);
        require(pool>90.f && reach>=740.f && scene_detail::opticVisibility(500.f,reach)>.99f &&
            scene_detail::opticVisibility(reach,reach)==0.f,
            "An exterior lamp lost its long-range emitter or cut off before the fade");
        float previous=1.f,filter=0.f;
        for (unsigned i=0;i<=100u;++i) {
            const float distance=reach*float(i)*.01f;
            const float visibility=scene_detail::opticVisibility(distance,reach);
            const float blur=scene_detail::fixtureFilter(distance,pool);
            require(visibility<=previous && previous-visibility<.1f && blur>=filter,
                "Spotlight filtering reversed or the far optic popped on approach");
            previous=visibility;
            filter=blur;
        }
        require(filter==1.f && scene_detail::fixtureFilter(1.f,pool)==0.f,
            "Exterior spotlight filter did not resolve near the camera");
    }
    {
        using namespace scenery;
        const auto mask=makeSkylineWindowMask();
        const auto facade=makeSkylineColorMap();
        require(mask==makeSkylineWindowMask() && mask.size()==skylineWindowMaskEdge*skylineWindowMaskEdge*4u &&
            facade.size()==skylineColorEdge*skylineColorEdge*4u,"Skyline atlas must be reproducible and complete");
        unsigned warm=0,cool=0,unlit=0,groups=0;
        for (int row=0;row<skylineWindowCells;++row) {
            bool adjacent=false;
            for (int col=0;col<skylineWindowCells;++col) {
                unsigned red=0,blue=0;
                for (int y=0;y<skylineWindowCellPixels;++y) for (int x=0;x<skylineWindowCellPixels;++x) {
                    const int u=col*skylineWindowCellPixels+x,v=row*skylineWindowCellPixels+y;
                    const auto p=std::size_t(v*skylineWindowMaskEdge+u)*4u;
                    if ((row==0 || row==skylineWindowCells-1) && (col==0 || col==skylineWindowCells-1))
                        require(facade[p]==255 && facade[p+1]==255 && facade[p+2]==255,
                            "A wrapped facade mip tinted a solid roof or freight hall");
                    red+=mask[p];
                    blue+=mask[p+2u];
                }
                if ((row==0 || row==skylineWindowCells-1) && (col==0 || col==skylineWindowCells-1))
                    require(!red && !blue,"A wrapped window mip leaked light onto the roof");
                warm+=red>blue && red>0;
                cool+=blue>red && blue>0;
                unlit+=red+blue==0;
                groups+=adjacent && red+blue>0;
                adjacent=red+blue>0;
            }
        }
        require(warm>60 && cool>60 && unlit>360 && groups>100,
            "Skyline lost its lit suites, warm or cool rooms, or dark bays");
        using scene_detail::windowLightFalloff;
        // A 44 cm lamp is considerably thinner than a pixel here. Across
        // changes of scale, the row must conserve its area and its anchors.
        const auto band=RoofLightStrip::make({12,130,0},{-12,130,0},{0,.44f,0});
        const auto rear=RoofLightStrip::make({-12,130,0},{12,130,0},{0,.44f,0});
        const std::array strips{band,rear};
        require(band.count>1 && std::abs(band.sampleArea*float(band.count)-24.f*.44f)<.001f,
                "The distant roof lighting must integrate the full strip");
        for (float distance:{2000.f,2400.f,3000.f,3999.5f,4000.f,4200.f}) {
            gfx::Camera eye{{0,130.22f,-distance},{0,0,1},48.f,.08f};
            const scene_detail::ViewBounds view(eye,16.f/9.f);
            require(scene_detail::filteredRoofWeight(distance)==1.f &&
                    scene_detail::mastRadiance(distance)==scene_detail::mastRadiance(2000.f),
                    "A distant light changed representation or mast intensity");
            for (float h:{540.f,720.f,1080.f,2160.f}) {
                std::vector<gfx::ParticleSprite> row;
                scene_detail::appendRoofLighting(row,strips,view,2.f*view.vertical/h,
                    6400.f,{.1f,1.f,.8f,1.f},1.f);
                require(row.size()==band.count,"A distant lamp vanished or the back wall lit through the tower");
                float energy=0.f;
                for (unsigned j=0;j<row.size();++j) {
                    const auto& spot=row[j];
                    require(rf::length(spot.position-band.first-band.step*float(j))<.001f &&
                        spot.style==gfx::ParticleStyle::Light && spot.color.a==1.f &&
                        std::abs(spot.color.b-.8f*spot.color.g)<.00001f,
                        "The skyline moved an emitter or changed its colour");
                    energy+=.436f*spot.color.g*spot.size*spot.size;
                }
                require(std::abs(energy-24.f*.44f)<.002f,"Resolution changes altered the projected light energy");
            }
        }
        require(scene_detail::filteredRoofWeight(300.f)==0.f &&
                std::abs(scene_detail::filteredRoofWeight(770.f)-.5f)<.0001f,
                "Near and distant trim must exchange intensity smoothly");
        gfx::Material pane;
        pane.emissive={1.6f,1.f,.8f,1};
        pane.emissiveTexture={7};
        auto dayPane=pane;
        scene_detail::resolveWindowLight(dayPane,0.f,.85f);
        require(!dayPane.emissiveTexture.value && dayPane.emissive.r==0.f &&
            dayPane.emissive.g==0.f && dayPane.emissive.b==0.f && !dayPane.filterDistantEmission,
            "Disabling daylight room masks must not turn a facade into a uniform emitter");
        scene_detail::resolveWindowLight(pane,.5f,.5f);
        require(pane.emissiveTexture.value==7 && pane.emissive.r==.4f &&
            pane.emissive.g==.25f && pane.emissive.b==.20f && pane.filterDistantEmission,
            "Twilight must fade masked room light continuously while retaining its hue");
        require(windowLightFalloff(0.f)==1.f && windowLightFalloff(2000.f*2000.f)>.7f &&
            windowLightFalloff(7100.f*7100.f)<.35f,"Distant lights faded early or failed to roll off at the skyline");
    }
    {
        const gfx::Camera eye{{0,1.8f,0},{0,0,1},48.f,.08f};
        const scene_detail::ViewBounds view(eye,16.f/9.f);
        WeatherFrame weather;
        weather.seconds=88321.25;
        weather.wetness=1.f;
        const auto drops=[&](float intensity,float access=1.f,V3 motion={}) {
            std::vector<gfx::ParticleSprite> sprites;
            weather.rain=intensity;
            scene_detail::appendMinimalRain(sprites,view,weather,motion,access,0.f);
            return sprites;
        };
        const auto shower=drops(.48f),heavy=drops(1.f),paused=drops(1.f);
        const auto moving=drops(1.f,1.f,{0,0,32});
        require(drops(0.f).empty() && drops(1.f,0.f).empty(),"Dry or sheltered view showed rain");
        require(shower.size()>10 && shower.size()<heavy.size() && heavy.size()<=scene_detail::minimalRainLimit &&
            paused.size()==heavy.size() && moving.size()==heavy.size(),"Minimal rain budget or density");
        weather.seconds+=1./60.;
        const auto next=drops(1.f);
        unsigned changed=0,stretched=0;
        for (std::size_t i=0;i<heavy.size();++i) {
            const auto& d=heavy[i];
            require(d.style==gfx::ParticleStyle::PrelitRain && !d.flight && d.velocity.y<0.f &&
                d.size>0.f && d.color.a>0.f && rf::distance(d.position,paused[i].position)==0.f,
                "Minimal rain must be deterministic and use only falling streaks");
            changed+=i<next.size() && rf::distance(d.position,next[i].position)>.01f;
            stretched+=rf::distance(d.velocity,moving[i].velocity)>.01f;
        }
        require(changed>25u && stretched>25u,"Minimal rain failed to track clock or car movement");
    }
    WorldWeather noon(37,12.),midnight(37,0.);
    require(noon.sample().sunDirection().y>.80f && midnight.sample().sunDirection().y<-.80f,
        "The sky did not complete a solar orbit");
    auto beforeMidnight=midnight.sample();
    auto afterMidnight=beforeMidnight;
    beforeMidnight.hours=23.999f;
    afterMidnight.hours=.001f;
    ++afterMidnight.elapsedDays;
    require(rf::distance(beforeMidnight.sunDirection(),afterMidnight.sunDirection())<.001f &&
        rf::distance(beforeMidnight.moonDirection(),afterMidnight.moonDirection())<.001f &&
        midnight.sample().moonDirection().y>.73f && noon.sample().moonDirection().y<-.73f,
        "A celestial orbit jumped at midnight or the moon missed the night sky");
    const auto lightingSettings=gfx::GraphicsSettings::high();
    const auto illuminate=[](const WeatherFrame& weather,bool haze,const gfx::GraphicsSettings& settings) {
        gfx::Environment environment;
        environment.image={1};
        const auto levels=scene_detail::applyCityEnvironment(environment,weather,settings,{2},true,
            gfx::Quality::High,haze);
        return std::pair{environment,levels};
    };
    const auto [clearDay,dayLights]=illuminate(noon.sample(),true,lightingSettings);
    const auto [clearNight,nightLights]=illuminate(midnight.sample(),true,lightingSettings);
    gfx::Environment underpass;
    auto maxLights=gfx::GraphicsSettings::max();
    auto wetNight=midnight.sample();
    wetNight.wetness=1.f;
    for (auto preset:graphicsPresets) {
        const auto options=graphics(preset,PerformanceTier::Accelerated);
        for (auto rain:{0.f,1.f}) {
            auto road=wetNight;
            road.rain=rain;
            gfx::Environment env;
            env.contactShadows=true;
            scene_detail::applyCityEnvironment(env,road,options.renderer,{2},options.atmosphere,
                options.clouds,options.haze,preset==GraphicsPreset::Max);
            require(!env.contactShadows,"Wet road lighting repeated the screen-space contact taps");
        }
        auto dry=wetNight;
        dry.wetness=dry.rain=0.f;
        gfx::Environment env;
        env.contactShadows=true;
        scene_detail::applyCityEnvironment(env,dry,options.renderer,{2},options.atmosphere,
            options.clouds,options.haze,preset==GraphicsPreset::Max);
        require(env.contactShadows,"Dry weather lost the caller's contact-shadow policy");
    }
    const auto wetLamps=scene_detail::applyCityEnvironment(underpass,wetNight,maxLights,{2},true,
        gfx::Quality::Ultra,true,true);
    require(underpass.diffuseIrradiance.skyMaskEnabled && clearDay.diffuseIrradiance.skyMaskEnabled &&
        underpass.ambientIntensity<clearNight.ambientIntensity && wetLamps.streetLamps>0.f,
        "Max wet night requires local lights, sky occlusion and darker street fill");
    maxLights.shadows=gfx::Quality::Off;
    scene_detail::applyCityEnvironment(underpass,wetNight,maxLights,{2},true,gfx::Quality::Ultra,true,true);
    require(!underpass.diffuseIrradiance.skyMaskEnabled,"Shadow-off must also disable deck occlusion");
    auto cloudyNight=midnight.sample();
    cloudyNight.kind=Weather::Overcast;
    cloudyNight.cloud=.66f;
    const auto nightCloud=illuminate(cloudyNight,true,lightingSettings).first;
    require(clearNight.moon.intensity>.5f && clearNight.stars.enabled && !clearDay.stars.enabled &&
        clearDay.moon.intensity==0.f && nightCloud.moon.intensity==0.f && !nightCloud.stars.enabled,
        "Celestial deltas did not follow daylight or cloud occlusion");
    const auto atNight=[&](float density,float lamps,float centreX) {
        auto environment=clearNight;
        scene_detail::applySkyPollution(environment,midnight.sample(),density,lamps,{centreX,0.f,0.f});
        return environment;
    };
    const auto rural=atNight(0.f,0.f,3700.f);
    const auto litLane=atNight(0.f,2.4f,3700.f);
    const auto fringe=atNight(.34f,0.f,900.f);
    const auto centre=atNight(1.f,4.7f,0.f);
    const auto western=atNight(.47f,1.4f,-390.f);
    require(rural.stars.enabled && rural.stars.intensity>litLane.stars.intensity*2.f &&
        fringe.stars.intensity>centre.stars.intensity*3.f && rural.stars.intensity>centre.stars.intensity*20.f &&
        rural.skyColor.b<.045f && rural.horizonGlow.r<centre.horizonGlow.r*.1f &&
        rf::length(centre.horizonGlowDirection)==0.f && western.horizonGlowDirection.x<-.9f &&
        centre.moon.intensity==rural.moon.intensity,
        "Road lamps and the city dome must dim stars continuously without hiding the Moon");
    const auto acrossBoundary=atNight(0.f,0.f,900.f);
    require(acrossBoundary.stars.intensity==fringe.stars.intensity,
        "The beltway density floor introduced a step in star intensity");
    auto daytime=clearDay;
    scene_detail::applySkyPollution(daytime,noon.sample(),1.f,4.7f,{0.f,0.f,0.f});
    require(daytime.horizonGlow.r==clearDay.horizonGlow.r && daytime.sunIntensity==clearDay.sunIntensity,
        "An artificial light dome appeared during daylight");
    auto later=noon.sample();
    later.seconds=10800.;
    const auto steady=illuminate(later,true,lightingSettings).first;
    later.wind={6.f,0.f,-5.f};
    const auto gust=illuminate(later,true,lightingSettings).first;
    require(rf::distance(steady.atmosphere.wind,gust.atmosphere.wind)*float(later.seconds)<100.f,
        "A gust applied to all elapsed travel displaced clouds by kilometres");
    auto cloudy=steady;
    cloudy.atmosphere.cloudCoverage=1.f;
    cloudy.atmosphere.cloudDensity=1.38f;
    cloudy.atmosphere.cloudThickness=101.f;
    float minTransmission=1.f,maxTransmission=0.f;
    for (int i=0;i<32;++i) {
        const float t=gfx::cloudTransmission(cloudy,cloudy.sunDirection,{float(i)*84.f,3.f,0.f});
        require(t>=0.f && t<=1.f,"Cloud attenuation exceeded the physical interval");
        minTransmission=std::min(minTransmission,t);
        maxTransmission=std::max(maxTransmission,t);
    }
    cloudy.atmosphere.clouds=gfx::Quality::Off;
    require(minTransmission<.1f && maxTransmission>minTransmission &&
        gfx::cloudTransmission(cloudy,cloudy.sunDirection)==1.f,
        "The cloud layer did not modulate direct illumination or respect the clouds switch");
    gfx::Environment moonlit,clouded;
    scene_detail::applyCityEnvironment(moonlit,midnight.sample(),gfx::GraphicsSettings::max(),{2},true,
        gfx::Quality::Ultra,true,true);
    scene_detail::applyCityEnvironment(clouded,cloudyNight,gfx::GraphicsSettings::max(),{2},true,
        gfx::Quality::Ultra,true,true);
    require(moonlit.skyColor.g>clouded.skyColor.g*2.f && moonlit.sunIntensity==0.f &&
        moonlit.skyColor.g*moonlit.ambientIntensity<clearDay.skyColor.g*clearDay.ambientIntensity*.1f,
        "Moonlit surface fill must follow cloud cover and stay dimmer than daytime light");
    gfx::Environment clearMax;
    scene_detail::applyCityEnvironment(clearMax,noon.sample(),gfx::GraphicsSettings::max(),{2},true,
        gfx::Quality::Ultra,true,true);
    require(clearMax.bloomScale>clearDay.bloomScale && clearMax.sunIntensity>clearDay.sunIntensity &&
        clearMax.imageBackgroundWeight<=.13f && clearMax.imageLightingWeight>.45f,
        "Max lost its direct sunlight, reflected sky or optical response");
    require(moonlit.bloomScale>clearMax.bloomScale && moonlit.exposureKey<clearMax.exposureKey &&
        moonlit.exposureBiasEV<clearMax.exposureBiasEV,"Max lost its night highlight and ambient separation");
    const auto [maximumDay,maximumLights]=illuminate(noon.sample(),true,gfx::GraphicsSettings::max());
    require(clearNight.groundColor.g*clearNight.ambientIntensity<clearDay.groundColor.g*clearDay.ambientIntensity*.28f &&
        nightLights.fixtures>.85f && clearDay.stars.intensity<clearNight.stars.intensity*.10f &&
        maximumDay.shadowDistance>clearDay.shadowDistance*1.20f,
        "Night contrast, powered fixtures or the extended Max shadow coverage were lost");
    auto rainy=noon.sample();
    rainy.kind=Weather::HeavyRain;
    rainy.cloud=.97f;
    rainy.fog=.58f;
    rainy.rain=.98f;
    const auto [rainyDay,rainLights]=illuminate(rainy,true,lightingSettings);
    rainy.hours=0.f;
    const auto rainNight=illuminate(rainy,true,lightingSettings).first;
    rainy.hours=12.f;
    require(!rainNight.stars.enabled && rainNight.moon.intensity==0.f,
        "Stars or the moon showed through heavy rain");
    require(rainNight.rainIntensity>.9f && clearNight.rainIntensity==0.f && clearNight.exposureKey<clearDay.exposureKey,
        "Water-film motion and exposure metering must follow rain and daylight independently");
    require(clearDay.sunIntensity>rainyDay.sunIntensity*5.f && rainyDay.sunIntensity==0.f &&
        clearNight.sunIntensity==0.f && clearNight.skyColor.b>clearNight.skyColor.r &&
        rainyDay.sunAngularRadius>clearDay.sunAngularRadius &&
        nightLights.streetLamps>rainLights.streetLamps && rainLights.streetLamps>0.f && dayLights.streetLamps==0.f,
        "Solar energy, cloud softness or fixture output lost its weather response");
    require(clearDay.exposureBiasEV<-.1f && clearNight.exposureBiasEV==0.f &&
            rainyDay.exposureBiasEV<clearDay.exposureBiasEV &&
            rainLights.streetLamps<.27f*nightLights.streetLamps &&
            rainLights.headlamps<.58f*nightLights.headlamps &&
            rainLights.headlamps>dayLights.headlamps && rainyDay.bloomScale<clearDay.bloomScale,
            "Daylight headroom or weather-adjusted daytime lamps lost their limits");
    auto sunrise=noon.sample();
    sunrise.hours=6.4f;
    const auto lowSun=illuminate(sunrise,true,lightingSettings).first;
    require(lowSun.sunIntensity>0.f && lowSun.sunColor.r<clearDay.sunColor.r &&
        lowSun.sunColor.b*clearDay.sunColor.r<lowSun.sunColor.r*clearDay.sunColor.b*.65f,
        "Low-angle sunlight lost its dimmer, warmer optical transmission");
    auto afternoon=noon.sample();
    afternoon.hours=17.17f;
    afternoon.cloud=.18f;
    const auto lateLight=illuminate(afternoon,true,lightingSettings).second;
    afternoon.cloud=.97f;
    const auto darkerStreet=illuminate(afternoon,true,lightingSettings).second;
    require(lateLight.streetLamps<.05f && darkerStreet.streetLamps>lateLight.streetLamps+.17f,
        "Streetlights compete with direct sun or fail to return under cloud at the same sun angle");
    auto afterRain=noon.sample();
    afterRain.wetness=.92f;
    const auto wetDay=illuminate(afterRain,true,lightingSettings).first;
    require(clearMax.daylightGrade.strength==1.f && moonlit.daylightGrade.strength==0.f &&
        clearNight.daylightGrade.strength==0.f && rainNight.daylightGrade.strength==0.f,
        "Daylight grade bled into the night resolve");
    require(clearMax.daylightGrade.finish==1.f && moonlit.daylightGrade.finish==1.f &&
        rainNight.daylightGrade.finish>0.f && clearDay.daylightGrade.finish<clearMax.daylightGrade.finish &&
        wetDay.daylightGrade.valid() && rainNight.daylightGrade.valid(),
        "The scene finish must stay active through weather and light changes");
    require(wetDay.daylightGrade.wetness>.95f && clearDay.daylightGrade.wetness==0.f &&
        wetDay.rainIntensity==0.f && rainyDay.daylightGrade.lowSun==0.f &&
        lowSun.daylightGrade.lowSun>.5f && clearDay.daylightGrade.lowSun==0.f,
        "Residual water, overcast skies and golden hour must respond independently");
    auto hourSweep=noon.sample();
    float previousGrade=0.f;
    for (unsigned step=0;step<=360u;++step) {
        hourSweep.hours=5.f+float(step)/120.f;
        const auto look=illuminate(hourSweep,true,lightingSettings).first.daylightGrade;
        require(look.strength>=previousGrade && look.strength-previousGrade<.035f &&
                look.strength<=1.f && look.lowSun>=0.f && look.lowSun<=1.f,
                "Daylight grading jumped during the morning handover");
        previousGrade=look.strength;
    }
    require(wetDay.groundColor.g<clearDay.groundColor.g*.8f &&
        wetDay.sunIntensity==clearDay.sunIntensity &&
        wetDay.aerial.extinctionPerMetre==clearDay.aerial.extinctionPerMetre,
        "Residual wetness must darken ground bounce without extending storm haze or clouding the sun");
    require(rainyDay.aerial.extinctionPerMetre>clearDay.aerial.extinctionPerMetre &&
        rainyDay.aerial.scaleHeightMetres<clearDay.aerial.scaleHeightMetres,
        "Rain did not confine denser haze to the near-ground layer");
    auto noVolume=lightingSettings;
    noVolume.volumetricFog=gfx::Quality::Off;
    const auto [hazeOnly,hazeLights]=illuminate(rainy,true,noVolume);
    const auto [clearAir,airLights]=illuminate(rainy,false,noVolume);
    require(hazeOnly.aerial.extinctionPerMetre==rainyDay.aerial.extinctionPerMetre &&
        clearAir.aerial.extinctionPerMetre==0.f && clearAir.fogDensity==0.f,
        "Analytic haze changed with the volumetric quality setting");

    auto edge=noon.sample();
    const float exchangeHour=6.f+std::asin(.245f/.86f)*(12.f/rf::pi);
    edge.hours=exchangeHour-.001f;
    const auto [twilightSky,twilightLights]=illuminate(edge,true,lightingSettings);
    edge.hours=exchangeHour+.001f;
    const auto [daySky,dayEdgeLights]=illuminate(edge,true,lightingSettings);
    require(twilightSky.image.value==2u && daySky.image.value==1u &&
        twilightSky.imageLightingWeight<.0001f && daySky.imageLightingWeight<.0001f &&
        std::abs(twilightSky.sunIntensity-daySky.sunIntensity)<.001f,
        "The HDR sky handoff introduced a visible lighting step");

    noon.advance(WorldWeather::dayDuration);
    require(std::abs(noon.sample().hours-12.f)<.0001f,"A full day and night must last 30 minutes");
    WorldWeather trial(711),repeat(711),otherSeed(712);
    const auto fresh=trial.sample();
    require(fresh.kind==Weather::Clear && fresh.rain==0.f && fresh.wetness==0.f &&
        fresh.secondsUntilChange>=90.f && fresh.secondsUntilChange<=210.f && fresh.nextKind!=fresh.kind,
        "A new session did not start dry with a forecast");
    require(fresh.secondsUntilChange!=otherSeed.sample().secondsUntilChange || fresh.nextKind!=otherSeed.sample().nextKind,
        "Changing the weather seed did not affect the forecast");

    WorldWeather saved(711),restored(0);
    saved.advance(fresh.secondsUntilChange-.5);
    const auto beforeSave=saved.sample();
    std::stringstream save;
    save.precision(std::numeric_limits<double>::max_digits10);
    saved.write(save);
    require(restored.read(save) && restored.sample().nextKind==beforeSave.nextKind &&
        std::abs(restored.sample().secondsUntilChange-beforeSave.secondsUntilChange)<.00001f,
        "A saved forecast did not resume the same countdown and weather");
    saved.advance(1.);
    restored.advance(1.);
    require(restored.sample().kind==beforeSave.nextKind && restored.sample().nextKind==saved.sample().nextKind &&
        std::abs(restored.sample().secondsUntilChange-saved.sample().secondsUntilChange)<.00001f,
        "Restored weather changed to a different forecast");

    std::array<bool,unsigned(Weather::Count)> seen{};
    unsigned age=0,minDuration=200,maxDuration=0;
    float largestRain=0,lowestWetness=1;
    bool drying=false,consecutiveUnsettled=false;
    unsigned clearSeconds=0;
    constexpr unsigned sampleSeconds=18000;
    for (unsigned i=0;i<sampleSeconds;++i) {
        const auto before=trial.sample();
        trial.advance(1.);
        repeat.advance(.5); repeat.advance(.5);
        const auto after=trial.sample();
        const auto repeated=repeat.sample();
        require(std::abs(before.cloud-after.cloud)<.08f && std::abs(before.rain-after.rain)<.09f &&
            std::abs(before.fog-after.fog)<.08f && rf::length(before.wind-after.wind)<.80f &&
            std::abs(before.wetness-after.wetness)<.08f,
            "Weather, wind or road wetness changed abruptly during its blend");
        require(after.kind==repeated.kind && after.nextKind==repeated.nextKind &&
            std::abs(after.secondsUntilChange-repeated.secondsUntilChange)<.001f && std::abs(after.hours-repeated.hours)<.001f,
            "Weather events depend on frame duration for the same seed");
        require(after.nextKind!=after.kind && after.secondsUntilChange>0.f,
            "Weather forecast repeated the current conditions or expired");
        clearSeconds+=unsigned(after.kind==Weather::Clear);
        seen[unsigned(after.kind)]=true;
        largestRain=std::max(largestRain,after.rain);
        lowestWetness=std::min(lowestWetness,after.wetness);
        drying|=after.rain<.001f && after.wetness>.20f && before.wetness>after.wetness;
        if (after.kind==before.kind) {
            ++age;
            require(after.nextKind==before.nextKind && std::abs(before.secondsUntilChange-after.secondsUntilChange-1.f)<.001f,
                "Weather countdown or forecast changed before the scheduled event");
        } else {
            minDuration=std::min(age,minDuration);
            maxDuration=std::max(age,maxDuration);
            consecutiveUnsettled|=before.kind!=Weather::Clear && after.kind!=Weather::Clear;
            require(after.kind==before.nextKind && before.secondsUntilChange<=1.001f,
                "Weather did not change as scheduled");
            age=1;
        }
        const auto a=signalAspect(i*.25,71u,false),b=signalAspect(i*.25,71u,true);
        require(a==SignalAspect::Red || b==SignalAspect::Red,"Cross traffic has a simultaneous green or amber signal");
    }
    require(std::all_of(seen.begin(),seen.end(),[](bool found){return found;}) && maxDuration>minDuration+30u &&
        largestRain>.91f && lowestWetness<.10f && drying && consecutiveUnsettled && clearSeconds>sampleSeconds*45u/100u,
        "Weather events lacked variety or the pavement failed to dry between rain");
    WorldWeather skipped(711);
    skipped.advance(sampleSeconds);
    const auto final=trial.sample(),jumped=skipped.sample();
    require(jumped.kind==final.kind && jumped.nextKind==final.nextKind &&
        std::abs(jumped.secondsUntilChange-final.secondsUntilChange)<.001f,
        "Advancing across several weather events changed the forecast sequence");
    const OpenWorld layout;
    const auto& route=layout.track(Venue::River);
    WeatherSurface outdoor(route,&layout);
    const auto straight=cityLayout().streets().front().at(22.f);
    WeatherFrame frame;
    frame.wetness=frame.rain=0.f;
    outdoor.setWeather(frame);
    const auto dry=outdoor.tirePatch(straight,{1,0,0},.34f,.26f);
    frame.wetness=1.f;
    frame.rain=.91f;
    outdoor.setWeather(frame);
    const auto wet=outdoor.tirePatch(straight,{1,0,0},.34f,.26f);
    require(dry.material.surface==Surface::Asphalt && wet.material.surface==Surface::Wet &&
        wet.material.grip<dry.material.grip*.81f && wet.material.waterDepth>.0013f && wet.height==dry.height,
        "Rain did not wet the outdoor tire contact");
    for (const auto venue:seriesVenues) {
        const auto p=layout.track(venue).lane(0.f,0.f);
        require(outdoor.ground(p.x,p.z).material.surface==Surface::Wet,"Rain did not reach a city race grid");
    }
    verifyWetPersistence(require,outdoor);
}
void ambientTrafficFleet() {
    SpeedDisplay dial;
    const auto km=[&](float speed){ return dial.sample(speed/3.6f,UnitSystem::Metric); };
    require(km(50.f)==50 && km(50.51f)==50 && km(50.76f)==50 && km(50.81f)==51 &&
        km(50.49f)==51 && km(50.19f)==50 && km(131.f)==131 && km(.1f)==0,
        "Speedometer flickered or failed to follow a rapid speed change");
    require(km(100.f)==100 && dial.sample(100.f/3.6f,UnitSystem::Imperial)==62 &&
        dial.sample(100.7f/3.6f,UnitSystem::Imperial)==62 && km(100.7f)==101,
        "Speedometer threshold did not follow display units");
    using trafficSpacing::followingSpeed;
    using trafficSpacing::mergeGapOpen;
    require(followingSpeed(1.70f,5.f,0.f,3.8f,0.f)==0.f && followingSpeed(7.f,15.f,4.f,3.8f,0.f)<5.f,
        "Traffic did not leave safe clearance to a stopped or slowing leader");
    require(followingSpeed(52.f,25.f,25.f,4.f,0.f)>followingSpeed(52.f,25.f,25.f,2.7f,1.f),
        "Traffic headway did not grow on wet roads");
    require(!mergeGapOpen(-44.f,30.f,21.f,1.f,4.7f,0.f) &&
        mergeGapOpen(-44.f,30.f,21.f,3.5f,4.7f,0.f) &&
        !mergeGapOpen(7.f,0.f,21.f,1.f,4.7f,1.f),
        "The merge must yield to a closing or stopped leader and accept cleared gaps");
    require(AmbientTraffic::targetPopulation(false,0.f,12.f)==18u &&
        AmbientTraffic::targetPopulation(false,1.f,12.f)==42u &&
        AmbientTraffic::targetPopulation(false,1.f,8.f)==56u &&
        AmbientTraffic::targetPopulation(false,1.f,18.f)==56u &&
        AmbientTraffic::targetPopulation(true,1.f,8.f)==52u &&
        AmbientTraffic::targetPopulation(true,1.f,22.f)==38u,
        "Off-peak and rush-hour traffic populations differ from their schedule");
    std::array<unsigned,carModelCount> appearances{};
    constexpr unsigned samples=20000;
    for (unsigned seed=0;seed<samples;++seed) {
        const auto model=AmbientTraffic::modelFor(seed);
        require(playableCar(model) || trafficVariant(model),"Ambient traffic selected an unavailable model");
        ++appearances[unsigned(model)];
    }
    unsigned carriers=0,freight=0;
    for (unsigned seed=0;seed<samples;++seed) {
        const auto model=AmbientTraffic::modelAt(seed,{3740,1,-3580},true);
        carriers+=model==CarClass::Portliner;
        freight+=model==CarClass::Portliner || model==CarClass::GritlineLorry;
        require(AmbientTraffic::modelAt(seed,{0,0,0},true)==AmbientTraffic::modelFor(seed) &&
                AmbientTraffic::modelAt(seed,{3740,1,-3580},false)!=CarClass::Portliner,
                "Freight mix leaked outside Southhaven or placed a rigid on a short bend");
    }
    const auto& carrier=carSpec(CarClass::Portliner);
    require(!playableCar(CarClass::Portliner) && carrier.length>8.9f && carrier.wheelbase>5.6f &&
            carrier.height>3.65f && carrier.mass>8000.f && carriers>samples*.26f && carriers<samples*.30f &&
            freight>samples*.45f && freight<samples*.53f,"Portliner specification or dock freight share changed");
    std::cout<<"Southhaven straight spawns "<<carriers<<" Portliners, "<<freight<<" trucks of "<<samples<<'\n';
    for (auto model:AmbientTraffic::spawnModels) {
        const auto cap=model==CarClass::GritlineLorry?80.f:100.f;
        require(std::abs(3.6f*AmbientTraffic::motorwayLimit(model)-cap)<.01f,"Traffic speed class");
    }
    require(std::abs(3.6f*AmbientTraffic::motorwayLimit(CarClass::Portliner)-80.f)<.01f,
        "Motorway container truck speed");
    float slowest=1.f,fastest=1.f;
    for (unsigned driver=1;driver<=samples;++driver) {
        const float pace=AmbientTraffic::cruiseFactor(driver);
        require(pace>=.8f && pace<=1.f,"Ambient cruise exceeds the posted limit or its pacing range");
        const float citySpeed=AmbientTraffic::streetCruise(50.f/3.6f,pace)*3.6f;
        require(citySpeed>=48.f && citySpeed<=50.01f &&
            AmbientTraffic::streetCruise(80.f/3.6f,pace)<=50.f/3.6f &&
            AmbientTraffic::streetCruise(15.f/3.6f,pace)<=15.f/3.6f,"Ambient street cruise lost its cap");
        slowest=std::min(slowest,pace);
        fastest=std::max(fastest,pace);
    }
    require(slowest<.801f && fastest>.999f,"Ambient traffic does not use the full cruise variation");
    unsigned specialAppearances=0;
    for (const auto model:playableCars) {
        if (model==careerStarterCar) continue;
        require(appearances[unsigned(model)]>25u,"A playable model is missing from rare traffic");
        specialAppearances+=appearances[unsigned(model)];
    }
    require(specialAppearances>samples*.044f && specialAppearances<samples*.056f,
        "Rare cars must account for approximately one in twenty ambient vehicles");
    for (const auto model:AmbientTraffic::spawnModels) {
        require(appearances[unsigned(model)]>samples*.033f,"A common traffic body is rarely selected");
        require(model==careerStarterCar || (trafficVariant(model) && !playableCar(model)),
            "Traffic-only variants must stay out of the playable catalog");
    }
}

void cabinOccupancyAndParking() {
    for (const auto model:{CarClass::SolsticeR,CarClass::GritlineRoadster,CarClass::GritlinePickup,
                           CarClass::GritlineVan,CarClass::GritlineSedan,CarClass::GritlineWagon,careerStarterCar}) {
        const unsigned capacity=vehicleSeatCount(model);
        unsigned populations=0;
        for (unsigned seed=0;seed<1024u;++seed) {
            const auto occupied=AmbientTraffic::occupantsFor(model,seed);
            require((occupied&1u) && occupied<(1u<<capacity) && occupied==AmbientTraffic::occupantsFor(model,seed),
                "Traffic must always carry a driver and occupy only seats in its cabin");
            populations|=1u<<std::popcount(occupied);
        }
        require(populations==((1u<<(capacity+1u))-2u),"Traffic should fill any number of its available seats");
    }

    std::vector<ParkingBay> bays;
    for (unsigned index=0;index<40u;++index)
        bays.push_back({{float(index)*8.f,3.8f,0.f},{0.f,.015f,1.f},2.1f,5.75f,index,index%2u==0u});
    for (unsigned index=0;index<16u;++index)
        bays.push_back({{float(index)*8.f,3.8f,10.f},{0,0,1},.8f,1.f,64u+index});
    jsd::PhysicsWorld world;
    const auto parked=populateParking(bays,world);
    require(parked.cars.size()>10u && parked.cars.size()<35u,"Parking must leave some marked spaces free");
    for (const auto& car:parked.cars) {
        require(car.ground.z==0.f && car.ground.y==3.8f,"A parked car overflowed a bay or moved to the ground floor");
        const auto hit=world.rayCast(car.ground+V3{0,3.f,0},car.ground);
        require(hit && hit->position.y>car.ground.y+.80f,"The parked car needs a solid collision shape");
        const auto forward=rf::transformVector(car.pose(),{0,0,1});
        require(forward.y>.012f && forward.z>.99f,"The parked chassis did not follow the grade of its bay");
    }
}

void loadingCinema() {
    using namespace std::chrono_literals;
    LoadingClock clock;
    const auto now=std::chrono::steady_clock::now();
    require(clock.sample(now) && !clock.sample(now+1ms) && clock.sample(now+34ms) &&
            clock.sample(now+2s) && !clock.sample(now+2001ms) && clock.sample(now+2002ms,true),
            "Loading camera refresh and forced capture");
    require(LoadingShot::at(0.f).index==0 && LoadingShot::at(3.f).phase==.5f &&
            LoadingShot::at(5.99f).phase>.999f && LoadingShot::at(6.f).index==1 &&
            LoadingShot::at(12.f).index==2 && LoadingShot::at(18.f).index==0,"Live loading camera timing");
    Race preview(Venue::River,productionCar,{},1,initialGrid(),true);
    auto& car=preview.racers.front().vehicle;
    car.bodyStyle.paint=7;
    car.bodyStyle.options[unsigned(BodyPart::Tint)]=2;
    car.setup.rideOffset=-.035f;
    car.damage.wingLost=true;
    car.bodyWetness=.72f;
    car.bodyDirt=.11f;
    const auto shot=LoadingCar::from(car);
    car.bodyStyle={};
    car.damage={};
    require(shot.model==productionCar && shot.style.paint==7 && shot.style[BodyPart::Tint]==2 &&
        shot.setup.rideOffset==-.035f && shot.damage.wingLost && shot.wetness==.72f && shot.dirt==.11f,
        "Loading camera lost the incoming vehicle or borrowed its state");
}

void minimapCompass() {
    const auto& points=hud_detail::compass;
    constexpr std::array<V3,4> rim{{{0,0,-1},{1,0,0},{0,0,1},{-1,0,0}}};
    for (unsigned i=0;i<4;++i) {
        const auto forward=points[i].axis;
        const auto right=rf::cross(forward,{0,1,0});
        for (unsigned j=0;j<4;++j)
            require(rf::distance(points[j].rim(right,forward),rim[(j+4-i)%4])<.001f,
                "Rotating minimap misplaced a compass label");
        require(rf::distance(hud_detail::WorldMapProjection::direction(forward),rim[i])<.001f,
            "Compass disagrees with the full map");
    }
}
void minimapDistrictLabel() {
    using namespace hud_detail;
    const auto& city=cityLayout();
    const auto& bounds=city.bounds();
    double area=0.;
    for (std::size_t i=0;i<mapDistricts.size();++i) {
        const auto& item=mapDistricts[i];
        require(districtAt(item.position)==i,"District anchor outside its own area");
        for (std::size_t j=0;j<i;++j) {
            const auto& other=mapDistricts[j];
            require(item.name!=other.name && (item.ink.r!=other.ink.r || item.ink.g!=other.ink.g || item.ink.b!=other.ink.b),
                "District key reused a name or colour");
        }
    }
    for (const auto& strip:districtStrips()) {
        const auto& p=strip.points;
        for (const auto v:p)
            require(v.x>=bounds.lo.x-.01f && v.x<=bounds.hi.x+.01f &&
                    v.z>=bounds.lo.z-.01f && v.z<=bounds.hi.z+.01f,"District crossed the surveyed city edge");
        const auto bottom=p[1].x-p[0].x,top=p[2].x-p[3].x;
        require(bottom>=-.001f && top>=-.001f && top+bottom>0.f && p[2].z>p[0].z,"Inverted district fill");
        area+=.5*double(bottom+top)*double(p[2].z-p[0].z);
        require(districtAt((p[0]+p[1]+p[2]+p[3])*.25f)==strip.district,"Strip colour differs from the driving district");
    }
    const auto extent=bounds.hi-bounds.lo;
    require(std::abs(area-double(extent.x)*extent.z)<50.,"Districts leave a gap or overlap");
    require(mapDistricts[districtAt(airport::worldOrigin)].name=="AIRPORT" &&
            mapDistricts[districtAt(northstar::origin)].name=="NORTHSTAR" &&
            mapDistricts[districtAt({3780,0,-3380})].name=="SOUTHHAVEN","Districts moved away from their landmarks");

    double length=0.,major=0.,verge=0.;
    unsigned changes=0;
    for (const auto& edge:districtBorders()) {
        const auto distance=rf::flatDistance(edge.a,edge.b);
        require(distance>0.f && edge.left!=edge.right,"Empty district border");
        if (edge.source==DistrictSource::Verge) {
            const auto onRim=[&](V3 p){ return p.x==bounds.lo.x || p.x==bounds.hi.x || p.z==bounds.lo.z || p.z==bounds.hi.z; };
            require((onRim(edge.a) || onRim(edge.b)) && distance<=160.f,"A district cuts across a block");
            verge+=distance;
            continue;
        }
        length+=distance;
        const bool motorway=edge.source==DistrictSource::Motorway;
        if (motorway || city.streets().at(edge.road).lanesPerDirection()>1) major+=distance;
        for (float t:{0.f,.25f,.5f,.75f,1.f}) {
            const auto p=rf::mix(edge.a,edge.b,t);
            if (motorway) {
                const auto& road=city.highway().sections().at(edge.road);
                float best=1.e6f;
                for (std::size_t i=1;i<road.stations.size();++i) {
                    auto a=road.stations[i-1].center,b=road.stations[i].center;
                    a.y=b.y=0.f;
                    const float u=rf::clamp(rf::dot(p-a,b-a)/std::max(.0001f,rf::dot(b-a,b-a)));
                    best=std::min(best,rf::flatDistance(p,rf::mix(a,b,u)));
                }
                require(road.mainline() && best<.55f,"Motorway border left the centreline");
            } else {
                const auto& road=city.streets().at(edge.road);
                const auto s=std::clamp(road.project(p).along,0.f,road.length);
                require(!road.rampDirection && road.access==CityStreet::AirportAccess::Public &&
                    rf::flatDistance(p,road.at(s))<.60f,"District crossed a block instead of following the street");
            }
        }
        if (distance<70.f) continue;
        const auto mid=rf::mix(edge.a,edge.b,.5f);
        const auto n=rf::normalized(V3{edge.b.z-edge.a.z,0,edge.a.x-edge.b.x});
        require(districtAt(mid-n*2.f)==edge.left && districtAt(mid+n*2.f)==edge.right,
            "Side of the road does not match the map");
        if (districtAt(mid-n*27.f)!=edge.left || districtAt(mid+n*27.f)!=edge.right ||
            nearDistrict(mid+n*27.f,edge.left,18.f)) continue;
        MinimapDistrict district;
        const auto left=mapDistricts[edge.left].name,right=mapDistricts[edge.right].name;
        require(district.update(mid-n*27.f)==left && district.update(mid+n*5.f)==left,"Name flickered on a border road");
        require(district.update(mid+n*27.f)==right && district.update(mid-n*5.f)==right,"Driving district change was unstable");
        district.reset();
        require(district.update(mid-n*5.f)==left,"A new drive reused a stale district label");
        ++changes;
    }
    require(length>70000. && major>length*.50 && verge<length*.02 && changes>50u,
        "Road hierarchy, border coverage or driving transition coverage regressed");
}

void trafficSwitch(Race& race) {
    WorldArt art;
    for (unsigned i=0;i<16u;++i)
        art.parkingBays.push_back({{float(i)*8.f,3.8f,0.f},{0,0,1},2.4f,6.f,i});
    race.addCityScenery(art);
    const auto parked=race.parkedTraffic().cars.size();
    const auto flights=race.airTraffic();
    const auto player=race.racers.front().vehicle.body;
    const auto bodies=race.world().statistics().bodies;
    const auto moving=race.traffic().size();
    require(race.trafficEnabled() && moving && parked && flights.count,
        "Traffic must start enabled alongside parked cars and airport operations");
    race.setTrafficEnabled(false);
    require(!race.trafficEnabled() && race.traffic().empty() && race.takeTrafficHorns().empty() &&
        race.world().statistics().bodies+moving==bodies,
        "Disabling traffic did not immediately clear civilian cars, horns and collision bodies");
    // Cover multiple spawn intervals with the switch off.
    constexpr float step=1.f/60.f;
    for (unsigned i=0;i<60u;++i) {
        race.tick(step,{.brake=1.f});
        require(race.traffic().empty(),"Civilian traffic respawned while disabled");
    }
    require(race.racers.size()==1u && race.racers.front().vehicle.body==player &&
        race.world().state(player).motion==jsd::MotionType::Dynamic &&
        race.parkedTraffic().cars.size()==parked &&
        std::ranges::equal(flights.planes(),race.airTraffic().planes(),{},
            &airport::Aircraft::id,&airport::Aircraft::id),
        "Disabling road traffic changed the player, parked scenery or air traffic");
    race.setTrafficEnabled(true);
    for (unsigned i=0;i<60u && race.traffic().empty();++i) race.tick(step,{.brake=1.f});
    require(race.trafficEnabled() && !race.traffic().empty() &&
        race.world().state(race.traffic().front().vehicle.body).motion==jsd::MotionType::Dynamic,
        "Re-enabling traffic failed to repopulate the road with physical cars");
}
void ambientTraffic() {
    const OpenWorld map;
    const auto& city=cityLayout();
    const auto& motorways=city.highway().sections();
    require(motorwaySpeedLimitKph(motorways[0])==120u && motorwaySpeedLimitKph(motorways[1])==100u &&
        motorwaySpeedLimitKph(motorways[2])==100u,"Beltway and crosstown motorway limits differ");
    unsigned controlledTJunctions=0,controlledRampJunctions=0,uncontrolledOutside=0;
    unsigned flashingJunctions=0,permanentJunctions=0;
    for (unsigned index=0;index<city.junctions().size();++index) {
        const auto& node=city.junctions()[index];
        const bool inside=city.insideBeltway(node.position);
        const bool airportAccess=std::ranges::any_of(node.streets,[&](unsigned index) {
            return city.streets()[index].airportAccess;
        });
        if (!airportAccess)
            require(streetSpeedLimitKph(city,node.position)==(inside?50u:80u),"Surface street zones have the wrong speed limits");
        unsigned incoming=0,controlled=0,flashing=0;
        bool ramp=false;
        std::array<bool,2> phases{};
        for (const auto street:node.streets) {
            const auto& road=city.streets()[street];
            const bool first=road.junctions[0]==index;
            const auto& mark=approachMarkings(city,street,first);
            ramp|=road.rampDirection!=0;
            const bool arrives=!road.travelDirection() || (first?road.travelDirection()<0:road.travelDirection()>0);
            incoming+=arrives;
            if (!mark.signalled) continue;
            require(arrives && mark.stop>mark.signalStation && std::abs(mark.signalOffset)>road.halfWidth &&
                mark.signalHeight>=3.8f,"A signal was installed without a valid inbound stop line and mount");
            ++controlled;
            flashing+=mark.overnightFlash;
            phases[mark.alternate]=true;
        }
        if (node.streets.size()>3 && !node.motorwayFork)
            require(incoming>0 && controlled==incoming,"A multi-arm crossing lacks a protected approach");
        require(controlled==0 || (controlled==incoming && phases[0] && phases[1]),
            "An intersection was left under partial signal control");
        require(!flashing || (flashing==controlled && !ramp),"Overnight flash split a junction or disabled an interchange signal");
        flashingJunctions+=flashing>0u;
        permanentJunctions+=controlled>0u && flashing==0u;
        controlledTJunctions+=controlled>0 && node.streets.size()==3 && city.urbanDensity(node.position)>=.49f;
        controlledRampJunctions+=controlled>0 && ramp;
        uncontrolledOutside+=controlled==0 && node.streets.size()==3 && !city.insideBeltway(node.position);
    }
    require(controlledTJunctions>0 && controlledRampJunctions>0 && uncontrolledOutside>0,
        "Signals did not distinguish busy urban and ramp junctions from quiet rural junctions");
    require(flashingJunctions>0u && permanentJunctions>0u,"Quiet and busy junctions need distinct overnight operation");
    WeatherFrame signalWeather;
    signalWeather.hours=14.f;
    for (unsigned groups=2;groups<=6;++groups) {
        std::array<bool,6> green{};
        bool clearance=false;
        for (unsigned tick=0;tick<2400;++tick) {
            signalWeather.seconds=.125*double(tick);
            unsigned active=0;
            for (unsigned stage=0;stage<groups;++stage) {
                const auto aspect=signalAspect(signalWeather,71u,stage,groups,false);
                green[stage]|=aspect==SignalAspect::Green;
                active+=aspect!=SignalAspect::Red;
            }
            require(active<=1u,"Two crossing signal phases released traffic simultaneously");
            clearance|=active==0u;
        }
        require(clearance && std::all_of(green.begin(),green.begin()+groups,[](bool v){return v;}),
            "Junction had no clearance interval or starved an approach");
    }
    for (const float hour:{21.99f,22.f,0.f,5.99f,6.f}) {
        signalWeather.hours=hour;
        const bool flashing=hour>=22.f || hour<6.f;
        require(signalFlashes(signalWeather,true)==flashing && !signalFlashes(signalWeather,false),
            "Signals changed to overnight operation outside their schedule");
        for (const double second:{3.25,3.75}) for (bool alternate:{false,true}) {
            signalWeather.seconds=second;
            const auto steady=signalAspect(second,71u,alternate);
            const auto warning=second<3.5?SignalAspect::Amber:SignalAspect::Dark;
            require(signalAspect(signalWeather,71u,alternate,false)==steady &&
                signalAspect(signalWeather,71u,alternate,true)==(flashing?warning:steady),
                "Overnight signal heads disagree or skip the dark part of the flash");
        }
    }
    bool distantMotorwayTraffic=false;
    const auto check=[&](V3 ground,V3 forward,bool expressway) {
        Race race(map,CarClass::ToyotaCorolla,{},ground,forward);
        unsigned moving=0,stoppedAtRed=0;
        std::vector<float> cityTurnSpeeds;
        std::array<unsigned,2> motorwayTraffic{};
        constexpr float step=1.f/60.f;
        for (unsigned tick=0;tick<60u*40u;++tick) {
            WeatherFrame weather;
            weather.seconds=double(tick)/60.;
            race.setWeather(weather);
            race.tick(step,{.brake=1.f});
            require(race.traffic().size()<=AmbientTraffic::maxCars,"Traffic exceeded its local physics budget");
            if (tick%15u) continue;
            for (const auto& actor:race.traffic()) {
                const auto& vehicle=actor.vehicle;
                if (const unsigned lamps=actor.litIndicators())
                    require(lamps==(actor.turnSignal>0?1u:2u),"Ambient turn signal used the opposite optic bank");
                require(vehicle.state.motion==jsd::MotionType::Dynamic,"Ambient traffic must use dynamic vehicle bodies");
                const auto transform=vehicle.pose(1.f);
                const auto direction=rf::transformVector(transform,{0,0,1});
                auto position=rf::transformPoint(transform,{});
                position.y-=vehicle.spec().ride;
                if (const auto elevated=city.highway().contact(position,.65f)) {
                    if (!motorways[elevated->section].mainline() || std::abs(elevated->offset)<Highway::innerLaneEdge)
                        continue;
                    require(rf::dot(direction,elevated->direction)*Highway::travelSign(std::copysign(1.f,elevated->offset))>.78f,
                        "Ambient traffic traveled the wrong way on a motorway");
                    if (expressway && vehicle.speed>12.f) {
                        ++moving;
                        ++motorwayTraffic[elevated->offset>0.f];
                        const float distance=rf::flatDistance(ground,position);
                        const auto offset=position-ground;
                        if (distance>334.f && distance<race.trafficTailVisibilityReach() &&
                            rf::dot(offset,forward)>.5f*distance && rf::dot(offset,direction)>.5f*distance)
                            distantMotorwayTraffic=true;
                    }
                    continue;
                }
                const auto pavement=city.paving(position.x,position.z);
                require(pavement.road<.15f,"Ambient traffic drove off the paved street");
                if (!expressway && !actor.routeStreet && actor.turnSignal && pavement.junction &&
                    vehicle.spec().wheelbase<3.6f && vehicle.speed>1.f)
                    cityTurnSpeeds.push_back(vehicle.speed);
                if (expressway || !actor.routeStreet || pavement.junction) continue;
                // Where street footprints overlap, test the actor's current approach
                // instead of the surface underneath with the deepest paved footprint.
                const auto& street=*actor.routeStreet;
                const auto projection=street.project(position);
                const float along=rf::dot(direction,street.heading(projection.along,true));
                if (std::abs(along)>.94f && projection.along>28.f && projection.along<street.length-28.f) {
                    require(street.rampDirection || along*projection.offset>0.f,
                        "Ambient traffic traveled in the wrong street lane");
                    if (vehicle.speed>7.f) ++moving;
                }
                if (vehicle.speed>.17f) continue;
                const bool towards=along>0.f;
                const auto streetId=unsigned(actor.routeStreet-city.streets().data());
                const auto& marks=approachMarkings(city,streetId,!towards);
                const float distance=(towards?street.length-projection.along:projection.along)-marks.stop;
                if (marks.stop>0.f && distance>1.8f && distance<4.f &&
                    signalAspect(weather.seconds,street.junctions[towards],marks.stage,marks.stageCount)==SignalAspect::Red) {
                    const float bumper=(vehicle.spec().length*.5f-vehicle.spec().massCenter())*std::abs(along);
                    require(distance+.06f>=bumper+.29f,"Stopped ambient traffic crossed the painted signal stop line");
                    ++stoppedAtRed;
                }
            }
        }
        require(moving>30,"Ambient traffic failed to keep moving through nearby roads");
        require(!expressway || (motorwayTraffic[0]>15u && motorwayTraffic[1]>15u),
            "A motorway carriageway does not carry traffic");
        require(expressway || stoppedAtRed>10,"Ambient traffic did not stop at signal-controlled street approaches");
        if (!expressway) {
            std::ranges::sort(cityTurnSpeeds);
            require(cityTurnSpeeds.size()>10 && cityTurnSpeeds[cityTurnSpeeds.size()/2]>5.4f,
                "Passenger traffic slowed to a crawl through ordinary junction turns");
            trafficSwitch(race);
        }
    };
    check(city.junctions()[foundryWestJunction].position,{0,0,1},false);
    constexpr std::array stationFractions{.45f,.28f,.67f};
    for (unsigned i=0;i<stationFractions.size();++i) {
        const auto station=motorways[i].at(motorways[i].length()*stationFractions[i]);
        check(station.at(-Highway::laneCenter(1)),rf::cross(station.right,{0,1,0}),true);
    }
    require(distantMotorwayTraffic,
        "No ambient car was traveling away within the new motorway taillight sightline beyond 334 metres");
}
void boundaryAndRivals() {
    for (auto venue:seriesVenues) {
        Race free(venue,CarClass::Boss302,{},1,initialGrid(),true);
        require(free.freeDrive() && free.racers.size()==1 && free.countdown()==0.f,"Free Drive did not start solo");
        auto& car=free.racers.front().vehicle;
        car.damage.engine=1.f;
        car.fuel=0.f;
        car.damage.tires[1]=.9f;
        car.bodyDirt=.6f;
        car.bodyWetness=.3f;
        car.wheels[1].soil=.7f;
        car.nitrousKg=0.f;
        require(free.resetPlayer() && car.disabled() && car.damage.engine==1.f && car.damage.tires[1]==.9f &&
            car.fuel==0.f && car.nitrousKg==0.f && car.bodyDirt==.6f && car.bodyWetness==.3f &&
            car.wheels[1].soil==.7f,"Position reset silently serviced the car");
        require(free.resetPlayer(ResetMode::Service) && car.damage.tires[1]==0.f && !car.disabled() && !free.finished(),"Free Drive service failed to recover the car");
    }
    Race race(Venue::River,CarClass::Boss302,{2,1,1},2,initialGrid());
    const auto gridBodies=race.world().statistics().bodies;
    race.setTrafficEnabled(false);
    require(race.racers.size()==fieldSize && race.world().statistics().bodies==gridBodies,
        "Disabling civilian traffic removed entrants from the race grid");
    race.racers[0].indicator={.remaining=.7f,.side=1};
    race.racers[1].indicator={.remaining=.7f,.side=1};
    require(race.litIndicators(0)==0u && race.litIndicators(1)==2u,
        "Turn signals must be suppressed for the player while remaining visible on rivals");
    race.racers[0].indicator={};
    race.racers[1].indicator={};
    require(race.racers.front().vehicle.setup.torque==setupFor(carSpec(CarClass::Boss302),{2,1,1}).torque,"player was given a rival power limit");
    for (unsigned i=1;i<race.racers.size();++i) {
        const auto& entry=race.racers[i];
        const auto& rival=entry.vehicle;
        const float ratio=rival.setup.torque/setupFor(rival.spec(),entry.gridTune).torque;
        require(ratio>=.91f && ratio<=1.f && std::abs(ratio-race.opponent(i).power)<.0001f,
            "A rival is severely restricted or exceeds the power of its installed hardware");
    }
}
void tireContactForces() {
    using namespace vehicle_detail;
    constexpr float along=4100.f,across=3500.f;
    const TireContact rolling{along,across,0.f}, turning{along,across,-.68f};
    require(rolling.longitudinalForce(0.f)==0.f && rolling.lateralForce(0.f)==0.f &&
        rolling.longitudinalForce(.001f)>0.f && rolling.longitudinalForce(-.001f)<0.f,
        "A rolling tire generated force at zero slip or selected the wrong direction during launch");
    const float unbraked=turning.lateralForce(0.f);
    require(unbraked<0.f && std::abs(turning.lateralForce(-.96f))<.84f*std::abs(unbraked) &&
        turning.longitudinalForce(-.96f)<0.f && turning.longitudinalForce(.96f)>0.f,
        "Combined slip failed to trade cornering grip for drive and brake force");
    require(std::abs(rolling.longitudinalForce(6.f)-along)<.002f &&
        std::abs(TireContact{along,across,-6.f}.lateralForce(0.f)+across)<.002f,
        "The two tire directions lost their independent friction limits");
    for (float lateral:{-4.1f,-.93f,-.16f,0.f,.44f,1.3f,4.1f}) {
        const TireContact patch{along,across,lateral},reverse{along,across,-lateral};
        float prior=-along-.01f;
        for (int step=-80;step<=80;++step) {
            const float slip=float(step)*.05f;
            const float fx=patch.longitudinalForce(slip),fy=patch.lateralForce(slip);
            require(fx>=prior-.002f && std::hypot(fx/along,fy/across)<=1.00001f &&
                std::abs(fx+reverse.longitudinalForce(-slip))<.002f &&
                std::abs(fy+reverse.lateralForce(-slip))<.002f,
                "The tire exceeded its combined budget, produced an asymmetric reverse force, or broke the wheel solver");
            prior=fx;
        }
    }
    require(tireSlipReference(0.f)>0.f && tireSlipReference(-.01f)==tireSlipReference(.01f) &&
        tireSlidingRetention(.50f,.63f,true)==1.f && tireSlidingRetention(5.f,.63f,true)<.64f,
        "Tire adhesion did not keep a continuous crawl state or shed grip in full sliding");
    for (float lateral:{-.82f,0.f,.44f,2.4f}) {
        const TireContact patch{along,across,lateral};
        for (float speed:{-106.f,-30.f,-.29f,0.f,7.f,52.f,106.f}) {
            const float inversePeak=1.f/(tireSlipReference(speed)*.13f);
            for (float free:{-340.f,-20.f,0.f,50.f,340.f})
                for (float brake:{0.f,50.f,700.f,2700.f}) {
                    constexpr float radius=.34f,step=.007f;
                    const float omega=patch.solveRotation(free,speed,radius,inversePeak,step,brake);
                    const float residual=omega-free+patch.longitudinalForce((omega*radius-speed)*inversePeak)*radius*step;
                    const float error=omega==0.f?std::max(0.f,std::abs(residual)-brake*step):
                        std::abs(residual+std::copysign(brake*step,omega));
                    require(error<.002f,"The implicit wheel update lost its force balance or static brake hold");
                }
        }
    }
    require(tireAquaplaning(0.f,90.f,.56f,1.f)==0.f &&
        tireAquaplaning(.006f,7.f,.56f,1.f)==0.f &&
        tireAquaplaning(.006f,27.f,.56f,.45f)>tireAquaplaning(.006f,27.f,.56f,1.35f)+.05f &&
        tireAquaplaning(.006f,30.f,.28f,1.f)>tireAquaplaning(.006f,30.f,.56f,1.f),
        "Hydroplaning lost its speed, load, or tread drainage response");
}
float brakingRun(float wetness,float damage) {
    constexpr float dt=1.f/120.f;
    Track track(Venue::Westbank);
    WeatherSurface terrain(track,nullptr);
    WeatherFrame weather;
    weather.wetness=wetness;
    weather.rain=wetness*.80f;
    terrain.setWeather(weather);
    jsd::PhysicsWorld world(V3{0,-9.80665f,0},1);
    Vehicle car(world,CarClass::Boss302,{},carSpec(CarClass::Boss302).color,8.f);
    car.place(world,track,12.f,0.f);
    car.damage.tires.fill(damage);
    constexpr float speed=22.f;
    world.velocity(car.body,track.at(12.f).tangent*speed);
    car.finishTick(world);
    for (unsigned i=0;i<car.wheels.size();++i) car.wheels[i].omega=speed/car.spec().radius(i<2);
    bool controlled=false;
    for (int step=0;step<660;++step) {
        car.apply(world,terrain,{0,1,0,0,false},dt);
        world.step(dt);
        car.finishTick(world);
        for (const auto& tire:car.wheels) {
            require(std::isfinite(tire.slipAngle) && std::isfinite(tire.slipRatio) && tire.gripUsed>=0.f && tire.gripUsed<=1.001f,
                "combined tire reaction exceeded its force envelope");
            controlled|=tire.absRelease>.05f;
        }
        if (car.longitudinalSpeed()<.55f) {
            require(controlled,"brake modulation did not operate during a stop");
            return track.gap(12.f,track.project(car.state.position).s);
        }
    }
    throw std::runtime_error("braking run failed to stop");
}
void grip() {
    const float dry=brakingRun(0.f,0.f);
    const float wet=brakingRun(1.f,0.f);
    const float damaged=brakingRun(1.f,.64f);
    std::cout<<"Braking from 79 km/h / dry "<<dry<<" m, wet "<<wet<<" m, wet with damage "<<damaged<<" m\n";
    require(dry>18.f && wet>1.15f*dry && damaged>1.16f*wet,"braking did not respond to available tire grip");
}
void checkpoints() {
    Track track(Venue::Lakeside);
    Progress p;
    p.relocate(track,track.lane(-5,0,.4f));
    p.update(track,track.lane(1,0,.4f),1,1);
    require(p.passed==1,"start gate missed");
    p.update(track,track.lane(track.gateDistance(2)+1.f,0,.4f),2,1);
    require(p.passed==1,"out-of-order gate scored");
    for (int i=1;i<=track.gateCount();++i) {
        p.relocate(track,track.lane(track.gateDistance(i)-1.5f,0,.4f));
        p.update(track,track.lane(track.gateDistance(i)+1.f,0,.4f),float(i+2),1);
    }
    require(p.finish>0 && p.best>0,"valid lap not classified");
}
void raceRecordsAndProgress() {
    const auto trial=raceEventKey(Venue::Westbank,RaceFormat::TimeTrial);
    const auto career=raceEventKey(Venue::Westbank,RaceFormat::Career,RaceRules{PerformanceClass::Sport,DriverSkill::Expert});
    const auto rookie=raceEventKey(Venue::Westbank,RaceFormat::Career,RaceRules{PerformanceClass::Sport,DriverSkill::Rookie});
    const RaceRules regionalRules{PerformanceClass::Sport,DriverSkill::Skilled};
    const auto regional=raceEventKey(Venue::MoorlandEndurance,RaceFormat::Career,regionalRules);
    RaceRecords records;
    require(records.record(trial,{105002,49200,CarClass::Boss302,1,1}).bestTime,"First finish did not set a race record");
    const auto better=records.record(trial,{102404,49600,CarClass::Boss302,1,1});
    require(better.rank==1 && better.bestTime && !better.bestLap,"Fastest race and fastest lap were not tracked separately");
    for (unsigned i=0;i<10;++i) records.record(trial,{111000+i*1000,52000+i*500,CarClass::Boss302,1,1});
    const auto extra=records.record(trial,{122000,48000,CarClass::Boss302,1,1});
    require(extra.rank==0 && extra.bestLap && records.find(trial)->runs.size()==eventRankingSize &&
        records.find(trial)->runs[0].time==102404 && records.find(trial)->bestLap==48000,
        "The local ranking failed to keep the fastest finishes and the best lap");
    records.record(career,{280112,68000,CarClass::Boss302,3,8});
    const auto regionalFinish=records.record(regional,{680200,168100,CarClass::Boss302,1,8});
    require(regionalFinish.rank==1 && eventPrize(regional.venue,regionalRules,0)>0,
        "An endurance win in the outer districts did not earn its record and prize");
    require(!records.find(rookie) && !records.find(raceEventKey(Venue::Orchard,RaceFormat::TimeTrial)),
        "A finish leaked into a different difficulty or circuit");
    require(raceEventLaps(career)==eventLaps(Venue::Westbank,PerformanceClass::Sport) &&
        timeMilliseconds(127.0027)==127003,"Record formatting disagreed with the race clock or lap count");
    const auto file=std::filesystem::temp_directory_path()/("apex-event-records-"+
        std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())+".txt");
    records.save(file);
    const auto saved=RaceRecords::load(file);
    {
        std::ofstream old(file,std::ios::trunc);
        old<<"AR_RECORDS_2 2\n"<<unsigned(trial.venue)<<" 0 0 0 42000 2\n"
           <<"92000 42000 28 1 1\n96000 45100 29 1 1\n"
           <<unsigned(Venue::Orchard)<<" 0 0 0 38500 1\n82000 38500 28 1 1\n";
    }
    const auto cleaned=RaceRecords::load(file);
    const auto* board=cleaned.find(trial);
    require(board && board->runs.size()==1 && board->runs.front().car==CarClass::CalderaR &&
        board->bestLap==45100 && !cleaned.find(raceEventKey(Venue::Orchard,RaceFormat::TimeTrial)),
        "An obsolete slot left an orphan lap or replaced an adjacent car record");
    std::filesystem::remove(file);
    const auto* trialBoard=saved.find(trial);
    const auto* careerBoard=saved.find(career);
    const auto* regionalBoard=saved.find(regional);
    require(regionalBoard && regionalBoard->runs.size()==1 && regionalBoard->runs[0].time==680200,
        "A regional event result did not survive a reload");
    require(trialBoard && careerBoard && trialBoard->runs[0].time==102404 && trialBoard->bestLap==48000 &&
        careerBoard->runs[0].place==3 && careerBoard->runs[0].entries==8,"Race records did not survive a reload");

    const Track track(Venue::Westbank);
    Progress progress;
    progress.distance=track.length()*2.f;
    require(progress.completion(track,2)==0.f,"Starting grid counted toward race progress");
    progress.passed=track.gateCount()+1;
    progress.distance=track.length()*1.25f;
    require(std::abs(progress.completion(track,2)-.625f)<.001f,"Percentage measured only the current lap");
    progress.passed=2*track.gateCount();
    progress.distance=2.f*track.length();
    progress.lapStart=60.f;
    progress.retired=true;
    require(progress.completion(track,2)<1.f,"An unclassified finish reached 100 percent");
    progress.retired=false;
    progress.relocate(track,track.lane(-1.f,0.f,.45f));
    progress.update(track,track.lane(1.f,0.f,.45f),120.f,2,.01f);
    require(progress.completion(track,2)==1.f && std::abs(progress.finish-119.995f)<.0002f &&
        std::abs(progress.best-59.995f)<.0002f,"The final crossing did not classify progress and interpolate the race clock");

    for (auto venue:seriesVenues) {
        constexpr float dt=1.f/120.f;
        Race race(venue,CarClass::Boss302,{},1,initialGrid(),false,RaceGrid::Solo);
        while (race.countdown()>0.f) race.tick(dt,{});
        auto& driver=race.racers.front();
        const auto start=race.track.at(14.f);
        driver.vehicle.place(race.world(),race.track,14.f,0.f);
        driver.vehicle.setAutomatic(false);
        race.world().velocity(driver.vehicle.body,start.tangent*23.f);
        driver.vehicle.finishTick(race.world());
        driver.progress.relocate(race.track,driver.vehicle.state.position);
        driver.progress.passed=race.track.gateCount()+1;
        driver.progress.distance=race.track.length();
        driver.progress.finish=1.8f;
        driver.progress.best=1.5f;
        for (unsigned i=0;i<120 && !race.finished();++i) race.tick(dt,{});
        require(race.finished(),"The completed solo race was not classified");
        const auto elapsed=race.elapsed(), fuel=driver.vehicle.fuel;
        for (unsigned i=0;i<120u*18u;++i) race.tick(dt,{0,1,1,1,true});
        require(race.track.gap(start.s,driver.progress.projection.s)>170.f &&
            driver.progress.projection.distance<race.track.halfWidth() &&
            driver.vehicle.longitudinalSpeed()>8.f && driver.vehicle.automatic,
            "The finished car did not continue under autopilot around the circuit");
        require(race.elapsed()==elapsed && driver.vehicle.fuel==fuel && driver.progress.finish==1.8f &&
            driver.progress.best==1.5f && driver.progress.completion(race.track,1)==1.f && race.classified()[0],
            "Live Results modified the official timing, classification or fuel");
    }
}

void racingLineGuidance() {
    const auto k2=[](V3 a,V3 b,V3 c) {
        auto x=b-a,y=c-b,z=c-a;
        x.y=y.y=z.y=0.f;
        const float turn=x.x*y.z-x.z*y.x;
        return 4.f*turn*turn/std::max(.01f,rf::dot(x,x)*rf::dot(y,y)*rf::dot(z,z));
    };
    for (const auto venue:seriesVenues) {
        Race race(venue,CarClass::Boss302,{},2,initialGrid(),false,RaceGrid::Solo);
        const auto& track=race.track;
        const auto& guide=race.racingLine();
        float centerEnergy=0.f,guideEnergy=0.f,maxOffset=0.f;
        for (float s=0.f;s<track.length();s+=2.f) {
            const auto sample=guide.at(s);
            require(cityLayout().roadClearance(sample.position)<-.65f &&
                sample.targetSpeed>3.f && sample.targetSpeed<=sample.criticalSpeed+.001f && sample.braking>0.f,
                "The guide used an unpaved lane or an invalid braking envelope");
            maxOffset=std::max(maxOffset,std::abs(sample.offset));
            centerEnergy+=k2(track.at(s-4.6f).position,track.at(s).position,track.at(s+4.6f).position);
            guideEnergy+=k2(guide.at(s-4.6f).position,sample.position,guide.at(s+4.6f).position);
        }
        require(guideEnergy<centerEnergy*.95f && maxOffset>.50f &&
            rf::flatDistance(guide.at(-.01f).position,guide.at(.01f).position)<.04f,
            "The guide did not straighten the line through corners or close at the lap seam");
        const auto turn=std::max_element(track.turns().begin(),track.turns().end(),[](const CourseTurn& a,const CourseTurn& b) {
            return std::abs(a.curvature)<std::abs(b.curvature);
        });
        const auto apex=guide.at(turn->apex);
        const auto approaching=guide.at(turn->apex-30.f);
        const float midway=rf::mix(apex.targetSpeed,apex.criticalSpeed,.65f);
        require(racingLineStress(apex,apex.targetSpeed)==0.f && racingLineStress(apex,midway)>0.f &&
            racingLineStress(apex,midway)<1.f && racingLineStress(apex,apex.criticalSpeed+6.f,7.f)>.95f &&
            racingLineStress(apex,apex.criticalSpeed+6.f,70.f)<.1f && approaching.targetSpeed>apex.targetSpeed,
            "Advisory colors did not distinguish target pace, a critical approach and early braking room");
        race.setWeather({.kind=Weather::HeavyRain,.rain=.9f,.wetness=1.f});
        const auto rain=race.racingLine().at(turn->apex);
        race.racers.front().vehicle.damage.tires.fill(.65f);
        const auto worn=race.racingLine().at(turn->apex);
        require(rain.targetSpeed<apex.targetSpeed*.94f && worn.targetSpeed<rain.targetSpeed*.94f &&
            worn.braking<apex.braking,"Advisory speed did not respond to wet pavement and tire wear");
    }
}

void tuningAndImpact() {
    for (unsigned i=0;i<factoryCarCount;++i) {
        const auto model=factoryCarAt(i);
        const auto& spec=carSpec(model);
        const auto baseline=setupFor(spec,{0,1,1});
        const auto power=setupFor(spec,{2,1,1});
        const auto economy=setupFor(spec,{0,1,2});
        require(power.torque>baseline.torque && power.finalDrive>baseline.finalDrive,"power tuning has no effect");
        require(economy.consumption<baseline.consumption && economy.torque<baseline.torque,"efficiency tradeoff missing");
        require(std::abs(tunedPowerKw(spec,baseline)-spec.powerKw)<.001f &&
            tunedPowerKw(spec,power)>spec.powerKw && tunedPowerKw(spec,economy)<spec.powerKw,
            "garage power did not follow the engine torque multiplier");
        jsd::PhysicsWorld world(V3{0,-9.80665f,0},1);
        Vehicle v(world,model,{},spec.color,10.f);
        require(v.condition()==1.f,"undamaged vehicle condition is not full");
        require(std::abs(v.localWheel(0).z-v.localWheel(2).z-spec.wheelbase)<.0001f &&
                std::abs(v.localWheel(1).x-v.localWheel(0).x-spec.track(true))<.0001f &&
                std::abs(v.localWheel(3).x-v.localWheel(2).x-spec.track(false))<.0001f,
                "the simulated axles disagree with the chassis dimensions");
        require(spec.axlePosition(true)<spec.length*.5f && spec.axlePosition(false)>-spec.length*.5f &&
                spec.massCenter()>spec.axlePosition(false) && spec.massCenter()<spec.axlePosition(true),
                "axle or center of mass outside the chassis envelope");
        for (int gear=1;gear<=int(spec.gears.size());++gear) {
            if (gear<=spec.gearCount) {
                v.gear=gear;
                require(v.driveRatio()>0,"configured forward gear gives no torque");
            } else require(spec.gears[unsigned(gear-1)]==0,"unused gear slot contains a ratio");
        }
        const auto before=v.state;
        // Strike the outer front corner on wide and narrow cars alike.
        // A fixed 0.5 m offset misses the tyre damage zone on wide bodies.
        const auto impact=v.collide(before,before.position+V3{spec.width*.29f,0,spec.length*.44f},{0,0,-1},24);
        const float maximumPower=.55f;
        require(impact.shedHood && v.healthPower()<maximumPower && v.damage.tires[1]>0 &&
            v.condition()<1.f-v.damage.engine*.5f,"impact damage did not reach the condition display");
        const auto rearImpact=v.collide(before,before.position+V3{0,0,-spec.length*.44f},{0,0,1},24);
        require(rearImpact.shedWing==(spec.aero.surfaces[AeroRearWing].area>0.f),"rear impact detached the wrong part");
        v.damage={};
        v.damage.engine=.98f;
        require(v.disabled() && v.condition()==0.f,"a destroyed engine still shows remaining condition");
        v.damage={};
        v.damage.tires[3]=.8f;
        require(v.condition()<.52f && !v.disabled(),"tire damage did not reduce condition");
    }
}
void aerodynamicGrip() {
    constexpr float dt=1.f/120.f;
    constexpr float referenceSpeed=200.f/3.6f;
    for (unsigned i=0;i<carModelCount;++i) {
        const auto model=CarClass(i);
        if (model==CarClass::Count || retiredConcept(i)) continue;
        const auto& spec=carSpec(model);
        const auto setup=setupFor(spec,{});
        const auto lowDrag=setupFor(spec,{0,0,1});
        const auto highDownforce=setupFor(spec,{0,2,1});
        const AeroFlow fast{.speed=referenceSpeed,.spoilerDeployment=1.f};
        const auto rest=aerodynamicLoads(spec,setup,{},{});
        const auto slow=aerodynamicLoads(spec,setup,{},{.speed=referenceSpeed*.5f,.spoilerDeployment=1.f});
        const auto straight=aerodynamicLoads(spec,setup,{},fast);
        const auto low=aerodynamicLoads(spec,lowDrag,{},fast);
        const auto high=aerodynamicLoads(spec,highDownforce,{},fast);
        const auto yawed=aerodynamicLoads(spec,setup,{},{.speed=referenceSpeed,.forward=.6f,.spoilerDeployment=1.f});
        const auto backwards=aerodynamicLoads(spec,setup,{},{.speed=referenceSpeed,.forward=-1.f});
        const auto highRide=aerodynamicLoads(spec,setup,{},{.speed=referenceSpeed,.frontRideDelta=.20f,.rearRideDelta=.20f,.spoilerDeployment=1.f});
        const auto stalled=aerodynamicLoads(spec,setup,{},
            {.speed=referenceSpeed,.frontRideDelta=-spec.aero.floorClearance,.rearRideDelta=-spec.aero.floorClearance,.spoilerDeployment=1.f});
        const auto damaged=aerodynamicLoads(spec,setup,{.aero=.75f,.hoodLost=true,.wingLost=true},fast);
        auto airborneFlow=fast;
        airborneFlow.frontGround=airborneFlow.rearGround=0.f;
        const auto airborne=aerodynamicLoads(spec,setup,{},airborneFlow);
        float panelSum=0.f;
        for (float load:straight.surfaces) panelSum+=load;
        require(rest.downforce()==0.f && rest.drag==0.f && std::abs(straight.downforce()-4.f*slow.downforce())<.02f,
            "downforce is not quadratic with speed at fixed ride height");
        require(straight.front>0.f && straight.rear>0.f && std::abs(panelSum-straight.downforce())<.02f &&
            straight.surfaces[AeroBody]<0.f,"air load no longer includes the correct axle split or body lift");
        require(low.downforce()<straight.downforce() && high.downforce()>straight.downforce() && low.drag<straight.drag && high.drag>straight.drag,
            "aero tuning did not trade drag for downforce");
        require(yawed.drag>straight.drag && yawed.downforce()<straight.downforce()*.41f && backwards.downforce()==0.f && backwards.drag>0.f,
            "airflow direction did not affect aerodynamic forces");
        require(highRide.surfaces[AeroFloor]<straight.surfaces[AeroFloor] && stalled.surfaces[AeroFloor]<straight.surfaces[AeroFloor] &&
            damaged.surfaces[AeroRearWing]==0.f && damaged.downforce()<straight.downforce(),"ride height, stall or crash damage lost its aero effect");
        require(airborne.surfaces[AeroFloor]<straight.surfaces[AeroFloor]*.15f &&
            std::abs(airborne.surfaces[AeroRearWing]-straight.surfaces[AeroRearWing])<.001f,
            "Losing road contact did not unload the floor independently of the wing");
        if (playableCar(model) || trafficVariant(model)) {
            const auto& geometry=spec.aero;
            const float wing=geometry.surfaces[AeroRearWing].span;
            require(geometry.sides[0].area>.65f && geometry.sides[1].area>.65f &&
                geometry.sides[0].center.z>geometry.sides[1].center.z &&
                ((wing>0.f)==(model==CarClass::SolsticeR || model==CarClass::VeloraGt)),
                "An active vehicle lacks measured side geometry or has a wing inconsistent with its mesh");
        }
        std::cout<<spec.name<<" at 200 km/h / front "<<straight.front<<" N, rear "<<straight.rear<<" N\n";
    }
    const auto& wingCar=carSpec(CarClass::Boss302);
    const auto wingTune=setupFor(wingCar,{});
    const float incidence=aeroIncidence(wingCar,wingTune,AeroRearWing,0.f);
    const auto aligned=aerodynamicLoads(wingCar,wingTune,{},
        {.speed=referenceSpeed,.forward=std::cos(incidence),.vertical=-std::sin(incidence)});
    const auto stalledWing=aerodynamicLoads(wingCar,wingTune,{},
        {.speed=referenceSpeed,.forward=.84f,.vertical=.54f});
    const auto straightWing=aerodynamicLoads(wingCar,wingTune,{}, {.speed=referenceSpeed});
    require(std::abs(aligned.surfaces[AeroRearWing])<.15f && stalledWing.surfaces[AeroRearWing]<straightWing.surfaces[AeroRearWing],
        "The actual wing angle does not set the zero-incidence point or the stall response");

    Track track(Venue::Lakeside);
    const V3 direction=track.at(12.f).tangent;
    jsd::PhysicsWorld world(V3{0,-9.80665f,0},1);
    Vehicle coupe(world,CarClass::Boss302,{},carSpec(CarClass::Boss302).color,8.f);
    coupe.place(world,track,12.f,0.f);
    const auto hold=[&](Vehicle& car,float speed) {
        world.velocity(car.body,direction*speed);
        car.finishTick(world);
        for (int tick=0;tick<78;++tick) {
            world.clearForces(car.body);
            car.apply(world,track,{},dt);
        }
    };
    hold(coupe,22.f);
    require(coupe.spoilerDeployment==0.f,"Fixed spoiler cannot deploy");
    const float calm=coupe.downforce;
    coupe.apply(world,track,{},dt,direction*(-5.f));
    require(coupe.downforce>calm*1.35f,"Headwind did not increase the relative-air load");
    const auto hypercar=CarClass::Chiron300Plus;
    Vehicle chiron(world,hypercar,{},carSpec(hypercar).color,8.f);
    chiron.place(world,track,12.f,0.f);
    hold(chiron,22.f);
    require(chiron.spoilerDeployment==0.f,"The Chiron wing must begin retracted");
    hold(chiron,referenceSpeed);
    require(chiron.spoilerDeployment>.94f,"The Chiron wing did not deploy at speed");
    hold(chiron,5.f);
    require(chiron.spoilerDeployment<.06f,"The Chiron wing did not retract at low speed");

    const auto tireLoad=[&](unsigned trim) {
        jsd::PhysicsWorld trackWorld(V3{0,-9.80665f,0},1);
        Vehicle testCar(trackWorld,CarClass::Boss302,{0,trim,1},carSpec(CarClass::Boss302).color,10.f);
        testCar.place(trackWorld,track,12.f,0.f);
        trackWorld.velocity(testCar.body,direction*44.f);
        testCar.finishTick(trackWorld);
        for (unsigned i=0;i<testCar.wheels.size();++i) testCar.wheels[i].omega=44.f/testCar.spec().radius(i<2);
        std::array<float,2> load{};
        for (int tick=0;tick<62;++tick) {
            testCar.apply(trackWorld,track,{},dt);
            trackWorld.step(dt);
            testCar.finishTick(trackWorld);
            if (tick<32) continue;
            for (unsigned i=0;i<testCar.wheels.size();++i) load[i/2]+=testCar.wheels[i].normalLoad/30.f;
        }
        return load;
    };
    const auto low=tireLoad(0),high=tireLoad(2);
    require(high[0]>low[0]+10.f && high[1]>low[1]+10.f,
        "aerodynamic forces did not raise tire contact loads at both axles");
}
void speedSensitiveSteering() {
    constexpr float dt=1.f/120.f;
    require(steeringFromStick(.099f)==0.f && steeringFromStick(-.099f)==0.f &&
        steeringFromStick(1.f)==1.f && steeringFromStick(-1.f)==-1.f &&
        steeringFromStick(.45f)>.20f && steeringFromStick(.45f)<.35f &&
        steeringFromStick(-.45f)==-steeringFromStick(.45f),"stick dead zone or progressive response changed");
    Track track(Venue::Westbank);
    for (unsigned model=0;model<factoryCarCount;++model) {
        const auto type=factoryCarAt(model);
        jsd::PhysicsWorld world(V3{0,-9.80665f,0},1);
        Vehicle car(world,type,{},carSpec(type).color,8.f);
        const float atRest=car.steeringLimit(0.f);
        require(std::abs(atRest-car.spec().steeringLockDegrees*rf::pi/180.f)<.0001f,"standing lock differs from the rack stop");
        float previous=atRest;
        for (float speed=.25f;speed<=88.f;speed+=.25f) {
            const float current=car.steeringLimit(speed);
            require(current>0.f && current<previous && current==car.steeringLimit(-speed),
                "steering lock must decrease smoothly with either direction of speed");
            previous=current;
        }
        require(car.steeringLimit(4.f)>atRest*.93f && car.steeringLimit(7.f)>atRest*.70f && car.steeringLimit(28.f)<atRest*.25f &&
            car.steeringLimit(55.f)<atRest*.14f,"low-speed turning lock and highway steering are too similar");
        for (const float speed:{46.f,62.f,83.f}) {
            const float lateral=speed*speed*std::tan(car.steeringLimit(speed))/car.spec().wheelbase;
            require(lateral<9.80665f*car.setup.grip*.99f,"The high-speed rack requests more lateral grip than the tires can deliver");
        }
        const auto setSpeed=[&](V3 direction,float speed) {
            world.velocity(car.body,direction*speed);
            car.finishTick(world);
        };
        car.place(world,track,8.f,0.f);
        const auto course=track.at(8.f);
        setSpeed(course.tangent,3.f);
        const auto planted=car.wheels.front();
        car.apply(world,track,{0,0,1},dt);
        const auto& current=car.wheels.front();
        const auto halfway=car.interpolatedWheels(.5f).front();
        require(std::abs(halfway.steer-rf::mix(planted.steer,current.steer,.5f))<1.e-6f &&
            std::abs(halfway.springLength-rf::mix(planted.springLength,current.springLength,.5f))<1.e-6f &&
            halfway.contactBlend>=0.f && halfway.contactBlend<=1.f,
            "wheel pose snapped ahead of the interpolated chassis");
        for (int frame=0;frame<36;++frame) car.apply(world,track,{0,0,1},dt);
        require(std::abs(car.steering-car.steerRange())<.001f && car.wheels[1].steer>car.wheels[0].steer &&
            car.wheels[2].steer==0.f && car.wheels[3].steer==0.f,"applied steering lost Ackermann steering geometry");
        setSpeed(course.tangent,46.f);
        car.apply(world,track,{0,0,1},dt);
        const float straight=car.steerRange();
        require(car.steering<=straight+.0001f,"previous low-speed lock leaked into high-speed steering");
        setSpeed(course.tangent,-46.f);
        require(std::abs(car.steerRange()-straight)<.002f,"reverse speed unlocked the rack");
        setSpeed(course.side,46.f);
        require(std::abs(car.steerRange()-straight)<.002f,"lateral speed bypassed the steering limiter");

        const auto pulse=[&](bool digital,unsigned frames) {
            car.place(world,track,8.f,0.f);
            setSpeed(course.tangent,44.f);
            Control input{0,0,1};
            input.digitalSteering=digital;
            for (unsigned frame=0;frame<frames;++frame) car.apply(world,track,input,dt);
            return car.steering;
        };
        const float tap=pulse(true,7),analog=pulse(false,7);
        const float sustained=pulse(true,72),full=pulse(false,72);
        require(tap>0.f && tap<analog*.61f && full>0.f && std::abs(sustained/full-1.f)<.06f,
            "keyboard steering did not soften taps and reach the same available lock as analog steering");
    }
}
class Skidpad final : public TerrainSurface {
public:
    float elevation(float,float) const override { return 0.f; }
    GroundSample ground(float x,float,bool=false) const override {
        const auto type=wet?Surface::Wet:Surface::Asphalt;
        const auto& s=surfaceSpec(type);
        const float water=wet?(deepWaterSide*x>0.f?.0044f:waterFilm):0.f;
        return {0.f,{0,1,0},{type,s.grip,s.rolling,s.loose,s.peakRatio,s.peakAngle,s.slidingGrip,water}};
    }
    GroundSample tirePatch(V3 point,V3,float,float) const override { return ground(point.x,point.z); }
    float waterFilm=.0013f,deepWaterSide=0.f;
    bool wet=false;
};
void stabilityAndDrift() {
    Skidpad pad;
    constexpr float step=1.f/120.f, degrees=180.f/rf::pi;
    const auto angle=[](const Vehicle& car) {
        return std::atan2(rf::dot(rf::transformVector(car.pose(1.f),{1,0,0}),car.state.velocity),
            std::max(2.f,car.longitudinalSpeed()));
    };
    for (unsigned i=0;i<factoryCarCount;++i) {
        const auto model=factoryCarAt(i);
        jsd::PhysicsWorld world(V3{0,-9.80665f,0},1);
        Vehicle car(world,model,{},carSpec(model).color,15.f);
        const auto tick=[&](const Control& control) {
            world.clearForces(car.body);
            car.apply(world,pad,control,step);
            world.step(step);
            car.finishTick(world);
        };
        const auto launch=[&](V3 moving,float yaw=0.f,float height=0.f) {
            car.place(world,{0,height,0},{0,0,1});
            if (height==0.f) for (int frame=0;frame<88;++frame) tick({});
            world.velocity(car.body,moving);
            world.angularVelocity(car.body,{0,yaw,0});
            car.finishTick(world);
            for (unsigned k=0;k<4;++k) car.wheels[k].omega=moving.z/car.spec().radius(k<2);
            car.gear=moving.z>47.f?4:moving.z>29.f?3:2;
        };
        pad.wet=false;
        {
            const auto feedback=[&](unsigned wheel) {
                return tireFeedback(car.wheels[wheel],car.spec(),car.brake);
            };
            launch({0,0,27});
            for (int n=0;n<40;++n) {
                tick({0.f,.22f,0.f});
                for (unsigned k=0;k<4;++k) {
                    const auto tire=feedback(k);
                    require(tire.braking==0.f && tire.handbrake==0.f && tire.cornering<.035f,
                        "Ordinary braking produced skid or cornering feedback");
                }
            }
            launch({0,0,32});
            float brakePeak=0.f;
            for (int n=0;n<68;++n) {
                tick({0,1.f,0.f});
                for (unsigned k=0;k<2;++k) brakePeak=std::max(brakePeak,feedback(k).braking);
            }
            require(brakePeak>.19f,"Hard service braking did not leave front tire feedback");

            launch({0,0,22});
            float handPeak=0.f;
            for (int n=0;n<45;++n) {
                tick({0,0,.37f,1.f});
                require(feedback(0).handbrake==0.f && feedback(1).handbrake==0.f,
                    "The parking brake marked or sounded the front wheels");
                for (unsigned k=2;k<4;++k) handPeak=std::max(handPeak,feedback(k).handbrake);
            }
            require(handPeak>.26f,"A sliding rear tire did not register handbrake feedback");

            const auto pullParkingBrake=[&](float speed,float pull) {
                launch({0,0,speed});
                float torque=0.f;
                float rearRolling=1.f;
                for (int n=0;n<72;++n) {
                    tick({0,0,0,pull});
                    for (unsigned k=0;k<2;++k)
                        require(car.wheels[k].parkingBrakeTorque==0.f,"The parking brake applied torque to a front wheel");
                    for (unsigned k=2;k<4;++k) {
                        const auto& tire=car.wheels[k];
                        torque=std::max(torque,tire.parkingBrakeTorque);
                        if (tire.grounded && tire.groundSpeed>10.f)
                            rearRolling=std::min(rearRolling,std::abs(tire.omega)*car.spec().radius(false)/tire.groundSpeed);
                    }
                }
                for (int n=0;n<60;++n) tick({});
                require(car.wheels[2].parkingBrakeTorque<torque*.001f,"The parking brake remained applied after release");
                for (int n=0;n<100;++n) tick({});
                for (unsigned k=2;k<4;++k) {
                    const auto& tire=car.wheels[k];
                    require(tire.grounded && std::abs(tire.slipRatio)<.12f,"A rear tire stayed locked after releasing the parking brake");
                }
                return std::array{torque,rearRolling};
            };
            const float lowSpeedTorque=pullParkingBrake(22.f,1.f)[0];
            const auto [highSpeedTorque,dryRearRolling]=pullParkingBrake(58.f,1.f);
            const float partialTorque=pullParkingBrake(58.f,.5f)[0];
            pad.wet=true;
            const auto [wetTorque,wetRearRolling]=pullParkingBrake(58.f,1.f);
            pad.wet=false;
            require(lowSpeedTorque>0.f && std::abs(highSpeedTorque-lowSpeedTorque)<lowSpeedTorque*.05f &&
                std::abs(wetTorque-highSpeedTorque)<highSpeedTorque*.05f &&
                partialTorque>highSpeedTorque*.40f && partialTorque<highSpeedTorque*.60f,
                "Parking brake torque changed with the road surface or failed to follow the lever position");
            require(dryRearRolling<.72f && wetRearRolling<.72f,"The parking brake could not slow the rear wheels at highway speed");

            const auto airWheelSpeed=[&](float pull) {
                launch({0,0,24.f},0.f,8.f);
                for (int n=0;n<31;++n) tick({0,0,0,pull});
                std::array<float,4> speed{};
                for (unsigned k=0;k<4;++k) {
                    require(!car.wheels[k].grounded,"The airborne brake fixture touched the road");
                    speed[k]=car.wheels[k].omega;
                }
                return speed;
            };
            const auto freeWheels=airWheelSpeed(0.f);
            const auto rearBrakedWheels=airWheelSpeed(1.f);
            for (unsigned k=0;k<2;++k)
                require(rearBrakedWheels[k]>freeWheels[k]-.5f && car.wheels[k].brakeTorque==0.f,
                    "The parking brake slowed a front wheel in the air");
            for (unsigned k=2;k<4;++k)
                require(rearBrakedWheels[k]>=0.f && rearBrakedWheels[k]<freeWheels[k]*.60f,
                    "The parking brake did not slow an airborne rear wheel");

            launch({0,0,25});
            std::array<float,4> cornerPeaks{};
            for (int n=0;n<77;++n) {
                tick({.20f,0.f,1.f});
                for (unsigned k=0;k<4;++k) cornerPeaks[k]=std::max(cornerPeaks[k],feedback(k).cornering);
            }
            require(std::max(cornerPeaks[0],cornerPeaks[2])>.25f &&
                std::max(cornerPeaks[0],cornerPeaks[2])>std::max(cornerPeaks[1],cornerPeaks[3])+.06f,
                "Sharp cornering feedback missed the loaded outside tires");
        }
        launch({0,0,60});
        float peakSlip=0.f;
        for (int n=0;n<236;++n) {
            tick({.35f,0.f,n<66?1.f:n<92?-.65f:0.f});
            peakSlip=std::max(peakSlip,std::abs(angle(car)));
        }
        if (peakSlip>=.106f || std::abs(angle(car))>=.029f || car.speed<=52.f)
            throw std::runtime_error(std::string(car.spec().name)+" lost grip in a high-speed correction. Peak slip " +
                std::to_string(peakSlip*degrees)+" degrees, final slip "+std::to_string(angle(car)*degrees)+
                " degrees at "+std::to_string(car.speed)+" m/s");

        launch({0,0,31});
        for (int n=0;n<58;++n) tick({.23f,0.f,.78f});
        for (int n=0;n<105;++n) tick({.16f,0.f,0.f});
        require(std::abs(car.steering)<.016f && std::abs(angle(car))<.033f &&
            std::abs(car.state.angularVelocity.y)<.15f && car.driftBlend<.01f,
            "The car still turned or slid after the steering input returned to centre");

        launch({-13,0,34},.78f);
        for (int n=0;n<240;++n) tick({0,.27f,0});
        if (std::abs(angle(car))>=.12f || car.speed<=18.f || car.gear<=0)
            throw std::runtime_error(std::string(car.spec().name)+" did not stabilize a slide on the brakes. Final slip " +
                std::to_string(angle(car)*degrees)+" degrees at "+std::to_string(car.speed)+" m/s");

        pad.wet=true;
        launch({-10,0,32},.65f);
        for (int n=0;n<250;++n)
            tick({.20f,.06f,rf::clamp(angle(car)*degrees*.052f,-1.f,1.f)});
        require(std::abs(angle(car))<.095f && std::abs(car.state.angularVelocity.y)<.23f && car.speed>21.f,
            "Countersteer could not recover a wet slide");

        const auto brakeInWetSlide=[&](float pedal) {
            launch({-11,0,32},.62f);
            for (int n=0;n<144;++n)
                tick({0.f,pedal,rf::clamp(angle(car)*degrees*.043f,-1.f,1.f)});
            return car.speed;
        };
        const float coastSpeed=brakeInWetSlide(0.f);
        const float brakedSpeed=brakeInWetSlide(.50f);
        require(brakedSpeed<coastSpeed*.95f && std::abs(angle(car))<25.f/degrees,
            "Braking during a wet slide failed to scrub speed while preserving countersteer");

        launch({0,0,50});
        for (int n=0;n<58;++n) tick({.23f,0.f,.84f});
        for (int n=0;n<105;++n) tick({.16f,0.f,0.f});
        require(std::abs(angle(car))<.0524f && car.speed>44.f,
            "The car carried a high-speed slide after the controls returned to centre on a wet road");

        pad.wet=false;
        launch({0,0,23});
        const Control boostRequest{.throttle=1.f,.overdrive=1.f};
        for (int n=0;n<40;++n) tick(boostRequest);
        require(!car.hasNitrous() && car.overdrive==0.f && car.nitrousFlow==0.f,
            "A car without a nitrous kit engaged overdrive");

        Tune driftTune;
        driftTune.parts[unsigned(UpgradePart::Nitrous)]=UpgradeTier::Street;
        car.applyTune(driftTune);
        require(car.hasNitrous()!=car.spec().electric,"Nitrous fitment did not respect the drivetrain type");
        car.nitrousKg=0.f;
        car.overdrive=1.f;
        tick(boostRequest);
        require(car.overdrive==0.f && car.nitrousFlow==0.f,
            "An empty bottle retained overdrive or started nitrous flow");
        car.nitrousKg=car.setup.nitrousCapacity;

        launch({0,0,23});
        unsigned controlledFrames=0;
        for (int n=0;n<360;++n) {
            const float beta=angle(car)*degrees;
            const float steer=n<49?.92f:n<258?rf::clamp((beta+17.5f)*.135f,-.82f,.50f):rf::clamp(beta*.072f,-1.f,1.f);
            tick({n<44?.37f:n<256?1.f:.06f,0.f,steer,n>=12 && n<44?.90f:0.f,false,n>43 && n<252?.90f:0.f});
            controlledFrames+=unsigned(n>=66 && n<248 && beta<-8.f && beta>-35.f && car.driftBlend>.24f);
        }
        const unsigned minimumSlide=car.hasNitrous()?39u:1u;
        if (controlledFrames<minimumSlide || std::abs(angle(car))>=.055f || car.overdrive>=.01f || car.speed<=18.f)
            throw std::runtime_error(std::string(car.spec().name)+" did not complete a controlled drift. " +
                std::to_string(controlledFrames)+" controlled frames, final slip "+std::to_string(angle(car)*degrees)+
                " degrees at "+std::to_string(car.speed)+" m/s");
        if (car.hasNitrous()) {
            require(car.nitrousKg<car.setup.nitrousCapacity,"A charged bottle never supplied nitrous under sustained load");
            car.overdrive=car.nitrousFlow=1.f;
            car.applyTune({});
            require(!car.hasNitrous() && car.nitrousKg==0.f && car.overdrive==0.f && car.nitrousFlow==0.f,
                "Removing the nitrous kit retained an active boost");
        }

        launch({27,0,0});
        tick({.8f,0,0,0,true});
        require(car.gear>0,"Reverse engaged while the car was still sliding");
    }
}
void wetSteeringUnderPower() {
    constexpr float step=1.f/120.f,speed=54.f,degrees=180.f/rf::pi;
    struct Result { float displacement,heading,yawRate; };
    const auto run=[&](CarClass model,bool wet,float deepWaterSide,Control control,unsigned frames) {
        jsd::PhysicsWorld world(V3{0,-9.80665f,0},1);
        Vehicle car(world,model,{},carSpec(model).color,15.f);
        Skidpad pad;
        const auto tick=[&](Control command) {
            car.apply(world,pad,command,step);
            world.step(step);
            car.finishTick(world);
        };
        car.place(world,V3{},V3{0,0,1});
        for (unsigned frame=0;frame<100u;++frame) tick({});
        pad.wet=wet;
        pad.waterFilm=.0015f;
        pad.deepWaterSide=deepWaterSide;
        world.velocity(car.body,{0.f,0.f,speed});
        car.finishTick(world);
        for (unsigned i=0;i<car.wheels.size();++i) car.wheels[i].omega=speed/car.spec().radius(i<2);
        car.gear=3;
        car.rpm=car.spec().powerRpm*.82f;
        for (unsigned frame=0;frame<frames;++frame) tick(control);
        const auto forward=rf::transformVector(car.pose(1.f),{0,0,1});
        return Result{car.state.position.x,std::atan2(forward.x,forward.z)*degrees,car.state.angularVelocity.y*degrees};
    };
    for (const auto model:playableCars) {
        const auto straight=run(model,true,0.f,{.98f},180u);
        require(std::abs(straight.displacement)<.02f && std::abs(straight.heading)<.05f,
            "A centred car steered itself while applying power on a uniformly wet road");
        for (const float side:{-1.f,1.f}) {
            const auto split=run(model,true,side,{.98f},180u);
            require(std::abs(split.displacement)<1.20f && std::abs(split.heading)<5.5f,
                "Unequal standing water under power pulled a car off its line");
        }
        const auto dry=run(model,false,0.f,{.30f,0.f,.85f},108u);
        const auto wet=run(model,true,0.f,{.30f,0.f,.85f},108u);
        require(wet.yawRate>dry.yawRate*.68f && wet.yawRate<dry.yawRate*.92f,
            "High-speed wet steering lost too much response or exceeded dry grip");
    }
}
void wetHighSpeedStability() {
    // At 216 km/h the first second misses most of the accumulated error.
    constexpr int hz=240;
    constexpr float step=1.f/hz,speed=60.f;
    const OpenWorld layout;
    WeatherSurface highway(layout.track(Venue::River),&layout);
    WeatherFrame rain;
    rain.rain=rain.wetness=1.f;
    highway.setWeather(rain);
    const auto& road=cityLayout().highway().sections().front();
    const auto lane=[&](float d){ return road.at(d).at(-Highway::laneCenter(1)); };
    const auto start=lane(530.f);
    const auto run=lane(930.f)-start;
    const auto heading=rf::normalized(V3{run.x,0.f,run.z});
    require(rf::flatDistance(start,lane(930.f))>399.9f,"The wet beltway test requires a 400 m straight");
    jsd::PhysicsWorld world(V3{0,-9.80665f,0},1);
    for (const auto model:playableCars) {
        for (const float side:{-1.f,1.f}) for (const bool split:{false,true}) {
            Vehicle car(world,model,{},carSpec(model).color,15.f);
            Skidpad pad;
            pad.wet=true;
            pad.waterFilm=.00172f;
            pad.deepWaterSide=side;
            const TerrainSurface& roadSurface=split?static_cast<const TerrainSurface&>(pad):highway;
            const auto forward=split?V3{0,0,1}:heading;
            const auto lateral=rf::cross(V3{0,1,0},forward);
            const auto tick=[&](Control command,V3 wind) {
                world.clearForces(car.body);
                car.apply(world,roadSurface,command,step,wind);
                world.step(step);
                car.finishTick(world);
            };
            car.place(world,split?V3{}:start,forward);
            for (int i=0;i<hz;++i) tick({},{});
            const auto origin=car.state.position;
            world.velocity(car.body,forward*speed);
            car.finishTick(world);
            for (unsigned i=0;i<car.wheels.size();++i) car.wheels[i].omega=speed/car.spec().radius(i<2);
            car.gear=4;
            car.rpm=car.spec().powerRpm*.82f;
            const auto wind=lateral*(split?0.f:8.3f*side);
            float peakOffset=0.f,peakSlip=0.f;
            for (int i=0;i<5*hz;++i) {
                tick({1.f},wind);
                peakOffset=std::max(peakOffset,std::abs(rf::dot(car.state.position-origin,lateral)));
                peakSlip=std::max(peakSlip,std::abs(car.sideslip));
            }
            if (!(peakOffset<.60f && peakSlip<.030f && car.speed>46.f && rf::dot(car.state.position-origin,forward)>250.f))
                throw std::runtime_error(std::string(car.spec().name)+(split?" split water":" wet crosswind")+
                    " exceeded the wet stability limits, peak displacement "+std::to_string(peakOffset)+" m");
            // A deliberate turn must take priority over the straight-line correction.
            for (int i=0;i<hz/2;++i) tick({.30f,0.f,-side*.85f},wind);
            require(-side*car.state.angularVelocity.y>.012f,"Straight-line assist fought a deliberate steering input");
            world.remove(car.body);
        }
    }
}
void worldMapOrientation() {
    using hud_detail::WorldMapProjection;
    static_assert(MapView::contains(432,385,12) && !MapView::contains(432,617) &&
                  !MapView::contains(76,608) && MapView::height+44.f<=MapView::frameHeight);
    const auto largest=MapView::steppedZoom(MapView::minZoom,20);
    require(largest==MapView::maxZoom && largest>=18.f && MapView::steppedZoom(largest,-20)==1.f,
        "City detail zoom limits failed");
    for (float zoom=1.f;;zoom=MapView::steppedZoom(zoom,1)) {
        const float scale=zoom*(MapView::height-42.f)/(cityLayout().bounds().hi.z-cityLayout().bounds().lo.z);
        for (const bool imperial:{false,true}) {
            const auto pixels=MapView::scaleBar(scale,imperial)*scale*(imperial?.3048f:1.f);
            require(pixels>=19.f && pixels<=55.f,"City map scale crossed into the legend or became too short");
        }
        if (zoom==largest) break;
    }
    WorldMapProjection map{{432.f,0.f,385.f},{284.f,0.f,-517.f},.13f};
    const auto pin=map.locate(583.f,247.f);
    require(pin.x<map.center.x && pin.z>map.center.z,"The full map is mirrored relative to a north-facing car");
    map.zoomAt(583.f,247.f,.43f);
    require(rf::flatDistance(map(pin),{583.f,0.f,247.f})<.001f,"Cursor zoom moved the selected road");
    map.drag(71.f,-34.f);
    require(rf::flatDistance(map(pin),{654.f,0.f,213.f})<.001f &&
        rf::flatDistance(map.locate(654.f,213.f),pin)<.001f,"Dragging changed the world point under the cursor");

    WorldMapProjection region{{432.f,0.f,385.f},{},.05f};
    const auto& city=cityLayout();
    const auto terminal=region(city.roadPosition(city.airportArrival()));
    const auto raceway=region(northstar::origin);
    const auto gate=region(northstar::path(northstar::Route::Access).front());
    require(terminal.x<region.origin.x && terminal.z<region.origin.z &&
        raceway.x>region.origin.x && raceway.z<region.origin.z &&
        gate.x>region.origin.x && gate.z<region.origin.z,
        "Airport and raceway must occupy opposite northern quadrants on the driving map");
    region.zoomAt(gate.x,gate.z,.28f);
    region.drag(-32.f,27.f);
    require(rf::flatDistance(region.locate(gate.x-32.f,gate.z+27.f),
        northstar::path(northstar::Route::Access).front())<.01f,"Lost the raceway gate on pan and zoom");

    // Compare the signed screen turn with the actual driver's right on both
    // carriageways. This also covers arbitrary headings around the beltway.
    const auto& ring=cityLayout().highway().sections().front();
    unsigned left=0,right=0;
    for (const float sign:{1.f,-1.f}) {
        const auto lane=[&](float d){ return ring.at(d).at(-sign*Highway::laneCenter(1)); };
        for (float station=70.f;station<ring.length()-70.f;station+=30.f) {
            const auto car=lane(station),front=lane(station+sign*5.f),ahead=lane(station+sign*65.f);
            const auto forward=rf::normalized(front-car);
            const auto across=rf::normalized(rf::cross(forward,{0,1,0}));
            const float turn=rf::dot(across,ahead-car);
            if (std::abs(turn)<1.f) continue;
            const auto arrow=rf::normalized(WorldMapProjection::direction(forward));
            const auto bend=map(ahead)-map(car);
            const float projected=arrow.x*bend.z-arrow.z*bend.x;
            require(std::abs(projected-turn*map.scale)<.002f &&
                rf::flatDistance(map.locate(map(car).x,map(car).z),car)<.002f,
                "The full map reversed a highway turn or picked the opposite carriageway");
            if (turn>0.f) ++right;
            else ++left;
        }
    }
    require(left>0 && right>0,"The full map needs both highway bend directions for verification");
}
void playerHeadlightAim() {
    using namespace scene_detail;
    const auto flat=lowBeamDirection(rf::compose({},{}),{0,-playerBeamDip,1},{{0,1,0},1.f});
    require(std::abs(-flat.y/flat.z-.0088f)<.00001f && trafficLowBeamReach==118.f,
        "Player low-beam throw or traffic headlamp range changed");
    const auto slope=lowBeamDirection(rf::compose({},{}),{0,-playerBeamDip,1},{rf::normalized(V3{0,1,-.06f}),1.f});
    require(std::abs(slope.y/slope.z-(.06f-.0088f))<.00001f,
        "The extended player beam failed to follow the road grade");
}
std::string checkpointBeforePaint(std::string snapshot,std::size_t racers) {
    constexpr unsigned fieldsBeforeFitments=9;
    constexpr unsigned linesPerRacer=5;
    auto newline=snapshot.find('\n');
    for (std::size_t racer=0;racer<racers;++racer) {
        auto paint=newline+1;
        const auto firstLineEnd=snapshot.find('\n',paint);
        for (unsigned field=0;field<fieldsBeforeFitments+bodyPartCount;++field) {
            const auto space=snapshot.find(' ',paint);
            require(space<firstLineEnd,"Invalid checkpoint fitment fixture");
            paint=space+1;
        }
        const auto nextField=snapshot.find(' ',paint);
        require(nextField<firstLineEnd,"Missing checkpoint paint fixture field");
        snapshot.erase(paint,nextField+1-paint);
        for (unsigned line=0;line<linesPerRacer;++line) {
            newline=snapshot.find('\n',newline+1);
            require(newline!=std::string::npos,"Invalid checkpoint record fixture");
        }
    }
    return snapshot;
}

std::string singleMakeCheckpoint(std::string snapshot,CarClass model,std::size_t racers) {
    auto newline=snapshot.find('\n');
    for (std::size_t index=0;index<racers;++index) {
        const auto first=newline+1u;
        if (index) {
            const auto end=snapshot.find(' ',first);
            require(end<snapshot.find('\n',first),"Invalid checkpoint grid fixture");
            snapshot.replace(first,end-first,std::to_string(unsigned(model)));
        }
        for (unsigned line=0;line<5u;++line) {
            newline=snapshot.find('\n',newline+1u);
            require(newline!=std::string::npos,"Invalid checkpoint record fixture");
        }
    }
    return snapshot;
}

void mustangRosterMigration() {
    const auto& spec=carSpec(CarClass::Boss302);
    require(spec.gearCount==4 && spec.frontDrive==0.f &&
        std::abs(spec.wheelbase-2.7432f)<1e-5f && std::abs(spec.track(true)-1.5113f)<1e-5f,
        "Mustang chassis or drivetrain calibration changed");
    require(spec.upgrades.rimDiameter[0]>spec.upgrades.brakeDiameter[0] &&
        spec.upgrades.rimDiameter[1]>spec.upgrades.brakeDiameter[1],
        "Factory brakes do not fit the car's wheels");
    const auto& nissan=carSpec(CarClass::GtrR35);
    require(nissan.gearCount==6 && nissan.frontDrive>.25f && nissan.frontDrive<.5f && nissan.turbo &&
        nissan.cylinders==6 && nissan.upgrades.brakeDiameter[0]<nissan.upgrades.rimDiameter[0] &&
        std::abs(nissan.wheelbase-2.780f)<1e-5f,"The GT-R requires its own calibrated twin-turbo AWD drivetrain");
    const auto& dodge=carSpec(CarClass::ChallengerHellcat);
    require(dodge.gearCount==8 && dodge.frontDrive==0.f && dodge.cylinders==8 &&
        dodge.powerKw==527.f && dodge.torque==881.f && std::abs(dodge.wheelbase-2.951f)<1e-5f,
        "The Hellcat requires the calibrated 6.2-litre V8 and eight-speed rear-wheel drivetrain");
    const auto& acura=carSpec(CarClass::AcuraNsx);
    require(acura.gearCount==9 && acura.gears.back()==.634f && acura.finalDrive==3.583f &&
        acura.frontDrive>0.f && acura.frontDrive<.5f && acura.turbo && acura.cylinders==6 &&
        acura.powerKw==427.3f && acura.radius(false)>acura.radius(true) && acura.tread(false)>acura.tread(true),
        "The NSX requires its nine-speed AWD drivetrain and staggered tires");
    const auto& chiron=carSpec(CarClass::Chiron300Plus);
    require(chiron.gearCount==7 && chiron.cylinders==16 && chiron.turbo && chiron.powerKw==1177.f &&
        chiron.torque==1600.f && chiron.frontDrive>.25f && chiron.frontDrive<.5f &&
        chiron.aero.activeRearWing && chiron.upgrades.speedLimit==440.f/3.6f &&
        chiron.radius(false)>chiron.radius(true) && chiron.tread(false)>chiron.tread(true),
        "The Chiron requires its own calibrated W16 drivetrain, active wing and tires");
    const auto& audi=carSpec(CarClass::AudiTtRs);
    require(audi.gearCount==7 && audi.cylinders==5 && audi.turbo && audi.powerKw==294.f &&
        audi.torque==480.f && audi.frontDrive>.5f && audi.frontDrive<.7f &&
        std::abs(audi.gears[1]*audi.finalDrive-2.526f*3.450f)<1e-5f &&
        std::abs(audi.gears[4]*audi.finalDrive-.788f*4.058f)<1e-5f &&
        audi.upgrades.speedLimit==250.f/3.6f && audi.wheelbase==2.505f,
        "The TT RS requires the five-cylinder quattro and the calibrated two-output S tronic");
    const auto& corvette=carSpec(CarClass::CorvetteC7);
    require(corvette.gearCount==7 && corvette.cylinders==8 && !corvette.turbo &&
        corvette.powerKw==343.02f && corvette.torque==630.45f && corvette.frontDrive==0.f &&
        corvette.gears[1]==2.066f && corvette.gears[6]==.478f && corvette.finalDrive==3.42f &&
        corvette.wheelbase==2.710f && corvette.tread(false)>corvette.tread(true),
        "The C7 Stingray requires its LT1 V8, Z51 gearing and staggered tires");
    const auto& supra=carSpec(CarClass::SupraA90);
    require(supra.gearCount==8 && supra.cylinders==6 && supra.turbo &&
        supra.powerKw==249.81f && supra.torque==494.88f && supra.frontDrive==0.f &&
        supra.gears[0]==5.250f && supra.gears[7]==.640f && supra.finalDrive==3.154f &&
        supra.wheelbase==2.470f && supra.tread(false)>supra.tread(true),
        "The Supra requires its B58 inline-six, eight-speed gearbox and staggered tires");
    require(checkpointCarSlots(RaceCheckpoint::Challenger)==3u && checkpointCarSlots(RaceCheckpoint::AcuraNsx)==4u &&
        checkpointCarSlots(RaceCheckpoint::Chiron300Plus)==5u && checkpointCarSlots(RaceCheckpoint::AudiTtRs)==6u &&
        checkpointCarSlots(RaceCheckpoint::CorvetteC7)==7u && checkpointCarSlots(RaceCheckpoint::SupraA90)==8u &&
        checkpointCarSlots(currentRaceCheckpoint)==carCount,
        "The Supra changed the archived roster boundaries");

    std::stringstream inventory;
    inventory<<"APEX_CAREER 3\n6240 130 17 1\n2 0 0 0 0 0 0 0\n17 151000 24 0 ";
    writeWear(inventory,Damage{.body=.51f,.engine=.22f},3);
    inventory<<' ';
    writeTune(inventory,{2,0,1},TuneFormat::Nitrous);
    for (unsigned i=0;i<tunePartCount(TuneFormat::Nitrous);++i) inventory<<" 1";
    for (unsigned i=0;i<bodyPartCount;++i) inventory<<" 0 1";
    const auto migrated=Career::read(inventory);
    require(migrated.active()==productionCar && migrated.car().tune==Tune{} && migrated.funds()==6240 &&
        migrated.balanceDue()==130 && migrated.licensed(PerformanceClass::Sport) && migrated.car().wear.body<.4f,
        "Existing career progress did not carry over to the Daybreak 20");

    Race previous(Venue::River,CarClass::Boss302,{},1,initialGrid(),true);
    auto& oldCar=previous.racers.front().vehicle;
    oldCar.state.position.y+=priorCheckpointRide[17]-spec.ride;
    const float priorY=oldCar.state.position.y;
    oldCar.fuel=32.f;
    oldCar.gear=5;
    oldCar.rpm=4000;
    oldCar.damage.body=.24f;
    std::stringstream checkpoint;
    previous.writeCheckpoint(checkpoint);
    auto content=checkpointBeforePaint(checkpoint.str(),previous.racers.size());
    content.replace(content.find('\n')+1,1,"17");
    std::istringstream saved(content);
    Race resumed(Venue::River,CarClass::Boss302,{},1,initialGrid(),true);
    resumed.readCheckpoint(saved,RaceCheckpoint::RivalTiming);
    const auto& starter=resumed.racers.front().vehicle;
    require(starter.fuel==32.f && starter.gear==4 && starter.damage.body==.24f &&
        std::abs(starter.state.position.y-priorY-(spec.ride-priorCheckpointRide[17]))<1e-5f,
        "Old race checkpoint did not carry over fuel, wear or position");
}
void rivalIntervals() {
    constexpr float step=1.f/120.f;
    constexpr float speed=19.f;
    constexpr auto model=CarClass::Boss302;
    Race race(Venue::Westbank,model,{},2,initialGrid());
    const auto grid=race.rivalIntervals(race.order());
    require(grid.ahead && grid.behind && !grid.ahead->seconds && !grid.behind->seconds,
        "The starting grid reported time before anyone crossed the line");

    while (race.countdown()>0.f) race.tick(step,{});
    const float line=race.track.length();
    const std::array offsets{0.f,15.2f,-11.4f};
    const std::array lanes{0.f,-2.8f,2.8f};
    const auto place=[&](unsigned index,float distance) {
        auto& car=race.racers[index].vehicle;
        car.place(race.world(),race.track,distance,lanes[index]);
        race.world().velocity(car.body,race.track.at(distance).tangent*speed);
        car.finishTick(race.world());
    };
    for (unsigned index=0;index<race.racers.size();++index) {
        auto& racer=race.racers[index];
        if (index>=offsets.size()) {
            racer.progress.retired=true;
            // Park the retired cars clear of the test section.
            racer.vehicle.place(race.world(),race.track,230.f+8.f*float(index),0.f);
            continue;
        }
        const float distance=line-31.f+offsets[index];
        place(index,distance);
        racer.progress.passed=race.track.gateCount();
        racer.progress.distance=distance;
        racer.progress.relocate(race.track,racer.vehicle.state.position);
    }

    const auto check=[&](float ahead,float behind,const char* message) {
        const auto gaps=race.rivalIntervals(race.order());
        require(gaps.ahead && gaps.ahead->racer==1 && gaps.ahead->seconds &&
            std::abs(*gaps.ahead->seconds-ahead)<.035f && gaps.behind && gaps.behind->racer==2 &&
            gaps.behind->seconds && std::abs(*gaps.behind->seconds-behind)<.035f,message);
    };
    for (unsigned frame=1;frame<=300;++frame) {
        for (unsigned index=0;index<offsets.size();++index)
            place(index,line-31.f+offsets[index]+float(frame)*step*speed);
        race.tick(step,{});
        if (frame==139) check(.8f,.6f,"Intervals were lost when the leading car crossed onto the next lap");
    }
    check(.8f,.6f,"Relative timing did not compare the same point on the correct lap");
    require(race.racers.front().progress.lap(race.track,race.laps())==2,"The interval test did not cross the lap line");
    race.racers.front().vehicle.bodyStyle.paint=3;
    race.racers.front().vehicle.bodyStyle.options[unsigned(BodyPart::Skirts)]=1;
    race.racers.front().vehicle.bodyStyle.finishes[unsigned(BodyPart::Skirts)]=8;
    std::stringstream session;
    race.writeCheckpoint(session);
    Race restored(Venue::Westbank,model,{},2,initialGrid());
    restored.readCheckpoint(session);
    require(restored.racers.front().vehicle.bodyStyle.paint==3,"Continue lost the applied paint finish");
    require(restored.racers.front().vehicle.bodyStyle.finish(BodyPart::Skirts)==8,
        "Continue lost the fitted part's independent finish");
    const auto restoredGaps=restored.rivalIntervals(restored.order());
    require(restoredGaps.ahead && restoredGaps.ahead->seconds && std::abs(*restoredGaps.ahead->seconds-.8f)<.035f &&
        restoredGaps.behind && restoredGaps.behind->seconds && std::abs(*restoredGaps.behind->seconds-.6f)<.035f,
        "Continue lost a measured interval");

    const auto snapshot=singleMakeCheckpoint(session.str(),model,race.racers.size());
    std::istringstream fleetSave(snapshot);
    Race singleMake(Venue::Westbank,productionCar,{},2,initialGrid());
    singleMake.readCheckpoint(fleetSave,currentRaceCheckpoint,true);
    const auto& migrated=singleMake.racers.front().vehicle;
    const auto allowedClass=careerCarRating(productionCar).raceClass;
    require(std::ranges::all_of(singleMake.racers,[&](const auto& racer) {
        const auto car=racer.vehicle.model;
        return (playableCar(car) || trafficVariant(car)) && careerCarRating(car,racer.gridTune).raceClass==allowedClass;
    }),"An archived race added a retired car or changed the class of the grid");
    require(migrated.bodyStyle.paint==3u && migrated.bodyStyle[BodyPart::Skirts]==0u &&
        migrated.bodyStyle.finish(BodyPart::Skirts)==0u,"An archived race did not preserve paint and clear old fitments");
    require(rf::distance(migrated.state.velocity,race.racers.front().vehicle.state.velocity)<.002f,
        "An archived race did not restore the saved velocity");
    const auto finishes=snapshot.find("PART_FINISHES\n");
    require(finishes!=std::string::npos,"The race checkpoint omitted part finishes");
    std::istringstream preFinishes(snapshot.substr(0,finishes));
    restored.readCheckpoint(preFinishes,RaceCheckpoint(paintCheckpointVersion),true);
    require(restored.racers.front().vehicle.bodyStyle.paint==3 &&
        restored.racers.front().vehicle.bodyStyle.finish(BodyPart::Skirts)==0,
        "A checkpoint from the previous release did not retain the correct factory part finish");
    const auto timing=snapshot.find("RIVAL_TIMING\n");
    require(timing!=std::string::npos,"The race checkpoint omitted its timing history");
    std::istringstream old(checkpointBeforePaint(snapshot.substr(0,timing),race.racers.size()));
    restored.readCheckpoint(old,RaceCheckpoint::CurrentRoster);
    old>>std::ws;
    const auto pending=restored.rivalIntervals(restored.order());
    require(old.peek()==std::char_traits<char>::eof() && restored.racers.front().vehicle.bodyStyle.paint==0 &&
        pending.ahead && pending.behind &&
        !pending.ahead->seconds && !pending.behind->seconds,"An old checkpoint invented prior passage times");

    race.racers[1].progress.retired=true;
    const auto leading=race.rivalIntervals(race.order());
    require(!leading.ahead && leading.behind && leading.behind->racer==2,
        "A retired opponent was selected instead of the next classified car");
    race.racers[1].progress.retired=false;
    race.racers[1].progress.finish=1.f;
    race.racers[0].progress.finish=1.5f;
    race.racers[2].progress.finish=2.f;
    check(.5f,.5f,"Classified gaps did not use the official finish times");
}
void stopping() {
    constexpr float step=1.f/120.f;
    Track track(Venue::Westbank);
    jsd::PhysicsWorld world(V3{0,-9.80665f,0},1);
    Vehicle vehicle(world,CarClass::Boss302,{},carSpec(CarClass::Boss302).color,12.f);
    vehicle.place(world,track,1,0);
    for (int i=0;i<1008;++i) {
        const auto c=i<624?Control{1,0,0,0,false}:Control{0,1,0,0,false};
        vehicle.apply(world,track,c,step);
        world.step(step);
        vehicle.finishTick(world);
        require(std::isfinite(vehicle.state.position.y) && vehicle.state.position.y<14.f,"unstable suspension");
        if (i==623)
            require(vehicle.longitudinalSpeed()>18.f && vehicle.gear>=2,"The Mustang failed to launch and upshift");
    }
    require(vehicle.longitudinalSpeed()<11.f && vehicle.longitudinalSpeed()>-1.f,"braking distance regression");
    for (int i=0;i<300;++i) {
        vehicle.apply(world,track,{.7f,0,0,0,true},step);
        world.step(step);
        vehicle.finishTick(world);
    }
    require(vehicle.gear<0 && vehicle.longitudinalSpeed()<-3.f,"reverse failed");
}
void automaticTransmission() {
    constexpr float step=1.f/120.f;
    constexpr auto model=CarClass::MercedesAmgGtR;
    Track track(Venue::Westbank);
    jsd::PhysicsWorld world(V3{0,-9.80665f,0},1);
    Vehicle car(world,model,{},carSpec(model).color,12.f);
    const auto gearAtSpeed=[&](float speed,int gear) {
        car.place(world,track,1.f,0.f);
        const auto forward=rf::transformVector(car.pose(1.f),{0,0,1});
        world.velocity(car.body,forward*speed);
        car.finishTick(world);
        car.gear=gear;
    };
    const auto apply=[&] {
        car.apply(world,track,{.throttle=1.f},step);
        world.step(step);
        car.finishTick(world);
    };
    gearAtSpeed(0.f,1);
    car.setAutomatic(false);
    car.shift(-1);
    apply();
    require(!car.automatic && car.gear==0,"Manual downshift did not select neutral");
    for (unsigned i=0;i<20u;++i) apply();
    require(car.gear==0 && std::abs(car.longitudinalSpeed())<.2f,"Manual mode did not hold neutral");
    car.setAutomatic(true);
    apply();
    require(car.gear==1,"Automatic mode could not engage first gear from neutral");

    gearAtSpeed(30.f,0);
    car.setAutomatic(true);
    apply();
    require(car.gear==3,"Automatic mode did not recover a rolling neutral gear at a safe ratio");

    gearAtSpeed(45.6f,4);
    car.throttle=1.f;
    car.rpm=car.spec().redline;
    apply();
    require(car.gear==5,"Automatic mode stayed at the limiter when the next gear could pull");

    gearAtSpeed(4.f,1);
    car.throttle=1.f;
    car.rpm=car.spec().redline;
    apply();
    require(car.gear==1,"Wheelspin triggered an upshift at launch speed");
}
void superchargerShift() {
    constexpr float step=1.f/120.f;
    constexpr auto model=CarClass::Boss302;
    Track track(Venue::Westbank);
    jsd::PhysicsWorld world(V3{0,-9.80665f,0},1);
    Tune kit;
    kit.parts[unsigned(UpgradePart::Supercharger)]=UpgradeTier::Performance;
    Vehicle vehicle(world,model,kit,carSpec(model).color,12.f);
    vehicle.place(world,track,1,0);
    vehicle.setAutomatic(false);
    const auto drive=[&](unsigned ticks) {
        for (unsigned i=0;i<ticks;++i) {
            vehicle.apply(world,track,{.throttle=1.f},step);
            world.step(step);
            vehicle.finishTick(world);
        }
    };
    drive(145);
    const auto pressure=vehicle.superchargerPressureBar;
    require(pressure>.22f && vehicle.gear==1,"Supercharger did not build pressure under load");
    vehicle.shift(1);
    drive(8);
    require(vehicle.gear==2 && vehicle.shiftTimer>0.f && vehicle.superchargerPressureBar<pressure*.48f,
        "Supercharger pressure persisted through a shift cut");
    drive(92);
    require(vehicle.superchargerPressureBar>.18f,"Supercharger did not rebuild pressure after a shift");
    vehicle.applyTune({});
    require(vehicle.superchargerPressureBar==0.f,"Factory fitment retained aftermarket pressure");
}
void circuitFactoryInstallation() {
    constexpr auto model=CarClass::SolsticeR;
    constexpr auto previousModel=CarClass::CalderaR;
    static_assert(unsigned(previousModel)==29u && unsigned(model)==55u && retiredConcept(30u));
    constexpr auto charger=UpgradePart::Supercharger;
    const auto& spec=carSpec(model);
    const auto stock=setupFor(spec,{});
    require(vehicleAssetStem(model)=="solstice-r" && performanceClass(model)==PerformanceClass::Elite &&
        spec.gearCount==7 && stock.superchargerBoostBar==.52f && std::abs(tunedPowerKw(spec,stock)-590.f)<.001f,
        "The circuit car did not retain its rated stock supercharged powertrain");
    const WorkshopProgress workshop;
    require(workshop.shows(model,charger,UpgradeTier::Factory) &&
        !workshop.shows(model,charger,UpgradeTier::Performance) &&
        !workshop.canApply(model,charger,UpgradeTier::Performance),
        "The circuit car offered a duplicate aftermarket supercharger");

    for (const auto car:playableCars) {
        const auto rank=careerCarRating(car).raceClass;
        require(performanceClass(car)==(rank<=4u?PerformanceClass::Street:rank<=9u?PerformanceClass::Sport:
            rank<=13u?PerformanceClass::Pro:PerformanceClass::Elite),"HUD and career divisions disagree");
    }
    require(carSpec(CarClass::SolsticeGt).mass>spec.mass && spec.aero.surfaces[AeroRearWing].span>1.6f &&
        carSpec(CarClass::SolsticeGt).aero.surfaces[AeroRearWing].span==0.f,"Invalid prototype variants");

    // A withdrawn slot cannot transfer wear or tuning to the replacement.
    const auto writeStored=[](std::ostream& out,unsigned id,unsigned fuel) {
        out<<id<<" 300 "<<fuel<<" 0 ";
        writeWear(out,{},9);
        out<<' ';
        writeTune(out,{});
        for (unsigned part=0;part<upgradePartCount;++part) out<<" 1";
        for (unsigned part=0;part<bodyPartCount;++part) out<<" 0 1";
        out<<" 0";
        writePartFinishes(out,{})<<'\n';
    };
    for (const auto slot:{28u,30u}) {
        std::stringstream retired;
        retired<<"APEX_CAREER 9\n12000 0 "<<slot<<" 1 0 0\n";
        for (unsigned division=0;division<performanceClassCount;++division) retired<<"0 0 ";
        writeStored(retired,slot,slot==28u?60u:78u);
        const auto migrated=Career::read(retired);
        const unsigned expected=slot==28u?93900u:480000u;
        require(migrated.funds()==expected && migrated.active()==careerStarterCar &&
            !migrated.owns(CarClass(slot)) && migrated.car().kilometres==0u,
            "An obsolete garage failed to refund the withdrawn car");
        std::stringstream refreshed;
        migrated.write(refreshed);
        require(Career::read(refreshed).funds()==expected,"A second load repeated the retirement credit");
    }
    std::stringstream mixed;
    mixed<<"APEX_CAREER 9\n12000 0 28 3 0 0\n";
    for (unsigned division=0;division<performanceClassCount;++division) mixed<<"0 0 ";
    writeStored(mixed,28,60);
    writeStored(mixed,29,39);
    writeStored(mixed,30,78);
    const auto retained=Career::read(mixed);
    require(retained.active()==previousModel && retained.funds()==561900u &&
        retained.garage().size()==1u && retained.car().fuel==39.f && retained.car().kilometres==300u,
        "Migration shifted the active car between retired slots");

    // Load an earlier model ID before buying the appended car.
    std::stringstream previous;
    previous<<"APEX_CAREER 8\n900000 0 29 1\n";
    for (unsigned division=0;division<performanceClassCount;++division) previous<<"0 0 ";
    previous<<"\n29 6200 31 0 ";
    writeWear(previous,{},8);
    previous<<' ';
    writeTune(previous,{});
    for (unsigned part=0;part<upgradePartCount;++part) previous<<" 1";
    for (unsigned part=0;part<bodyPartCount;++part) previous<<" 0 1";
    previous<<" 3";
    writePartFinishes(previous,{})<<'\n';
    auto career=Career::read(previous);
    require(career.active()==previousModel && career.car().kilometres==6200u &&
        career.car().body.installed.paint==3u && !career.owns(model),
        "Expanding the fleet changed a previously saved model");
    const auto offered=dealerStock(DealerTier::Exotic);
    require(std::ranges::find(offered,model)!=offered.end() && career.purchase(model) &&
        career.active()==model && career.funds()==900000u-carPrice(model),
        "The circuit car is unavailable through the Exotic dealer");
    std::stringstream updated;
    career.write(updated);
    const auto reload=Career::read(updated);
    require(reload.active()==model && reload.owns(previousModel) &&
        setupFor(spec,reload.car().tune).superchargerBoostBar==stock.superchargerBoostBar,
        "A circuit car garage save did not retain the existing fleet or its factory boost");

    constexpr float step=1.f/120.f;
    Track track(Venue::Westbank);
    jsd::PhysicsWorld world(V3{0,-9.80665f,0},1);
    Vehicle car(world,model,reload.car().tune,spec.color,reload.car().fuel);
    car.place(world,track,1.f,0.f);
    car.setAutomatic(false);
    const auto drive=[&](unsigned ticks) {
        for (unsigned i=0;i<ticks;++i) {
            car.apply(world,track,{.throttle=1.f},step);
            world.step(step);
            car.finishTick(world);
        }
    };
    drive(145);
    const float loaded=car.superchargerPressureBar;
    require(loaded>.36f,"The factory blower did not build pressure under load");
    car.shift(1);
    drive(4);
    require(car.gear==2 && car.shiftTimer>0.f && car.superchargerPressureBar<loaded*.52f,
        "The factory blower did not bypass pressure during a shift");
    drive(88);
    require(car.superchargerPressureBar>.25f,"The factory blower failed to rebuild pressure after a shift");
}
void electricDrive() {
    constexpr float step=1.f/120.f;
    const auto model=CarClass::TeslaModelSP100d;
    const auto& spec=carSpec(model);
    require(spec.electric && spec.gearCount==1 && spec.operatingMass(50.f)==spec.operatingMass(90.f),
        "Electric drive requires a single reduction and constant battery mass");
    Track track(Venue::Westbank);
    jsd::PhysicsWorld world(V3{0,-9.80665f,0},1);
    Vehicle car(world,model,{},spec.color,50.f);
    car.place(world,track,1,0);
    car.setAutomatic(false);
    car.shift(1);
    const auto tick=[&](Control control,int frames) {
        for (int i=0;i<frames;++i) {
            car.apply(world,track,control,step);
            world.step(step);
            car.finishTick(world);
        }
    };
    tick({1,0,0,0,false},360);
    require(car.gear==1 && car.longitudinalSpeed()>12.f && car.fuel<49.99f,
        "The motor must launch in drive and draw battery power");
    tick({},28);
    const float beforeRegen=car.fuel;
    tick({},82);
    require(car.fuel>beforeRegen,"Lifting off while moving must recover battery energy");
    tick({0,1,0,0,false},380);
    tick({.7f,0,0,0,true},190);
    require(car.gear<0 && car.longitudinalSpeed()<-2.f,"Electric reverse must move without selecting a forward ratio");
}
void collisionIntegration() {
    constexpr float step=1.f/120.f;
    Race race(Venue::Lakeside,CarClass::Boss302,{},1,initialGrid());
    for (int i=0;i<460;++i) race.tick(step,{});
    auto& v=race.racers[0].vehicle;
    relay::test::wallGrind(v);
    constexpr float s=-21.f;
    const auto point=race.track.at(s);
    const std::array<WorldObstacle,1> wall{WorldObstacle{race.track.lane(s,race.track.halfWidth()+1.16f,.72f),
        {.55f,.80f,7.f},std::atan2(point.tangent.x,point.tangent.z)}};
    race.addObstacles(wall);
    const float yaw=std::atan2(point.side.x,point.side.z);
    const Quat rotation{0,std::sin(yaw*.5f),0,std::cos(yaw*.5f)};
    race.world().teleport(v.body,race.track.lane(s,race.track.halfWidth()-2.30f,v.spec().ride),rotation,true);
    race.world().velocity(v.body,point.side*29.f);
    v.finishTick(race.world());
    bool detached=false;
    for (int i=0;i<66;++i) {
        race.tick(step,{});
        for (const auto& hit:race.takeImpacts())
            detached|=hit.racer==0 && hit.impact.shedHood && hit.wallMetal>=0.f;
    }
    require(detached && !race.debris().empty() && v.healthPower()<.70f,"wall collision did not alter the drivetrain and spawn physical debris");
    require(v.damage.scarCount>0 && v.damage.scars[0].abrasion>.3f &&
        rf::length(v.damage.scars[0].offset)>.06f &&
        std::any_of(race.debris().begin(),race.debris().end(),[](const Debris& piece) {return piece.panel==CrashPart::Hood;}),
        "The contact did not leave a local dent and detach the original hood");

    const auto& spec=v.spec();
    v.damage={};
    v.place(race.world(),race.track,s,0.f);
    const auto body=v.pose(1.f);
    const auto dent=v.collide(v.state,rf::transformPoint(body,{spec.width*.46f,-.025f,spec.axlePosition(true)-spec.massCenter()}),
        rf::transformVector(body,{-1,0,0}),34.f,rf::transformVector(body,{0,0,14}));
    require((dent.detached&crashPart(CrashPart::RightFrontWheel)) && !v.missingWheel(0),
        "A severe front quarter impact removed the wrong wheel");
    v.apply(race.world(),race.terrain(),{},step);
    require(!v.wheels[1].grounded && v.wheels[1].normalLoad==0.f,"A detached wheel still applied suspension force");
    v.damage={};
    const auto p=rf::transformPoint(body,{-spec.width*.49f,.12f,-.02f});
    v.scrape(p,rf::transformVector(body,{1,0,0}),rf::transformVector(body,{0,0,14}),.9f);
    require(v.damage.missingParts()==0 && v.damage.scarCount==1 && v.damage.scars[0].abrasion>.70f &&
        rf::length(v.damage.scars[0].offset)<.035f,"Side scraping caused a major collision or lost the paint wear");

    v.damage={};
    const V3 frontCorner{spec.width*.31f,-.025f,spec.length*.49f};
    const auto contact=rf::transformPoint(body,frontCorner-V3{0,0,spec.massCenter()});
    const auto inward=rf::transformVector(body,{0,0,-1});
    const auto first=v.collide(v.state,contact,inward,14.58f);
    const float shallow=rf::length(v.damage.scars[0].offset);
    require(first.detached==0u && shallow>.04f,"A moderate collision skipped directly to tearing off parts");
    const auto next=v.collide(v.state,contact,inward,14.58f);
    require(v.damage.scarCount==1 && rf::length(v.damage.scars[0].offset)>shallow+.01f &&
        (next.detached&crashPart(CrashPart::FrontBumper)) && !v.damage.missing(CrashPart::RearBumper),
        "Repeated hits must crush and weaken the struck panel");
    require(rf::length(v.damage.dentAt(frontCorner,.2f))>.06f &&
        rf::length(v.damage.dentAt({-frontCorner.x,frontCorner.y,frontCorner.z},.2f))<.001f,
        "Localized deformation spread to the opposite corner");

    Vehicle chiron(race.world(),CarClass::Chiron300Plus,{},spec.color,10.f);
    const auto& exotic=chiron.spec();
    const auto chassis=chiron.pose(1.f);
    const auto front=rf::transformPoint(chassis,{exotic.width*.31f,-.025f,exotic.length*.49f-exotic.massCenter()});
    const auto slide=chiron.collide(chiron.state,front,rf::transformVector(chassis,{0,0,-1}),24.f,
        rf::transformVector(chassis,{-16.f,0,0}));
    require(chiron.damage.scarCount==2 && rf::dot(chiron.damage.scars[0].offset,chiron.damage.scars[1].offset)<0.f &&
        !(slide.detached&crashPart(CrashPart::FrontBumper)),
        "A glancing impact should crease the Chiron's integrated bumper without spawning an invisible part");
}
void visualCrashSeverity() {
    jsd::PhysicsWorld world(V3{0,-9.80665f,0},1);
    constexpr std::array speeds{5.f,14.5f,24.f,34.f};
    for (unsigned index=0;index<factoryCarCount;++index) {
        const auto model=factoryCarAt(index);
        const auto& spec=carSpec(model);
        Vehicle car(world,model,{},spec.color,10.f);
        car.place(world,V3{0,0,float(index)*8.f},V3{.8f,0,.6f});
        const auto pose=car.pose(1.f);
        const float y=spec.height*.34f-spec.ride;
        const std::array contacts{
            std::pair{V3{0,y,spec.length*.49f},V3{0,0,-1}},
            std::pair{V3{0,y,-spec.length*.49f},V3{0,0,1}},
            std::pair{V3{spec.width*.49f,y,0},V3{-1,0,0}},
            std::pair{V3{0,spec.height-spec.ride,0},V3{0,-1,0}}
        };
        for (const auto& [center,inward]:contacts) {
            const auto point=rf::transformPoint(pose,center-V3{0,0,spec.massCenter()});
            const auto normal=rf::transformVector(pose,inward);
            std::array<float,speeds.size()> folds{};
            for (std::size_t hit=0;hit<speeds.size();++hit) {
                car.damage={};
                car.collide(car.state,point,normal,speeds[hit]);
                require(car.damage.scarCount>0,"A crash failed to record a dent for visual deformation");
                const auto& scar=car.damage.scars.front();
                require(rf::dot(rf::normalized(scar.offset),inward)>.999f,
                    "Crash deformation was not transformed into car coordinates");
                folds[hit]=scar.visualCrush();
            }
            require(folds[0]==0.f && folds[1]>.14f && folds[1]<.94f && folds[2]>folds[1] && folds[2]>.90f && folds[3]==1.f,
                "Whole-part folding did not increase with crash severity");
        }

        car.damage={};
        const auto scrape=rf::transformPoint(pose,{-spec.width*.49f,y,-spec.massCenter()});
        car.scrape(scrape,rf::transformVector(pose,{1,0,0}),rf::transformVector(pose,{0,0,18}),1.f);
        require(car.damage.scarCount==1 && car.damage.scars.front().abrasion>.8f &&
            car.damage.scars.front().visualCrush()==0.f,"Paint scrape incorrectly folded a vehicle panel");
    }

    // The existing wear layout carries one dent without a rendering-specific field.
    std::istringstream saved("0.32 0.18 0.2 0 0 0 0 0 0 0 0 1 0 0 2.2 0 0 -0.2 1 0 0 0.9 0.7");
    OwnedCar owned;
    readWear(saved,owned.wear);
    require(owned.wear.scarCount==1 && owned.wear.scars.front().visualCrush()>.95f,
        "A saved collision lost its whole-part visual deformation");
    owned.service(CarClass::Boss302,Service::Restore);
    require(owned.wear.scarCount==0 && owned.wear.scars.front().visualCrush()==0.f,
        "Full body repair did not remove the deformation input");
}
void roadsideSignBreakaway() {
    for (const float speed:{3.f,19.f}) {
        Race race(Venue::Lakeside,CarClass::Boss302,{},1,initialGrid(),true,RaceGrid::Solo);
        const auto station=race.track.at(-21.f);
        const auto start=race.track.lane(-21.f,0.f);
        const auto strike=start+station.tangent*4.f;
        const V3 post{strike.x,race.terrain().elevation(strike.x,strike.z)+1.4f,strike.z};
        const std::array obstacles{WorldObstacle{post,{.06f,1.4f,.06f},0.f,0u}};
        race.addObstacles(obstacles);
        auto& car=race.racers.front().vehicle;
        car.place(race.world(),start,station.tangent);
        race.world().velocity(car.body,station.tangent*speed);
        car.finishTick(race.world());
        const auto& sign=race.roadsideSigns().front();
        const auto initial=race.world().state(sign.body);
        float travelSpeed=0.f,tumble=0.f;
        for (unsigned tick=0;tick<120u;++tick) {
            race.tick(1.f/120.f,{});
            const auto body=race.world().state(sign.body);
            travelSpeed=std::max(travelSpeed,rf::dot(body.velocity,station.tangent));
            tumble=std::max(tumble,rf::length(body.angularVelocity));
        }
        const auto body=race.world().state(sign.body);
        if (speed<7.f) {
            require(!sign.broken && body.motion==jsd::MotionType::Static &&
                rf::distance(body.position,initial.position)<.001f && car.damage.body<.01f,
                "A low-speed bump broke a mounted sign or caused excessive damage");
        } else {
            require(sign.broken && body.motion==jsd::MotionType::Dynamic &&
                travelSpeed>4.f && travelSpeed<speed*1.4f && tumble>1.f &&
                rf::dot(body.position-initial.position,station.tangent)>.8f &&
                rf::dot(car.state.position-strike,station.tangent)>2.f,
                "A high-speed sign strike did not release and tumble the post under the solved impact");
            require(car.damage.scarCount>0u && car.damage.body>.005f && car.damage.body<.13f &&
                car.damage.missingParts()==0u,"A sign strike did not leave properly localized car damage");
        }
    }
}
void districtBreakaway() {
    for (const float speed:{2.f,20.f}) {
        Race race(Venue::Lakeside,CarClass::Boss302,{},1,initialGrid(),true,RaceGrid::Solo);
        const auto forward=race.track.at(-21.f).tangent;
        const auto start=race.track.lane(-21.f,0.f);
        auto base=start+forward*4.f;
        base.y=race.terrain().elevation(base.x,base.z);
        const auto normal=forward*(-1.f);
        const float yaw=std::atan2(normal.x,normal.z);
        const std::array pair{
            WorldObstacle{base+V3{0,1.55f,0},{.0525f,1.55f,.0525f},yaw,3u,RoadsideKind::DistrictPost,0,false,7u},
            WorldObstacle{base+V3{0,2.76f,0}+normal*.13f,{1.71f,.525f,.0485f},yaw,7u,RoadsideKind::DistrictPanel}
        };
        race.addObstacles(pair);
        auto& car=race.racers.front().vehicle;
        car.place(race.world(),start,forward);
        race.world().velocity(car.body,forward*speed);
        car.finishTick(race.world());
        const auto& post=*race.roadsideProp(3);
        const auto& plate=*race.roadsideProp(7);
        float spin=0.f;
        for (int tick=0;tick<200;++tick) {
            race.tick(1.f/120.f,{});
            spin=std::max(spin,rf::length(race.roadsideState(plate,1.f).angularVelocity));
        }
        const auto state=race.roadsideState(plate,1.f);
        if (speed<3.f)
            require(!post.broken && !plate.broken && rf::distance(state.position,pair[1].position)<.001f,
                    "District sign anchor failed under a light tap");
        else
            require(post.broken && plate.broken && spin>.1f && state.position.y<base.y+1.9f &&
                    rf::dot(car.state.position-base,forward)>3.f,
                    "District sign did not detach, spin and fall after the support sheared");
    }
}

void roadsideFurnitureBreakaway() {
    struct Fixture {
        RoadsideKind kind;
        V3 halfExtent;
        float speed;
    };
    constexpr std::array fixtures{
        Fixture{RoadsideKind::TrashBin,{.30f,.50f,.30f},16.f},
        Fixture{RoadsideKind::Bench,{.97f,.46f,.33f},23.f},
        Fixture{RoadsideKind::BusShelter,{1.50f,1.32f,.64f},34.f},
        Fixture{RoadsideKind::StreetLight,{.14f,3.55f,.14f},29.f},
        Fixture{RoadsideKind::TrafficLight,{.15f,2.55f,.15f},29.f},
        Fixture{RoadsideKind::Chevron,{.44f,.435f,.0475f},12.f}
    };
    constexpr float step=1.f/120.f;
    for (const auto& fixture:fixtures) {
        Race race(Venue::Lakeside,CarClass::Boss302,{},1,initialGrid(),true,RaceGrid::Solo);
        const auto track=race.track.at(-21.f);
        const auto start=race.track.lane(-21.f,0.f);
        const auto strike=start+track.tangent*5.25f;
        const V3 origin{strike.x,race.terrain().elevation(strike.x,strike.z)+fixture.halfExtent.y,strike.z};
        const std::array obstacles{WorldObstacle{origin,fixture.halfExtent,.37f,0u,fixture.kind}};
        race.addObstacles(obstacles);
        auto& car=race.racers.front().vehicle;
        car.place(race.world(),start,track.tangent);
        race.world().velocity(car.body,track.tangent*fixture.speed);
        car.finishTick(race.world());

        unsigned breaks=0;
        float displacement=0.f;
        for (unsigned frame=0;frame<100u;++frame) {
            race.tick(step,{});
            for (const auto& impact:race.takeRoadsideImpacts()) {
                require(impact.kind==fixture.kind && impact.appearance==0u && std::isfinite(impact.energy) && impact.energy>0.f,
                    "A fixture impact lost its identity or solved energy");
                breaks+=impact.broke;
            }
            const auto body=race.roadsideState(race.roadsideSigns().front(),1.f);
            displacement=std::max(displacement,rf::distance(body.position,origin));
        }
        if (fixture.kind==RoadsideKind::Chevron)
            require(car.condition()>.999f && rf::dot(car.state.velocity,track.tangent)>fixture.speed*.80f,
                "The island marker damaged the car or blocked its path");
        require(race.roadsideSigns().front().broken && breaks==1u && displacement>.25f,
            "A moving car failed to release and displace a breakaway fixture");
    }
}
void roadsideStreaming() {
    Race race(Venue::Lakeside,CarClass::Boss302,{},1,initialGrid(),true,RaceGrid::Solo);
    auto& car=race.racers.front().vehicle;
    const auto heading=race.track.at(-21.f).tangent;
    const auto near=race.track.lane(-21.f,0.f);
    auto far=near+V3{435.f,0.f,0.f};
    far.y=race.terrain().elevation(far.x,far.z);
    car.place(race.world(),near,heading);
    const std::array fixtures{
        WorldObstacle{near+heading*6.f+V3{0,.50f,0},{.30f,.50f,.30f},0.f,0u,RoadsideKind::TrashBin},
        WorldObstacle{far+heading*6.f+V3{0,.46f,0},{.97f,.46f,.33f},0.f,1u,RoadsideKind::Bench}
    };
    race.addObstacles(fixtures);
    const auto props=race.roadsideSigns();
    require(props[0].body!=jsd::Body{} && props[1].body==jsd::Body{},
        "Distant street fixtures reserved physics bodies at startup");
    car.place(race.world(),far,heading);
    race.tick(1.f/120.f,{});
    require(props[0].body==jsd::Body{} && props[1].body!=jsd::Body{} &&
        rf::distance(race.roadsideState(props[0],1.f).position,fixtures[0].position)<.01f,
        "Roadside physics did not follow traffic or retain the pose of dormant fixtures");
}
void terrainCrashIntegration() {
    constexpr float step=1.f/120.f;
    Race race(Venue::Lakeside,CarClass::Boss302,{},1,initialGrid(),true,RaceGrid::Solo);
    auto& car=race.racers.front().vehicle;
    for (unsigned i=0;i<180;++i) race.tick(step,{.brake=1.f});
    require(car.damage.scarCount==0u,"Ordinary suspension settling damaged the chassis");

    auto rolling=car.state;
    rolling.position=race.track.lane(-14.f,0.f,car.spec().ride+1.1f);
    rolling.velocity=race.track.at(-14.f).tangent*12.f+V3{0,-18.f,0};
    rolling.rotation={0,0,1,0};
    car.restoreMotion(race.world(),rolling);
    for (unsigned i=0;i<36;++i) race.tick(step,{});
    const auto scars=std::span(car.damage.scars).first(car.damage.scarCount);
    require(car.damage.body>.015f && std::ranges::any_of(scars,[&](const PanelScar& scar) {
        return scar.center.y>car.spec().height*.68f-car.spec().ride &&
            scar.abrasion>.25f && rf::length(scar.offset)>.025f;
    }),"The roof of an overturned car did not deform on the terrain");
}
void trafficCollisionIntegration() {
    constexpr float step=1.f/120.f;
    const OpenWorld map;
    const auto& city=cityLayout();
    const auto& avenue=city.streetBetween(12,277);
    const float station=avenue.length*.51f;
    const V3 heading=avenue.heading(station,true);
    const auto ground=[&](V3 p) {
        p.y=city.elevation(p.x,p.z);
        return p;
    };
    const V3 collision=ground(avenue.at(station,avenue.laneCenter(true,0)));
    Race race(map,CarClass::ToyotaCorolla,{},ground(avenue.at(station,-avenue.halfWidth*.69f)),heading);
    for (unsigned i=0;i<240u && race.traffic().size()<2u;++i)
        race.tick(step,{.brake=1.f});
    require(race.traffic().size()>=2u,"Open world did not spawn traffic for the collision test");

    const auto& attacker=race.traffic()[0].vehicle;
    const auto& target=race.traffic()[1].vehicle;
    const auto attackerBody=attacker.body,targetBody=target.body;
    require(race.world().state(attackerBody).motion==jsd::MotionType::Dynamic &&
        race.world().state(targetBody).motion==jsd::MotionType::Dynamic,"Traffic collision involved an immovable car");
    const float yaw=std::atan2(heading.x,heading.z)*.5f;
    const Quat forward{0,std::sin(yaw),0,std::cos(yaw)},backward{0,std::cos(yaw),0,-std::sin(yaw)};
    const V3 targetStart=collision+V3{0,target.spec().ride+.025f,0};
    const float gap=(attacker.spec().length+target.spec().length)*.46f+1.9f;
    const V3 attackStart=ground(collision-heading*gap)+V3{0,attacker.spec().ride+.025f,0};
    race.world().teleport(attackerBody,attackStart,forward,true);
    race.world().teleport(targetBody,targetStart,backward,true);
    race.world().velocity(attackerBody,heading*48.f);

    const auto driver=[&](jsd::Body body)->const Vehicle* {
        for (const auto& actor:race.traffic())
            if (actor.vehicle.body==body) return &actor.vehicle;
        return nullptr;
    };
    bool hit=false;
    float push=0.f;
    for (unsigned i=0;i<28u;++i) {
        race.tick(step,{.brake=1.f});
        for (const auto& event:race.takeImpacts())
            hit|=event.racer==fieldSize && event.impact.detached!=0u && rf::distance(event.impact.point,collision)<7.f;
        if (const auto* result=driver(targetBody))
            push=std::max(push,rf::dot(result->state.velocity,heading));
    }
    const auto* damagedTarget=driver(targetBody);
    const auto* damagedAttacker=driver(attackerBody);
    require(hit && damagedTarget && damagedAttacker && damagedTarget->damage.scarCount>0u &&
        damagedAttacker->damage.scarCount>0u && !race.debris().empty(),
        "Two traffic cars did not receive visible impact damage and physical debris");
    require(push>4.f && rf::dot(damagedTarget->state.position-targetStart,heading)>.35f,
        "A traffic impact did not push the struck car in the direction of the collision");

    // Both drivable and disabled wrecks must release the road. Damage and
    // physical motion are checked before the recovery controller intervenes.
    const_cast<Vehicle&>(*damagedTarget).fuel=0.f;
    for (unsigned i=0;i<120u*6u;++i) race.tick(step,{.brake=1.f});
    require(!driver(targetBody),"A disabled traffic vehicle remained in the roadway");
    if (const auto* recovered=driver(attackerBody)) {
        const auto pose=recovered->pose(1.f);
        require(rf::transformVector(pose,{0,1,0}).y>.56f,
            "A traffic car stayed overturned after the impact recovery window");
    }
}
void playerReset() {
    constexpr float dt=1.f/120.f;
    Race race(Venue::Westbank,CarClass::Boss302,{},1,initialGrid());
    require(!race.resetPlayer(),"reset allowed during the starting countdown");
    for (int i=0;i<465;++i) race.tick(dt,{});
    auto& player=race.racers.front();
    player.progress.passed=2;
    player.progress.distance=race.track.gateDistance(1)+15.f;
    player.progress.best=51.6f;
    player.progress.lapStart=42.1f;
    player.vehicle.damage.body=.31f;
    player.vehicle.damage.alignment=.12f;
    const auto& spec=player.vehicle.spec();
    const float before=player.progress.distance;
    const float fuel=player.vehicle.fuel;
    const float elapsed=race.elapsed();
    auto& blocker=race.racers[1].vehicle;
    blocker.place(race.world(),race.track,before-5.f,0.f);
    race.world().teleport(player.vehicle.body,race.track.lane(before,12.f,spec.ride),{},true);
    race.world().velocity(player.vehicle.body,{1.f,4.f,11.f});
    race.world().angularVelocity(player.vehicle.body,{0,3,0});
    player.vehicle.finishTick(race.world());
    require(race.resetPlayer(),"reset failed with an adjacent lane available");
    require(player.progress.passed==2 && player.progress.distance<=before-5.f &&
            player.progress.best==51.6f && player.progress.lapStart==42.1f && race.elapsed()==elapsed,
            "reset changed checkpoint, lap or race time bookkeeping");
    require(std::abs(player.progress.projection.offset)>2.5f &&
            std::abs(player.progress.projection.offset)<race.track.halfWidth()-1.f,
            "player reset into a car or outside the track lane");
    require(rf::length(player.vehicle.state.velocity)<.01f && rf::length(player.vehicle.state.angularVelocity)<.01f &&
            player.vehicle.automatic && player.vehicle.gear==1 && player.recoveries==1 &&
            std::abs(player.vehicle.fuel-(fuel-.12f))<.001f &&
            player.vehicle.damage.body==.31f && player.vehicle.damage.alignment==.12f,
            "reset lost damage or retained motion");
    player.progress.retired=true;
    require(!race.resetPlayer(),"reset allowed after retirement");

    const OpenWorld map;
    const auto& city=cityLayout();
    const auto& avenue=city.streets()[city.nearestRoad(city.junctions()[foundryWestJunction].position).street];
    const auto [ground,heading]=city.recoveryPoint(avenue.at(avenue.length*.5f),avenue.heading(avenue.length*.5f,true));
    Race open(map,careerStarterCar,{},ground,heading);
    auto& car=open.racers.front().vehicle;
    TrafficCar npc(open.world(),careerStarterCar,{1.f,.7f,.4f,1.f},71u);
    npc.vehicle.place(open.world(),ground,heading);
    const auto away=ground-heading*8.f;
    const auto fixed=open.world().box({.position=away+V3{0.f,.85f,0.f},.halfExtent={1.3f,.85f,2.4f},
        .dynamic=false});
    require(open.resetPlayer() && rf::flatDistance(npc.vehicle.state.position,car.state.position)>2.5f &&
        rf::flatDistance(away,car.state.position)>2.5f,"Open-world reset ignored a traffic car or solid obstacle");
    open.world().remove(fixed);

    open.world().remove(npc.vehicle.body);
    open.world().velocity(car.body,heading*10.f);
    car.finishTick(open.world());
    open.tick(dt,{});
    car.place(open.world(),ground,heading*(-1.f));
    const auto facing=[&] { return rf::dot(heading,rf::transformVector(car.pose(1.f),{0,0,1})); };
    require(open.resetPlayer() && facing()>.9f,"A spin lost the previous travel direction");
    const std::array route{ground,ground,ground-heading*15.f,ground+heading*40.f};
    car.damage.engine=.44f;
    require(open.resetPlayer(ResetMode::Position,route) && facing()<-.9f && car.damage.engine==.44f,
        "Reset ignored the first local navigation leg or repaired damage");
    require(open.resetPlayer(ResetMode::Service) && facing()<-.9f && car.damage.engine==0.f,
        "Service did not keep the new direction");
    open.setArrivalHeading(heading);
    require(open.resetPlayer() && facing()>.9f,"A previous trip overrode the arrival direction");
    car.damage.tires[2]=.84f;
    require(open.resetPlayer(ResetMode::Service,route) && facing()<-.9f && car.damage.tires[2]==0.f,
        "Service ignored the route or left a worn tire");
    const auto garageBlock=open.world().box({.position=ground+V3{0.f,1.f,0.f},.halfExtent={122.f,13.f,122.f},
        .dynamic=false});
    car.damage.engine=.66f;
    const auto beforeBlocked=car.state.position;
    const auto resets=open.racers.front().recoveries;
    require(!open.resetPlayer(ResetMode::Service) && rf::distance(car.state.position,beforeBlocked)<.001f &&
        car.damage.engine==.66f && open.racers.front().recoveries==resets,
        "A fully blocked reset moved or serviced the player's car");
    open.world().remove(garageBlock);
    open.setTrafficEnabled(false);
    const auto destination=map.facilityWaypoint(Facility::Safehouse);
    for (const auto& section:city.highway().sections()) if (section.mainline()) {
        for (const float fraction:{.16f,.31f,.54f,.79f}) for (const float side:{-1.f,1.f}) {
            const auto station=section.at(section.length()*fraction);
            const auto point=station.at(side*Highway::laneCenter(1));
            const auto legal=rf::cross(station.right,V3{0,1,0})*Highway::travelSign(side);
            Navigation nav;
            nav.select(city,point+V3{0,.4f,0},destination);
            require(nav.path().size()>2u,"Motorway test lost its route to the garage");
            for (const auto mode:{ResetMode::Position,ResetMode::Service}) {
                car.place(open.world(),point,legal*(-1.f));
                open.setArrivalHeading(legal*(-1.f));
                car.damage.tires[1]=.7f;
                require(open.resetPlayer(mode,nav.path()),"Clear motorway grade blocked a reset");
                const auto nose=rf::transformVector(car.pose(1.f),{0,0,1});
                require(rf::dot(legal,nose)>.9f && car.damage.tires[1]==(mode==ResetMode::Position?.7f:0.f),
                    "A motorway reset lost its direction or applied the wrong service");
            }
        }
    }
}
void careerEconomyAndGrids() {
    Career career(CareerCharacter::TessaKovac);
    require(career.active()==careerStarterCar && career.car().wear.engine>0.f &&
        career.funds()==2000 && career.level()==1u && career.experience()==0u &&
        !career.licensed(PerformanceClass::Sport),"Career starter, level or licence changed");
    const auto street=RaceRules{PerformanceClass::Street,DriverSkill::Rookie};
    require(career.finish(Venue::Westbank,street,8).prize==0 && career.experience()==0u,"career awarded a DNF");
    const auto debut=career.finish(Venue::Westbank,street,0);
    require(debut.experience>0 && debut.previousLevel==1u && debut.level==2u,"The first win did not advance career level");
    career.finish(Venue::Westbank,street,4);
    require(career.licensed(PerformanceClass::Sport),"Licence progression failed");
    require(career.spend(unsigned(career.funds())),"could not exercise an empty account");
    career.car().wear.engine=1.f;
    career.car().wear.body=.998f;
    career.car().wear.hoodLost=true;
    career.car().fuel=0.f;
    require(career.tow() && career.balanceDue()==towCharge && !career.repair(Service::Restore) &&
        career.repair(Service::Roadworthy) && !career.car().disabled() && career.car().wear.hoodLost,
        "emergency credit, roadworthy repair, or full repair restrictions failed");
    const auto debt=career.balanceDue();
    const auto award=career.finish(Venue::Westbank,street,0);
    require(award.withheld && career.balanceDue()==debt-award.withheld && career.funds()==award.prize-award.withheld,
        "repair credit was not deducted from the next payout");
    auto& style=career.car().body.installed;
    style.paint=3;
    style.options[unsigned(BodyPart::Rims)]=1;
    style.finishes[unsigned(BodyPart::Rims)]=7;
    career.car().body.owned[unsigned(BodyPart::Rims)]=3;
    const auto file=std::filesystem::temp_directory_path()/("apex-career-check-"+
        std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())+".txt");
    career.save(file);
    const auto old=Career::load(file);
    require(old && old->car().wear.hoodLost && old->car().wear.scarCount==0,"Legacy career damage could not be loaded");
    career.car().wear.detached=crashPart(CrashPart::RightMirror)|crashPart(CrashPart::RearBumper);
    career.car().wear.addScar({{.7f,.2f,.35f},{-.15f,0,0},{0,0,1},.70f,.83f});
    career.finish(Venue::Westbank,street,0);
    career.save(file);
    const auto loaded=Career::load(file);
    std::filesystem::remove(file);
    require(loaded && loaded->active()==careerStarterCar && loaded->character()==CareerCharacter::TessaKovac &&
        loaded->experience()==career.experience() && loaded->level()==career.level() &&
        loaded->funds()==career.funds() && loaded->balanceDue()==career.balanceDue() &&
        loaded->car().body.installed.paint==3u && loaded->car().body.installed[BodyPart::Rims]==1u &&
        loaded->car().body.installed.finish(BodyPart::Rims)==7u &&
        loaded->car().body.has(BodyPart::Rims,1u) &&
        loaded->car().wear.engine==career.car().wear.engine,
        "Career save lost the character, level, starter car or body equipment");
    require(loaded->car().wear.missing(CrashPart::RightMirror) && loaded->car().wear.missing(CrashPart::RearBumper) &&
        loaded->car().wear.scarCount==1 && loaded->car().wear.scars[0].offset.x==-.15f &&
        loaded->car().wear.scars[0].abrasion==.83f,"Detailed paint and panel damage did not survive the save");
    require(career.repair(Service::Restore) && !career.car().wear.hoodLost && career.car().wear.body==0.f &&
        career.car().wear.engine==0.f && career.car().wear.scarCount==0 && career.car().wear.missingParts()==0 &&
        career.car().body.installed.paint==3u,
        "full restoration changed the paint finish");

    const auto& city=cityLayout();
    const OpenWorld cityWorld;
    std::array<unsigned,3> garageGrades{};
    for (const auto& site:city.garages()) {
        if (site.kind!=Facility::Tuning && site.kind!=Facility::BodyWorks) continue;
        const auto access=workshopAccess(&site,true);
        ++garageGrades[unsigned(access.highest)-1u];
        require(access.permits(access.enterLevel) && (access.enterLevel==1u || !access.permits(access.enterLevel-1u)) &&
            access.stocks(access.highest) && workshopAccess(&site,false).stocks(UpgradeTier::Racing),
            "A workshop must respect its career entry and equipment grade");
    }
    require(garageGrades==std::array{6u,5u,3u},"The career lacks its budget, standard or specialist garages");
    for (unsigned rank=1;rank<=20u;++rank) {
        unsigned available=0;
        for (unsigned index=0;index<venueCount;++index) {
            const auto event=Venue(index);
            const auto required=raceRequiredLevel(event);
            const bool eligible=raceAllows(event,rank);
            require(required>=1u && required<=careerMaximumLevel &&
                raceUnlocked(event,rank,required)==eligible && !raceUnlocked(event,rank,required-1u),
                "A race unlock ignored its car range or required driver rank");
            available+=raceUnlocked(event,rank,careerMaximumLevel);
        }
        require(available>=4u,"A numbered car class has too few eligible events");
    }
    for (const auto& place:cityWorld.waypoints()) {
        const auto* site=waypointWorkshop(place);
        if (!site) continue;
        const auto access=workshopAccess(site,true);
        require(waypointUnlocked(place,1u,access.enterLevel) &&
            !waypointUnlocked(place,1u,access.enterLevel-1u),"A garage marker unlocked at the wrong driver level");
    }
    Career veteran(CareerCharacter::OwenMalik);
    for (unsigned win=0;win<128u;++win) veteran.finish(Venue::Westbank,street,0u);
    require(veteran.level()==20u && veteran.experience()==careerExperienceForLevel(20u) &&
        veteran.finish(Venue::Westbank,street,0u).experience==0u,"Career experience exceeded level twenty");
    for (unsigned rank=2;rank<=careerMaximumLevel;++rank) {
        const auto threshold=careerExperienceForLevel(rank);
        require(careerLevelForExperience(threshold-1u)==rank-1u && careerLevelForExperience(threshold)==rank,
            "A career level boundary has an incorrect threshold");
    }
    const auto& home=city.facility(Facility::Safehouse);
    Navigation homeRoute;
    homeRoute.select(city,cityWorld.event(Venue::River).position,cityWorld.facilityWaypoint(Facility::Safehouse));
    require(!city.insideBeltway(home.door) && city.landUse(home.door)!=LandUse::City &&
        city.streets()[home.approach.street].outskirts && homeRoute.path().size()>1u,
        "The rural safehouse is not accessible from outside the Beltway");
    for (Facility facility:{Facility::Repair,Facility::MotorExchange,Facility::SelectMotors}) {
        const auto& building=city.facility(facility);
        const auto start=building.stall();
        const auto apron=building.at(0.f,building.apron-2.15f);
        require(!city.waterAt(start.x,start.z) && building.parked(start) && city.occupiesGarage(start) &&
            city.paving(apron.x,apron.z).driveway && city.ground(start.x,start.z).material.surface==Surface::Concrete,
            "new facility needs a clear paved approach and a drivable bay");
        Navigation directions;
        directions.select(city,cityWorld.event(Venue::River).position,cityWorld.facilityWaypoint(facility));
        require(directions.target() && directions.target()->name==building.label() && directions.path().size()>1,
            "new facility could not be reached via road navigation");
    }
    for (const auto venue:seriesVenues) for (unsigned c=0;c<performanceClassCount;++c) {
        const auto group=PerformanceClass(c);
        const auto tune=divisionTune(group);
        require(performanceClass(CarClass::Boss302,tune)==group,"A division tune should match its performance class");
        float previousPace=0.f,previousReaction=0.f;
        for (unsigned s=0;s<driverSkillCount;++s) {
            const auto rules=RaceRules{group,DriverSkill(s)};
            Race race(venue,CarClass::Boss302,tune,eventLaps(venue,group),initialGrid(),false,RaceGrid::Full,rules);
            require(race.racers.size()==fieldSize && race.opponent(1).pace>previousPace &&
                race.opponent(1).reaction>previousReaction && eventPrize(venue,rules,0)>eventPrize(venue,rules,7),
                "Race skill did not change pace, reaction, or payout for the selected course");
            previousPace=race.opponent(1).pace;
            previousReaction=race.opponent(1).reaction;
            const auto rank=careerCarRating(CarClass::Boss302,tune).raceClass;
            for (const auto& row:race.racers)
                require(careerCarRating(row.vehicle.model,row.gridTune).raceClass==rank,
                    "Race grid contains a chassis from a different numbered class");
        }
    }
    std::cout<<"48 venue, class, and skill grids verified\n";
}

void junctionGuidance() {
    const auto& city=cityLayout();
    unsigned protectedNodes=0,roundabouts=0,dual=0,priority=0;
    std::vector<V3> islands;
    for (unsigned index=0;index<city.junctions().size();++index) {
        const auto& node=city.junctions()[index];
        if (node.motorwayFork || node.streets.size()<3u) continue;
        protectedNodes+=node.streets.size()>3u;
        roundabouts+=node.islandRadius>0.f;
        if (node.ringDivider()>0.f) {
            ++dual;
            require(node.circulatingRadius(1)-node.circulatingRadius(-1)>=3.89f &&
                node.circulatingRadius(1)<node.radius-1.90f && node.circulatingRadius(-1)>node.islandRadius+3.f,
                "The circulating lanes do not fit within the marked ring");
        }
        const auto direction=[&](unsigned street) {
            const auto& road=city.streets()[street];
            const bool first=road.junctions[0]==index;
            return road.heading(first?0.f:road.length,first);
        };
        bool skew=false,controlled=false;
        unsigned arrivals=0;
        for (auto i:node.streets) {
            const auto& a=city.streets()[i];
            const bool first=a.junctions[0]==index;
            const bool enters=!a.travelDirection() || (a.travelDirection()<0)==first;
            const auto& sign=city.roadMarkings(i,first);
            arrivals+=enters;
            controlled|=sign.signalled || sign.giveWay;
            if (enters && node.streets.size()>=4u) require(sign.signalled,"Unprotected multi-arm arrival");
            if (sign.signalled)
                require(!sign.giveWay && sign.stage<sign.stageCount && sign.stop>0.f,
                    "Signal conflicts with a yield line or has no phase");
            for (auto j:node.streets) if (j>i) {
                const auto& b=city.streets()[j];
                const auto& other=city.roadMarkings(j,b.junctions[0]==index);
                const auto x=direction(i),y=direction(j);
                const float dot=rf::dot(x,y);
                if (sign.signalled && other.signalled)
                    require(sign.stageCount==other.stageCount && (sign.stage!=other.stage || dot<-.799f),
                        "Intersecting signal movements share a green");
                if (a.circleRadius>0.f || b.circleRadius>0.f) continue;
                skew|=dot>.50002f;
                if (node.islandRadius<=0.f) continue;
                require(node.radius-node.islandRadius>=5.44f,"Circulating lane lacks manoeuvring space");
                const auto path=node.circulation(node.position+x*node.radius,node.position+y*node.radius);
                for (std::size_t k=1;k<path.size();++k) {
                    const float radius=rf::flatDistance((path[k-1]+path[k])*.5f,node.position);
                    require(radius>node.islandRadius+1.6f && radius<=node.radius+.05f,
                        "A roundabout movement crosses the central kerb or outer verge");
                }
            }
        }
        if (node.islandRadius<=0.f) {
            if (skew && arrivals>=3u) {
                require(controlled,"An acute junction is missing priority controls");
                ++priority;
            }
            continue;
        }
        require(node.streets.size()>=3 && node.streets.size()<=5 && !node.motorwayFork &&
            node.radius>=11.2f,"Unsuitable circle site");
        for (auto pos:islands) require(rf::flatDistance(pos,node.position)>=265.f,"Circles crowd one another");
        islands.push_back(node.position);
        unsigned pairs=0;
        for (auto i:node.streets) {
            const auto& r=city.streets()[i];
            require(!r.rampDirection && !r.airportExpress && !r.airportAccess &&
                r.kind!=StreetKind::Bridge && !r.travelDirection(),"Protected road turned into a circle");
            for (auto j:node.streets) if (j>i) {
                const auto dot=rf::dot(direction(i),direction(j));
                require(dot<=.64001f,"Too little space between circulating entries");
                pairs+=dot<-.94f;
            }
        }
        require(node.streets.size()==5 || pairs+2u<node.streets.size(),"Through junction turned into a circle");
        for (const auto& road:city.streets()) {
            if (road.junctions[0]==index || road.junctions[1]==index) continue;
            const auto [station,offset]=road.project(node.position);
            require(station<0.f || station>road.length || std::abs(offset)>node.islandRadius+road.halfWidth+.11f,
                "A neighbouring street cuts through a planted island");
        }
    }
    const auto& highway=city.highway();
    const auto& roads=highway.sections();
    const auto warnings=motorwayWarnings(highway);
    const auto boards=motorwayDistances(highway);
    std::vector<unsigned> coverage(roads.size());
    const auto distanceTo=[](const HighwaySection& road,float station,float end,float side) {
        float ahead=(end-station)*Highway::travelSign(side);
        if (road.ring() && ahead<0.f) ahead+=road.length();
        return ahead;
    };
    for (const auto& sign:warnings) {
        const auto& exit=roads.at(sign.exitRamp);
        const auto& source=roads.at(sign.section);
        require(exit.hasDeparture() && !source.entryRamp(),"An on-ramp carries or is advertised by an exit sign");
        float distance=distanceTo(source,sign.station,departureOpening(exit),sign.side);
        if (sign.via!=~0u) {
            const auto& link=roads.at(sign.via);
            if (sign.via==exit.mergeHighway && link.regionalLink())
                distance=departureOpening(exit)+distanceTo(source,sign.station,link.sourceMergeDistance,sign.side);
            else {
                distance=(departureOpening(exit)-link.mergeDistance)*Highway::travelSign(link.mergeSide);
                distance+=link.length()+(sign.section==sign.via?-sign.station:
                    distanceTo(source,sign.station,link.sourceMergeDistance,sign.side));
            }
        }
        require(sign.station>=0.f && sign.station<=source.length() && std::abs(distance-float(sign.metres))<.05f,
            "Advance board distance disagrees with the driven route");
        coverage[sign.exitRamp]|=sign.metres==1000u?4u:sign.metres==500u?2u:sign.metres==200u?1u:0u;
    }
    for (unsigned i=0;i<roads.size();++i) {
        const auto& road=roads[i];
        if (road.hasDeparture()) require(coverage[i]==7u,"Missing 1000, 500 or 200 metre exit warning");
        if (!road.entryRamp()) {
            require(!motorwayEntryBoard(highway,i,9.f),"An entrance guide can be placed on a motorway or exit");
            continue;
        }
        require(!coverage[i] && !motorwayEntryBoard(highway,i,road.length()-1.f) &&
            atMotorwayEntry(highway,road.mergeHighway,road.mergeDistance,road.mergeSide),
            "The mainline end of an entrance accepts a guide or a departure warning");
        bool fits=false;
        for (float distance=9.f;distance<=57.f;distance+=2.f) {
            const auto board=motorwayEntryBoard(highway,i,distance);
            if (!board) continue;
            const auto at=road.at(distance);
            const float edge=rf::dot(board->center-at.center,at.right)+MotorwayEntryBoard::width*.5f;
            require(edge< -road.laneHalfWidth()-1.f &&
                rf::dot(board->normal,rf::cross(at.right,V3{0,1,0}))<-.99f &&
                distance<road.stations[road.levelStart].distance,
                "A ramp direction panel overhangs its lane, faces away from traffic or reaches the merge");
            fits=true;
        }
        require(fits,"An entrance has no upstream verge available for its direction panel");
    }
    const auto arrows=motorwayLaneArrows(highway);
    std::array<unsigned,3> arrowCounts{};
    for (unsigned i=0;i<arrows.size();++i) {
        const auto& mark=arrows[i];
        const auto& host=roads.at(mark.section);
        const auto at=host.at(mark.station);
        require((host.mainline() || host.regionalLink()) && at.auxiliary(mark.side)>=Highway::auxiliaryLaneWidth*(float(mark.lane)+.98f),
            "An arrow is outside the full-width auxiliary lane");
        if (mark.direction==MotorwayLaneArrow::Direction::Depart)
            require(!atMotorwayEntry(highway,mark.section,mark.station,mark.side),
                "A departure arrow points into a motorway entrance");
        for (unsigned j=0;j<i;++j) {
            const auto& previous=arrows[j];
            if (previous.section!=mark.section || previous.side!=mark.side || previous.lane!=mark.lane) continue;
            const float gap=previous.station-mark.station;
            require(std::abs(host.ring()?std::remainder(gap,host.length()):gap)>=14.f,
                "Two motorway arrows overlap on a shared lane");
        }
        ++arrowCounts[unsigned(mark.direction)];
    }
    require(std::ranges::all_of(arrowCounts,[](unsigned n){ return n>0u; }),
        "Motorway marking plan is missing a lane transition type");
    std::vector<std::array<bool,2>> signedDirections(roads.size());
    for (const auto& board:boards) {
        const auto& host=roads.at(board.section);
        signedDirections[board.section][board.side>0.f]=true;
        std::vector<std::pair<float,unsigned>> ahead;
        for (unsigned i=0;i<roads.size();++i) {
            const auto& q=roads[i];
            if (!q.hasDeparture() || board.section!=(q.connector()?q.sourceHighway:q.mergeHighway) ||
                board.side!=(q.connector()?q.sourceMergeSide:q.mergeSide)) continue;
            const float distance=distanceTo(host,board.station,departureOpening(q),board.side);
            if (distance>0.f) ahead.emplace_back(distance,i);
        }
        std::ranges::sort(ahead);
        require(ahead.size()>=2 && board.metres[0]>=164.9f && board.metres[1]>board.metres[0],
            "A distance board has no useful lead time");
        for (unsigned i=0;i<2;++i)
            require(board.ramps[i]==ahead[i].second && std::abs(ahead[i].first-board.metres[i])<.05f,
                "A distance board skips the next departure or measures the opposite carriageway");
    }
    for (unsigned i=0;i<roads.size();++i) if (roads[i].mainline())
        require(signedDirections[i][0] && signedDirections[i][1],"Missing next-exit panel on a carriageway");
    require(protectedNodes && priority && roundabouts && dual && !boards.empty(),"Missing junction or motorway guidance");
    std::cout<<protectedNodes<<" four-plus-arm junctions, "<<roundabouts<<" planted islands ("<<dual<<" two-lane), "
        <<warnings.size()<<" advance warnings and "<<boards.size()<<" destination boards verified\n";
}

void highwayEntranceGuidance() {
    const auto& city=cityLayout();
    const auto& roads=city.streets();
    const auto directions=highwayEntranceDirections(city);
    std::vector<bool> entrances(roads.size());
    for (const auto& ramp:city.highway().sections())
        if (!ramp.mainline() && !ramp.connector() && ramp.entrance)
            entrances[ramp.street]=true;
    unsigned upstream=0,immediate=0;
    for (unsigned approach=0;approach<roads.size();++approach) {
        if (roads[approach].rampDirection || roads[approach].kind==StreetKind::Drag) continue;
        for (const bool forward:{false,true}) {
            const auto junction=roads[approach].junctions[forward];
            const auto& plan=directions[approach][forward];
            if (roads[approach].access!=CityStreet::AirportAccess::Public ||
                (roads[approach].travelDirection() && !forward)) {
                require(!plan,"A directional sign sends traffic through a restricted approach");
                continue;
            }
            float shortest=std::numeric_limits<float>::infinity();
            for (const auto branch:city.junctions()[junction].streets) {
                if (branch==approach || roads[branch].kind==StreetKind::Drag) continue;
                const bool leavesForward=roads[branch].junctions[0]==junction;
                if (entrances[branch] && leavesForward) shortest=0.f;
                if (roads[branch].rampDirection || !directions[branch][leavesForward]) continue;
                shortest=std::min(shortest,roads[branch].length+directions[branch][leavesForward]->distance);
            }
            require(bool(plan)==std::isfinite(shortest),"A highway signed approach has incorrect ramp reachability");
            if (!plan) continue;
            require(plan->entrance<entrances.size() && entrances[plan->entrance] && plan->branch!=approach &&
                std::abs(plan->distance-shortest)<.03f &&
                std::ranges::find(roads[plan->branch].junctions,junction)!=roads[plan->branch].junctions.end(),
                "A highway signed approach is not selecting the nearest reachable ramp");
            const bool leavesForward=roads[plan->branch].junctions[0]==junction;
            if (plan->branch==plan->entrance) {
                require(leavesForward && plan->distance==0.f,"An entrance guide uses an inbound ramp");
                ++immediate;
                continue;
            }
            const auto& next=directions[plan->branch][leavesForward];
            require(!roads[plan->branch].rampDirection && next && next->entrance==plan->entrance &&
                plan->distance>next->distance &&
                std::abs(plan->distance-next->distance-roads[plan->branch].length)<.03f,
                "Directional guides do not lead continuously to their advertised entrance");
            ++upstream;
        }
    }
    require(upstream>=200u && immediate>=20u,"Highway guidance is missing local connections or entrance approaches");
}

void expandedCity() {
    const auto& city=cityLayout();
    const auto& bounds=city.bounds();
    require(bounds.hi.x-bounds.lo.x>=6720.f && bounds.hi.z-bounds.lo.z>=6380.f,
        "The regional map does not reach twice the previous radius");
    const auto& highway=city.highway();
    const auto& sections=highway.sections();
    require(sections.size()>17 && Highway::lanesPerDirection==3,
        "The expressway network has too few corridors or ramps");
    require(Highway::laneWidth>=4.f && Highway::innerShoulderWidth>=2.f && Highway::outerShoulderWidth>=3.f,
        "Highway lanes or safety shoulders are too narrow");
    const auto& ring=sections.front();
    require(ring.ring() && ring.length()>13000.f &&
        rf::flatDistance(ring.stations.front().center,ring.stations.back().center)<.01f &&
        rf::dot(ring.stations.front().right,ring.stations.back().right)>.99999f,
        "The Beltway lost its smooth closed loop");
    const auto& northSouth=sections[1];
    const auto& eastWest=sections[2];
    for (unsigned index:{1u,2u}) {
        const auto& corridor=sections[index];
        const auto extent=corridor.stations.back().center-corridor.stations.front().center;
        const float span=index==1?std::abs(extent.z):std::abs(extent.x);
        const float lateral=index==1?std::abs(extent.x):std::abs(extent.z);
        require(corridor.mainline() && !corridor.ring() && span>3400.f && lateral<span*.24f,
            "A cross-city highway fails to span opposite sides of the city");
    }

    const auto limits=[](const HighwaySection& road) {
        rf::AABB box{road.stations.front().center,road.stations.front().center};
        for (const auto& station:road.stations) for (float side:{-1.f,1.f}) {
            const auto edge=station.at(road.edge(station,side));
            box.lo.x=std::min(box.lo.x,edge.x);
            box.lo.z=std::min(box.lo.z,edge.z);
            box.hi.x=std::max(box.hi.x,edge.x);
            box.hi.z=std::max(box.hi.z,edge.z);
        }
        return box;
    };
    const auto beltwayBounds=limits(ring);
    const auto& streets=city.streets();
    const auto withinBeltway=[&](V3 point) {
        bool inside=false;
        for (std::size_t n=1;n<ring.stations.size();++n) {
            const auto a=ring.stations[n-1].center,b=ring.stations[n].center;
            if ((a.z>point.z)!=(b.z>point.z) && point.x<(b.x-a.x)*(point.z-a.z)/(b.z-a.z)+a.x)
                inside=!inside;
        }
        return inside;
    };
    std::vector<unsigned> trunks;
    for (unsigned i=0;i<sections.size();++i) if (sections[i].mainline()) trunks.push_back(i);
    require(trunks.size()==7u,"Missing one of the seven motorway corridors");
    const auto trunkIndex=[&](unsigned section) {
        const auto found=std::ranges::find(trunks,section);
        require(found!=trunks.end(),"Ramp points to a non-mainline section");
        return unsigned(found-trunks.begin());
    };
    // Only the southern through pair crosses the M40 without joining it.
    for (unsigned index=1;index<sections.size();++index) {
        const auto& road=sections[index];
        if ((!road.mainline() && road.mergeHighway==0u) || road.sourceHighway==0u) continue;
        if (road.sourceTerminal && road.mergeTerminal) {
            require(road.connector() && ((road.sourceHighway==1u && sections[road.mergeHighway].name=="M4 Highland Pass") ||
                (road.mergeHighway==1u && sections[road.sourceHighway].name=="M4 Highland Pass")) &&
                withinBeltway(road.stations.front().center)!=withinBeltway(road.stations.back().center),
                "A through movement misses the southern M1 / M4 junction");
            continue;
        }
        const auto host=road.mainline()?index:road.mergeHighway;
        // The stadium slips are outside the Beltway even where the bore
        // itself starts on the ring.
        const bool urban=!road.stadiumBranch() &&
            trunkIndex(sections[host].connector()?sections[host].sourceHighway:host)<3u;
        for (const auto& at:road.stations) for (float lateral:{road.edge(at,-1.f),0.f,road.edge(at,1.f)})
            require(withinBeltway(at.at(lateral))==urban,"A motorway crossed the wrong side of the Beltway");
    }

    float urbanRoadMetres=0.f,outerRoadMetres=0.f;
    std::array<unsigned,4> plannedByDistrict{},diagonalByDistrict{},outerNeighborhoods{};
    const auto metropolitan=[](const CityStreet& road) { return road.plannedNeighborhood && !road.outskirts; };
    constexpr float diagonalThreshold=.208f; // Sine of 12 degrees from the cardinal axes.
    for (const auto& road:streets) {
        if (road.rampDirection || road.airportAccess) continue;
        const unsigned spans=std::max(1u,unsigned(std::ceil(road.length/55.f)));
        const float spacing=road.length/float(spans);
        for (unsigned i=0;i<spans;++i) {
            const auto p=road.at((float(i)+.5f)*spacing);
            if (withinBeltway(p)) urbanRoadMetres+=spacing;
            else {
                outerRoadMetres+=spacing;
                require(!metropolitan(road),"A generated metropolitan street extends past the Beltway");
            }
        }
        const auto center=road.at(road.length*.5f);
        const unsigned district=unsigned(center.x>0.f)+2u*unsigned(center.z>0.f);
        if (!metropolitan(road)) {
            if (road.plannedNeighborhood && road.outskirts && road.kind==StreetKind::Local && !withinBeltway(center)) {
                ++outerNeighborhoods[district];
                for (float station=5.f;station<road.length-5.f;station+=12.f) {
                    const auto point=road.at(station);
                    require(city.waterDistance(point.x,point.z)>road.halfWidth,
                        "A suburban street crosses the water");
                    if (highway.reserves(point,road.halfWidth)) {
                        const float ground=city.elevation(point.x,point.z);
                        require(!highway.contact({point.x,ground+Highway::streetClearance+Highway::deckThickness-.05f,
                                point.z},0.f),"A motorway obstructs a suburban street");
                    }
                }
            }
            continue;
        }
        const auto bearing=road.heading(road.length*.5f,true);
        ++plannedByDistrict[district];
        diagonalByDistrict[district]+=std::min(std::abs(bearing.x),std::abs(bearing.z))>diagonalThreshold;
    }
    for (unsigned district=0;district<plannedByDistrict.size();++district)
        require(plannedByDistrict[district]>15u && diagonalByDistrict[district]*5u>=plannedByDistrict[district],
            "A metropolitan district is still dominated by north-south and east-west streets");

    unsigned plannedJunctions=0,obliqueJunctions=0;
    for (unsigned id=0;id<city.junctions().size();++id) {
        const auto& junction=city.junctions()[id];
        std::vector<V3> directions;
        for (const unsigned street:junction.streets) {
            const auto& road=streets[street];
            if (!metropolitan(road) || road.rampDirection) continue;
            const bool forward=road.junctions[0]==id;
            directions.push_back(road.heading(forward?0.f:road.length,forward));
        }
        if (directions.size()<2) continue;
        ++plannedJunctions;
        bool oblique=false;
        for (std::size_t a=0;a<directions.size();++a) for (std::size_t b=a+1;b<directions.size();++b) {
            const float dot=std::abs(rf::dot(directions[a],directions[b]));
            oblique|=dot>.28f && dot<.91f;
        }
        obliqueJunctions+=oblique;
    }
    require(plannedJunctions>30u && obliqueJunctions*8u>=plannedJunctions,
        "The generated street alignments reproduce a single rectangular grid");

    unsigned ruralSites=0;
    for (float x=bounds.lo.x+160.f;x<bounds.hi.x-160.f;x+=170.f)
        for (float z=bounds.lo.z+160.f;z<bounds.hi.z-160.f;z+=170.f) {
            const V3 point{x,0.f,z};
            if (withinBeltway(point) || city.waterAt(x,z) || highway.reserves(point,25.f)) continue;
            const auto use=city.landUse(point);
            if (use==LandUse::Airport) continue;
            require((use==LandUse::Meadow || use==LandUse::Orchard) && city.urbanDensity(point)<.14f,
                "The road network beyond the Beltway is zoned for metropolitan development");
            ++ruralSites;
        }
    unsigned blocks=0,served=0;
    float farthestFromStreet=0.f;
    for (float x=beltwayBounds.lo.x+90.f;x<beltwayBounds.hi.x;x+=170.f)
        for (float z=beltwayBounds.lo.z+90.f;z<beltwayBounds.hi.z;z+=170.f) {
            const V3 point{x,0.f,z};
            if (!withinBeltway(point) || city.waterAt(x,z) || highway.reserves(point,20.f)) continue;
            require(city.urbanDensity(point)>=.25f && city.landUse(point)!=LandUse::Meadow,
                "A neighborhood inside the Beltway is zoned as countryside");
            ++blocks;
            const auto nearest=city.nearestRoad(point);
            const auto& road=streets[nearest.street];
            const float distance=rf::flatDistance(point,road.at(nearest.along));
            farthestFromStreet=std::max(farthestFromStreet,distance);
            served+=!road.rampDirection && distance<=125.f;
        }
    require(blocks>250 && 100u*served>=95u*blocks && farthestFromStreet<300.f,
        "The interior street network leaves substantial unserved blocks");
    require(ruralSites>250u && outerRoadMetres*float(blocks)<.55f*urbanRoadMetres*float(ruralSites),
        "The outer road network is as dense as the metropolitan streets");
    require(std::ranges::all_of(outerNeighborhoods,[](unsigned count){return count>=2u;}),
        "A quadrant outside the Beltway lacks a residential street network");

    struct FrontageCoverage { unsigned sites{},served{}; };
    std::array<FrontageCoverage,4> outerCoverage{};
    float farthestOuterSite=0.f;
    for (float x=bounds.lo.x+80.f;x<bounds.hi.x-80.f;x+=125.f) {
        for (float z=bounds.lo.z+80.f;z<bounds.hi.z-80.f;z+=125.f) {
            const V3 point{x,0.f,z};
            if (city.insideBeltway(point) || city.landUse(point)!=LandUse::Meadow ||
                city.waterDistance(x,z)<25.f || highway.reserves(point,25.f)) continue;
            const auto nearest=city.nearestRoad(point);
            float distance=rf::flatDistance(point,streets[nearest.street].at(nearest.along));
            // Count the drivable oval and infield roads on the raceway
            // parcel itself. Surrounding lots still need public frontage.
            if (northstar::reserved(point))
                distance=std::min(distance,std::max(0.f,northstar::pavementEdge(point)));
            auto& coverage=outerCoverage[unsigned(x>0.f)+2u*unsigned(z>0.f)];
            ++coverage.sites;
            coverage.served+=distance<=95.f;
            farthestOuterSite=std::max(farthestOuterSite,distance);
        }
    }
    require(farthestOuterSite>0.f && farthestOuterSite<225.f &&
        std::ranges::all_of(outerCoverage,[](FrontageCoverage coverage) {
            return coverage.sites>0u && coverage.served*4u>=coverage.sites*3u;
        }),"Buildable land outside the Beltway lacks nearby street access");

    constexpr auto previousRoadCount=std::size(survey::streets)+std::size(survey::outskirtsStreets)+survey::beltwayAccess.size();
    constexpr auto originalInfillCount=std::size(survey::centerInfill)+std::size(survey::regionalInfill);
    const auto addedStreets=std::span(streets).subspan(previousRoadCount,originalInfillCount);
    for (const auto& road:addedStreets) {
        const auto& from=city.junctions()[road.junctions[0]];
        const auto& to=city.junctions()[road.junctions[1]];
        const float reach=road.halfWidth+road.sidewalk;
        require(road.length>from.radius+to.radius+13.f,"An infill street is covered by its junctions");
        for (float station=5.f;station<road.length-5.f;station+=5.f) {
            const auto center=road.at(station);
            require(city.waterDistance(center.x,center.z)>reach,"An unbridged neighborhood street crosses water");
            if (station<=from.radius+20.f || station>=road.length-to.radius-20.f) continue;
            for (float side:{-1.f,1.f}) {
                const auto edge=road.at(station,side*(road.halfWidth-.40f));
                const auto paving=city.paving(edge.x,edge.z);
                require(paving.street==&road && paving.road<-.1f,
                    "A neighborhood street overlaps another street between junctions");
            }
        }
    }

    const auto verifyClearance=[&](const HighwaySection& section) {
        const auto* approach=section.mainline() || section.connector()?nullptr:&streets[section.street];
        const auto* terminal=approach?&city.junctions()[approach->junctions[1]]:nullptr;
        std::array<unsigned,2> samples{};
        float gradeVariation=0.f;
        const auto grade=[](const HighwayStation& a,const HighwayStation& b) {
            return (b.center.y-a.center.y)/(b.distance-a.distance);
        };
        for (std::size_t i=1;i<section.stations.size();++i) {
            const auto& a=section.stations[i-1];
            const auto& b=section.stations[i];
            const float slope=grade(a,b);
            require(std::abs(slope)<(section.mainline()?.045f:.096f),
                "A deck grade exceeds its design limit");
            if (i>1u || section.ring()) {
                const auto& before=i>1u?section.stations[i-2u]:section.stations[section.stations.size()-2u];
                const auto& middle=i>1u?a:section.stations.back();
                const float runIn=middle.distance-before.distance;
                const float runOut=b.distance-a.distance;
                const float change=std::abs(slope-grade(before,middle));
                gradeVariation+=change;
                require(change*2.f/(runIn+runOut)<(section.mainline()?.00118f:.00317f),
                    "A highway deck has an abrupt vertical crest or dip");
            }
            const auto at=section.at((a.distance+b.distance)*.5f);
            for (float lateral=section.edge(at,-1.f);lateral<=section.edge(at,1.f);lateral+=1.17f) {
                const auto p=at.at(lateral);
                const auto ground=city.paving(p.x,p.z);
                if (section.covered(at.distance)) {
                    require(ground.elevation>=p.y+7.44f,"A tunnel roof projects through the ground");
                    continue;
                }
                if (section.stadiumBranch() && p.y<ground.elevation-.028f) {
                    const V3 top{p.x,ground.elevation,p.z};
                    require(highway.cutDistance(top)<0.f,"Terrain blocks the open tunnel approach");
                    require(ground.road>=0.f || (approach && (ground.street==approach || ground.junction==terminal)),
                        "Open tunnel approach intersects a surface road");
                    continue;
                }
                if (!approach || at.distance>5.f)
                    require(p.y>=ground.elevation-.028f,"The deck clips the terrain");
                if (ground.road<0.f && (!approach || (ground.street!=approach && ground.junction!=terminal))) {
                    ++samples[0];
                    require(p.y-ground.elevation>=Highway::deckThickness+Highway::streetClearance-.04f,
                        "Overpass leaves insufficient clearance above a city street");
                }
                if (city.waterAt(p.x,p.z)) {
                    ++samples[1];
                    require(p.y-CityLayout::waterLevel>=Highway::deckThickness+Highway::waterClearance-.02f,
                        "A bridge sits too close to the water");
                }
            }
        }
        if (section.mainline())
            require(gradeVariation<section.length()*.00030f,"The motorway has repeated grade changes");
        return samples;
    };
    const auto clearance=verifyClearance(ring);
    require(clearance[0]>60u && clearance[1]>60u,"The Beltway lost its street overpasses or water crossings");
    const auto bridgePlan=highway.bridgePlan(city);
    const auto& supports=bridgePlan.supports;
    unsigned pairedSupports=0,recessedSupports=0,rampSupports=0;
    std::vector<std::pair<V3,float>> foundations;
    for (const auto& support:supports) {
        const auto& road=sections.at(support.section);
        const auto at=road.at(support.distance);
        const auto forward=rf::cross(at.right,V3{0,1,0});
        const float underside=at.center.y-Highway::deckThickness;
        const float clearHeight=underside-HighwaySupport::bearingHeight-support.capHeight;
        const auto deckBelow=[&](V3 p) {
            return highway.contact({p.x,underside-.05f,p.z},0.f);
        };
        pairedSupports+=support.footCount==2u;
        recessedSupports+=support.capHeight==0.f;
        rampSupports+=!road.mainline();
        require(support.footCount>=1u && support.footCount<=2u,"A highway support has an invalid column count");
        for (unsigned i=0;i<support.footCount;++i) {
            const auto& foot=support.feet[i];
            const float edge=support.columnWidth*.5f+HighwaySupport::footingOverhang;
            require(clearHeight-foot.ground.y>1.f,"A column was placed under an at-grade deck");
            require(foot.foundationDepth>(foot.inWater?2.8f:.9f),"A pier has no embedded foundation");
            foundations.emplace_back(foot.ground,edge*1.414214f);
            for (float lateral:{-edge,0.f,edge}) for (float along:{-edge,0.f,edge}) {
                const auto p=foot.ground+at.right*lateral+forward*along;
                const auto lower=deckBelow(p);
                require(city.sidewalkClearance(p)>.25f && !city.paving(p.x,p.z).driveway &&
                    (!lower || lower->section==support.section || lower->height<city.elevation(p.x,p.z)-.11f),
                    "A highway support obstructs a street, driveway or lower deck");
            }
        }
        if (support.capHeight<=0.f) continue;
        for (float lateral=-support.capHalfWidth;lateral<support.capHalfWidth+1.f;lateral+=1.f) {
            const auto p=at.at(std::min(lateral,support.capHalfWidth));
            const auto below=city.paving(p.x,p.z);
            const auto lower=deckBelow(p);
            require((below.verge>=.02f || clearHeight-below.elevation>=Highway::streetClearance-.01f) &&
                (!lower || lower->section==support.section || clearHeight-lower->height>=Highway::streetClearance-.01f),
                "A bridge cap reduces clearance over a crossing");
        }
    }
    require(pairedSupports>90u && rampSupports>60u && recessedSupports>20u,
        "Elevated routes are missing clearance-aware bridge supports");
    for (std::size_t i=0;i<foundations.size();++i) for (std::size_t j=0;j<i;++j) {
        const auto& [a,radiusA]=foundations[i];
        const auto& [b,radiusB]=foundations[j];
        require(rf::flatDistance(a,b)+.01f>=radiusA+radiusB,"Two motorway pier footings overlap");
    }
    unsigned longTrusses=0;
    require(rf::flatDistance(ring.atRouteDistance(ring.length()+6.f).center,ring.at(6.f).center)<.01f &&
        rf::flatDistance(ring.atRouteDistance(ring.length()-6.f).center,
            ring.atRouteDistance(ring.length()+6.f).center)>10.f,
        "A bridge spanning the Beltway seam lost its geometry after the end of the lap");
    for (const auto& bridge:bridgePlan.spans) {
        const auto& road=sections[bridge.section];
        const float span=bridge.end-bridge.start;
        require(span>=5.f && bridge.underDeckDepth>=0.f,"A motorway span has invalid structural dimensions");
        if (span>75.f) require(bridge.trussHeight>0.f || bridge.underDeckDepth>1.3f,
            "A long bridge span has no suitable superstructure");
        if (bridge.trussHeight<=0.f) continue;
        const bool through=bridge.trussHeight>=6.35f;
        longTrusses+=span>75.f && through;
        const bool pony=span<=112.f && bridge.trussHeight>=std::max(2.85f,span/22.f) && bridge.trussHeight<=5.92f;
        require((through || pony) && bridge.trussStart>=bridge.start && bridge.trussEnd<=bridge.end &&
            bridge.trussEnd-bridge.trussStart>=span*.80f,"A motorway truss has insufficient depth or deck clearance");
        for (float distance=bridge.trussStart;distance<bridge.trussEnd;distance+=4.f) {
            const auto at=road.atRouteDistance(distance);
            for (float side:{-1.f,1.f}) require(highway.hasBarrier(bridge.section,at.distance,side) &&
                std::abs(road.edge(at,side))-.65f>=road.laneHalfWidth(),
                "A motorway truss obstructs a merge or driving lane");
        }
    }
    require(longTrusses>=5u,"Long motorway crossings lost their through trusses");
    const auto& openings=highway.medianOpenings();
    std::vector<unsigned> openingsPerMainline(trunks.size());
    std::vector<V3> medianEnds;
    for (const auto& opening:openings) {
        const auto& road=sections.at(opening.section);
        require(road.mainline() && opening.start>0.f && opening.end<road.length() &&
            opening.end-opening.start>=16.f && opening.end-opening.start<=75.f,
            "A median opening is not a short, usable lane change on a motorway");
        ++openingsPerMainline.at(trunkIndex(opening.section));
        medianEnds.push_back(road.at(opening.start).center);
        medianEnds.push_back(road.at(opening.end).center);
        float previous=opening.start;
        for (unsigned index=0;index<HighwayMedianOpening::coneCount;++index) {
            const auto station=opening.coneStation(index);
            require(station>previous && station<opening.end,"A cone is outside its median opening");
            previous=station;
        }
        for (float fraction:{.13f,.5f,.87f}) {
            const auto at=road.at(rf::mix(opening.start,opening.end,fraction));
            for (float offset:{-Highway::laneCenter(0),0.f,Highway::laneCenter(0)}) {
                const auto p=at.at(offset);
                const auto deck=highway.contact(p+V3{0,.32f,0});
                require(deck && deck->section==opening.section && std::abs(deck->height-p.y)<.06f,
                    "Median opening lacks continuous pavement between the inner lanes");
            }
        }
    }
    require(std::ranges::all_of(openingsPerMainline,[](unsigned count){return count>=2u;}),
        "A motorway has no recurring lane-change openings");

    unsigned wallEnds=0,groundRamps=0;
    std::vector<unsigned> medianMatches(medianEnds.size());
    for (const auto& section:sections) groundRamps+=!section.mainline() && !section.connector();
    for (const auto& wall:highway.walls()) {
        require(wall.joints.size()>=2,"A highway wall has no spans");
        if (wall.closed) {
            require(rf::distance(wall.joints.front().center,wall.joints.back().center)==0.f &&
                rf::distance(wall.joints.front().across,wall.joints.back().across)==0.f,
                "A closed highway wall has a gap at its wrap point");
        } else {
            for (const auto* end:{&wall.joints.front(),&wall.joints.back()}) {
                bool atRampFoot=false,atHighwayEnd=false;
                const auto median=std::ranges::find_if(medianEnds,[&](V3 center) {
                    return rf::distance(end->center,center)<.02f;
                });
                if (median!=medianEnds.end()) {
                    ++medianMatches[std::size_t(median-medianEnds.begin())];
                    continue;
                }
                for (const auto& road:sections) {
                    if (road.connector() || road.ring()) continue;
                    if (road.mainline()) {
                        for (const auto& terminus:{road.stations.front(),road.stations.back()})
                            atHighwayEnd|=rf::flatDistance(end->center,terminus.center)<road.halfWidth+8.f &&
                                std::abs(end->center.y-terminus.center.y)<1.5f;
                        continue;
                    }
                    const auto& foot=road.stations.front();
                    for (float side:{-1.f,1.f}) {
                        if (rf::distance(end->center,foot.at(road.edge(foot,side)))>=.24f) continue;
                        atRampFoot=true;
                        require(end->footingDrop>.15f,"A ramp wall has no footing through the ground blend");
                        for (const auto& face:wall.cap(end==&wall.joints.front()))
                            for (const auto& corner:face.corners)
                                require(rf::dot(corner-foot.center,foot.right)*side>=
                                    road.laneHalfWidth()+Highway::rampClearance,
                                    "A ramp wall cap obstructs the lane or its safety clearance");
                    }
                }
                require(atRampFoot || atHighwayEnd,"An exposed highway wall has an unintended open end");
                wallEnds+=atRampFoot;
            }
        }
        auto top=wall.span(0).back().corners;
        for (std::size_t n=1;n<wall.joints.size();++n) {
            const auto next=wall.span(n-1).back().corners;
            if (n>1)
                require(rf::distance(top[1],next[0])==0.f && rf::distance(top[2],next[3])==0.f,
                    "Adjacent highway wall spans do not share their edge");
            require(rf::cross(next[1]-next[0],next[2]-next[0]).y>0.f &&
                rf::cross(next[2]-next[0],next[3]-next[0]).y>0.f,
                "A highway wall span folds across its neighbor");
            top=next;
        }
    }
    require(wallEnds==2u*groundRamps,"Highway walls gained an opening away from the city approaches or terminals");
    require(std::ranges::all_of(medianMatches,[](unsigned count){return count==1u;}),
        "A median opening is not bounded by two concrete wall ends");
    unsigned longStraights=0;
    float straight=0.f,curved=0.f;
    for (std::size_t i=1;i<ring.stations.size();++i) {
        const auto& a=ring.stations[i-1];
        const auto& b=ring.stations[i];
        const float span=b.distance-a.distance;
        const float turn=rf::length(b.right-a.right);
        require(span>0.f && turn/span<.012f,"Beltway has an abrupt change of direction");
        if (turn<1.e-4f) {
            straight+=span;
        } else {
            if (straight>180.f) ++longStraights;
            straight=0.f;
            curved+=span;
        }
    }
    require(longStraights>=3 && curved>1000.f,"Beltway is missing its district straights or connecting curves");
    for (unsigned id:trunks) {
        const auto& road=sections[id];
        if (id!=0) verifyClearance(road);
        for (float distance=13.f;distance<road.length()-13.f;distance+=41.f) {
            const auto station=road.at(distance);
            for (float side:{-1.f,1.f}) for (unsigned lane=0;lane<Highway::lanesPerDirection;++lane) {
                const auto point=station.at(side*Highway::laneCenter(lane));
                const auto deck=highway.contact(point+V3{0,.4f,0});
                const float ground=city.elevation(point.x,point.z);
                require(deck && std::abs(deck->height-point.y)<.06f && deck->normal.y>.90f && point.y>=ground-.03f,
                    "A mainline travel lane is obstructed");
                if (point.y-ground>Highway::streetClearance) {
                    const auto below=highway.contact({point.x,ground+.6f,point.z});
                    require(!below || below->section!=id,"Traffic under an overpass was put on the highway");
                }
                const auto safe=highway.recovery(point+V3{0,.4f,0},{});
                require(safe && rf::dot(safe->first-station.center,rf::cross(safe->second,V3{0,1,0}))>1.f,
                    "Highway recovery faces into opposing traffic");
            }
            for (const float side:{-1.f,1.f}) {
                for (const float x:{side*(Highway::innerLaneEdge-.45f),road.edge(station,side)-side*.72f}) {
                    const auto shoulder=station.at(x)+V3{0,.38f,0};
                    require(highway.contact(shoulder).has_value() && highway.reserves(shoulder),
                        "A highway safety shoulder is missing pavement or vegetation clearance");
                }
            }
        }
    }
    const auto perpendicular=[](V3 a,V3 b) { return a.x*b.z-a.z*b.x; };
    unsigned highwayCrossings=0;
    for (std::size_t i=1;i<northSouth.stations.size();++i) {
        const auto a=northSouth.stations[i-1].center,b=northSouth.stations[i].center;
        for (std::size_t j=1;j<eastWest.stations.size();++j) {
            const auto c=eastWest.stations[j-1].center,d=eastWest.stations[j].center;
            const float cross=perpendicular(b-a,d-c);
            if (std::abs(cross)<.01f) continue;
            const float along=perpendicular(c-a,d-c)/cross,across=perpendicular(c-a,b-a)/cross;
            if (along<0.f || along>1.f || across<0.f || across>1.f) continue;
            const auto first=rf::mix(a,b,along),second=rf::mix(c,d,across);
            const auto upper=first.y>second.y?first:second,lower=first.y>second.y?second:first;
            const auto below=highway.contact(lower+V3{0,.4f,0}),above=highway.contact(upper+V3{0,.4f,0});
            require(upper.y-lower.y>=Highway::deckThickness+Highway::streetClearance-.08f &&
                below && above && below->section!=above->section &&
                std::abs(below->height-lower.y)<.05f && std::abs(above->height-upper.y)<.05f,
                "The cross-city motorways cross without separate drivable levels");
            ++highwayCrossings;
        }
    }
    require(highwayCrossings>0,"The two cross-city motorways never intersect");

    struct AuxiliaryMouth {
        float station,side;
        bool entering;
    };
    std::vector<std::vector<AuxiliaryMouth>> laneMouths(sections.size());
    for (const auto& ramp:sections) {
        if (ramp.mainline()) continue;
        if (!ramp.mergeTerminal)
            laneMouths.at(ramp.mergeHighway).push_back({ramp.mergeDistance,ramp.mergeSide,ramp.entrance});
        if (ramp.connector() && !ramp.sourceTerminal)
            laneMouths.at(ramp.sourceHighway).push_back({ramp.sourceMergeDistance,ramp.sourceMergeSide,false});
    }
    for (unsigned host=0;host<laneMouths.size();++host) {
        const auto& road=sections[host];
        const float reach=Highway::accelerationLength(host)+3.f+Highway::taperLength(host);
        for (const auto& at:road.stations) for (float side:{-1.f,1.f}) {
            if (at.auxiliary(side)<.01f) continue;
            const bool connected=std::ranges::any_of(laneMouths[host],[&](const AuxiliaryMouth& mouth) {
                if (mouth.side!=side) return false;
                const float relative=at.distance-mouth.station;
                const float distance=road.ring()?std::remainder(relative,road.length()):relative;
                const float intoLane=distance*Highway::travelSign(side)*(mouth.entering?1.f:-1.f);
                if (intoLane< -Highway::mouthBlendLength-.01f) return false;
                if (intoLane<=reach+.01f) return true;
                if (road.ring()) return false;
                // The inside speed-change lane follows a shorter curve than its host.
                // Measure along the paved lane up to the start of its taper.
                const float advance=intoLane-Highway::taperLength(host)-3.f;
                const float dir=Highway::travelSign(side)*(mouth.entering?1.f:-1.f);
                const auto point=[&](float d) {
                    const auto on=road.at(mouth.station+dir*d);
                    return on.at(side*(road.laneHalfWidth()+Highway::auxiliaryBufferWidth+
                        road.at(mouth.station).auxiliary(side)*.5f));
                };
                float actual=0.f;
                auto last=point(0.f);
                for (float d=3.f;d<advance;d+=3.f) {
                    auto next=point(d);
                    actual+=rf::flatDistance(last,next);
                    if (actual>Highway::accelerationLength(host)+2.1f) return false;
                    last=next;
                }
                return actual+rf::flatDistance(last,point(advance))<=Highway::accelerationLength(host)+2.1f;
            });
            require(connected,"An auxiliary lane continues beyond the entry or exit that uses it");
        }
    }

    const auto positionOn=[](const HighwaySection& road,float distance) {
        return road.at(road.station(distance));
    };
    const auto verifyAuxiliary=[&](unsigned host,float distance,float side,bool entering,unsigned lanes) {
        const auto& road=sections[host];
        require((road.mainline() || (road.regionalLink() && side<0.f)) && std::abs(side)==1.f,"A ramp joins the wrong carriageway");
        const auto travel=Highway::travelSign(side)*(entering?1.f:-1.f);
        const float acceleration=Highway::accelerationLength(host);
        const float end=distance+travel*acceleration;
        require(road.ring() || (end>=0.f && end<=road.length()),
            "A merge lane runs past the end of its motorway");
        const float minimumWidth=Highway::auxiliaryLaneWidth*float(lanes);
        const float center=road.laneHalfWidth()+Highway::auxiliaryBufferWidth+minimumWidth*.5f;
        auto last=positionOn(road,distance).at(side*center);
        float metres=0.f;
        const auto samples=unsigned(std::ceil(acceleration/5.f));
        for (unsigned sample=0;sample<=samples;++sample) {
            const float progress=acceleration*float(sample)/float(samples);
            const auto at=positionOn(road,distance+travel*progress);
            const float width=at.auxiliary(side);
            require(width>=minimumWidth-.01f,
                "An auxiliary lane tapers before providing the full merge distance");
            const float auxiliaryOuter=road.laneHalfWidth()+Highway::auxiliaryBuffer(width)+width;
            require(Highway::auxiliaryBuffer(width)>=Highway::rampClearance &&
                std::abs(road.edge(at,side))-auxiliaryOuter>=Highway::rampClearance-.01f,
                "A merge lane is missing a two-metre clearance strip");
            const auto next=at.at(side*center);
            metres+=rf::flatDistance(last,next);
            last=next;
        }
        // Continue measuring around the bend only while the whole lane is
        // still present. A centreline-only check overestimates inside lanes.
        for (float d=acceleration+1.f;!road.ring() && metres<acceleration && d<acceleration*1.25f;d+=1.f) {
            const auto at=positionOn(road,distance+travel*d);
            if (at.auxiliary(side)<minimumWidth-.01f) break;
            const auto next=at.at(side*center);
            metres+=rf::flatDistance(last,next);
            last=next;
        }
        require(metres>=(road.ring()?500.f:acceleration-.10f),"A merge lane lacks sufficient full-width speed-change distance");
    };
    const auto area=[](const jsd::SurfacePolygon& face) {
        float sum=0.f;
        for (std::size_t corner=2;corner<face.size();++corner) {
            const auto p=face.front().position;
            sum+=rf::cross(face[corner-1].position-p,face[corner].position-p).y*.5f;
        }
        return sum;
    };
    std::vector<std::vector<unsigned>> connectivity(trunks.size()*2,std::vector<unsigned>(trunks.size()*2));
    unsigned entries=0,exits=0;
    std::array<unsigned,2> downtownAccess{};
    std::vector<std::array<unsigned,2>> newAxisAccess(trunks.size());
    std::array<unsigned,4> accessTypes{};
    std::vector<std::array<unsigned,4>> surfaceAccess(trunks.size());
    std::vector<std::array<unsigned,2>> regionalAccess(trunks.size());
    std::vector<std::array<std::array<std::array<unsigned,2>,2>,2>> ringLinks(trunks.size()-1u);
    std::vector<std::array<std::array<bool,2>,2>> throughTerminal(trunks.size()-1u);
    std::array<std::array<unsigned,2>,4> accessJunctions{};
    OpenWorld world;
    jsd::PhysicsWorld highwayWorld(V3{0,-9.80665f,0},1);
    highwayWorld.staticTriangleMesh(highway.triangles(),.67f);
    const auto goal=world.facilityWaypoint(Facility::Repair);
    for (unsigned i=0;i<sections.size();++i) {
        const auto& ramp=sections[i];
        if (ramp.mainline()) continue;
        verifyClearance(ramp);
        const V3 first=ramp.stations.front().center,last=ramp.stations.back().center;
        const auto& target=sections.at(ramp.mergeHighway);
        const auto merge=positionOn(target,ramp.mergeDistance);
        const float travel=Highway::travelSign(ramp.mergeSide)*(ramp.entrance?1.f:-1.f);
        const auto tangent=rf::cross(merge.right,V3{0,1,0});
        const float laneCenter=target.laneHalfWidth()+Highway::auxiliaryBufferWidth+
            Highway::auxiliaryLaneWidth*float(ramp.lanes())*.5f;
        const float mergeCenter=ramp.mergeTerminal?Highway::terminalLaneCenter:laneCenter;
        require((ramp.mergeTerminal || ramp.mergeGapEnd-ramp.mergeGapStart>10.f) &&
            rf::flatDistance(last,merge.at(ramp.mergeSide*mergeCenter))<.08f &&
            std::abs(last.y-merge.center.y)<.08f &&
            rf::dot(rf::cross(ramp.stations.back().right,V3{0,1,0}),tangent*travel)>.995f,
            "A ramp has a disconnected or incorrectly aligned destination merge");
        const auto gap=positionOn(target,ramp.mergeDistance+(ramp.mergeGapStart+ramp.mergeGapEnd)*.5f).distance;
        if (!ramp.mergeTerminal) {
            require(!highway.hasBarrier(ramp.mergeHighway,gap,ramp.mergeSide),"An outer barrier blocks the merge");
            verifyAuxiliary(ramp.mergeHighway,ramp.mergeDistance,ramp.mergeSide,ramp.entrance,ramp.lanes());
        }
        if (ramp.connector()) {
            if (ramp.interchange==9u) {
                const V3 forward=rf::normalized(rf::cross(ramp.stations.front().right+ramp.stations.back().right,
                    V3{0,1,0}));
                for (std::size_t sample=1;sample<ramp.stations.size();++sample) {
                    const auto step=ramp.stations[sample].center-ramp.stations[sample-1u].center;
                    require(rf::dot(step,forward)>-.04f*rf::length(step),
                        "A cross-city connector turns back to make a loop");
                }
            }
            const auto& source=sections.at(ramp.sourceHighway);
            const auto join=positionOn(source,ramp.sourceMergeDistance);
            const auto sourceGap=positionOn(source,ramp.sourceMergeDistance+(ramp.sourceGapStart+ramp.sourceGapEnd)*.5f).distance;
            const float sourceCenter=ramp.sourceTerminal?Highway::terminalLaneCenter:laneCenter;
            require(ramp.sourceHighway!=ramp.mergeHighway &&
                rf::flatDistance(first,join.at(ramp.sourceMergeSide*sourceCenter))<.08f &&
                std::abs(first.y-join.center.y)<.08f &&
                rf::dot(rf::cross(ramp.stations.front().right,V3{0,1,0}),
                    rf::cross(join.right,V3{0,1,0})*Highway::travelSign(ramp.sourceMergeSide))>.995f &&
                (ramp.sourceTerminal || !highway.hasBarrier(ramp.sourceHighway,sourceGap,ramp.sourceMergeSide)),
                "An interchange connector cannot be reached from its source carriageway");
            if (!ramp.sourceTerminal)
                verifyAuxiliary(ramp.sourceHighway,ramp.sourceMergeDistance,ramp.sourceMergeSide,false,ramp.lanes());
            require(ramp.lanes()>=2u && 2.f*ramp.laneHalfWidth()/float(ramp.lanes())>=3.60f,
                "An interchange connector has fewer than two full-width lanes");
            for (float station=0.f;station<ramp.length();station+=9.f) {
                const auto at=ramp.at(station);
                for (unsigned k=0;k<ramp.lanes();++k) {
                    const auto lane=at.at((float(k)+.5f)*Highway::rampLaneWidth-ramp.laneHalfWidth());
                    const auto pavement=highway.contact(lane+V3{0,.23f,0},.20f);
                    require(pavement && std::abs(pavement->height-lane.y)<.06f,
                        "A lane through a motorway interchange lacks continuous pavement");
                }
            }
            const auto from=trunkIndex(ramp.sourceHighway)*2u+unsigned(ramp.sourceMergeSide>0.f);
            const auto to=trunkIndex(ramp.mergeHighway)*2u+unsigned(ramp.mergeSide>0.f);
            ++connectivity.at(from).at(to);
            const bool radialEnd=ramp.sourceHighway==0u || ramp.mergeHighway==0u;
            const float direct=rf::flatDistance(first,last);
            const float ringSide=ramp.sourceHighway==0u?ramp.sourceMergeSide:ramp.mergeSide;
            const bool flyover=radialEnd && !(ramp.sourceTerminal || ramp.mergeTerminal);
            // The M45 reaches the M5 via the stadium district.
            const float maximum=ramp.stadiumBranch()?std::min(3000.f,direct*1.40f):ramp.regionalLink()?direct*1.19f:
                flyover?(ramp.interchange>=40u?770.f:700.f):radialEnd?430.f:ramp.directionalFlyover?direct*1.48f:590.f;
            require(ramp.length()<=maximum && (!radialEnd || flyover || ramp.length()<direct*1.35f),
                "A motorway interchange takes an unnecessarily long route");
            if (ramp.sourceTerminal && ramp.mergeTerminal) {
                throughTerminal.at(trunkIndex(ramp.sourceHighway)-1u)[0][0]=true;
                throughTerminal.at(trunkIndex(ramp.mergeHighway)-1u)[0][1]=true;
            }
            if (radialEnd) {
                const bool intoCity=ramp.sourceHighway==0u;
                const unsigned trunk=intoCity?ramp.mergeHighway:ramp.sourceHighway;
                const float along=intoCity?ramp.mergeDistance:ramp.sourceMergeDistance;
                const float side=intoCity?ramp.mergeSide:ramp.sourceMergeSide;
                const auto& road=sections[trunk];
                const bool farEnd=along>road.length()*.5f;
                const float inward=farEnd?-1.f:1.f;
                if (ramp.stadiumBranch()) {
                    // Both express links use the same M5 carriageway at different
                    // stations. Check direction through the district itself.
                    const float heading=intoCity?1.f:-1.f;
                    const float through=ramp.at(ramp.portalEnd).center.z-ramp.at(ramp.portalStart).center.z;
                    require(road.name=="M5 Northstar" && side==-1.f && ringSide==-heading &&
                        heading*through>1200.f && ramp.lanes()==3u,
                        "The M45 has a reversed bore or joins the wrong carriageway");
                } else require(Highway::travelSign(side)==inward*(intoCity?1.f:-1.f),
                    "A Beltway connector faces away from the city or its terminal");
                ++ringLinks.at(trunkIndex(trunk)-1u)[farEnd][intoCity][ringSide>0.f];
                if (ramp.sourceTerminal || ramp.mergeTerminal)
                    throughTerminal.at(trunkIndex(trunk)-1u)[farEnd][intoCity]=true;
            }
        } else {
            const auto& approach=streets.at(ramp.street);
            if (ramp.entrance) ++entries;
            else {
                ++exits;
                auto previous=ramp.stations.back().right;
                for (float distance=2.f;distance<=8.f;distance+=2.f) {
                    const auto right=ramp.at(ramp.length()-distance).right;
                    const float turn=std::atan2(rf::length(rf::cross(previous,right)),rf::dot(previous,right));
                    require(turn<.016f,"An exit bends sharply as it leaves the motorway");
                    previous=right;
                }
            }
            if (target.mainline()) ++surfaceAccess.at(trunkIndex(ramp.mergeHighway))[2u*unsigned(ramp.mergeSide>0.f)+unsigned(ramp.entrance)];
            if (target.mainline() && ramp.mergeHighway && ramp.interchange>=14u && rf::flatDistance(first,{})<1125.f) {
                ++downtownAccess[ramp.entrance];
                if (ramp.interchange>=27u) ++newAxisAccess.at(trunkIndex(ramp.mergeHighway))[ramp.entrance];
            }
            const bool regional=ramp.interchange>=18u;
            if (regional && target.mainline()) ++regionalAccess[trunkIndex(ramp.mergeHighway)][ramp.entrance];
            if (ramp.mergeHighway!=0u)
                require(ramp.length()+approach.length<=(ramp.stadiumBranch()?620.f:
                    ramp.interchange==61u?465.f:ramp.interchange>=40u?440.f:regional?325.f:310.f) &&
                    ramp.length()<rf::flatDistance(first,last)*1.29f,
                    "A cross-city ramp takes an unnecessarily long route to its street");
            if (ramp.mergeHighway==0 && ramp.interchange>=1u && ramp.interchange<=accessTypes.size()) {
                const unsigned interchange=ramp.interchange-1u,carriageway=ramp.mergeSide>0.f?1u:0u;
                accessTypes[interchange]|=1u<<(carriageway*2u+unsigned(ramp.entrance));
                auto& terminalJunction=accessJunctions[interchange][carriageway];
                if (terminalJunction==0u) terminalJunction=approach.junctions[0];
                require(terminalJunction==approach.junctions[0],"Paired ramps do not connect at the same surface intersection");
            }
            const auto& junction=city.junctions()[approach.junctions[0]];
            const auto& terminal=city.junctions()[approach.junctions[1]];
            const bool joinsStreet=std::ranges::any_of(junction.streets,[&](unsigned street) {
                return streets[street].rampDirection==0;
            });
            require(joinsStreet && terminal.streets.size()==1 &&
                approach.rampDirection==(ramp.entrance?1:-1) &&
                std::abs(approach.halfWidth-ramp.halfWidth)<.01f &&
                approach.halfWidth-approach.laneWidth()*.5f>=Highway::rampClearance &&
                rf::flatDistance(first,terminal.position)<.02f &&
                std::abs(first.y-city.elevation(first.x,first.z))<.05f &&
                rf::dot(approach.heading(approach.length,true),rf::cross(ramp.stations.front().right,V3{0,1,0}))>.9999f,
                "A ramp does not continue its own junction arm");
            require(approach.length>junction.radius+junction.sidewalk,
                "A ramp side wall begins within its feeder street intersection");
            // Cover the former sidewalk ring and the edges of every deck.
            for (float d=.125f;d<6.f;d+=.25f) {
                const auto station=ramp.at(d);
                for (float w=-4.f;w<=4.f;w+=.25f) {
                    const auto point=station.at(w);
                    const auto ground=city.paving(point.x,point.z);
                    const bool cut=ramp.stadiumBranch() && highway.cutDistance({point.x,ground.elevation,point.z})<0.f;
                    require(ground.road<=0.f && (ground.elevation<=point.y+.005f || cut),
                        "A raised sidewalk or shoulder intrudes into a motorway ramp");
                }
            }
            for (float distance:{.32f,1.3f,3.8f,7.2f,9.3f}) {
                const auto at=ramp.at(distance);
                for (const float side:{-.9f,0.f,.9f}) {
                    const auto point=at.at(side*ramp.laneHalfWidth());
                    const auto deck=highway.contact(point+V3{0,.32f,0},.17f);
                    const auto hit=highwayWorld.rayCast(point+V3{0,.28f,0},point-V3{0,.28f,0});
                    require(deck && deck->section==i && hit && std::abs(hit->position.y-deck->height)<.006f,
                        "The ramp throat did not give the tires and chassis the same continuous deck height");
                }
            }
            for (float side:{-1.f,1.f}) {
                require(highway.hasBarrier(i,0.f,side),"Ramp side protection starts after the paved mouth");
                for (float distance=0.f;distance<=24.f && distance<ramp.length();distance+=2.f) {
                    const auto at=ramp.at(distance);
                    const auto p=at.at(ramp.edge(at,side)+side*.14f);
                    const auto paving=city.paving(p.x,p.z);
                    require(p.y-paving.elevation>=Highway::streetClearance || paving.verge>=-.02f ||
                        paving.street==&approach || paving.junction==&terminal,
                        "Ramp side protection obstructs a neighboring street or sidewalk");
                }
            }
            if (ramp.mergeHighway!=0u) {
                auto start=ramp.entrance?approach.at(ramp.approach*.77f):ramp.at(ramp.length()*.50f).center;
                if (ramp.entrance) start.y=city.elevation(start.x,start.z);
                Navigation directions;
                directions.select(city,start+V3{0,.36f,0},goal);
                const auto& path=directions.path();
                require(path.size()>1u && rf::flatDistance(path.back(),goal.position)<.1f &&
                    std::ranges::any_of(path,[&](V3 p) {
                        const auto deck=highway.contact(p+V3{0,.08f,0},.20f);
                        return deck && deck->section==(ramp.entrance?ramp.mergeHighway:i);
                    }),"Route guidance loses a cross-city surface ramp");
            }
        }
        for (std::size_t j=1;j<ramp.stations.size();++j) {
            const auto& a=ramp.stations[j-1];
            const auto& b=ramp.stations[j];
            for (float side:{-1.f,1.f}) {
                const float offset=side*(ramp.laneHalfWidth()+Highway::rampClearance);
                const auto shoulder=rf::mix(a.at(offset),b.at(offset),.5f)+V3{0,.20f,0};
                require(std::abs(ramp.edge(a,side))>std::abs(offset) &&
                    highway.contact(shoulder).has_value() && (ramp.covered((a.distance+b.distance)*.5f) || highway.reserves(shoulder)),
                    "Ramp clearance strip is missing pavement or vegetation exclusion");
            }
        }
        bool trimmedJoin=false;
        for (std::size_t j=ramp.levelStart;j+1<ramp.stations.size();++j) {
            const auto& a=ramp.stations[j];
            const auto& b=ramp.stations[j+1];
            const float width=ramp.halfWidth;
            float exposed=0.f;
            for (const auto& face:highway.surface(i,a,b,-width,width)) {
                exposed+=area(face);
                require(std::ranges::all_of(face,[&](const auto& point) {
                    float distance=ramp.mergeDistance;
                    for (int iter=0;iter<5;++iter) {
                        auto station=target.at(distance);
                        distance+=rf::dot(point.position-station.center,rf::cross(station.right,V3{0,1,0}));
                    }
                    return std::abs(point.position.y-target.at(distance).center.y)<.09f;
                }),"A merge drops away from the receiving deck");
            }
            const float full=area({{a.at(-width)},{b.at(-width)},{b.at(width)},{a.at(width)}});
            require(exposed<=full+.003f,"Deck clipping introduced overlapping pavement");
            trimmedJoin|=exposed>.02f && exposed<full-.02f;
        }
        require(trimmedJoin,"A ramp failed to taper into its destination deck");
    }
    for (unsigned index=0;index<sections.size();++index) {
        const auto& road=sections[index];
        for (unsigned n=1;n<road.stations.size();++n) {
            const auto& a=road.stations[n-1u];
            const auto& b=road.stations[n];
            for (float side:{-1.f,1.f}) {
                const auto edge=highway.exposedEdge(index,n-1u,a.at(road.edge(a,side)),b.at(road.edge(b,side)));
                float previous=0.f;
                const auto verifySpan=[&](float start,float end,bool protectedSide) {
                    if ((end-start)*(b.distance-a.distance)<.020f) return;
                    const float middle=rf::mix(a.distance,b.distance,(start+end)*.5f);
                    require(highway.hasBarrier(index,middle,side)==protectedSide,
                        "A highway side is unprotected or a wall blocks a welded ramp opening");
                };
                for (const auto& [start,end]:edge) {
                    verifySpan(previous,start,false);
                    verifySpan(start,end,true);
                    previous=end;
                }
                verifySpan(previous,1.f,false);
            }
        }
    }
    require(std::ranges::all_of(surfaceAccess,[](const auto& counts) {
        return std::ranges::all_of(counts,[](unsigned count){return count>=2u;});
    }),"A motorway carriageway lacks frequent surface entrances or exits");
    require(downtownAccess[0]>=4u && downtownAccess[1]>=4u,
        "Downtown is missing additional motorway entries or exits");
    require(newAxisAccess[1][0]>0u && newAxisAccess[1][1]>0u &&
        newAxisAccess[2][0]>0u && newAxisAccess[2][1]>0u,
        "The new surface connections must add both an entry and an exit on M1 and M2");
    require(regionalAccess[0][0]>=4u && regionalAccess[0][1]>=4u &&
        regionalAccess[1][0]>=2u && regionalAccess[1][1]>=2u &&
        regionalAccess[2][0]>=2u && regionalAccess[2][1]>=2u,
        "The Beltway or a cross-city motorway lacks new entrances or exits");
    for (const auto& links:ringLinks) for (const auto& end:links) for (const auto& directions:end)
        require(directions[0]>0u && directions[1]>0u,
            "A cross-city motorway end cannot reach both directions of the Beltway");
    for (const auto& axis:throughTerminal) for (const auto& end:axis)
        require(end[0] && end[1],"An axis terminal is missing a continuous two-way connection");
    for (unsigned from=0;from<connectivity.size();++from) {
        std::vector<bool> reached(connectivity.size());
        std::vector<unsigned> pending{from};
        reached[from]=true;
        for (std::size_t i=0;i<pending.size();++i) for (unsigned to=0;to<reached.size();++to) {
            if (!reached[to] && connectivity[pending[i]][to]) {
                reached[to]=true;
                pending.push_back(to);
            }
        }
        require(pending.size()==reached.size(),"A mainline carriageway cannot reach the rest of the highway network");
    }
    for (unsigned ns:{2u,3u}) for (unsigned ew:{4u,5u})
        require(connectivity[ns][ew] && connectivity[ew][ns],
            "A turn between the cross-city motorways lacks a direct two-lane connector");
    for (unsigned i=0;i<accessTypes.size();++i) {
        require(accessTypes[i]==0xfu,"An interchange does not serve both directions of travel");
        const auto& crossroad=city.streetBetween(accessJunctions[i][0],accessJunctions[i][1]);
        const auto at=crossroad.at(crossroad.length*.5f);
        const auto ground=city.ground(at.x,at.z);
        require(crossroad.outskirts && !crossroad.rampDirection && ground.material.surface==Surface::Asphalt &&
            !highway.contact({at.x,city.elevation(at.x,at.z)+.4f,at.z}),
            "An interchange lacks a two-way surface street beneath the expressway");
    }
    std::array<unsigned,5> raceTypes{};
    for (unsigned i:{0u,1u,2u}) for (float side:{-1.f,1.f}) {
        const auto& road=sections[i];
        const auto station=road.at(road.length()*.31f);
        const auto deck=station.at(side*Highway::laneCenter(1));
        Navigation directions;
        directions.select(city,deck+V3{0,.41f,0},goal);
        require(directions.path().size()>100 && std::abs(directions.path().front().y-deck.y)<.10f &&
            rf::flatDistance(directions.path().back(),goal.position)<.1f &&
            std::ranges::any_of(directions.path(),[&](V3 p) {
                const auto link=highway.contact(p+V3{0,.08f,0},.20f);
                return link && !sections[link->section].mainline() && !sections[link->section].entrance;
            }),"Route guidance did not leave the highway deck through an exit ramp");
        const auto heading=rf::cross(station.right,V3{0,1,0})*Highway::travelSign(side);
        require(rf::dot(directions.path()[2]-directions.path().front(),heading)>0.f,
            "Highway routing heads against right-hand traffic");
    }
    const auto beltwayEntry=std::ranges::find_if(sections,[](const HighwaySection& road) {
        return !road.mainline() && !road.connector() && road.mergeHighway==0 && road.entrance;
    });
    require(beltwayEntry!=sections.end(),"A Beltway entrance is missing");
    const auto& entry=*beltwayEntry;
    auto approach=city.streets()[entry.street].at(entry.approach*.54f);
    approach.y=city.elevation(approach.x,approach.z)+.35f;
    Navigation fromApproach;
    fromApproach.select(city,approach,goal);
    require(std::ranges::any_of(fromApproach.path(),[&](V3 p) {
        const auto link=highway.contact(p+V3{0,.08f,0},.20f);
        return link && link->section==0u && std::abs(p.y-link->height)<.15f;
    }),
        "One-way entrance guidance did not join the beltway");
    std::cout<<streets.size()<<" streets, "<<served<<'/'<<blocks<<" interior blocks served, "
        <<obliqueJunctions<<'/'<<plannedJunctions<<" oblique new intersections, "
        <<entries<<" surface entries and "<<exits<<" exits with speed-change lanes, "
        <<openings.size()<<" median openings verified\n";
    std::array<unsigned,4> regionalEvents{}, newOuterEvents{};
    unsigned motorwayEvents=0,mixedEvents=0;
    const auto& waypoints=world.waypoints();
    const auto airport=std::ranges::find(waypoints,std::optional{DestinationKind::Airport},&Waypoint::destination);
    require(airport!=waypoints.end(),"The map lost the airport waypoint");
    const auto originalPins=std::span(waypoints).first(static_cast<std::size_t>(airport-waypoints.begin()));
    constexpr unsigned previousVenues=unsigned(Venue::NorthwoodCircuit);
    constexpr unsigned firstAirportVenue=unsigned(Venue::RunwayTwelveSprint);
    const auto airportEvents=std::ranges::find(waypoints,std::optional{Venue::RunwayTwelveSprint},&Waypoint::event);
    constexpr auto newFuelCount=CityLayout::previousFuelCount-CityLayout::publishedFuelCount;
    require(airportEvents!=waypoints.end(),"Airport races have no map entries");
    const auto earlierPins=std::span(waypoints).first(std::size_t(airportEvents-waypoints.begin()));
    const auto tailPins=earlierPins.last(firstAirportVenue-previousVenues+newFuelCount);
    const auto outerPins=tailPins.first(firstAirportVenue-previousVenues);
    require(std::ranges::all_of(tailPins.last(newFuelCount),&Waypoint::fuel),
        "A new fuel stop displaced a previously published waypoint");
    std::array<unsigned,20> classCoverage{};
    for (unsigned id=0;id<venueCount;++id) {
        const auto venue=Venue(id);
        const auto& track=world.track(venue);
        const auto& info=trackInfo(venue);
        require(info.minimumClass>=1u && info.maximumClass<=classCoverage.size() &&
            info.minimumClass<=info.maximumClass &&
            (info.minimumClass>1u || info.maximumClass<classCoverage.size()),
            "An event has no numbered class restriction");
        for (auto number=info.minimumClass;number<=info.maximumClass;++number)
            ++classCoverage[number-1u];
        if (id<4u) continue;
        ++raceTypes[unsigned(info.type)];
        require(world.nearbyEvent(world.event(venue).position)==venue,"An added race shares an unusable entry marker");
        require(info.classes && info.classes!=0xfu,"An event was left without a class restriction");
        if (track.motorway()) {
            unsigned motorway=0,surface=0;
            for (float distance=0.f;distance<track.length();distance+=10.f) {
                const auto point=track.at(distance);
                const auto deck=highway.contact(point.position+V3{0,.23f,0},.20f);
                if (deck && std::abs(deck->height-point.position.y)<.22f) {
                    if (sections[deck->section].mainline()) {
                        const float direction=Highway::travelSign(std::copysign(1.f,deck->offset));
                        require(rf::dot(point.tangent,deck->direction)*direction>.78f,
                            "A motorway race is against traffic or cuts across carriageways");
                        ++motorway;
                    }
                } else if (city.paving(point.position.x,point.position.z).road<.15f) ++surface;
                else throw std::runtime_error(std::string(info.name)+" leaves the road");
            }
            require(motorway>30u && (track.mixedCourse()?surface>=7u:surface==0u),
                "A motorway event lost the motorway or its mixed route");
            if (track.mixedCourse()) ++mixedEvents;
            else ++motorwayEvents;
        } else if (northstarRace(venue)) {
            require(track.closed() && track.length()>1900.f && track.gateCount()>=24 &&
                    rf::distance(track.at(0.f).position,northstar::origin+V3{56,0,260})<.03f,
                    "Northstar course lost its timing line or checkpoints");
            for (float distance=0;distance<track.length();distance+=2.f)
                for (float offset:{-5.9f,0.f,5.9f}) {
                    const auto p=track.lane(distance,offset);
                    require(city.ground(p.x,p.z).material.surface==Surface::Asphalt &&
                            std::abs(p.y-northstar::origin.y-northstar::bankRise(p))<.06f,"Northstar lane leaves the asphalt");
                }
            const RacingLine line(track,carSpec(productionCar));
            float widest=0.f;
            for (float s=0.f;s<track.length();s+=3.f) {
                const auto point=line.at(s);
                widest=std::max(widest,std::abs(point.offset));
                require(northstar::pavementEdge(point.position)<-1.f,"Race line leads into a kerb");
            }
            if (venue!=Venue::NorthstarOval) require(widest>.5f,"Racing line treated the circuit as unpaved");
            Progress lap;
            lap.relocate(track,track.at(-1.f).position);
            for (float s=0.f;s<track.length()+3.f;s+=1.2f)
                lap.update(track,track.at(s).position,1.f+s/24.f,1u,.05f);
            require(lap.finish>0 && lap.completion(track,1)==1.f,"Northstar lap failed timing gates");
            Progress stop;
            stop.relocate(track,track.at(-1.f).position);
            const auto& pit=northstar::path(northstar::Route::Pit);
            const auto entry=track.project(pit.front()).s;
            for (float s=0.f;s<entry;s+=1.2f)
                stop.update(track,track.at(s).position,1.f+s/24.f,1u,.05f);
            float when=1.f+entry/24.f;
            for (auto p:pit) {
                when+=.15f;
                stop.update(track,p,when,1u,.15f);
            }
            require(stop.finish>0.f && stop.passed==track.gateCount()+1,
                    "A legal pit-lane lap lost a timing checkpoint");
        } else if (venue>=Venue::HighridgeCircuit && !airportRace(venue)) {
            const auto& event=world.event(venue);
            const auto position=event.position;
            const unsigned district=std::abs(position.x)>std::abs(position.z)?
                unsigned(position.x>0.f):2u+unsigned(position.z>0.f);
            ++regionalEvents[district];
            if (venue>=Venue::CrownPasturesCircuit && id<previousVenues) {
                ++newOuterEvents[district];
                const auto& pin=originalPins[originalPins.size()-(previousVenues-id)];
                require(!city.insideBeltway(position) && pin.event==venue &&
                    rf::flatDistance(pin.position,position)<OpenWorld::eventRadius,
                    "A new race start is inside the Beltway or displaced a saved map waypoint");
            }
            if (id>=previousVenues) require(outerPins[id-previousVenues].event==venue && !city.insideBeltway(position),
                "An outskirts event replaced a prior waypoint or starts inside the Beltway");
            require(std::ranges::any_of(world.waypoints(),[venue](const Waypoint& pin) { return pin.event==venue; }) &&
                track.length()>1100.f && track.halfWidth()>=5.6f,
                "A regional event has no navigable entry marker or its course is too narrow");
            for (float distance=-32.f;distance<track.length();distance+=4.f) {
                for (float lateral:{-4.f,0.f,4.f}) {
                    const auto point=track.lane(distance,lateral);
                    require(city.paving(point.x,point.z).road<-.10f &&
                        (!city.waterAt(point.x,point.z) || city.waterCrossing(point.x,point.z)) &&
                        !highway.contact(point,.4f),
                        "A suburban course leaves the surface road or its paved grid");
                }
            }
        }
        if (!track.closed()) {
            require(trackInfo(venue).laps==1 && rf::flatDistance(track.at(0.f).position,track.at(track.length()).position)>30.f,
                "Point-to-point event wraps onto its start");
            Progress progress;
            progress.relocate(track,track.at(-1.f).position);
            for (float distance=0.f;distance<track.length()+3.f;distance+=1.21f)
                progress.update(track,track.at(distance).position,1.f+distance/20.f,1u,.06f);
            require(progress.finish>0 && progress.completion(track,1)==1.f,"Point-to-point timing did not recognize the finish");
        }
    }
    require(raceTypes==std::array<unsigned,5>{22u,17u,3u,8u,2u} && motorwayEvents==6u && mixedEvents==4u &&
        std::ranges::all_of(regionalEvents,[](unsigned count) { return count>=4u; }) &&
        newOuterEvents==std::array<unsigned,4>{2u,2u,2u,2u} &&
        std::ranges::all_of(classCoverage,[](unsigned count) { return count>0u; }),
        "Race routes must cover every district, event format and numbered class");
    require(std::abs(world.track(Venue::QuarterMile).length()-402.336f)<.06f &&
        std::abs(world.track(Venue::HalfMile).length()-804.672f)<.06f,"Dragway distance calibration changed");
    const unsigned classCount=performanceClassCount;
    for (unsigned i=0;i<classCount;++i) {
        const auto division=PerformanceClass(i);
        const auto tune=divisionTune(division);
        auto maps=tune;
        maps.power=2;
        maps.efficiency=0;
        maps.aero=2;
        require(performanceClass(CarClass::Boss302,maps)==performanceClass(CarClass::Boss302,tune),
            "A setup adjustment changed the installed performance class");
        for (const auto venue:championshipCourses(CarClass::Boss302,tune))
            require(raceAllows(venue,careerCarRating(CarClass::Boss302,tune).raceClass),"A championship round rejects the entered class");
    }
    Career profile;
    std::vector<CarClass> stock;
    const auto performance=[](CarClass model) { return careerCarRating(model).performanceScore; };
    require(std::ranges::is_sorted(carsByPerformance(),{},performance),
        "The garage does not order cars by their factory performance score");
    for (const auto tier:{DealerTier::Budget,DealerTier::Mainstream,DealerTier::Premium,DealerTier::Exotic}) {
        const auto offered=dealerStock(tier);
        require(!offered.empty() && std::ranges::is_sorted(offered,{},performance),
            "The dealer lineup is empty or out of performance order");
        stock.insert(stock.end(),offered.begin(),offered.end());
    }
    std::sort(stock.begin(),stock.end());
    auto expected=playableCars;
    std::sort(expected.begin(),expected.end());
    require(std::ranges::equal(stock,expected),"A dealership omitted a playable model or listed a retired car");
    const auto balance=profile.funds();
    require(profile.purchase(careerStarterCar) && !profile.purchase(CarClass::Boss302) &&
        profile.garage()==std::vector{careerStarterCar} && profile.funds()==balance,
        "The showroom charged for the starter car or offered a retired model");
    const auto price=carPrice(CarClass::QuarryRs);
    for (unsigned race=0;race<8u && profile.funds()<price;++race)
        profile.finish(Venue::River,{PerformanceClass::Street,DriverSkill::Rookie},0);
    const auto earned=profile.funds();
    require(profile.purchase(CarClass::QuarryRs) && profile.active()==CarClass::QuarryRs &&
        profile.funds()==earned-price,"Imported car purchase did not update the active car");
    std::stringstream twoCars;
    profile.write(twoCars);
    const auto reloaded=Career::read(twoCars);
    require(reloaded.active()==CarClass::QuarryRs && reloaded.garage()==std::vector{careerStarterCar,CarClass::QuarryRs} &&
        reloaded.funds()==profile.funds(), "Career save lost the imported vehicle or its purchase price");

}

void riverAndAirport() {
    const auto& city=cityLayout();
    const auto& bounds=city.bounds();
    const auto& river=city.river();
    require(river.front().position.z>bounds.hi.z+490.f && river.back().position.z<bounds.lo.z-490.f,
        "The river ends inside the playable map or its terrain skirt");
    for (const float z:{bounds.hi.z+145.f,bounds.hi.z,bounds.lo.z,bounds.lo.z-145.f}) {
        const auto station=std::ranges::find_if(river,[&](const auto& current) { return current.position.z<=z; });
        require(station!=river.begin() && station!=river.end(),"The river misses a map boundary");
        const auto p=(station-1)->position,q=station->position;
        const float x=rf::mix(p.x,q.x,(z-p.z)/(q.z-p.z));
        require(city.waterAt(x,z) && city.waterDistance(x,z)<-19.f &&
            city.landElevation(x,z)<CityLayout::waterLevel-2.f,"The river fails to carve the terrain at a map edge");
        require(!city.waterAt(x+72.f,z),"A river bank is wider than its visible water surface");
    }
    const auto airportCenter=airport::worldOrigin;
    require(city.bounds().hi.x==4536.f && city.bounds().hi.z==4536.f &&
        city.bounds().lo.x==-4536.f && city.bounds().lo.z==-4536.f,"The drivable map radius did not increase by 20 percent");
    const auto rotated=airport::worldDirection({1.f,0.f,0.f});
    require(std::abs(rotated.z+.5f)<.0001f && rotated.x>.86f,"The airport is rotated away from its 30 degree alignment");
    for (const auto corner:airport::worldOutline)
        require(corner.x<city.bounds().hi.x-30.f && corner.z<city.bounds().hi.z-30.f,
            "The airport crosses the map's northeast boundary");
    require(city.landUse(airportCenter)==LandUse::Airport && city.occupiesService(airportCenter) &&
        city.landUse(airportCenter+V3{0,0,-1400})!=LandUse::Airport,"The airport zoning leaks outside the site");
    for (const auto& section:city.highway().sections()) {
        for (const auto& station:section.stations) {
            require(!airport::contains(station.center,42.f),"A motorway conflicts with the airport");
        }
    }
    for (const auto& street:city.streets()) {
        if (street.access!=CityStreet::AirportAccess::Public) continue;
        const auto count=std::max(1u,static_cast<unsigned>(std::ceil(street.length/8.f)));
        for (unsigned i=0;i<count;++i) {
            const auto p=street.at(street.length*float(i)/float(count));
            const auto q=street.at(street.length*float(i+1u)/float(count));
            if (!street.airportAccess)
                require(!airport::siteIntersects(p,q,street.halfWidth+street.sidewalk),
                    "A neighborhood road crosses the reserved airport grounds");
            require(airport::vehicleAccess(p,false) && airport::vehicleAccess(q,false),
                "A public road crosses the controlled airport");
        }
    }
    const auto terminal=airport::toWorld(airport::arrival);
    const auto dropoff=airport::toWorld({1670,0,airport::terminalDropoffZ});
    const auto dock=airport::toWorld({3025,0,2692});
    const auto airside=airport::toWorld(airport::runways.front().pavement.center());
    require(!airport::vehicleAccess(terminal,true) && !airport::vehicleAccess(terminal,false) &&
        airport::vehicleAccess(dropoff,true) && !airport::vehicleAccess(dropoff,false) &&
        airport::vehicleAccess(dock,true) && !airport::vehicleAccess(dock,false) &&
        !airport::vehicleAccess(airside,true) && !airport::vehicleAccess(airside,false),
        "Airport vehicle permissions disagree with the terminal or runway boundary");
    for (const auto& road:city.streets()) {
        if (!road.airportAccess) continue;
        for (float station=0.f;station<=road.length;station+=4.f)
            for (float side:{-1.f,0.f,1.f}) {
                const auto local=airport::toLocal(road.at(station,side*road.halfWidth));
                require(!airport::passengerPrecinct.contains(local),
                    "A drivable airport road overlaps the pedestrian terminal precinct");
                require(!airport::aviationGallery.contains(local,3.f) &&
                    rf::flatDistance(local,airport::compassPlaza)>17.25f,
                    "A public airport road cuts through a landmark");
            }
    }
    const auto indentedCorner=airport::toWorld({1127,0,2260});
    require(!airport::contains(indentedCorner) && airport::contains(indentedCorner,airport::residentialSetback),
        "The visible airport footprint lacks a setback around its contour");
    for (const auto& runway:airport::runways) {
        const auto rectangle=runway.pavement;
        require(rectangle.width()>2100.f && rectangle.depth()>=45.f,"An airport runway lacks a full-width strip");
        for (float x=rectangle.west+8.f;x<rectangle.east;x+=33.f) {
            const auto world=airport::toWorld({x,0.f,rectangle.center().z});
            require(city.roadClearance(world)>18.f && !city.waterAt(world.x,world.z) &&
                    city.ground(world.x,world.z).material.surface==Surface::Asphalt &&
                    std::abs(city.elevation(world.x,world.z)-airport::grade)<.005f,
                "The runway surface has the wrong grade, grip or clearance");
        }
    }

    const OpenWorld world;
    const auto entry=std::ranges::find(world.waypoints(),std::optional{DestinationKind::Airport},&Waypoint::destination);
    require(entry!=world.waypoints().end() && city.streets()[entry->road.street].airportAccess &&
        !airport::contains(entry->position),"The airport has no public approach waypoint");
    const auto& target=*entry;
    Navigation navigation;
    const auto& home=city.facility(Facility::Safehouse);
    navigation.select(city,city.roadPosition(home.approach),target);
    require(!navigation.unavailable() && navigation.plannedPath().size()>12u &&
        rf::flatDistance(navigation.plannedPath().back(),target.position)<12.f &&
        std::ranges::all_of(navigation.plannedPath(),[](V3 point){return airport::vehicleAccess(point,false);}),
        "The public airport route fails to arrive outside the controlled property");
    for (const auto& garage:airport::garages) {
        const auto frontage=airport::toWorld({garage.throat.center().x,0,airport::publicParkingZ});
        const auto publicRoad=city.nearestRoad(frontage,true);
        require(rf::flatDistance(frontage,city.roadPosition(publicRoad))<2.f &&
            airport::vehicleAccess(airport::toWorld(garage.building.center()),false) &&
            airport::parkingDriveWeight(airport::toWorld(garage.throat.center()))>.95f,
            "An airport car park is disconnected from the public road");
    }
    for (const auto& business:airport::businesses) {
        const auto front=airport::toWorld({business.building.center().x,0,business.building.north});
        const auto publicRoad=city.nearestRoad(front,true);
        require(airport::contains(front) && airport::vehicleAccess(front,false) &&
            rf::flatDistance(front,city.roadPosition(publicRoad))<40.f,
            "An airport business has no public frontage");
        if (business.hasDriveThrough()) {
            const auto& lane=city.streets()[publicRoad.street];
            require(lane.name==business.name && lane.travelDirection()==1 && lane.length>60.f &&
                std::abs(airport::toLocal(lane.at(lane.length*.5f)).z-airport::hotelDriveZ)<.02f,
                "A hotel has no separate one-way drop-off lane");
            auto route=world.roadWaypoint(lane.at(lane.length*.6f));
            navigation.select(city,target.position,route);
            require(!navigation.unavailable(),"A hotel drop-off lane is unreachable");
        }
    }
    const auto& eventLane=city.streets()[city.airportEventLane()];
    require(eventLane.oneWay==1 && eventLane.name==airport::raceCheckInRoad &&
        eventLane.access==CityStreet::AirportAccess::Public,"The airport events lack a dedicated public check-in lane");
    for (const auto label:{airport::galleryName,airport::plazaName}) {
        const auto pin=std::ranges::find(world.waypoints(),label,&Waypoint::name);
        require(pin!=world.waypoints().end() && pin->destination==DestinationKind::Airport &&
            airport::vehicleAccess(pin->position,false),"An airport landmark lacks public access");
        navigation.select(city,target.position,*pin);
        require(!navigation.unavailable(),"The airport landmark is unreachable");
    }
    for (const auto venue:{Venue::RunwayTwelveSprint,Venue::RunwayThirtyDrag,Venue::TowerCircuit}) {
        const auto& course=world.track(venue);
        const auto& checkIn=world.event(venue);
        const auto pin=std::ranges::find(world.waypoints(),std::optional{venue},&Waypoint::event);
        require(pin!=world.waypoints().end() && pin->road.street==city.airportEventLane() &&
            rf::flatDistance(checkIn.position,eventLane.at(eventLane.project(checkIn.position).along))<.04f &&
            airport::vehicleAccess(checkIn.position,false),"An airport race check-in is on a through carriageway");
        navigation.select(city,target.position,*pin);
        require(!navigation.unavailable(),"The airport check-in cannot be reached by public road");
        for (float station=-34.f;station<course.length()+(course.closed()?0.f:120.f);station+=2.8f) {
            for (float edge:{-course.halfWidth(),0.f,course.halfWidth()})
                require(airport::pavementAt(course.lane(station,edge))==airport::Pavement::Asphalt,
                    "A closed airport course leaves the paved runway or taxiway");
        }
        Race eventRace(venue,careerStarterCar,{},1u,initialGrid());
        require(eventRace.traffic().empty() && std::ranges::all_of(eventRace.airTraffic().planes(),[](const auto& aircraft) {
            return aircraft.phase==airport::FlightPhase::Docked;
        }),"Civil traffic occupies a closed airfield course");
        for (const auto& entrant:eventRace.racers)
            require(airport::pavementAt(entrant.vehicle.state.position)==airport::Pavement::Asphalt &&
                !airport::vehicleAccess(entrant.vehicle.state.position,true),
                "An airport starting grid is outside the closed apron and runways");
    }
    require(std::abs(world.track(Venue::RunwayThirtyDrag).length()-804.672f)<.01f,
        "The airport half mile has the wrong timing distance");
    const auto fuel=std::ranges::find(city.fuelSites(),"Airport Parkway Fuel",&FuelSite::name);
    require(fuel!=city.fuelSites().end() && !airport::contains(fuel->forecourt) &&
        rf::flatDistance(fuel->forecourt,airport::parkwayEnd)<500.f,
        "The public parkway has no nearby airport fuel stop");
    const auto fuelWaypoint=std::ranges::find(world.waypoints(),fuel->name,&Waypoint::name);
    require(fuelWaypoint!=world.waypoints().end(),"The airport fuel stop has no waypoint");
    const auto& fuelRoad=city.streets()[fuel->approach.street];
    const bool oppositeDirection=fuel->streetSide<0.f;
    auto oppositeLane=fuelRoad.at(fuel->approach.along,fuelRoad.laneCenter(oppositeDirection,0u));
    oppositeLane.y=city.elevation(oppositeLane.x,oppositeLane.z);
    navigation.select(city,oppositeLane,*fuelWaypoint);
    require(fuelRoad.airportExpress && !navigation.unavailable() && navigation.remaining()>180.f &&
        rf::flatDistance(navigation.plannedPath().back(),fuel->bay())<.2f,
        "Guidance crosses the airport parkway median when routing from the opposite carriageway");
    const auto returnFuel=std::ranges::find(city.fuelSites(),"Airport Parkway Return Fuel",&FuelSite::name);
    require(returnFuel!=city.fuelSites().end() && returnFuel->streetSide*fuel->streetSide<0.f &&
        city.streets()[returnFuel->approach.street].airportExpress,"The M3 lacks one fuel station per carriageway");
    const auto returnPin=std::ranges::find(world.waypoints(),returnFuel->name,&Waypoint::name);
    require(returnPin!=world.waypoints().end(),"The return carriageway fuel station has no map entry");
    navigation.select(city,oppositeLane,*returnPin);
    require(!navigation.unavailable() && rf::flatDistance(navigation.plannedPath().back(),returnFuel->bay())<.2f,
        "The second M3 fuel station is unreachable");
    require(city.roundabouts().size()>=2u,"The two airport approaches lack public turnarounds");

    const auto arms=airport::entryBarriers();
    for (const auto& gate:arms)
        require(gate.hinge.y+gate.length+airport::boomHalfExtent(gate).y<airport::grade+airport::checkpointClearance,
            "The raised gate boom clips the overhead structure");
    const auto& arm=arms[0];
    const V3 probe=arm.center(0.f);
    require(streetSpeedLimitKph(city,probe)==15u && streetSpeedLimitKph(city,airport::toWorld(airport::arrival))==30u,
        "Airport traffic fails to slow for the checkpoint and terminal approaches");
    require(rf::dot(rf::transformVector(rf::compose({},arm.rotation(1.f)),{0.f,0.f,1.f}),arm.axis(1.f))>.9999f &&
        arm.requestsAccess(probe-arm.approach*18.f,4.4f,0.f) &&
        !arm.requestsAccess(probe-arm.approach*18.f,26.f,0.f),
        "The checkpoint admits speeding cars or renders a mismatched physical boom");
    auto start=probe-arm.approach*14.f;
    start.y=city.elevation(start.x,start.z);
    Race race(world,careerStarterCar,{},start,arm.approach);
    WorldArt art;
    art.airportBoom={1u};
    race.addCityScenery(art);
    const auto struck=[&] { return race.world().rayCast(probe-arm.approach*.75f,probe+arm.approach*.75f); };
    require(bool(struck()),"The lowered checkpoint boom is missing its collision body");
    constexpr float step=1.f/120.f;
    Control brake;
    brake.brake=1.f;
    for (unsigned i=0;i<125u;++i) race.tick(step,brake);
    require(race.gateLift(0,1.f)>.95f && !struck(),
        "The checkpoint did not admit the player at the posted approach speed");
    const auto clear=city.roadPosition(city.airportArrival());
    race.racers.front().vehicle.place(race.world(),clear,{1,0,0});
    for (unsigned i=0;i<480u;++i) race.tick(step,brake);
    require(race.gateLift(0,1.f)<.03f && struck(),"The checkpoint fails to close after a vehicle clears it");
    auto& player=race.racers.front().vehicle;
    // The circuit shares the kinematic boom but has no airport roadblock.
    for (unsigned lane=0;lane<northstar::entryArms.size();++lane) {
        const auto& arm=northstar::entryArms[lane];
        const unsigned id=airport::entryBarrierCount+lane;
        const auto center=arm.center(0.f);
        const auto obstructed=[&] { return race.world().rayCast(center-arm.approach*.42f,center+arm.approach*.42f); };
        require(race.gateLift(id,1.f)==0.f && obstructed(),"Northstar barrier has no closed collision body");
        require(!northstar::gateSensor(arm,center-arm.approach*30.f,{}) &&
            northstar::gateSensor(arm,center-arm.approach*30.f,arm.approach*34.f) &&
            !northstar::gateSensor(arm,center+arm.arm*7.f,{}),
            "Checkpoint detector ignored speed or triggered the other lane");
        V3 approach=center-arm.approach*14.f;
        approach.y=city.elevation(approach.x,approach.z);
        player.place(race.world(),approach,arm.approach);
        for (unsigned i=0;i<122u;++i) race.tick(step,brake);
        require(race.gateLift(id,1.f)>.99f && !obstructed() &&
            race.gateLift(airport::entryBarrierCount+1u-lane,1.f)==0.f,"Northstar did not open the correct lane");
        auto wait=center;
        wait.y=city.elevation(wait.x,wait.z);
        player.place(race.world(),wait,arm.approach);
        for (unsigned i=0;i<251u;++i) race.tick(step,brake);
        require(race.gateLift(id,1.f)>.99f,"Northstar arm descended on a waiting vehicle");
        player.place(race.world(),clear,{1,0,0});
        for (unsigned i=0;i<430u;++i) race.tick(step,brake);
        require(race.gateLift(id,1.f)<.01f && obstructed(),"Northstar arm did not close and restore collision");
    }
    const auto towardTerminal=airport::worldDirection({0,0,1});
    auto nearPlaza=airport::toWorld({1740,airport::grade,airport::passengerPrecinct.south-.80f});
    nearPlaza.y=city.elevation(nearPlaza.x,nearPlaza.z);
    player.place(race.world(),nearPlaza,towardTerminal);
    auto attempt=player.state;
    attempt.velocity=towardTerminal*21.f;
    player.restoreMotion(race.world(),attempt);
    for (unsigned i=0;i<30u;++i) {
        race.tick(step,{});
        require(airport::vehicleAccess(player.state.position,true),
            "The player car can cross into the closed terminal precinct");
    }
    require(airport::toLocal(player.state.position).z>airport::passengerPrecinct.south-2.f,
        "Crossing the pedestrian boundary reset the player away from the terminal");

    const airport::Lamp first{{},airport::LampType::Approach,0},second{{},airport::LampType::Approach,1};
    const airport::Lamp edge{{},airport::LampType::Edge,0};
    require(airport::lampPulse(first,1.8)>.90f && airport::lampPulse(second,1.8)<.2f &&
        airport::lampPulse(second,1.896)>.90f && airport::lampPulse(edge,1.896)==1.f,
        "Runway approach flashes are not sequenced independently of steady edge lights");
}

void airportForkClearance() {
    const auto& city=cityLayout();
    const auto& roads=city.streets();
    unsigned checked=0,frontageTurns=0;
    for (unsigned id=0;id<city.junctions().size();++id) {
        const auto& node=city.junctions()[id];
        if (!node.motorwayFork && std::ranges::none_of(node.streets,[&](unsigned street) {
            const auto& arm=roads[street];
            return arm.airportExpress || arm.name==northstar::loop || arm.name==northstar::parkway ||
                arm.name=="Airport Perimeter Road" || arm.name=="Airport South Bypass" ||
                arm.name=="Airport West Bypass" || arm.name=="Hazelfield Lane" ||
                arm.name=="North Boundary Road" || arm.name=="East Market Road";
        })) continue;
        const float gap=airport::medianSetback(city,node);
        if (node.motorwayFork)
            require(gap>=airport::forkTrim(node)+3.f,"The M3 divider occupies a flyover turning area");
        for (const auto a:node.streets) for (const auto b:node.streets) {
            const auto& in=roads[a];
            const auto& out=roads[b];
            if (a==b || in.rampDirection>0 || out.rampDirection<0 ||
                in.access!=CityStreet::AirportAccess::Public || out.access!=CityStreet::AirportAccess::Public) continue;
            const bool arriving=in.junctions[1]==id,leaving=out.junctions[0]==id;
            // Direct ramp-to-terminal and terminal-to-ramp movements, plus
            // both directions through the junction. Exclude U-turns.
            if (node.motorwayFork && ((in.rampDirection<0 || arriving)!=(out.airportExpress && leaving))) continue;
            const float before=node.motorwayFork?72.f:std::min(57.f,in.length*.68f);
            const float after=node.motorwayFork?72.f:std::min(57.f,out.length*.68f);
            const auto start=in.at(arriving?in.length-before:before,in.laneCenter(arriving,0));
            const float distance=leaving?after:out.length-after;
            const auto end=out.at(distance,out.laneCenter(leaving,0));
            Navigation route;
            route.select(city,start,Waypoint{out.name,{b,distance},end});
            const auto path=route.plannedPath();
            if (node.motorwayFork) {
                require(!route.unavailable() && path.size()>20 && route.remaining()<190.f &&
                    rf::flatDistance(path.back(),end)<1.f,"An M3 fork connection is missing or takes a detour");
                ++checked;
            } else {
                require(!route.unavailable() && path.size()>3 && route.remaining()<before+after+25.f &&
                    rf::flatDistance(path.back(),end)<3.f,"A local frontage turn is missing or takes a detour");
                ++frontageTurns;
            }
            // Test a 5.4 x 2.24 m vehicle along each actual navigation curve.
            // Sample the concrete starting at the same setback as its colliders.
            for (const auto arm:node.streets) {
                const auto& divider=roads[arm];
                if (!divider.airportExpress) continue;
                for (float d=gap;d<55.f;d+=.25f) {
                    const auto median=divider.at(divider.junctions[0]==id?d:divider.length-d);
                    for (std::size_t k=1;k+1<path.size();++k) {
                        auto direction=path[k+1]-path[k-1];
                        direction.y=0.f;
                        const auto along=rf::normalized(direction);
                        const auto offset=median-path[k];
                        require(std::abs(rf::dot(offset,along))>3.1f ||
                            std::abs(rf::dot(offset,rf::cross(along,{0,1,0})))>1.40f,
                            "A vehicle following the airport route overlaps a solid lane separator");
                    }
                }
            }
        }
    }
    require(frontageTurns>=128u,"The airport or motor park frontage lost a public connection");
    require(checked==6u,"Airport fork coverage lost a turn or through movement");
}
void airportFlightsAndParkway() {
    const auto& city=cityLayout();
    const auto& highway=city.highway();
    constexpr unsigned noRamp=~0u;
    std::array<unsigned,2> entrances{noRamp,noRamp},exits{noRamp,noRamp};
    const auto& ring=highway.sections().front();
    for (const auto& road:highway.sections()) {
        if (road.interchange!=airport::interchange) continue;
        auto& connection=(road.entrance?entrances:exits)[road.mergeSide>0.f];
        require(connection==noRamp,"The airport interchange duplicates a movement");
        connection=unsigned(&road-highway.sections().data());
        require(!road.mainline() && !road.connector() && road.mergeHighway==0u &&
            city.streets()[road.street].airportAccess,"The airport slip road does not connect to the Beltway");
        const auto foot=road.stations.front().center;
        require(std::abs(city.elevation(foot.x,foot.z)-foot.y)<.13f,
            "An airport motorway slip street has a discontinuous approach");
        const auto merge=road.stations.back().center;
        require(std::abs(ring.at(road.mergeDistance).center.y-merge.y)<.08f,
            "An airport motorway slip street has a raised merge");
        require(road.length()<1.22f*rf::flatDistance(foot,merge),"An airport slip road loops before merging");
    }
    using namespace route_detail;
    const auto usesRamp=[](std::span<const RoadLeg> route,unsigned index) {
        return std::ranges::any_of(route,[=](const RoadLeg& leg) {
            return leg.surface==RouteSurface::Ramp && leg.section==index;
        });
    };
    std::array<unsigned,2> forks{};
    for (const float side:{-1.f,1.f}) {
        const auto direction=Highway::travelSign(side);
        const auto index=unsigned(side>0.f);
        const auto entrance=entrances[index],exit=exits[index];
        require(entrance!=noRamp && exit!=noRamp,"Airport Parkway lost a Beltway entry or exit direction");
        const auto& ontoRing=highway.sections()[entrance];
        const auto& fromRing=highway.sections()[exit];
        const auto fork=city.streets()[ontoRing.street].junctions[0];
        forks[index]=fork;
        require(city.junctions()[fork].motorwayFork && city.streets()[fromRing.street].junctions[0]==fork,
            "An M3 entry and exit do not share their expressway junction");
        const auto deck=ring.atRouteDistance(fromRing.mergeDistance-130.f*direction);
        const auto towardAirport=fastestRoute(city,{}, {city.airportArrival(),1}, HighwayContact{
            .height=deck.center.y,.distance=deck.distance,.offset=side*Highway::laneCenter(2),.section=0u});
        // The new M3 can beat the parkway. Check both the fastest itinerary
        // to the terminal and the original signed exit to its own ramp foot.
        const auto terminalExit=std::ranges::any_of(towardAirport,[&](const RoadLeg& leg) {
            if (leg.surface!=RouteSurface::Ramp) return false;
            const auto& slip=highway.sections()[leg.section];
            return slip.interchange==50u && !slip.entrance && !slip.connector();
        });
        require((usesRamp(towardAirport,exit) || terminalExit) && !usesRamp(towardAirport,exits[1u-index]) &&
            towardAirport.back().surface==RouteSurface::Street && towardAirport.back().section==city.airportArrival().street,
            "Guidance to the airport misses both signed terminal approaches");
        const auto direct=fastestRoute(city,{},{{fromRing.street,city.streets()[fromRing.street].length*.6f},-1},
            HighwayContact{.height=deck.center.y,.distance=deck.distance,.offset=side*Highway::laneCenter(2),.section=0u});
        require(usesRamp(direct,exit) && !usesRamp(direct,exits[1u-index]),"Direct M40 airport exit is inaccessible");
        const auto nextExit=std::ranges::min_element(highway.sections(),{},[&](const HighwaySection& road) {
            if (road.mainline() || road.connector() || road.entrance || road.mergeHighway ||
                road.mergeSide!=side || road.interchange==airport::interchange)
                return std::numeric_limits<float>::max();
            return ring.station(direction*(road.mergeDistance-ontoRing.mergeDistance));
        });
        const auto towardRing=fastestRoute(city,{city.airportArrival(),-1},
            {{nextExit->street,city.streets()[nextExit->street].length*.6f},-1},std::nullopt);
        require(usesRamp(towardRing,entrance) && !usesRamp(towardRing,entrances[1u-index]),
            "Guidance from the airport skips the direct entry for the requested carriageway");
    }
    require(forks[0]!=forks[1] && city.junctions()[forks[0]].streets.size()==3u &&
        city.junctions()[forks[1]].streets.size()==4u,"The airport forks overlap or block through lanes");
    float parkwayLength=0.f;
    RoadPoint postedCheck{};
    for (const auto& road:city.streets()) if (road.airportExpress) {
        parkwayLength+=road.length;
        const auto id=unsigned(&road-city.streets().data());
        if (road.junctions[0]==forks[0]) {
            require(road.heading(0.f,true).z>.995f && road.curved(),"The M3 fork does not approach both slips tangentially");
            postedCheck={id,road.length*.83f};
        }
        require(road.lanesPerDirection()==3u,"Airport Parkway lost a through lane");
        for (const bool first:{false,true}) {
            const auto& node=city.junctions()[road.junctions[first?0u:1u]];
            if (node.streets.size()==2u || node.motorwayFork) {
                const auto& mark=city.roadMarkings(id,first);
                require(!mark.signalled && mark.crossing==0.f && mark.stop==0.f,
                    "An airport parkway through lane has a signal or stop line");
            }
        }
    }
    require(parkwayLength>1000.f && streetSpeedLimitKph(city,city.roadPosition(postedCheck))==90u,
        "Airport Parkway has no continuous expressway section");

    constexpr auto count=airport::stands.size();
    std::array<unsigned,8> phases{};
    std::array<bool,count> docked{};
    std::array<bool,airport::runways.size()> usedRunways{};
    const auto checkSchedule=[&](unsigned seed) {
        auto last=airport::AirTrafficFrame{};
        constexpr float step=.25f;
        for (double seconds=0.;seconds<4500.;seconds+=step) {
            const auto frame=airport::airTraffic(seconds,seed);
            unsigned occupied=0,groundMovements=0;
            for (const auto& plane:frame.planes()) {
                const auto flag=1u<<plane.stand;
                const auto code=plane.callsign();
                require(!(occupied&flag) && code.starts_with("GL") &&
                    std::ranges::all_of(code.substr(2),[](char digit) { return digit>='0' && digit<='9'; }),
                    "A gate has multiple aircraft or an invalid flight number");
                occupied|=flag;
                ++phases[unsigned(plane.phase)];
                const bool runwayRoll=plane.phase==airport::FlightPhase::LandingRoll || plane.phase==airport::FlightPhase::TakeoffRoll;
                if (runwayRoll) {
                    usedRunways[plane.runway]=true;
                    const auto runway=airport::runways[plane.runway].pavement;
                    require(runway.contains(plane.position) &&
                        std::abs(plane.position.z-runway.center().z)<.02f &&
                        plane.heading.x>.999f && plane.gear>.999f,
                        "An aircraft landed or took off outside the marked runway");
                }
                if (!plane.airborne() && plane.phase!=airport::FlightPhase::Docked) {
                    ++groundMovements;
                    require(airport::pavementAt(airport::toWorld(plane.position))!=airport::Pavement::Turf,
                        "An aircraft left the runway, taxiway or apron");
                }
                if (plane.phase==airport::FlightPhase::Docked && frame.jetways[plane.stand]>.9999f) {
                    const auto& stand=airport::stands[plane.stand];
                    const auto door=plane.position+V3{airport::doorX,airport::doorY,-airport::doorZ};
                    require(rf::distance(door,stand.door())<.015f && rf::dot(plane.heading,{0,0,-1})>.999f,
                        "A parked aircraft's door does not line up with the jetway");
                    docked[plane.stand]=true;
                }
                if (plane.phase==airport::FlightPhase::Pushback)
                    require(frame.jetways[plane.stand]<.001f,"An aircraft pushed back with a connected jetway");
                const auto before=std::ranges::find(last.planes(),plane.id,&airport::Aircraft::id);
                if (before!=last.planes().end())
                    require(before->livery==plane.livery && rf::distance(before->position,plane.position)<
                        std::max(before->speed,plane.speed)*step+1.15f,"An aircraft changed livery or jumped along its route");
            }
            require(groundMovements<=1u,"Two aircraft received conflicting taxi or runway clearance");
            last=frame;
        }
    };
    checkSchedule(42u);
    checkSchedule(1137446u);
    require(std::ranges::all_of(phases,[](unsigned ticks) { return ticks>15u; }) &&
        std::ranges::all_of(docked,[](bool present) { return present; }) &&
        std::ranges::all_of(usedRunways,[](bool used) { return used; }),
        "The timetable failed to serve every gate and runway");
}

void metroNetwork() {
    const auto& city=cityLayout();
    const auto& metro=city.railway();
    const auto& guide=metro.points();
    constexpr float consistLength=Railway::spacing*float(Railway::carriageCount);
    require(metro.length()>10000.f && metro.period()>=2.*Railway::headway &&
        std::fmod(metro.period(),Railway::headway)==0. &&
        rf::flatDistance(guide.front().center,guide.back().center)<.01f,
        "The metro has an incomplete loop or an irregular timetable");
    const auto chainGap=[&](float a,float b) { return std::abs(std::remainder(a-b,metro.length())); };
    for (std::size_t i=1;i<guide.size();++i) {
        const auto a=guide[i-1u].center,b=guide[i].center;
        require(std::abs(a.y-b.y)<Railway::maximumGrade*rf::flatDistance(a,b)+.004f &&
            b.y-Railway::deckDepth-city.elevation(b.x,b.z)>6.5f,
            "The metro deck is too steep or too low to clear streets");
        for (const float side:{-Railway::deckHalfWidth,0.f,Railway::deckHalfWidth}) {
            const auto across=guide[i].right*side;
            auto probe=b+across;
            probe.y=450.f;
            if (const auto deck=city.highway().contact(probe))
                require(b.y-Railway::deckDepth-deck->height>9.9f,"A rail bridge cuts through a motorway");
        }
        for (std::size_t j=0;j+1u<i;++j) {
            if (chainGap(guide[i].distance,guide[j].distance)<40.f) continue;
            require(rf::flatDistance(b,guide[j].center)>2.f*Railway::deckHalfWidth+1.f,
                "The metro alignment crosses itself");
        }
    }

    const OpenWorld world;
    constexpr unsigned terminal=unsigned(RailStop::Airport);
    const auto& home=city.facility(Facility::Safehouse);
    for (unsigned i=0;i<metro.stations().size();++i) {
        const auto& station=metro.stations()[i];
        require(city.insideBeltway(station.center)==(i!=terminal) &&
            (i!=terminal || airport::contains(station.center,165.f)) &&
            airport::vehicleAccess(station.approach,false) &&
            metro.reserves(station.entrance) && metro.reserves(station.center),
            "A metro station is outside its district or has no public entrance");
        const auto& access=station.access;
        const float height=access.top.y-access.foot.y;
        require(height>0.f && height<12.f && access.flights>0u &&
            std::abs(rf::dot(access.axis,station.forward))>.9999f &&
            std::abs(access.top.y-station.center.y-1.006f)<.012f &&
            std::abs(height-float(access.flights)*access.rise)<.01f &&
            std::abs(rf::dot(access.top-access.foot,access.axis)-access.length())<.005f &&
            access.run>=1.85f*access.rise && access.rise<3.17f,
            "Metro transfer must climb directly along the platform at a walkable slope");
        require(rf::length(access.lift-access.foot+access.axis*4.f)<.01f &&
            std::abs(rf::dot(access.top-station.center,access.axis))<Railway::platformHalfLength-3.98f,
            "A station lift or stair falls beyond the island");
        for (float j=-RailAccess::rear;j<=access.length();j+=.5f) {
            const auto p=access.foot+access.axis*j;
            require(city.roadClearance(p)>RailAccess::halfWidth+.38f && metro.reserves(p),
                "A train station blocks a road or lost its public access reservation");
        }
        bool lower=false,upper=false;
        for (int tick=-10;tick<820;++tick) {
            const auto lift=scene_detail::liftPose(tick*.05,height,i);
            require(lift.height>=0.f && lift.height<=height && (!lift.streetDoor || lift.height==0.f) &&
                (!lift.platformDoor || lift.height==height),"Metro lift opened doors away from its landing");
            lower|=lift.streetDoor>.99f;
            upper|=lift.platformDoor>.99f;
        }
        require(lower && upper,"Metro lift does not reach both levels");
        // The entrance was often a concrete step standing in grass. Check
        // the tire contact on both sides of the new paved approach.
        auto direction=station.approach-station.entrance;
        direction.y=0.f;
        const auto forward=rf::normalized(direction);
        const auto across=rf::cross(V3{0,1,0},forward);
        for (float side:{-3.5f,0.f,3.5f}) {
            const auto point=station.entrance+forward*4.48f+across*side;
            require(city.roadClearance(point)>.20f && city.ground(point.x,point.z).material.surface==Surface::Concrete,
                "Station forecourt intrudes on a traffic lane or lacks a paved contact surface");
        }
        const auto pin=std::ranges::find(world.waypoints(),station.name,&Waypoint::name);
        require(pin!=world.waypoints().end() && pin->destination==DestinationKind::RailStation,
            "A metro station has no map marker");
        Navigation route;
        route.select(city,city.roadPosition(home.approach),*pin);
        require(!route.unavailable() && rf::flatDistance(route.plannedPath().back(),pin->position)<12.f,
            "A metro station approach is unreachable from the public road network");
        for (float distance:{-50.f,50.f}) {
            const auto sample=metro.at(station.distance+distance);
            require(std::abs(sample.center.y-station.center.y)<.045f &&
                rf::dot(sample.forward,station.forward)>.999f,
                "A metro platform curves, tilts or steps away from a stopping train");
        }
        for (bool reverse:{false,true}) {
            const auto stop=RailStop(i);
            const double departure=metro.untilDeparture(stop,reverse,0.);
            require(departure>=0. && departure<Railway::headway &&
                std::abs(metro.untilDeparture(stop,reverse,departure+1.)-(Railway::headway-1.))<1.e-6,
                "A metro station lost its five-minute departure interval");
            const auto frame=metro.service(departure);
            require(std::ranges::any_of(frame.trains(),[&](const MetroTrain& train) {
                return train.reverse==reverse && chainGap(train.distance,station.distance)<.021f;
            }),"A metro departure has no train at the platform");
        }
    }
    for (double t=0.;t<metro.period();t+=1.) {
        const auto frame=metro.service(t);
        const auto repeat=metro.service(t+metro.period());
        require(frame.count==repeat.count && frame.count>=4u,"Metro service dropped trains between rotations");
        for (unsigned i=0;i<frame.count;++i) {
            const auto& train=frame.units[i];
            require(train.id==repeat.units[i].id && chainGap(train.distance,repeat.units[i].distance)<.03f,
                "The metro clock changes a train's route between cycles");
            require(rf::flatDistance(metro.trackPoint(train.distance,false),
                metro.trackPoint(train.distance,true))>10.f,"Opposite rail directions share one running surface");
            for (unsigned j=0;j<i;++j) {
                const auto& other=frame.units[j];
                if (train.reverse==other.reverse)
                    require(chainGap(train.distance,other.distance)>consistLength+55.f,
                        "A second metro train enters an occupied block");
            }
        }
    }
}

void checkStadium(const OpenWorld& world) {
    const auto& city=cityLayout();
    const auto pins=world.waypoints();
    const auto stadiumPin=std::ranges::find_if(pins,[](const auto& pin) {
        return pin.destination==DestinationKind::Stadium;
    });
    require(stadiumPin!=pins.end() && rf::flatDistance(stadiumPin->position,stadium::mainGate)<6.f &&
            !city.insideBeltway(stadium::origin),"Stadium or its arrival pin is misplaced");
    for (const auto& lot:stadium::lots) {
        const auto x=.5f*(lot.x0+lot.x1),z=.5f*(lot.z0+lot.z1);
        require(city.ground(x,z).material.surface==Surface::Asphalt &&
                std::abs(city.elevation(x,z)-lot.level)<.2f,"Stadium apron has loose or uneven ground");
    }
    for (const auto& lane:stadium::drives) {
        const V3 half{.5f*(lane.x1-lane.x0),0,.5f*(lane.z1-lane.z0)};
        const auto middle=V3{lane.x0,0,lane.z0}+half;
        const auto span=half.x>half.z?V3{half.x,0,0}:V3{0,0,half.z};
        bool joined=false;
        for (int step=-30;step<=30;++step) {
            const auto p=middle+span*(float(step)/31.f);
            joined|=city.roadClearance(p)<0.f;
            const auto surface=city.paving(p.x,p.z);
            require(surface.road<=0.f && surface.kerb>0.f && city.ground(p.x,p.z).material.surface==Surface::Asphalt,
                "A stadium driveway crosses a curb or loose ground");
        }
        require(joined,"Stadium driveway does not meet the street");
        const auto axis=rf::normalized(span);
        const auto side=V3{axis.z,0,-axis.x};
        const auto reach=rf::length(span)-.5f;
        // Test the driving lines as well as the centre stripe. A curb or
        // change of nearest street must not introduce a vertical step.
        for (const float offset:{-3.f,0.f,3.f}) {
            const auto entrance=middle+side*offset-axis*reach;
            float lastY=city.elevation(entrance.x,entrance.z);
            for (float d=.25f;d<reach*2.f;d+=.25f) {
                const auto p=entrance+axis*d;
                const auto y=city.elevation(p.x,p.z);
                require(std::abs(y-lastY)<.045f && city.ground(p.x,p.z).material.surface==Surface::Asphalt,
                        "Stadium access has a height step or unpaved lane");
                lastY=y;
            }
        }
    }
    unsigned ramps=0;
    for (const auto& ramp:city.highway().sections()) if (ramp.interchange==stadium::interchange) {
        require(ramp.mergeHighway==0 && !ramp.connector(),"Stadium slip missed the M40 ring");
        const auto bit=1u<<((ramp.mergeSide>0.f?2u:0u)+unsigned(ramp.entrance));
        require(!(ramps&bit),"Duplicate stadium connection");
        ramps|=bit;
        Navigation nav;
        const auto& approach=city.streets().at(ramp.street);
        const auto from=approach.at(approach.length*.7f);
        if (!ramp.entrance) nav.select(city,from,*stadiumPin);
        else {
            const auto entrance=std::ranges::find_if(pins,[&](const auto& p){return p.name==ramp.name;});
            require(entrance!=pins.end(),"Missing stadium motorway return pin");
            nav.select(city,stadiumPin->position,*entrance);
        }
        const auto path=nav.plannedPath();
        require(!path.empty() && rf::flatDistance(path.back(),ramp.entrance?
            ramp.stations.front().center:stadiumPin->position)<6.f,"Stadium ramp disconnected from parking");
    }
    require(ramps==15u,"Stadium interchange must serve both carriageways");
}


void checkBorrowedLanes(const OpenWorld& world,relay::app::drive::Itinerary route) {
    using namespace relay::app::drive;
    const auto& city=cityLayout();
    const auto& ring=city.highway().sections().front();
    const V3 up{0,1,0};
    for (auto kind:{PassKind::Multiple,PassKind::Turn,PassKind::Opposing}) {
        // Use the real outer carriageway and an undivided local road.
        const bool opposed=kind==PassKind::Opposing;
        const auto path=[&](float s) {
            if (opposed) {
                const auto& street=city.streets().at(2267);
                auto p=street.at(39.f+s,street.laneCenter(true,0));
                p.y=city.elevation(p.x,p.z);
                return p;
            }
            return ring.at(1100.f+s).at(-Highway::laneCenter(2));
        };
        route.frames.clear();
        for (int i=0;i<=1600;++i) {
            const float s=float(i)*.1f;
            route.frames.push_back({path(s),rf::normalized(path(s+.1f)-path(s-.1f)),s,14.f,0,"Test"});
        }
        route.ends.fill(160.f);
        const auto p=route.frames.front();
        const auto side=rf::normalized(rf::cross(up,p.heading));
        Race actor(world,CarClass::SolsticeR,{},p.position,p.heading);
        std::array<TrafficCar,3> cars{TrafficCar(actor.world(),careerStarterCar,{1,1,1,1},701u),
            TrafficCar(actor.world(),careerStarterCar,{1,1,1,1},702u),
            TrafficCar(actor.world(),careerStarterCar,{1,1,1,1},703u)};
        cars[0].vehicle.place(actor.world(),path(50.f),p.heading);
        cars[1].vehicle.place(actor.world(),path(47.0f)+side*4.f,p.heading);
        cars[2].vehicle.place(actor.world(),path(48.f)+side*8.f,p.heading);
        const auto traffic=std::span<const TrafficCar>(cars);
        const auto use=traffic.first(opposed?1:kind==PassKind::Multiple?2:3);
        if (opposed) {
            cars[1].vehicle.place(actor.world(),path(120.f)+side*2.95f,p.heading*-1.f);
            auto state=cars[1].vehicle.state;
            state.velocity=p.heading*-23.f;
            cars[1].vehicle.restoreMotion(actor.world(),state);
            relay::app::drive::Driver wait(route);
            for (int i=0;i<80;++i) wait.tick(actor,traffic.first(2));
            require(!wait.passAttempts,"Guide ignored an approaching car");
        }
        relay::app::drive::Driver driver(route);
        float excursion=0;
        for (int i=0;i<6000 && !driver.done();++i) {
            driver.tick(actor,use);
            const auto pose=driver.pose();
            const auto lateral=rf::dot(pose.position-path(pose.metres),side);
            if (std::abs(lateral)>std::abs(excursion)) excursion=lateral;
            for (const auto& trafficCar:use) {
                const auto delta=trafficCar.vehicle.state.position-pose.position;
                require(std::abs(rf::dot(delta,p.heading))>4.9f || std::abs(rf::dot(delta,side))>2.25f,
                        "Passing path clipped a vehicle");
            }
        }
        require(driver.done() && driver.overtakes==1 && std::abs(rf::dot(driver.pose().position-path(160.f),side))<.2f,
            "Guide did not return to its route after borrowing a lane");
        if (opposed) require(driver.opposingOvertakes==1 && excursion>2.7f,"Missed opposing lane");
        if (kind==PassKind::Multiple) require(driver.multiLaneOvertakes==1 && excursion>7.5f,"Missed second lane");
        if (kind==PassKind::Turn) require(driver.turnLaneOvertakes==1 && excursion< -5.6f,"Missed exit lane");
    }
}


void checkPassingOptions(const OpenWorld& world,relay::app::drive::Itinerary route) {
    namespace sim=relay::app::drive;
    const sim::Scenario defaults{};
    const auto wet=defaults.prepareWeather();
    require(defaults.model==CarClass::CalderaR && defaults.time==sim::Time::Route &&
            wet.wetness==1.f && wet.kind==Weather::HeavyRain && route.hourAt(0.f)==16.f &&
            route.hourAt(route.ends.back())==22.f,"Default benchmark changed");
    for (auto model:playableCars)
        require(sim::selectCar(vehicleAssetStem(model))==model && sim::selectCar(carSpec(model).name)==model,
                "Benchmark can't select a showroom vehicle");
    require(!sim::selectCar("unknown-model") && !sim::selectWeather("unknown-weather") &&
            sim::selectCar("Camaro V8")==sim::selectCar("camaro-v8") &&
            sim::selectWeather("SEA-FOG")==Weather::SeaFog,"Invalid benchmark selector handling");
    auto dry=defaults;
    dry.weather=Weather::Clear;
    require(dry.prepareWeather().wetness==0.f,"Clear override retained the rain film");
    for (const auto time:{sim::Time::Day,sim::Time::Night}) {
        route.time=time;
        for (auto station:{0.f,route.stadiumPass,route.ends.back()})
            require(route.hourAt(station)==(time==sim::Time::Day?12.f:0.f),"Fixed lighting changed en route");
    }

    // From the outside lane, every intervening lane has to be checked
    // both out and back, including multiple lanes over the centre line.
    const auto& city=cityLayout();
    for (unsigned index:{524u,473u}) {
        const auto& road=city.streets().at(index);
        const unsigned n=road.lanesPerDirection();
        const float x=road.laneCenter(true,n-1u);
        route.frames.clear();
        for (int i=0;i<=2000;++i) {
            const float s=float(i)*.1f;
            auto p=road.at(45.f+s,x);
            p.y=city.streetElevation(road,45.f+s,x);
            route.frames.push_back({p,road.heading(45.f+s,true),s,14.f,0,"Test"});
        }
        route.ends.fill(200.f);
        const auto p=route.frames.front();
        const auto lanes=sim::passRoad(p);
        require(lanes.count==2u*n-1u,"Avenue lanes omitted");
        for (unsigned i=0;i<n;++i)
            require(lanes.supports({float(n+i)*road.laneWidth(),sim::PassKind::Opposing}),
                    "Opposing option missing from the outer lane");
        if (n!=2u) continue;
        const auto side=rf::normalized(rf::cross(V3{0,1,0},p.heading));
        Race actor(world,CarClass::SolsticeR,{},p.position,p.heading);
        std::array<TrafficCar,3> cars{TrafficCar(actor.world(),careerStarterCar,{1,1,1,1},801u),
            TrafficCar(actor.world(),careerStarterCar,{1,1,1,1},802u),
            TrafficCar(actor.world(),careerStarterCar,{1,1,1,1},803u)};
        for (int i=0;i<2;++i)
            cars[i].vehicle.place(actor.world(),route.at(52.f).position+side*(float(i)*road.laneWidth()),p.heading);
        cars[2].vehicle.place(actor.world(),route.at(61.f).position+side*(2.f*road.laneWidth()),p.heading*-1.f);
        sim::Driver wait(route);
        for (int i=0;i<80;++i) wait.tick(actor,cars);
        require(!wait.passAttempts,"Cut across a stationary opposing vehicle to reach the far lane");
        sim::Driver pass(route);
        float excursion=0.f;
        for (int i=0;i<6000 && !pass.done();++i) {
            pass.tick(actor,std::span<const TrafficCar>(cars).first(2));
            const auto pose=pass.pose();
            const auto lateral=rf::dot(pose.position-route.at(pose.metres).position,side);
            excursion=std::max(excursion,lateral);
            if (std::abs(pose.metres-52.f)<5.f)
                require(lateral>road.laneWidth()+2.25f,"Avenue pass clipped the queue");
        }
        require(pass.done() && pass.opposingOvertakes==1 && excursion>6.8f &&
                rf::flatDistance(pass.pose().position,route.frames.back().position)<.25f,
                "Did not pass two blocked lanes and rejoin the original route");
    }
}

void checkStagedReturn(const OpenWorld& world,relay::app::drive::Itinerary route) {
    namespace sim=relay::app::drive;
    const auto& city=cityLayout();
    // A car fills the return gap after our move into the far lane.
    // Accept the open middle lane while the original lane is occupied.
    const auto& ring=city.highway().sections().front();
    const auto path=[&](float s) { return ring.at(1100.f+s).at(-Highway::laneCenter(2)); };
    route.frames.clear();
    for (int i=0;i<=1800;++i) {
        const float s=float(i)*.1f;
        route.frames.push_back({path(s),rf::normalized(path(s+.1f)-path(s-.1f)),s,14.f,0,"Test"});
    }
    route.ends.fill(180.f);
    const auto p=route.frames.front();
    const auto side=rf::normalized(rf::cross(V3{0,1,0},p.heading));
    Race actor(world,CarClass::SolsticeR,{},p.position,p.heading);
    std::array<TrafficCar,3> cars{TrafficCar(actor.world(),careerStarterCar,{1,1,1,1},811u),
        TrafficCar(actor.world(),careerStarterCar,{1,1,1,1},812u),
        TrafficCar(actor.world(),careerStarterCar,{1,1,1,1},813u)};
    cars[0].vehicle.place(actor.world(),path(50.f),p.heading);
    cars[1].vehicle.place(actor.world(),path(47.f)+side*4.f,p.heading);
    sim::Driver driver(route);
    bool staged=false,added=false;
    for (int i=0;i<6000 && !driver.done();++i) {
        const float s=driver.pose().metres;
        const bool closed=s>=46.f && s<115.f;
        if (closed && (i%8==0 || !added)) {
            added=true;
            cars[2].vehicle.place(actor.world(),path(s-1.f),p.heading);
            auto state=cars[2].vehicle.state;
            state.velocity=p.heading*driver.pose().speed;
            cars[2].vehicle.restoreMotion(actor.world(),state);
        }
        driver.tick(actor,std::span<const TrafficCar>(cars).first(closed?3:2));
        const auto pose=driver.pose();
        const float x=rf::dot(pose.position-path(pose.metres),side);
        if (closed) require(x>2.65f,"Merge into occupied home lane");
        if (s>90.f && closed && std::abs(x-4.f)<.35f && pose.speed>8.f) staged=true;
    }
    require(staged && driver.done() && driver.multiLaneOvertakes==1 && !driver.resets &&
            rf::flatDistance(driver.pose().position,path(180.f))<.25f,"A blocked return lane stalled the pass");
}

float benchmarkStation(const relay::app::drive::Itinerary& route,V3 pin,V3 direction) {
    float station=-1.f,best=2.5f;
    for (const auto& p:route.frames) {
        const float gap=rf::flatDistance(p.position,pin);
        if (gap<best && rf::dot(p.heading,direction)>.90f) {
            station=p.metres;
            best=gap;
        }
    }
    require(station>0.f,"Drive no longer visits the street under test");
    return station;
}

void checkNarrowMeeting(const OpenWorld& world,const relay::app::drive::Itinerary& drive) {
    // At the approach to Bracken Way a turning car can straddle the
    // centreline while waiting for the guide. Recreate that standstill.
    const float approach=benchmarkStation(drive,{-3081.f,0,-2722.f},{0,0,1});
    auto slice=drive;
    slice.frames.clear();
    for (unsigned i=0;i<=600;++i) {
        const float distance=.1f*float(i);
        auto frame=drive.at(approach+distance);
        frame.metres=distance;
        frame.speed=i?8.f:.01f;
        slice.frames.push_back(frame);
    }
    slice.ends.fill(60.f);
    const auto start=slice.frames.front();
    const auto side=rf::normalized(rf::cross(V3{0,1,0},start.heading));
    Race actor(world,CarClass::SolsticeR,{},start.position,start.heading);
    std::array<TrafficCar,2> cars{TrafficCar(actor.world(),careerStarterCar,{1,1,1,1},772u),
        TrafficCar(actor.world(),careerStarterCar,{1,1,1,1},773u)};
    cars[0].vehicle.place(actor.world(),start.position+start.heading*6.8f+side*1.9f,start.heading*-1.f);
    cars[1].vehicle.place(actor.world(),start.position+start.heading*4.f-side*3.1f,start.heading);
    relay::app::drive::Driver guide(slice);
    for (int i=0;i<720;++i) guide.tick(actor,cars);
    require(guide.pose().metres<.2f,"Guide squeezed through a blocked verge");
    for (int i=0;i<4800 && !guide.done();++i) {
        guide.tick(actor,std::span<const TrafficCar>(cars).first(1));
        const auto pose=guide.pose();
        const auto gap=cars[0].vehicle.state.position-pose.position;
        if (std::abs(rf::dot(gap,start.heading))<5.f)
            require(rf::dot(gap,side)>2.35f,"Guide crowded a turning vehicle");
    }
    require(guide.done() && !guide.passAttempts && rf::flatDistance(guide.pose().position,slice.at(60.f).position)<.2f,
        "Guide failed to give way and resume its lane");
}

void checkFoxgloveMeeting(const OpenWorld& world,const relay::app::drive::Itinerary& route) {
    // v0.1.31 stopped at 10184.7 m. Both entry paths have changed, so
    // locate the eastbound approach geographically, not by odometer.
    const float junction=benchmarkStation(route,{-1924.9f,0,-2476.23f},{1,0,0});
    auto section=route;
    section.frames.clear();
    for (unsigned i=0;i<=580;++i) {
        auto frame=route.at(junction-12.f+.1f*float(i));
        frame.metres=.1f*float(i);
        frame.speed=4.f;
        section.frames.push_back(frame);
    }
    section.ends.fill(58.f);
    const auto start=section.frames.front();
    Race actor(world,CarClass::SolsticeR,{},start.position,start.heading);
    std::array<TrafficCar,2> cars{TrafficCar(actor.world(),careerStarterCar,{1,1,1,1},772u),
        TrafficCar(actor.world(),careerStarterCar,{1,1,1,1},773u)};
    relay::app::drive::Driver guide(section);
    for (int i=0;i<600;++i) guide.tick(actor,{});
    const auto at=guide.pose();
    const auto left=rf::normalized(rf::cross(V3{0,1,0},at.heading));
    const auto obstacle=at.position+at.heading*8.15f+left*1.25f;
    cars[0].vehicle.place(actor.world(),obstacle,rf::normalized(at.heading*-1.f-left*.25f));
    cars[1].vehicle.place(actor.world(),at.position-at.heading*5.45f,at.heading);
    float previous=at.metres;
    bool reverse=false;
    for (unsigned i=0;i<30u*240u && !guide.done();++i) {
        guide.tick(actor,std::span<const TrafficCar>(cars).first(i<900u?2u:1u));
        const auto p=guide.pose();
        require(p.metres>=previous,"Yielding rewound the benchmark clock");
        previous=p.metres;
        const auto delta=obstacle-p.position;
        if (std::abs(rf::dot(delta,at.heading))<4.6f)
            require(rf::dot(delta,left)>2.6f,"Junction recovery crowded the oncoming car");
        if (i<900u) require(rf::dot(p.position-at.position,at.heading)>-.1f,"Reversed into a queue");
        if (guide.input.reverse && guide.input.throttle>0.f) reverse=true;
    }
    require(reverse && guide.done() && !guide.passAttempts,"Foxglove meeting failed to clear");
}

void checkBlockedPass(const OpenWorld& world,relay::app::drive::Itinerary route) {
    // Use a real two-lane stretch of the city approach. Hold the adjacent
    // lane until the guide has actually stopped behind the first car.
    const auto p=route.at(benchmarkStation(route,{-259.2f,0,270.5f},{.88f,0,-.47f}));
    const auto left=rf::normalized(rf::cross(V3{0,1,0},p.heading));
    const auto point=[&](float d) {
        auto q=p.position+p.heading*d;
        q.y=cityLayout().elevation(q.x,q.z);
        return q;
    };
    route.frames.clear();
    for (unsigned i=0;i<800;++i) {
        const float d=i*.1f;
        route.frames.push_back({point(d),p.heading,d,16.f,1,"City centre"});
    }
    route.frames.front().speed=8.f;
    route.ends.fill(route.frames.back().metres);
    Race actor(world,CarClass::SolsticeR,{},p.position,p.heading);
    std::array<TrafficCar,3> cars{TrafficCar(actor.world(),careerStarterCar,{1,1,1,1},501u),
                                 TrafficCar(actor.world(),careerStarterCar,{1,1,1,1},503u),
                                 TrafficCar(actor.world(),careerStarterCar,{1,1,1,1},502u)};
    cars[0].vehicle.place(actor.world(),point(24.f),p.heading);
    cars[1].vehicle.place(actor.world(),point(14.f)-left*3.65f,p.heading);
    cars[2].vehicle.place(actor.world(),point(35.f)+left*3.65f,p.heading*-1.f);
    relay::app::drive::Driver guide(route);
    const auto traffic=std::span<const TrafficCar>(cars);
    for (unsigned i=0;i<6u*240u;++i) guide.tick(actor,traffic);
    require(!guide.passAttempts && !guide.resets && guide.pose().speed<.1f,"Guide forced a pass into an occupied lane");
    auto rear=cars[1].vehicle.state;
    rear.position=point(-14.f)-left*3.65f;
    rear.velocity=p.heading*22.f;
    cars[1].vehicle.restoreMotion(actor.world(),rear);
    for (unsigned i=0;i<24u;++i) guide.tick(actor,traffic);
    require(!guide.passAttempts,"Guide cut off an approaching car");
    for (unsigned i=0;i<16u*240u && !guide.done();++i) {
        guide.tick(actor,traffic.first(1));
        if (i==7u) require(guide.passAttempts==1,"Driver waited after the passing lane was clear");
        const auto pose=guide.pose();
        if (std::abs(pose.metres-24.f)<5.f)
            require(rf::dot(pose.position-p.position,left)<-2.85f,"Guide clipped the stopped car");
    }
    require(guide.done() && guide.blockedOvertakes==1 && guide.blockedPassAttempts==1 &&
            guide.overtakes==1 && std::abs(rf::dot(guide.pose().position-p.position,left))<.2f,
            "Guide failed to pass a stationary blocker and return to the route");

    // Block the preferred lane and both adjacent lanes at the start. Leave a
    // second vehicle exactly where an unchecked forward teleport would land.
    route.frames.front().speed=.01f;
    cars[0].vehicle.place(actor.world(),point(6.6f),p.heading);
    cars[1].vehicle.place(actor.world(),point(7.f)-left*3.65f,p.heading);
    cars[2].vehicle.place(actor.world(),point(17.f),p.heading);
    // An NPC disappears precisely on the old teleport tick. The guide
    // must not use a stale target while waiting for the next planning step.
    relay::app::drive::Driver released(route);
    for (unsigned i=0;i<1200u;++i) released.tick(actor,traffic);
    cars[0].vehicle.place(actor.world(),point(6.6f)+V3{0,6.f,0},p.heading);
    released.tick(actor,traffic);
    require(!released.resets,"A car on a separate deck or in another lane caused a reset");
    cars[0].vehicle.place(actor.world(),point(6.6f),p.heading);
    relay::app::drive::Driver trapped(route);
    actor.racers.front().vehicle.damage.engine=.15f;
    for (unsigned i=0;i<1200u;++i) trapped.tick(actor,traffic);
    require(!trapped.resets && trapped.pose().metres<.2f,"Premature traffic reset");
    trapped.tick(actor,traffic);
    require(trapped.resets==1 && trapped.recoveryMetres>25.f && trapped.pose().metres<42.f &&
        trapped.pose().speed<.1f && rf::dot(trapped.pose().heading,p.heading)>.999f &&
        actor.racers.front().vehicle.damage.engine==.15f,
        "Five-second reset failed to find a clear route slot or changed car condition");
    for (unsigned i=0;i<10u*240u && !trapped.done();++i) trapped.tick(actor,traffic);
    require(trapped.done() && trapped.resets==1,"Driver did not resume after recovery");
}

void checkSignalHold(const OpenWorld& world,relay::app::drive::Itinerary route) {
    // Replay the city-centre queue. Keep a car stopped at the line through
    // a red phase, then leave it stranded after the signal turns green.
    using namespace relay::app::drive;
    constexpr float start=15209.f;
    const auto past=route;
    route.frames.clear();
    for (unsigned i=0;i<=200u;++i) {
        auto frame=past.at(start+float(i)*.5f);
        frame.metres=float(i)*.5f;
        frame.speed=i?12.f:.01f;
        route.frames.push_back(frame);
    }
    route.ends.fill(100.f);
    const auto p=route.frames.front();
    const auto& city=cityLayout();
    const auto at=city.nearestRoad(p.position,true);
    const auto& road=city.streets()[at.street];
    const bool forward=rf::dot(road.heading(at.along,true),p.heading)>0.f;
    const auto& mark=approachMarkings(city,at.street,!forward);
    require(mark.signalled,"Missing city centre signal fixture");
    Race actor(world,CarClass::SolsticeR,{},p.position,p.heading);
    TrafficCar lead(actor.world(),careerStarterCar,{},501u);
    lead.vehicle.place(actor.world(),p.position+p.heading*6.6f,p.heading);
    const auto traffic=std::span<const TrafficCar>(&lead,1);
    const auto phase=[&](SignalAspect aspect) {
        WeatherFrame w{};
        for (unsigned i=0;i<180;++i) {
            w.seconds=double(i);
            if (signalAspect(w,road.junctions[forward],mark.stage,mark.stageCount,mark.overnightFlash)==aspect) {
                actor.setWeather(w);
                return;
            }
        }
        throw std::runtime_error("Signal phase missing");
    };
    relay::app::drive::Driver guide(route);
    phase(SignalAspect::Green);
    for (int i=0;i<950;++i) guide.tick(actor,traffic);
    phase(SignalAspect::Red);
    for (int i=0;i<8*240;++i) guide.tick(actor,traffic);
    require(!guide.resets && guide.pose().metres<.2f,"Reset while waiting at a red signal");
    phase(SignalAspect::Green);
    for (int i=0;i<1200;++i) guide.tick(actor,traffic);
    require(!guide.resets,"Signal wait counted toward the blockage timeout");
    guide.tick(actor,traffic);
    require(guide.resets==1,"A stranded vehicle on green did not trigger recovery");
}

void checkSouthhavenTurn(const OpenWorld& world,const relay::app::drive::Itinerary& route,CarClass model) {
    using Driver=relay::app::drive::Driver;
    const auto& start=route.frames.front();
    Race actor(world,model,{},start.position,start.heading);
    actor.carLights=true;
    actor.setAirTrafficClock(-1.,31u);
    actor.setTrafficEnabled(true);
    actor.setWeather({Weather::HeavyRain,120.,16.f,.97f,1.f,.42f,1.f,{5.2f,0,-2.1f}});
    Navigation nav;
    nav.select(cityLayout(),start.position,route.stops[0]);
    const auto run=[&](Driver& guide) {
        guide.tick(actor);
        Race::DriveTimes times{};
        actor.tick(1.f/240.f,guide.input,false,nav.path(),&times,guide.reserveAhead());
        for (const auto& hit:actor.takeImpacts())
            require(hit.racer!=0u || hit.wallMetal<0.f,"Guide touched a wall on the South motorway");
        actor.takeRoadsideImpacts();
        require(!times.npcContactStarts,"Guide made contact with Southhaven traffic");
    };
    for (unsigned j=0;j<12u;++j) {
        Driver warmup(route);
        for (unsigned n=0;n<8u;++n) run(warmup);
    }
    Driver guide(route);
    unsigned samples=0;
    for (unsigned i=0;i<2400u;++i) {
        if (i%8u==0u) {
            const auto pose=guide.pose();
            nav.update(cityLayout(),pose.position);
            actor.setWeather({Weather::HeavyRain,120.+i/240.,route.hourAt(pose.metres),.97f,1.f,.42f,1.f,{5.2f,0,-2.1f}});
        }
        run(guide);
        // The oncoming quay lane is west of the centre stripe at x=3780.
        // Include both ends of a turning truck, not just its axle centre.
        for (const auto& traffic:actor.traffic()) {
            const auto& car=traffic.vehicle;
            const auto nose=rf::transformVector(car.pose(1.f),{0,0,1});
            const auto box=drive_clearance::envelope(car,nose);
            if (box.length<5.5f || box.center.z< -3471.f || box.center.z> -3455.f ||
                box.center.x<3772.f || box.center.x>3780.f || nose.z<.4f) continue;
            const float edge=box.center.x+box.radius({1,0,0});
            require(edge<=3780.025f,"Southhaven lorry crossed the opposing lane with its overhang");
            ++samples;
        }
    }
    require(samples>30 && !guide.resets && guide.pose().metres>110.f,
        "Southhaven freight turn was absent or blocked the guide");
    // Run the same traffic history into the motorway split. Starting the
    // test at the median would omit the two-lane pass that led up to it.
    const float beyond=.205f*route.ends.back();
    for (unsigned i=2400u;i<330u*240u && guide.pose().metres<beyond;++i) {
        if (i%8u==0u) {
            const auto pose=guide.pose();
            nav.update(cityLayout(),pose.position);
            actor.setWeather({Weather::HeavyRain,120.+i/240.,route.hourAt(pose.metres),.97f,1.f,.42f,1.f,{5.2f,0,-2.1f}});
        }
        run(guide);
        // Check the physical vehicle between alignment steps. A glancing
        // contact can be too weak to change the integrity percentage.
        const auto d=guide.pose().metres;
        if (d>=3500.f && d<=4100.f) {
            const auto& car=actor.racers.front().vehicle;
            const auto box=drive_clearance::envelope(car,rf::transformVector(car.pose(1.f),{0,0,1}));
            const auto& highway=cityLayout().highway();
            const auto deck=highway.contact(box.center);
            if (deck && highway.sections()[deck->section].mainline() && std::abs(deck->height-box.center.y)<1.6f)
                require(std::abs(deck->offset)>Highway::medianHalfWidth+box.radius(deck->right)+.40f,
                    "Car corner entered the median clearance at the South motorway fork");
        }
    }
    require(!guide.resets && guide.pose().metres>=beyond && actor.racers[0].vehicle.integrity()>99.99f,
        "Motorway split caused a collision, reset or stall");
}

void checkSouthhavenTurn(const OpenWorld& world,const relay::app::drive::Itinerary& route) {
    // At 16% the navigation line moves a lane left. Holding the same
    // two-lane offset would put the car inside the central reservation.
    for (const auto model:playableCars) {
        const auto& spec=carSpec(model);
        const float reach=76.f/float(relay::app::drive::Itinerary::hz);
        const auto straight=relay::app::drive::medianLimit(route.at(3550.f),spec,reach);
        const auto fork=relay::app::drive::medianLimit(route.at(3893.f),spec,reach);
        require(straight>=2.f*Highway::laneWidth && fork>=Highway::laneWidth && fork<2.f*Highway::laneWidth,
            "Median guard must preserve safe passes and exclude the obsolete inner lane");
    }
    // The default car and the Solstice arrive in different traffic gaps.
    checkSouthhavenTurn(world,route,relay::app::drive::Scenario{}.model);
    checkSouthhavenTurn(world,route,CarClass::SolsticeR);
}

void checkOrchardQueue(const OpenWorld& world,relay::app::drive::Itinerary route) {
    using namespace relay::app::drive;
    // South motorway, Orchard exit. Follow the actual outside collector
    // and its taper into the beltway, not a synthetic straight motorway.
    const float start=route.ends[0]-4410.f;
    const auto original=route;
    route.frames.clear();
    for (unsigned i=0;i<=800u;++i) {
        const float s=float(i)*.5f;
        auto at=original.at(start+s);
        at.metres=s;
        at.speed=i?34.f:18.f;
        route.frames.push_back(at);
    }
    route.ends.fill(400.f);
    const auto first=route.at(0.f);
    const auto road=passRoad(first);
    for (float s=0.f;s<270.f;s+=2.f) {
        const auto r=passRoad(route.at(s));
        require(r.road && r.road==road.road && r.supports({Highway::laneWidth,PassKind::Regular}),
            "Orchard collector lost its left lane at a branch or taper");
    }
    Race actor(world,CarClass::SolsticeR,{},first.position,first.heading);
    actor.setWeather({Weather::HeavyRain,120.,17.f,.97f,1.f,.42f,1.f,{5.2f,0,-2.1f}});
    std::array<TrafficCar,3> queue{TrafficCar(actor.world(),CarClass::GritlineRoadster,{},701u),
        TrafficCar(actor.world(),CarClass::GritlineSedan,{},702u),
        TrafficCar(actor.world(),CarClass::GritlinePickup,{},703u)};
    relay::app::drive::Driver guide(route);
    float excursion=0;
    for (unsigned i=0;i<4800u && !guide.done();++i) {
        if (i%8==0) for (unsigned j=0;j<queue.size();++j) {
            auto& vehicle=queue[j].vehicle;
            auto p=route.at(30.f+14.f*float(j)+float(i)/240.f*6.f);
            vehicle.place(actor.world(),p.position,p.heading);
            auto state=vehicle.state;
            state.velocity=p.heading*6.f;
            vehicle.restoreMotion(actor.world(),state);
        }
        guide.tick(actor,queue);
        const auto p=guide.pose();
        const auto line=route.at(p.metres);
        const auto left=rf::normalized(rf::cross(V3{0,1,0},line.heading));
        const float x=rf::dot(p.position-line.position,left);
        require(x>-.15f && x<4.2f,"Guide steered into the Orchard gore or left the collector");
        excursion=std::max(excursion,x);
        for (const auto& traffic:queue) {
            const auto delta=traffic.vehicle.state.position-p.position;
            require(std::abs(rf::dot(delta,line.heading))>5.f || std::abs(rf::dot(delta,left))>2.3f,
                "Guide cut into the queue before it was clear");
        }
    }
    require(guide.done() && guide.overtakes && !guide.resets && excursion>3.65f,
        "Missed a clear wet-weather pass at Orchard");
}

void checkTightBends(const OpenWorld& world,const relay::app::drive::Itinerary& route) {
    const auto& start=route.frames.front();
    Race actor(world,CarClass::SolsticeR,{},start.position,start.heading);
    relay::app::drive::Driver guide(route);
    const auto& car=actor.racers.front().vehicle;
    bool entry=false,slip=false,recovered=false;
    for (unsigned i=0;i<60u*240u && guide.pose().metres<1000.f;++i) {
        guide.tick(actor,{});
        entry|=guide.input.handbrake>.2f;
        if (i%8u || rf::length(car.state.velocity)<4.f) continue;
        const auto forward=rf::transformVector(car.pose(1.f),{0,0,1});
        const float cosine=rf::dot(forward,rf::normalized(car.state.velocity));
        require(cosine>.96f,"Guided slide exceeded its yaw limit");
        if (entry && cosine<.995f) slip=true;
        if (slip && cosine>.9998f && !guide.input.handbrake) recovered=true;
    }
    require(entry && slip && recovered && guide.drifts>0,"No controlled brake, slip and recovery on the port bends");
}

void checkTimeline(const OpenWorld& world,const relay::app::drive::Itinerary& route) {
    using Bar=relay::DriveTimeline;
    static_assert(Bar::hit(Bar::left,Bar::center)==0.f && Bar::hit(Bar::left+Bar::span,Bar::center)==1.f);
    static_assert(Bar::hit(Bar::left+Bar::span*.5f,Bar::center)==.5f);
    static_assert(!Bar::hit(Bar::left-6.f,Bar::center) && !Bar::hit(Bar::left,Bar::center-11.f));
    const auto& start=route.frames.front();
    Race race(world,CarClass::VeloraGt,{},start.position,start.heading);
    relay::app::drive::Driver guide(route);
    const auto& car=race.racers.front().vehicle;
    for (float fraction:{.09f,.69f,.31f,.96f,1.f,0.f,.85f}) {
        const auto expected=route.at(fraction*route.ends.back());
        const float fuel=car.fuel;
        guide.seek(race,fraction);
        const auto actual=guide.pose();
        require(rf::flatDistance(actual.position,expected.position)<.02f &&
                rf::flatDistance(car.state.position,expected.position)<.02f && actual.leg==expected.leg &&
                std::abs(actual.speed-expected.speed)<.01f && car.fuel==fuel && race.trafficEnabled() &&
                guide.done()==(fraction==1.f) && guide.resets==0u,
                "Benchmark seek lost its centreline, car state or route leg");
        if (guide.done()) continue;
        for (int step=0;step<24;++step) {
            guide.tick(race);
            race.tick(1.f/240.f,guide.input,false,{},nullptr,guide.reserveAhead());
        }
        require(guide.pose().metres>=actual.metres && guide.pose().metres<actual.metres+10.f,
                "Driver resumed at an earlier pass or carried a previous progress value");
    }
}

void checkBenchmarkDrive(const OpenWorld& world) {
    using namespace drive_clearance;
    const Envelope car{{},{0,0,1},{0,0,20},4.6f,1.9f};
    const Envelope crossing{{-12,0,16},{1,0,0},{15,0,0},5.f,1.95f};
    require(closing(car,crossing,1.2f) && !closing(car,crossing,.25f),"Cross traffic prediction missed the common interval");
    auto bridge=crossing;
    bridge.center.y=6.f;
    require(!closing(car,bridge,1.2f),"A vehicle on the bridge blocked guided driving below");
    auto ahead=car;
    ahead.center={0,0,17};ahead.velocity={0,0,5};
    require(closing(car,ahead,1.1f) && !closing(ahead,car,1.1f),"Following car failed to anticipate braking");
    ahead.center.x=3.5f;
    require(!closing(car,ahead,1.1f),"An adjacent lane was treated as occupied");
    ahead.velocity.x=-3.f;
    require(closing(car,ahead,1.1f),"A cut-in did not trigger a brake request");
    const auto mist=[](float speed,float depth,bool grounded=true,float load=3000.f) {
        return wet_wake::sample(grounded,0.f,depth,.23f,load,speed,0.f,0.f).mistHz;
    };
    require(!mist(0.f,.001f) && !mist(30.f,0.f) && !mist(30.f,.002f,false) &&
        !mist(30.f,.002f,true,0.f),"Dry, unloaded or still wheels emitted mist");
    require(mist(15.f,.001f)>0.f && mist(30.f,.001f)>mist(15.f,.001f) &&
        mist(30.f,.009f)>mist(30.f,.001f),"Tire spray lost film or velocity response");
    using Route=relay::app::drive::Itinerary;
    using Kind=Route::Kind;
    const Route route(world);
    checkTimeline(world,route);
    for (unsigned i:{0u,1u}) {
        const float end=route.ends[i];
        require(rf::dot(route.at(end-5.f).heading,route.at(end+5.f).heading)>.95f,
            "Through checkpoint sends the benchmark back down its arrival lane");
    }
    checkStadium(world);
    checkBorrowedLanes(world,route);
    checkPassingOptions(world,route);
    checkStagedReturn(world,route);
    checkNarrowMeeting(world,route);
    checkFoxgloveMeeting(world,route);
    checkBlockedPass(world,route);
    checkSignalHold(world,route);
    checkSouthhavenTurn(world,route);
    checkOrchardQueue(world,route);
    checkTightBends(world,route);
    require(route.frames.size()>10000 && route.frames.size()<=24000,"Drive must fit the performance trace");
    require(route.poseAt(0.).metres==route.frames.front().metres &&
            route.poseAt(route.duration()+1.).metres==route.ends.back(),"Live drive endpoints changed");
    for (const int fps:{15,45,144,360}) {
        float previous=-1.f;
        for (int i=0;i<fps*10;++i) {
            const auto p=route.poseAt(double(i)/fps);
            require(p.metres>previous && std::abs(rf::length(p.heading)-1.f)<.001f,
                    "Live drive paused or reversed at a non-30 Hz render cadence");
            previous=p.metres;
        }
        require(std::abs(route.poseAt(double(10*fps)/fps).metres-route.frames[10*Route::hz].metres)<.001f,
                "Live route depends on the presentation rate");
    }
    const auto full=route.schedule(false),sample=route.schedule(true);
    require(std::ranges::all_of(full,[](auto k){return k==Kind::Timed;}),"Missing frame in continuous drive");
    require(std::count(sample.begin(),sample.end(),Kind::Timed)==18*18 && sample.back()==Kind::Timed,
            "Sampled route is missing a window or the airport");
    bool ridge=false,core=false;
    unsigned stadiumFrames=0;
    float lastHour=16.f;
    const auto& stop=route.stops[2];
    require(stop.motorway && stop.motorway->section==0u && stop.motorway->side<0.f &&
            route.hourAt(route.stadiumPass)==21.f && route.hourAt(route.ends.back())==22.f,
            "Stadium pass must stay on the M40 through lane at night");
    float last=-1.f;
    unsigned windows=0;
    for (std::size_t i=0;i<route.frames.size();++i) {
        const auto& p=route.frames[i];
        require(p.metres>last && p.metres-last<2.6f && std::abs(rf::length(p.heading)-1.f)<.001f,
                "Drive has discontinuous stationing or heading");
        last=p.metres;
        const float hour=route.hourAt(p.metres);
        require(hour>=lastHour && hour-lastHour<.002f && p.leg==route.legAt(p.metres),
                "Route clock jumped or the guide selected a different leg");
        lastHour=hour;
        if (sample[i]!=Kind::Timed) continue;
        if (p.sector=="Stadium at night") {
            const auto road=cityLayout().highway().contact(p.position,.4f);
            require(core && road && road->section==0u && hour>20.75f && hour<21.1f &&
                    rf::flatDistance(stadium::origin,p.position)<740.f,
                    "Timed stadium window missed the M40 or the night lighting");
            ++stadiumFrames;
        }
        if (!i || sample[i-1]!=Kind::Timed) {
            require(i>=4 && std::all_of(sample.begin()+i-4,sample.begin()+i,
                    [](auto k){return k==Kind::Lead;}),"Sample timing includes a gap");
            ++windows;
        }
        ridge|=p.position.y>85.f && p.position.x<-2500.f && p.position.z<-2350.f;
        core|=ridge && rf::flatDistance(p.position,{})<80.f;
    }
    require(windows==18 && stadiumFrames==72 && core && route.frames.front().sector=="Southhaven" &&
            rf::flatDistance(route.frames.back().position,cityLayout().roadPosition(cityLayout().airportArrival()))<6.f,
            "Expected docks, ridge, downtown, M40 stadium and airport in that order");
}

void southhavenAccess() {
    using namespace route_detail;
    const auto& city=cityLayout();
    testHarborSurfaces(city);
    testRegionalMaterials();
    testStreamPlan();
    const auto& roads=city.highway().sections();
    const auto pass=std::ranges::find(roads,"M4 Highland Pass",&HighwaySection::name);
    require(pass!=roads.end() && pass->length()>8800.f,"M4 is missing its extended outer alignment");
    bool river=false,outerEast=false,outerSouth=false;
    for (const auto& at:pass->stations) {
        const auto p=at.center;
        outerEast|=p.x<-3900.f;
        outerSouth|=p.z<-4100.f;
        river|=p.z<-3900.f && city.waterAt(p.x,p.z) &&
            p.y-CityLayout::waterLevel>=Highway::waterClearance+Highway::deckThickness;
    }
    require(river && outerEast && outerSouth,"M4 must cross the southern river and reach the eastern flank");
    float west=0.f;
    for (const auto& junction:city.junctions()) west=std::max(west,junction.position.x);
    require(port::westLimit<=west && west-port::westLimit<.1f &&
            city.waterAt(west-2.f,-3420.f) && !city.waterAt(west+2.f,-3420.f),
            "The tidal basin exceeds the city or stops short of the westernmost junction");
    std::array<bool,4> routed{};
    for (unsigned index=0;index<roads.size();++index) {
        const auto& link=roads[index];
        if (!link.regionalLink()) continue;
        const auto& src=roads.at(link.sourceHighway);
        const auto& dst=roads.at(link.mergeHighway);
        const unsigned k=link.interchange-56;
        const auto outside=k<2?"M5 Northstar":"M6 Portway";
        const bool toPass=k==1 || k==2;
        require(!routed.at(k) && src.name==(toPass?outside:"M4 Highland Pass") &&
            dst.name==(toPass?"M4 Highland Pass":outside) && link.lanes()==2,
            "An outer motorway pair is missing or reversed");
        const auto at=src.at(link.sourceMergeDistance-90.f*Highway::travelSign(link.sourceMergeSide));
        const HighwayContact deck{.height=at.center.y,.distance=at.distance,
            .offset=link.sourceMergeSide*Highway::laneCenter(1),.section=link.sourceHighway};
        for (const auto& exit:roads) {
            if (exit.mainline() || exit.connector() || exit.entrance || exit.mergeHighway!=link.mergeHighway ||
                exit.mergeSide!=link.mergeSide || (exit.mergeDistance-link.mergeDistance)*Highway::travelSign(exit.mergeSide)<=0.f)
                continue;
            const auto path=fastestRoute(city,{},{{exit.street,10.f},-1},deck);
            if (std::ranges::any_of(path,[&](const auto& leg){
                return leg.surface==RouteSurface::Ramp && leg.section==index && leg.end>leg.start;
            })) {
                routed[k]=true;
                break;
            }
        }
    }
    require(std::ranges::all_of(routed,[](bool ok){return ok;}),"A direct link has no onward route");
    const Track harbor(Venue::HarborInterchangeCircuit);
    for (float s=10.f;s<harbor.length();s+=10.f)
        require(std::abs(harbor.gap(s,harbor.project(harbor.at(s).position).s))<1.f,
            "Harbor Interchange backtracks over the same race checkpoint");
    const auto m4=unsigned(pass-roads.begin());
    for (const auto& [from,to]:std::array{std::pair{1u,m4},std::pair{m4,1u}}) {
        const auto exit=std::ranges::find_if(roads,[&](const HighwaySection& r){
            return !r.mainline() && !r.connector() && !r.entrance && r.mergeHighway==to && r.mergeSide<0.f;
        });
        require(exit!=roads.end(),"No onward exit from Southgate");
        const auto start=roads[from].at(104.f);
        const auto path=fastestRoute(city,{},{{exit->street,10.f},-1},HighwayContact{.height=start.center.y,
            .distance=start.distance,.offset=Highway::laneCenter(1),.section=from});
        require(std::ranges::any_of(path,[&](const auto& leg){
            if (leg.surface!=RouteSurface::Ramp) return false;
            const auto& road=roads[leg.section];
            return road.sourceTerminal && road.mergeTerminal && road.sourceHighway==from && road.mergeHighway==to;
        }),"Southgate guidance sends through traffic onto a turning ramp");
    }
    const OpenWorld world;
    const auto& pins=world.waypoints();
    const auto it=std::ranges::find_if(pins,[](const auto& p){return p.destination==DestinationKind::Port;});
    require(it!=pins.end(),"No cargo port marker");
    checkBenchmarkDrive(world);
    const auto arrival=world.travelArrival(*it);
    require(arrival && arrival->first.x>3700.f && arrival->first.z<-3150.f &&
        city.waterDistance(arrival->first.x,arrival->first.z)>10.f,"Dock arrival is off the quay");
    require(city.waterAt(4050,-3420) && city.waterAt(3550,-4030) &&
        !city.waterAt(4050,-3245) && !city.waterAt(4050,-3595),"Piers and dock basins no longer align");
    unsigned access=0;
    for (const auto& r:roads) {
        if (r.interchange!=55u || r.mainline() || r.connector()) continue;
        const auto& main=roads[r.mergeHighway];
        require(main.name=="M6 Portway","The Southhaven exit must be on the Portway");
        const auto deck=main.at(r.mergeDistance-130.f*Highway::travelSign(r.mergeSide));
        const auto path=r.entrance
            ?fastestRoute(city,{it->road,0},{{r.street,city.streets()[r.street].length*.6f},1},std::nullopt)
            :fastestRoute(city,{},{it->road,0},HighwayContact{.height=deck.center.y,.distance=deck.distance,
                .offset=r.mergeSide*Highway::laneCenter(1),.section=r.mergeHighway});
        require(!path.empty() && std::ranges::any_of(path,[&](const RoadLeg& leg) {
            return r.entrance ? leg.surface==RouteSurface::Street && leg.section==r.street :
                leg.surface==RouteSurface::Ramp && &roads[leg.section]==&r;
        }),"Port access is disconnected from the local street grid");
        ++access;
    }
    require(access==4u,"Southhaven needs an exit and entrance for both carriageways");
    for (const float z:{-3225.f,-3575.f}) {
        const auto pier=city.nearestRoad({4110,0,z},true);
        require(city.streets()[pier.street].name.ends_with("Cargo Pier") &&
            !fastestRoute(city,{it->road,0},{pier,0},std::nullopt).empty() &&
            !fastestRoute(city,{pier,0},{it->road,0},std::nullopt).empty(),"Pier road has no public return path");
    }
}

void pairedAccessAndOuterDestinations() {
    const auto& city=cityLayout();
    const auto& highway=city.highway();
    const auto& sections=highway.sections();
    const auto& ring=sections.front();
    const OpenWorld world;
    for (unsigned index=0;index<sections.size();++index) {
        const auto& road=sections[index];
        if (!road.mainline() && !road.regionalLink() && road.interchange<60) continue;
        const auto click=road.at(road.length()*.5f).center;
        const auto pin=world.mapWaypoint(click,1.f);
        require(pin.motorway && pin.motorway->section==index && world.travelArrival(pin),
                "A motorway destination snapped to a different road");
        Navigation route;
        route.select(city,world.waypoints().front().position,pin);
        const auto path=route.plannedPath();
        require(!path.empty() && rf::distance(path.back(),pin.position)<5.f,
                "Motorway navigation ends away from its selected lane");
    }
    unsigned appended=0;
    constexpr std::array localExchanges{46u,47u,48u,49u,50u,51u,54u,55u,60u,61u,62u,63u,64u,65u,66u,67u};
    std::array<unsigned,localExchanges.size()> movements{};
    for (const auto& approach:city.motorwayApproaches()) {
        if (!approach.appendedBeltway) continue;
        const auto ramp=std::ranges::find_if(sections,[&](const HighwaySection& section) {
            return !section.mainline() && !section.connector() && section.street==approach.street;
        });
        require(ramp!=sections.end() && (sections.at(ramp->mergeHighway).mainline() || sections.at(ramp->mergeHighway).regionalLink()),
            "A new slip road does not connect to a motorway");
        const auto& feeder=city.streets()[approach.street];
        const auto start=ramp->stations.front().center;
        require(feeder.rampDirection==(ramp->entrance?1:-1) &&
            feeder.junctions[0]!=feeder.junctions[1] && std::abs(city.elevation(start.x,start.z)-start.y)<.13f,
            "A new slip road has the wrong direction or a step at its street connection");
        if (approach.trunk) {
            const auto& host=sections[ramp->mergeHighway];
            require(!ramp->connector() && (host.regionalLink()?host.interchange==approach.trunk:
                approach.trunk>=3u && approach.trunk<=6u && host.name.starts_with("M"+std::to_string(approach.trunk)+" ")) &&
                std::ranges::find(localExchanges,ramp->interchange)!=localExchanges.end(),
                "A regional ramp leads to the wrong motorway");
            const auto bit=1u<<((ramp->mergeSide>0.f?2u:0u)+unsigned(ramp->entrance));
            auto& movement=movements[std::ranges::find(localExchanges,ramp->interchange)-localExchanges.begin()];
            require(!(movement&bit),"Duplicate local ramp on a regional motorway");
            movement|=bit;
            if (ramp->entrance) continue;
            const auto entry=std::ranges::find_if(sections,[&](const HighwaySection& other) {
                return other.entryRamp() && other.mergeHighway==ramp->mergeHighway &&
                    other.interchange==ramp->interchange && other.mergeSide==ramp->mergeSide;
            });
            require(entry!=sections.end(),"A regional exit has no matching return ramp");
            const auto separation=(entry->mergeDistance-ramp->mergeDistance)*Highway::travelSign(ramp->mergeSide);
            require(separation>2.f*Highway::accelerationLength(ramp->mergeHighway) && separation<750.f,
                "Exit and re-entry are out of sequence or too far apart");
            using namespace route_detail;
            const auto link=fastestRoute(city,{{ramp->street,.5f},-1},{{entry->street,.5f},1},std::nullopt);
            float length=0.f;
            for (const auto& leg:link) {
                require(leg.surface==RouteSurface::Street,"Paired ramps force a motorway detour");
                length+=std::abs(leg.end-leg.start);
            }
            require(!link.empty() && length<650.f,"Paired ramps lack a short public road connection");
            continue;
        }
        ++appended;
        require(ramp->mergeHighway==0u,"A new slip road does not connect to the Beltway");
        const bool paired=std::ranges::any_of(sections,[&](const HighwaySection& candidate) {
            if (candidate.mainline() || candidate.connector() || candidate.mergeHighway!=0u ||
                candidate.interchange!=ramp->interchange || candidate.mergeSide!=ramp->mergeSide ||
                candidate.entrance==ramp->entrance) return false;
            const float entry=ramp->entrance?ramp->mergeDistance:candidate.mergeDistance;
            const float exit=ramp->entrance?candidate.mergeDistance:ramp->mergeDistance;
            const float gap=ring.station((entry-exit)*Highway::travelSign(ramp->mergeSide));
            const auto first=feeder.junctions[0], second=city.streets()[candidate.street].junctions[0];
            const bool sharedRoad=first==second || std::ranges::any_of(city.junctions()[first].streets,[&](unsigned index) {
                const auto& road=city.streets()[index];
                return !road.rampDirection && road.length<320.f &&
                    (road.junctions[0]==second || road.junctions[1]==second);
            });
            return gap>180.f && gap<650.f && sharedRoad;
        });
        require(paired,"A new Beltway slip has no paired exit-before-entrance at its local junction");
    }
    require(appended>=5u,"Too few new paired Beltway slips");
    require(std::ranges::all_of(std::span(movements).first(8),[](unsigned mask){return mask==15u;}) &&
        std::ranges::all_of(std::span(movements).subspan(8),[](unsigned mask){return mask==3u || mask==12u;}),
        "A regional interchange lacks an entry or exit on one carriageway");

    const auto& places=world.waypoints();
    const V3 origin=city.facility(Facility::Safehouse).stall();
    const auto distances=routeDistances(city,origin,places);
    require(distances.size()==places.size(),"The map is missing road distances");
    unsigned landmarks=0,events=0;
    std::array<bool,4> regions{};
    for (std::size_t n=0;n<places.size();++n) {
        const auto& place=places[n];
        const bool site=place.destination && outerLandmark(*place.destination);
        const bool event=place.event && *place.event>=Venue::NorthwoodCircuit && !airportRace(*place.event) && !northstarRace(*place.event);
        if (place.facility==Facility::Safehouse) require(distances[n]==0.f,"The current garage is not at distance zero");
        if (!(site || event)) continue;
        landmarks+=site;
        events+=event;
        require(!city.insideBeltway(place.position),"A new outskirts destination is inside the Beltway");
        require(std::isfinite(distances[n]) && distances[n]>=rf::flatDistance(origin,place.position)-1.f,
            "An outskirts map entry has no valid driving distance");
        require(!event || world.track(*place.event).length()>950.f,"An outskirts event has no complete course");
        const unsigned region=unsigned(place.position.x>=0.f)+2u*unsigned(place.position.z>=0.f);
        if (event) regions[region]=true;
        Navigation guidance;
        guidance.select(city,origin,place);
        require(!guidance.unavailable() && guidance.remaining()>100.f &&
            std::abs(guidance.remaining()-distances[n])<std::max(40.f,distances[n]*.065f),
            "An outskirts distance does not agree with the navigable road route");
    }
    require(landmarks==4u && events==6u && std::ranges::all_of(regions,[](bool hasEvent) {return hasEvent;}),
        "The outskirts content is missing in a district");

    const auto& road=city.streets()[city.airportArrival().street];
    const float a=road.length*.24f,b=road.length*.74f;
    const V3 start=city.roadPosition({city.airportArrival().street,a});
    const Waypoint end=world.roadWaypoint(city.roadPosition({city.airportArrival().street,b}));
    const auto local=routeDistances(city,start,std::span(&end,1u));
    require(std::abs(local.front()-(b-a))<.5f,"A short route on the same road detours through a junction");
}

void motorwayConeCrossing() {
    const auto& highway=cityLayout().highway();
    const auto& openings=highway.medianOpenings();
    require(!openings.empty(),"The motorway has no cone-divided crossover");
    const auto& opening=openings.front();
    const auto& road=highway.sections()[opening.section];
    constexpr unsigned centerCone=HighwayMedianOpening::coneCount/2u;
    const auto crossing=road.at(opening.coneStation(centerCone));
    const OpenWorld map;
    Race race(map,CarClass::ToyotaCorolla,{},crossing.at(-9.f),crossing.right);
    const auto blocked=[&](HighwayStation at) {
        return race.world().occluded(at.at(-2.f)+V3{0,.4f,0},at.at(2.f)+V3{0,.4f,0},{.staticOnly=true});
    };
    require(!blocked(crossing) && blocked(road.at(opening.start-3.f)) && blocked(road.at(opening.end+3.f)),
        "A crossover is blocked or loses the adjacent concrete walls");
    const auto& cones=race.trafficCones();
    require(cones.size()==(openings.size()+1u)*HighwayMedianOpening::coneCount,"A motorway opening is missing cones");
    const auto& city=cityLayout();
    const auto& airportGap=city.airportMedianOpening();
    const auto& m3=city.streets()[airportGap.section];
    require(m3.airportExpress && airportGap.end-airportGap.start>=35.f,"The M3 median opening is too short");
    for (unsigned index=0;index<HighwayMedianOpening::coneCount;++index) {
        const auto& prop=cones[cones.size()-HighwayMedianOpening::coneCount+index];
        const auto state=race.world().state(prop.body);
        require(state.motion==jsd::MotionType::Dynamic &&
            rf::flatDistance(state.position,m3.at(airportGap.coneStation(index)))<.02f,
            "The airport crossover is missing a pushable cone");
    }
    const auto body=cones[centerCone].body;
    const auto before=race.world().state(body);
    require(before.motion==jsd::MotionType::Dynamic && race.world().massProperties(body).massKg<6.,
        "A crossover cone is not a lightweight dynamic prop");
    auto& player=race.racers.front().vehicle;
    race.world().velocity(player.body,crossing.right*17.f);
    player.finishTick(race.world());
    for (unsigned tick=0;tick<55u;++tick) race.tick(1.f/60.f,{.throttle=.4f});
    const auto after=race.world().state(body);
    require(rf::dot(after.position-before.position,crossing.right)>.25f &&
        rf::dot(player.state.position-crossing.center,crossing.right)>.50f && player.damage.body<=.01f,
        "The car cannot push a cone aside and drive through the crossover");
}

void standings() {
    Championship championship;
    Tune selected{2,2,1};
    selected.parts[unsigned(UpgradePart::Brakes)]=UpgradeTier::Performance;
    championship.start(CarClass::Boss302,selected);
    auto order = initialGrid();
    std::array<bool,fieldSize> classified{};
    classified.fill(true);
    classified[2]=false;
    for (unsigned i=0;i<roundCount;++i)
        championship.score(order,classified);
    require(championship.round==roundCount && championship.entries[1].points==100 && championship.entries[2].points==0,
            "standings scoring regression");
    require(championship.standings().front()==1,"championship tie-break order regression");
    const auto path=std::filesystem::temp_directory_path()/
        ("relay-series-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())+".txt");
    const bool saved=championship.save(path) && championship.save(path);
    Championship restored;
    const bool loaded=restored.load(path);
    require(saved && loaded && restored.model==CarClass::Boss302 && restored.round==roundCount &&
        restored.entries[1].points==100 && restored.tune==selected,
            "tournament persistence failed");
    {
        std::ofstream legacy(path,std::ios::trunc);
        legacy<<"APEX_RELAY_SERIES 1\n1 0 2 1 0 2\n";
        for (unsigned i=0;i<fieldSize;++i) legacy<<"0 0 0 0\n";
    }
    const bool loadedLegacy=restored.load(path);
    std::filesystem::remove(path);
    require(loadedLegacy && restored.model==CarClass::Boss302 && restored.tune==Tune{},
        "a championship from 0.14 could not be resumed");
}
void fullRace(Venue venue,CarClass model,bool strict,const WeatherFrame* weather=nullptr) {
    constexpr float step=1.f/120.f;
    Race race(venue,model,{},trackInfo(venue).laps,initialGrid());
    if (weather) race.setWeather(*weather);
    while (!race.finished()) {
        race.tick(step,{},true);
        race.takeImpacts();
    }
    unsigned finished=0;
    std::cout<<trackInfo(venue).name<<" / "<<carSpec(model).name;
    if (weather) std::cout<<" / "<<weatherName(weather->kind);
    std::cout<<" "<<race.elapsed()<<" s\n";
    for (auto i:race.order()) {
        const auto& r=race.racers[i];
        finished+=r.progress.finish>0;
        std::cout<<"  "<<race.opponent(i).name<<" time="<<r.progress.finish<<" gate="<<r.progress.passed<<" recoveries="<<r.recoveries
                 <<" damage="<<r.vehicle.damage.body<<" fuel="<<r.vehicle.fuel<<'\n';
    }
    if (strict)
        require(race.racers[0].progress.finish>0 && finished>=5,"race failed to produce a competitive finish");
}
}
int main() {
    try {
        {
            scene_detail::RouteMomentum prediction;
            require(prediction.update(56.f,.016f,false)==56.f,"A fresh route lost the measured speed");
            for (int i=0;i<4;++i) prediction.update(0.f,.1f,true);
            require(prediction.speed>40.f,"Hard braking dropped read-ahead too early");
            require(prediction.update(0.f,.016f,false)==0.f,"A changed route retained stale requests");
            prediction.update(24.f,.016f,false);
            for (int i=0;i<11;++i) prediction.update(0.f,.1f,true);
            require(prediction.speed==0.f,"A stationary car kept predicting indefinitely");
            float chaseYaw=0.f;
            for (int i=0;i<24;++i) {
                const float next=scene_detail::advanceChaseYaw(chaseYaw,i%2?rf::pi:-rf::pi,1.f/12.f);
                const auto step=std::remainder(next-chaseYaw,2.f*rf::pi);
                require(step>=-.0001f && step<=.4001f,"Chase camera snapped on a reversing car");
                chaseYaw=next;
            }
            require(std::abs(std::abs(chaseYaw)-rf::pi)<.003f,"Reverse chase never reached travel direction");
            scene_detail::CornerRetention turn;
            turn.begin({0,0,0});
            for (unsigned index=0;index<60u;++index) turn.keep(index);
            turn.advance({1,0,2},.08f);
            require(turn.count==20u && turn.batches.back()==19u,"Turn retention overflowed its nearest structural slots");
            for (int tick=0;tick<14;++tick) turn.advance({},.1f);
            require(!turn.count,"A stopped car retained old meshes indefinitely");
            turn.begin({});
            turn.keep(14);
            turn.advance({0,0,50},.01f);
            require(!turn.count && !turn.remaining,"A teleport carried stale road geometry");
            using Warm=scene_detail::ViewWarmup;
            Warm warm;
            require(warm.step(1,0,false,false,0)==Warm::State::Working,"Missing structures bypassed loading");
            for (int i=0;i<10;++i)
                require(warm.step(0,1,false,false,1)==Warm::State::Working,"Texture preparation timed out too soon");
            require(warm.step(0,0,true,false,0)==Warm::State::Working &&
                warm.step(0,0,false,false,0)==Warm::State::Ready,"A new mesh needs another visibility pass");
            for (int i=0;i<5;++i) warm.step(1,0,false,false,0);
            require(warm.step(1,0,false,false,0)==Warm::State::Stalled,"Unresolvable loading must terminate");
        }
        relay::testCityLod();
        relay::testRainCover();
        suburbanYardsAndTrafficLights();
        temporalScaleUnderLoad();
        sceneryVisibility();
        junctionGuidance();
        geometry();
        scenery::test::bridgeSeams();
        scenery::test::fixtureClearance();
        scenery::test::workshopFloors();
        boundaryAndRivals();
        terrainResponses();
        worldConnections();
        riverAndAirport();
        airportForkClearance();
        airportFlightsAndParkway();
        metroNetwork();
        pairedAccessAndOuterDestinations();
        southhavenAccess();
        waterfrontRecovery();
        waypointRouting();
        motorwayRoutingGraph();
        parkingAndFuel();
        destinationRouting();
        cityNetwork();
        superchargerShift();
        circuitFactoryInstallation();
        streetDetails();
        motorwayLightingAndFinish();
        relay::verifyFoliage(require);
        relay::verifyRegistration(require);
        relay::testTireSmoke();
        relay::test::speedOptics(Skidpad{});
        relay::test::ventSteam();
        relay::test::windowRooms();
        relay::test::facadePalette();
        relay::verifyClockToggle(require);
        relay::verifyVehicleShadowContacts(require);
        relay::verifyWheelSupport(require);
        relay::test::streamedTrees(require);
        speedwayServiceAndWear();
        relay::test::regionalRoads(require);
        relay::test::careerAutosave(require);
        pavementMaterials();
        weatherAndSignals();
        ambientTrafficFleet();
        cabinOccupancyAndParking();
        loadingCinema();
        minimapCompass();
        minimapDistrictLabel();
        ambientTraffic();
        checkpoints();
        raceRecordsAndProgress();
        racingLineGuidance();
        tuningAndImpact();
        partTuning();
        careerCarRatings();
        sameClassGrid();
        paintShopAndLegacyRoster();
        aerodynamicGrip();
        speedSensitiveSteering();
        stabilityAndDrift();
        wetSteeringUnderPower();
        wetHighSpeedStability();
        playerHeadlightAim();
        worldMapOrientation();
        mustangRosterMigration();
        rivalIntervals();
        tireContactForces();
        grip();
        stopping();
        automaticTransmission();
        electricDrive();
        collisionIntegration();
        visualCrashSeverity();
        roadsideSignBreakaway();
        districtBreakaway();
        roadsideFurnitureBreakaway();
        roadsideStreaming();
        terrainCrashIntegration();
        trafficCollisionIntegration();
        playerReset();
        careerEconomyAndGrids();
        expandedCity();
        highwayEntranceGuidance();
        motorwayConeCrossing();
        standings();
        for (auto venue:seriesVenues)
            fullRace(venue,CarClass::Boss302,true);
        const WeatherFrame storm{Weather::HeavyRain,23.,19.f,.94f,1.f,.56f,.98f,{-7.f,0,1.f}};
        fullRace(Venue::River,CarClass::Boss302,true,&storm);
        std::cout<<"Simulation checks passed\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr<<e.what()<<'\n';
        return 1;
    }
}
