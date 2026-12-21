#include "game.hpp"
#include "geometry.hpp"
#include "northstar.hpp"
#include "road_markings.hpp"
#include "verify_junction_lighting.hpp"
#include <set>
#include <tuple>

#include <bit>
#include <fstream>
#include <iostream>
#include <iterator>
#include <numeric>
#include <sstream>

namespace relay::app {

const HighwayGuideSign* Game::verifyMotorwaySigns(const CityLayout& city,const WorldArt& art) {
    const auto require=[](bool passed,const char* message) { if (!passed) throw std::runtime_error(message); };
    require(art.streetSigns>=60 && art.highwaySigns>=20 && art.highwaySignLights.size()>art.highwaySigns,
        "City or beltway road signs are missing");
    const auto& highway=city.highway();
    const auto& sections=highway.sections();
    std::vector<std::array<unsigned,2>> guides(sections.size());
    std::vector<unsigned> entries(sections.size()),departures(sections.size());
    require(art.highwaySignLightOwners.size()==art.highwaySignLights.size(),"A motorway spotlight has no damage owner entry");
    unsigned earlyGuides=0,confirmations=0,entrancePanels=0;
    for (const auto& board:art.countdowns) {
        const auto& warning=board.plan;
        const auto& source=sections.at(warning.section);
        const auto at=source.at(warning.station);
        const float direction=Highway::travelSign(warning.side);
        const auto& exit=sections.at(warning.exitRamp);
        require(exit.hasDeparture() && !source.entryRamp(),"A countdown points at or stands on an entrance");
        const auto along=[&](float end) {
            const float distance=(end-warning.station)*direction;
            return source.ring() && distance<0.f?distance+source.length():distance;
        };
        float distance=along(departureOpening(exit));
        if (warning.via!=~0u) {
            const auto& link=sections.at(warning.via);
            distance=(departureOpening(exit)-link.mergeDistance)*Highway::travelSign(link.mergeSide);
            distance+=link.length()+(warning.section==warning.via?-warning.station:along(link.sourceMergeDistance));
        }
        require(std::abs(distance-warning.metres)<.05f,"Incorrect warning distance on the motorway");
        require(rf::dot(rf::cross(at.right,V3{0,1,0})*direction,board.normal)<-.99f &&
            (board.median?source.mainline() && rf::flatDistance(board.support,at.center)<.05f:
            highway.hasBarrier(warning.section,warning.station,warning.side)),
            "Unprotected countdown or reverse-facing motorway sign");
        const auto nearMark=[&](int mark) {
            return std::abs(int(warning.metres)-mark)<=(warning.via==~0u?0:60);
        };
        guides[warning.exitRamp][0]|=nearMark(1000)?4u:nearMark(500)?2u:nearMark(200)?1u:0u;
        earlyGuides+=!nearMark(200);
    }
    require(art.distanceBoards.size()>=6u,"Missing route distance boards");
    const HighwayGuideSign* firstEntry=nullptr;
    for (const auto& sign:art.highwayGuideSigns) {
        require(sign.exitRamp>0u && sign.exitRamp<sections.size(),"A motorway guide points to an invalid ramp");
        const auto& ramp=sections[sign.exitRamp];
        if (sign.kind==HighwayGuideKind::Entrance) {
            const auto planned=motorwayEntryBoard(highway,sign.exitRamp,sign.station);
            require(planned && rf::distance(planned->support,sign.rightSupport)<.02f &&
                rf::dot(planned->normal,sign.normal)>.99f && sign.clearance>2.f && sign.clearance<2.5f,
                "A motorway entrance panel is off its ramp verge or faces away from the ramp");
            if (!firstEntry) firstEntry=&sign;
            ++entrancePanels;
            ++entries[sign.exitRamp];
            continue;
        }
        require(ramp.hasDeparture() && ramp.interchange>0u,
            "A motorway guide lacks a numbered departure");
        if (sign.kind==HighwayGuideKind::Confirmation) {
            const float travel=ramp.connector()?1.f:-1.f;
            const auto at=ramp.at(sign.station);
            const float split=ramp.stations[ramp.connector()?ramp.sourceLevelEnd:ramp.levelStart].distance;
            const float ledge=std::abs(ramp.edge(at,-travel))+Highway::barrierCenterOffset;
            const float offset=rf::dot(sign.rightSupport-at.center,at.right)*-travel;
            const auto forward=rf::cross(at.right,V3{0,1,0})*travel;
            require((sign.station-split)*travel>=12.9f && std::abs(offset-ledge)<.04f &&
                highway.hasBarrier(sign.exitRamp,sign.station,-travel) && rf::dot(forward,sign.normal)<-.99f,
                "A numbered exit confirmation is unprotected or faces away from the ramp");
            ++confirmations;
            ++departures[sign.exitRamp];
            continue;
        }
        const auto host=ramp.connector()?ramp.sourceHighway:ramp.mergeHighway;
        const auto& road=sections[host];
        const float side=ramp.connector()?ramp.sourceMergeSide:ramp.mergeSide;
        const float travel=Highway::travelSign(side);
        const float merge=ramp.connector()?ramp.sourceMergeDistance:ramp.mergeDistance;
        const float gap=ramp.connector()?(travel>0.f?ramp.sourceGapStart:ramp.sourceGapEnd):
            (travel>0.f?ramp.mergeGapStart:ramp.mergeGapEnd);
        const float opening=ramp.sourceTerminal?merge:merge+gap;
        const float approaching=(opening-sign.station)*travel;
        const float advance=road.ring()?std::remainder(approaching,road.length()):approaching;
        const auto at=road.at(sign.station);
        const float offset=rf::dot(sign.rightSupport-at.center,at.right)*side;
        const auto forward=rf::cross(at.right,V3{0,1,0})*travel;
        const float ledge=std::abs(road.edge(at,side))+Highway::barrierCenterOffset;
        require(rf::dot(forward,sign.normal)<-.99f && std::abs(offset-ledge)<.04f &&
            highway.hasBarrier(host,sign.station,side),
            "A motorway exit sign faces the wrong traffic or obstructs its right shoulder");
        if (sign.kind==HighwayGuideKind::Departure) {
            const float minimum=host==0u?30.f:24.f;
            require(!atMotorwayEntry(highway,host,sign.station,side) &&
                sign.clearance>=5.60f && advance+.01f>=minimum && advance<=160.f &&
                highway.hasBarrier(host,sign.station,-side),
                "A departure gantry intrudes on an entrance, a driving lane or an unprotected shoulder");
            ++guides[sign.exitRamp][1];
        }
    }
    for (unsigned index=1;index<sections.size();++index) {
        const auto& road=sections[index];
        if (road.mainline()) continue;
        if (road.entrance && !road.connector()) {
            require(entries[index]==1u && !guides[index][0] && !guides[index][1] && !departures[index],
                "A surface entrance needs one verge panel and no exit signs");
            continue;
        }
        if (guides[index][0]==7u && guides[index][1]==1u && departures[index]==1u) continue;
        throw std::runtime_error("Motorway exit lacks its lead-up or confirmation signs: "+
            std::string(sections[index].name));
    }
    require(earlyGuides>=9u && confirmations>=16u,"The motorway exits miss advance guides or numbered confirmations");
    require(entrancePanels==std::ranges::count_if(sections,[](const auto& road) {
        return road.entryRamp();
    }),"Motorway entrances lack verge direction panels");
    std::cout<<art.highwayGuideSigns.size()+art.countdowns.size()<<" motorway guides, including "<<earlyGuides<<
        " early warnings, "<<confirmations<<" numbered exit confirmations and "<<entrancePanels<<" ramp-side direction panels\n";
    require(firstEntry!=nullptr,"Missing ramp-side direction panel");
    return firstEntry;
}

void Game::verifyAdvanceSigns(const CityLayout& city,const WorldArt& art) {
    const auto require=[](bool passed,const char* message) { if (!passed) throw std::runtime_error(message); };
    const auto& signs=art.advanceSigns;
    const auto entranceDirections=highwayEntranceDirections(city);
    std::vector<bool> signedInterchanges(city.junctions().size());
    std::array<unsigned,4> suburbanGuides{};
    unsigned serviceGuides=0,upstreamGuides=0;
    for (const auto& sign:signs) {
        const auto& street=city.streets().at(sign.approach);
        const auto& node=city.junctions().at(sign.junction);
        const bool forward=street.junctions[1]==sign.junction;
        const auto projection=street.project(sign.position);
        require(std::ranges::find(street.junctions,sign.junction)!=street.junctions.end() &&
            projection.offset*(forward?1.f:-1.f)>street.halfWidth &&
            rf::dot(sign.normal,street.heading(projection.along,forward))<-.97f &&
            sign.advanceMetres>=node.radius+24.f && !city.highway().reserves(sign.position,1.f) &&
            (sign.directions==1u || sign.directions==2u),"An advance direction sign faces the wrong approach");
        for (unsigned i=0;i<sign.directions;++i) {
            const auto branch=sign.branches[i];
            require(branch!=sign.approach && std::ranges::find(node.streets,branch)!=node.streets.end() &&
                city.streets().at(branch).rampDirection>=0,
                "An advance direction sign points into a nonconnecting or exit-only street");
            if (city.streets()[branch].rampDirection>0) signedInterchanges[sign.junction]=true;
        }
        if (sign.entrance!=~0u) {
            const auto& direction=entranceDirections[sign.approach][forward];
            require(direction && sign.entrance==direction->entrance && sign.branches[0]==direction->branch,
                "An advance sign points away from the next reachable highway entrance");
            upstreamGuides+=sign.entrance!=sign.branches[0];
        }
        if (street.outskirts && city.urbanDensity(sign.position)<.22f)
            ++suburbanGuides[unsigned(sign.position.x>=0.f)+2u*unsigned(sign.position.z>=0.f)];
        serviceGuides+=sign.service;
    }
    const auto interchanges=std::count(signedInterchanges.begin(),signedInterchanges.end(),true);
    std::cout<<signs.size()<<" advance direction signs across "<<interchanges<<" signed entrance junctions, "
        <<serviceGuides<<" directions to services, "<<upstreamGuides<<" upstream entrance guides\n";
    require(signs.size()>=150u && interchanges>=12 && serviceGuides>=8u && upstreamGuides>=35u &&
        std::ranges::all_of(suburbanGuides,[](unsigned count) { return count>0u; }),
        "The advance guides miss important suburban, service or motorway approaches");
}

// Test the *placed* hardware against the same banked surface used by tyres.
// Placement reservations alone cannot detect an omitted or mis-sized fixture.
static void verifyMotorwayLights(const Highway& motorway,const WorldArt& world) {
    if (!world.fixtureAudit.checked || world.fixtureAudit.conflicts)
        throw std::runtime_error("Roadside fixture placement audit failed");
    const auto check=[&](V3 center,float halfHeight,bool support,unsigned owner) {
        const auto deck=motorway.contact(center,halfHeight);
        if (!deck || center.y-halfHeight>=deck->height+Highway::streetClearance) return;
        if (support) {
            // Supports may stand on a barrier or median, but never inside
            // a travel lane. Include widening auxiliary lanes at merges.
            const auto& road=motorway.sections().at(deck->section);
            const float across=std::abs(deck->offset);
            if (road.mainline() && across<Highway::innerLaneEdge) return;
            const float extra=road.at(deck->distance).auxiliary(deck->offset);
            if (across>road.laneHalfWidth()+extra+Highway::auxiliaryBuffer(extra)) return;
        }
        throw std::runtime_error("Light fixture "+std::to_string(owner)+" obstructs motorway "+
            std::to_string(deck->section)+" at "+std::to_string(deck->distance)+" m");
    };
    for (const auto& head:world.signalHeads)
        check(head.position,head.horizontal?.23f:.52f,false,head.roadsideSign);
    for (const auto& post:world.obstacles)
        if (post.roadsideKind==RoadsideKind::TrafficLight || post.roadsideKind==RoadsideKind::StreetLight)
            check(post.position,post.halfExtent.y,true,post.roadsideSign);
    for (unsigned i=0;i<world.roadsideLightOwners.size();++i) {
        const auto owner=world.roadsideLightOwners[i];
        if (owner!=~0u) check(world.lights.at(i).position,0.f,false,owner);
    }
}

static void verifyNorthstar(const CityLayout& city,const WorldArt& world) {
    using northstar::Route;
    constexpr auto origin=northstar::origin;
    const auto fail=[](std::string_view route,V3 p,std::string_view problem) {
        std::ostringstream error;
        error<<"Northstar "<<route<<" at ("<<p.x<<", "<<p.z<<") "<<problem;
        throw std::runtime_error(error.str());
    };
    // Test the actual collision boxes, including long walls whose centres can
    // be well outside the lane. Project pitched boxes onto the driving plane.
    struct Footprint {
        V3 center,across,along;
        float width,depth;
        float reach(V3 axis) const {
            return std::abs(rf::dot(axis,across))*width+std::abs(rf::dot(axis,along))*depth;
        }
        bool overlaps(const Footprint& other) const {
            for (auto axis:{across,along,other.across,other.along})
                if (std::abs(rf::dot(other.center-center,axis))>reach(axis)+other.reach(axis)) return false;
            return true;
        }
        bool contains(V3 p) const {
            return std::abs(rf::dot(p-center,across))<=width && std::abs(rf::dot(p-center,along))<=depth;
        }
    };
    std::vector<Footprint> solids;
    for (const auto& ob:world.obstacles) {
        const auto h=ob.halfExtent;
        if (!northstar::reserved(ob.position,65.f+h.x+h.y+h.z)) continue;
        const float c=std::abs(std::cos(ob.pitch)),s=std::abs(std::sin(ob.pitch));
        const float vertical=c*h.y+s*h.z;
        if (ob.position.y+vertical<origin.y+.04f || ob.position.y-vertical>origin.y+2.6f) continue;
        solids.push_back({ob.position,rf::rotate({1,0,0},ob.yaw),rf::rotate({0,0,1},ob.yaw),h.x,c*h.z+s*h.y});
    }
    // Catch scenery-only parcels too, including a rear wing with no separate
    // collider. Do not rely on the same rejection logic as the parcel planner.
    const auto plot=[&](V3 p,V3 right,V3 front,float w,float d) {
        if (northstar::reserved(p,65.f+w+d)) solids.push_back({p,right,front,w,d});
    };
    for (const auto& b:world.mapBuildings) {
        plot(b.center,b.right,b.front,b.halfWidth,b.halfDepth);
        if (b.rearWing) plot(b.rearWing->center,b.right,b.front,b.rearWing->halfWidth,b.rearWing->halfDepth);
    }
    for (const auto& park:world.mapRecreation)
        plot(park.center,park.right,park.front,park.halfWidth,park.halfDepth);

    unsigned guards=0,contacts=0;
    float metres=0.f;
    const auto corridor=[&](std::string_view name,V3 a,V3 b,float half,bool oval) {
        const float span=rf::flatDistance(a,b);
        if (!(span>.001f)) fail(name,a,"has an invalid station");
        const V3 forward=rf::normalized({b.x-a.x,0.f,b.z-a.z}),side=rf::cross(forward,{0,1,0});
        const auto mid=(a+b)*.5f;
        const Footprint lane{mid,side,forward,half-.1f,span*.5f};
        for (const auto& box:solids) {
            if (!lane.overlaps(box)) continue;
            std::ostringstream problem;
            problem<<"is obstructed by a "<<2.f*box.width<<" x "<<2.f*box.depth<<" m footprint at ("
                <<box.center.x<<", "<<box.center.y<<", "<<box.center.z<<")";
            fail(name,mid,problem.str());
        }
        if (oval) {
            const auto rail=mid+side*22.f;
            if (northstar::edge(rail,Route::Access)>8.f) {
                if (std::ranges::none_of(solids,[&](const Footprint& box) { return box.contains(rail); }))
                    fail(name,rail,"has a gap in its perimeter guard");
                ++guards;
            }
        }
        // Check the tyre footprint itself down the centre and on both driving
        // lines, leaving rumble strips and the edges of merge tapers alone.
        const int steps=int(std::ceil(span/1.5f));
        for (int i=0;i<=steps;++i) {
            const auto center=rf::mix(a,b,float(i)/steps);
            for (float lateral:{0.f,half-.95f,.95f-half}) {
                const auto p=center+side*lateral;
                const auto hit=city.tirePatch(p,forward,.34f,.23f);
                if (!(hit.material.surface==Surface::Asphalt &&
                      hit.material.grip>=.99f*surfaceSpec(Surface::Asphalt).grip &&
                      std::abs(hit.height-origin.y)<.07f && hit.normal.y>.99f))
                    fail(name,p,"has a gap or step in the driveable asphalt");
                ++contacts;
            }
        }
        metres+=span;
    };
    constexpr std::array names{"oval","infield","pit lane","access"};
    for (const auto route:northstar::routes) {
        const auto& path=northstar::path(route);
        const auto name=names[unsigned(route)];
        if (path.size()<2u) fail(name,origin,"has no route");
        const auto onOval=[](V3 p) {
            return northstar::edge(p,Route::Oval)+northstar::halfWidth(Route::Oval)<.05f;
        };
        if (!onOval(path.back()) || (route!=Route::Access && !onOval(path.front())) ||
            (route==Route::Oval && rf::distance(path.front(),path.back())>.01f))
            fail(name,path.back(),"does not connect to the oval");
        for (std::size_t i=1;i<path.size();++i)
            corridor(name,path[i-1],path[i],northstar::halfWidth(route),route==Route::Oval);
    }
    const auto gate=northstar::path(Route::Access).front();
    const auto road=std::ranges::find(city.streets(),northstar::gateName,&CityStreet::name);
    if (road==city.streets().end() || road->access!=CityStreet::AirportAccess::Public ||
        road->travelDirection() || rf::flatDistance(road->at(road->length),gate)>.05f ||
        city.junctions().at(road->junctions.front()).streets.size()<2u)
        fail("gate",gate,"lacks a two-way connection to the public network");
    corridor("gate",road->start,gate,road->halfWidth,false);
    if (guards<400u || metres<3500.f) fail("circuit",origin,"has incomplete perimeter or route coverage");
    std::cout<<"Northstar verified "<<metres<<" m across the oval, infield, pit and gate, "
        <<guards<<" guard sections and "<<contacts<<" tyre contacts\n";
}

void verifyJunctionFixtures(const CityLayout& city,const WorldArt& worldArt) {
    const auto require=[](bool ok,const char* message) { if (!ok) throw std::runtime_error(message); };
    verifyMotorwayLights(city.highway(),worldArt);
    verifyNorthstar(city,worldArt);
    std::cout<<verifyJunctionLighting(city,worldArt)<<" intersections verified for wet-night lighting"<<std::endl;
    {
        std::set<std::tuple<unsigned,unsigned,unsigned>> lanes;
        for (const auto& head:worldArt.signalHeads) {
            require(head.street<city.streets().size() && head.junction<city.junctions().size(),
                "Signal head references a missing approach");
            const auto& road=city.streets()[head.street];
            const bool start=road.junctions[0]==head.junction;
            const auto& marks=approachMarkings(city,head.street,start);
            require((start || road.junctions[1]==head.junction) && marks.signalled &&
                head.stage==marks.stage && head.stageCount==marks.stageCount &&
                head.overnightFlash==marks.overnightFlash && head.lane<road.lanesPerDirection() &&
                lanes.emplace(head.junction,head.street,head.lane).second,
                "Repeated, misplaced or unsynchronised signal head");
            const float distance=start?head.station:road.length-head.station;
            require(head.station>0.f && head.station<marks.stop &&
                std::abs(head.station-marks.signalStation)<8.01f &&
                rf::flatDistance(head.position,road.at(distance,road.laneCenter(!start,head.lane)))<.22f,
                "An overhead head is misaligned with its receiving lane");
        }
        for (unsigned j=0;j<city.junctions().size();++j) {
            const auto& node=city.junctions()[j];
            for (auto id:node.streets) {
                const auto& road=city.streets()[id];
                if (!approachMarkings(city,id,road.junctions[0]==j).signalled) continue;
                for (unsigned lane=0;lane<road.lanesPerDirection();++lane)
                    require(lanes.contains({j,id,lane}),"A controlled approach has a missing lane head");
            }
        }
        std::cout<<lanes.size()<<" synchronised lane heads verified\n";
    }
}

void Game::verifyCityUpdate(const std::filesystem::path& out) {
    const auto require=[](bool passed,const char* message) { if (!passed) throw std::runtime_error(message); };
    std::filesystem::create_directories(out);
    {
        WorldArt index;
        index.indexBatches();
        for (unsigned segment=0;segment<34u;++segment) {
            const auto first=unsigned(index.lights.size());
            index.lights.push_back(gfx::pointLightLumens({float(segment)*6.f,-2.f,1.f},300.f,4.f));
            index.lights.push_back(gfx::pointLightLumens({float(segment)*6.f,2.f,1.f},300.f,4.f));
            index.entryLights.push_back(first+1u);
            index.indexNewBatches();
        }
        const auto verify=[&](const SceneVisibility& tree,const std::vector<unsigned>& ids,bool entrances) {
            std::vector<unsigned> found;
            tree.query([](const auto&) { return true; },[&](unsigned item,const auto&) { found.push_back(ids[item]); });
            std::ranges::sort(found);
            require(found.size()==34u,"Appended fixture trees lost or duplicated a light");
            for (unsigned i=0;i<found.size();++i)
                require(found[i]==2u*i+unsigned(entrances),"A streamed light was assigned to the wrong visibility tree");
        };
        verify(index.fixtureVisibility,index.fixtureLights,false);
        verify(index.entryLightVisibility,index.entryLights,true);
    }
    {
        const auto saved=menu_;
        menu_.graphics=graphics(GraphicsPreset::Minimal);
        setGraphics();
        show(Screen::Graphics);
        const auto rows=graphicsRows();
        const auto choice=std::find_if(rows.begin(),rows.end(),[](const GraphicsRow& row){
            return row.field==GraphicsField::TextureResolution;
        });
        require(choice!=rows.end(),"Texture quality is missing from the graphics menu");
        const int row=int(choice-rows.begin())+1;
        actGraphics({row});
        require(menu_.preset==GraphicsPreset::Custom &&
            menu_.graphics.renderer.textureQuality==gfx::TextureQuality::Low,
            "The simplified menu did not apply texture quality or missed the Custom preset");
        const auto stored=loadPreferences(persistence_);
        require(stored.menu.preset==GraphicsPreset::Custom && stored.menu.graphics==menu_.graphics,
            "The Custom preset did not persist its requested settings");
        actGraphics({row,-1});
        require(menu_.preset==GraphicsPreset::Minimal,"Restoring the requested settings did not restore the preset");
        actGraphics({int(rows.size())+2});
        require(screen_==Screen::Settings,"The Graphics menu did not return to Settings");
        menu_=saved;
        setGraphics();
        show(Screen::Title);
    }
    {
        const auto saved=menu_.audio;
        show(Screen::Settings);
        act({SettingsAudio});
        require(screen_==Screen::Audio,"Settings did not open the Audio menu");
        act({0,-1});
        act({1,-1});
        act({2,-1});
        const AudioLevels expected{saved.master-1u,saved.game-1u,saved.radio-1u};
        require(menu_.audio==expected && loadPreferences(persistence_).menu.audio==expected,
            "Master, game and radio levels did not save independently");
        goBack();
        require(screen_==Screen::Settings,"The Audio menu did not return to Settings");
        const bool previousHud=menu_.compactDrivingHud;
        act({SettingsHud});
        require(menu_.compactDrivingHud!=previousHud && loadPreferences(persistence_).menu.compactDrivingHud==menu_.compactDrivingHud,
            "The compact driving HUD did not persist");
        act({SettingsHud});
        menu_.audio=saved;
        syncAudioSettings();
        savePrefs();
        show(Screen::Title);
    }
    std::string_view previousStage;
    scene_.prepare([&](std::string_view stage,float) {
        if (stage==previousStage) return;
        std::clog<<stage<<'\n';
        previousStage=stage;
    });
    act({1});
    act({int(DriverSkill::Skilled)});
    const auto residency=scene_.cityResidency(race_->racers.front().vehicle.state.position,500.f);
    const auto& nearby=residency.nearby;
    require(nearby.readyMeshes>0 && nearby.textures.readyBytes>0 && nearby.readyMeshes<=nearby.meshCount &&
        nearby.meshes.readyBytes<=residency.registered.meshes.readyBytes &&
        nearby.textures.readyBytes<=residency.registered.textures.readyBytes,
        "City residency must count ready asset payloads within the measured area");
    std::cout<<"City asset payload within 500 m: "<<nearby.meshes.readyBytes<<" / "<<nearby.meshes.targetBytes
        <<" mesh bytes, "<<nearby.textures.readyBytes<<" / "<<nearby.textures.targetBytes<<" texture bytes"<<std::endl;
    const auto& city=cityLayout();
    const auto& worldArt=scene_.cityArt();
    verifyJunctionFixtures(city,worldArt);
    require(worldArt.airportGuideSigns>=10u && worldArt.airportSpots.size()>=60u &&
        std::ranges::all_of(worldArt.airportSpots,[](const gfx::Light& spot) {
            return spot.type==gfx::LightType::Spot && !spot.castShadow && spot.stableDirectLighting &&
                airport::contains(spot.position) && std::abs(rf::length(spot.direction)-1.f)<.001f;
        }),"The airport is missing guide signs or correctly aimed architectural lights");
    std::cout<<worldArt.airportGuideSigns<<" airport guide signs and "<<worldArt.airportSpots.size()
        <<" stable architectural spotlights\n";
    std::vector<bool> shells(worldArt.buildingLods.size());
    for (const auto& batch:worldArt.batches) {
        if (batch.layer==SceneryLayer::Skyline && batch.buildingLod<shells.size() &&
            !batch.streamed && renderer_.meshResident(batch.mesh)) shells[batch.buildingLod]=true;
        if (batch.layer==SceneryLayer::Main && batch.streamed) {
            if (batch.terrainFallbackTile && worldArt.fineTerrainTiles[batch.terrainFallbackTile-1u]) continue;
            require(batch.coarse.value && renderer_.meshResident(batch.coarse),
                "A streamed road or terrain patch lacks resident coverage");
        }
    }
    require(!shells.empty() && std::ranges::all_of(shells,[](bool ready) { return ready; }),
        "A building group has no resident skyline fallback");
    std::cout<<shells.size()<<" building groups with resident silhouettes"<<std::endl;
    unsigned motorwayPaintBatches=0,streetPaintBatches=0,infrastructureBatches=0;
    for (const auto& batch:worldArt.batches) {
        if (!batch.roadMarking && batch.layer!=SceneryLayer::Infrastructure) continue;
        if (batch.motorwayPaint) ++motorwayPaintBatches;
        else if (batch.roadMarking) ++streetPaintBatches;
        if (batch.layer==SceneryLayer::Infrastructure) ++infrastructureBatches;
        require(batch.mesh.value && !batch.streamed && renderer_.requestMesh(batch.mesh,0.f),
            "An essential road mesh is absent from the resident scene");
    }
    require(motorwayPaintBatches>0 && streetPaintBatches>0 && infrastructureBatches>0,
        "Glassport is missing structural meshes or traffic markings");
    std::cout<<motorwayPaintBatches<<" motorway and "<<streetPaintBatches<<" street marking batches and "
        <<infrastructureBatches<<" structural road batches resident at startup\n";
    const auto fixtures=race_->roadsideSigns();
    std::vector<bool> matched(worldArt.roadsideSigns.size());
    std::vector<bool> taggedBatches(worldArt.batches.size());
    for (const auto& fixture:fixtures) {
        const auto id=fixture.appearance;
        require(id<matched.size() && !matched[id] && worldArt.roadsideSigns[id].firstBatch<worldArt.batches.size(),
            "A breakaway street fixture must register its city render batches");
        matched[id]=true;
        for (auto batch=worldArt.roadsideSigns[id].firstBatch;batch!=~0u;
             batch=worldArt.batches[batch].nextRoadsideBatch) {
            require(batch<taggedBatches.size() && !taggedBatches[batch] && worldArt.batches[batch].roadsideSign==id,
                "A breakaway fixture links a duplicate or unrelated render batch");
            taggedBatches[batch]=true;
        }
    }
    require(fixtures.size()==matched.size(),"A breakaway city prop has no physics registration");
    constexpr std::array kinds{RoadsideKind::Sign,RoadsideKind::TrashBin,RoadsideKind::Bench,
        RoadsideKind::BusShelter,RoadsideKind::TrafficLight,RoadsideKind::StreetLight,RoadsideKind::Chevron};
    for (const auto kind:kinds) require(std::ranges::any_of(fixtures,[kind](const RoadsideSign& fixture) {
        return fixture.kind==kind;
    }),"A destructible street fixture category is missing from the city");
    std::cout<<fixtures.size()<<" breakaway fixtures across all seven roadside categories\n";
    const auto accessStreets=city.frontageStreets();
    require(!accessStreets.empty() && std::ranges::all_of(accessStreets,[&](const CityStreet& road) {
        return road.kind==StreetKind::Local && !road.rampDirection && road.sidewalk>=1.4f &&
            city.junctions()[road.junctions[0]].streets.size()>=2 &&
            city.junctions()[road.junctions[1]].streets.size()>=2;
    }),"A local frontage street is missing a public connection");
    const auto verifyAccess=[&](const MapStreetAccess& access,const CityStreet& road,bool pedestrian) {
        const auto [along,offset]=road.project(access.sidewalk);
        const float distance=rf::flatDistance(access.door,access.sidewalk);
        const float verge=road.vergeWidth(along,offset);
        require(std::isfinite(access.door.y+access.sidewalk.y+distance) && distance>.25f && distance<64.f &&
            std::abs(offset)>=road.halfWidth-.2f && std::abs(offset)<=road.halfWidth+verge+.35f,
            "A property access does not meet its frontage sidewalk");
        if (pedestrian) {
            for (float near:{0.f,.25f,.5f,.75f,1.f}) {
                const auto point=rf::mix(access.door,access.sidewalk,near);
                require(city.roadClearance(point)>-.03f && city.waterDistance(point.x,point.z)>3.f,
                    "A pedestrian access crosses a carriageway or shoreline");
            }
        }
    };
    require(!worldArt.mapRecreation.empty(),"Street-connected recreation spaces are missing");
    for (const auto& park:worldArt.mapRecreation) {
        require(park.sourceStreet<city.streets().size() && park.halfDepth>0.f && park.halfWidth>0.f,
            "A recreation space lacks a street-facing footprint");
        verifyAccess(park.streetAccess,city.streets()[park.sourceStreet],true);
    }
    require(std::ranges::all_of(worldArt.streetBusinessCounts,[](unsigned count) { return count>0; }),
        "A neighbourhood storefront type is missing");
    const auto businessCount=std::accumulate(worldArt.streetBusinessCounts.begin(),worldArt.streetBusinessCounts.end(),0u);
    std::cout<<accessStreets.size()<<" local frontage streets, "<<worldArt.mapRecreation.size()
        <<" recreation spaces and "<<businessCount<<" neighbourhood storefronts\n";
    require(scene_.cityArt().opaqueFacades.size()>100 && scene_.cityArt().utilityCovers>=15,
        "Glassport lost its opaque facade bounds or roadway utility covers");
    const auto& roofs=scene_.cityArt().buildingRoofForms;
    require(std::ranges::all_of(roofs,[](unsigned count){return count>=10u;}) && scene_.cityArt().steppedTowers>=10u,
        "Glassport is missing varied roofs or stepped skyscraper profiles");
    const auto& ring=city.highway().sections().front();
    unsigned rearWings=0,largeComplexes=0;
    float largestComplex=0.f;
    std::array<unsigned,4> districtBuildings{},suburbanHomes{};
    std::vector<unsigned> facadeSeeds;
    facadeSeeds.reserve(worldArt.mapBuildings.size());
    for (const auto& building:scene_.cityArt().mapBuildings) {
        if (!building.landmark) {
            require(building.facadeSeed!=0u,"A generated building has no facade variation");
            facadeSeeds.push_back(building.facadeSeed);
        }
        if (building.landmark && building.commercial) {
            largestComplex=std::max(largestComplex,4.f*building.halfWidth*building.halfDepth);
            ++largeComplexes;
        }
        require(building.sourceStreet && *building.sourceStreet<city.streets().size(),
            "A building has no valid frontage street");
        const auto& frontage=city.streets()[*building.sourceStreet];
        require(building.streetAccess.has_value(),"A building has no street access");
        verifyAccess(*building.streetAccess,frontage,!building.landmark);
        const auto district=unsigned(building.center.x>0.f)+2u*unsigned(building.center.z>0.f);
        if (frontage.plannedNeighborhood && !frontage.outskirts) {
            require(!frontage.rampDirection && city.landUse(building.center)==LandUse::City,
                "A new building extends outside metropolitan land");
            for (float lateral:{-building.halfWidth,building.halfWidth}) {
                for (float along:{-building.halfDepth,building.halfDepth}) {
                    const auto corner=building.center+building.right*lateral+building.front*along;
                    require(city.sidewalkClearance(corner)>.5f && city.waterDistance(corner.x,corner.z)>8.f,
                        "A new building obstructs the public right of way or shoreline");
                }
            }
            ++districtBuildings[district];
        }
        if (building.suburbanHouse) {
            require(!airport::contains(building.center,airport::residentialSetback+
                std::hypot(building.halfWidth,building.halfDepth)),"A house is inside the airport setback");
            require(frontage.outskirts && !frontage.rampDirection && !city.insideBeltway(building.center) &&
                building.halfWidth<=6.8f && building.halfDepth<=6.8f,
                "A suburban house has incorrect frontage or scale");
            for (float lateral:{-building.halfWidth,building.halfWidth})
                for (float along:{-building.halfDepth,building.halfDepth}) {
                    const auto corner=building.center+building.right*lateral+building.front*along;
                    require(!city.insideBeltway(corner) && city.sidewalkClearance(corner)>.5f &&
                        city.waterDistance(corner.x,corner.z)>8.f && !city.occupiesService(corner),
                        "A suburban house overlaps an access lane, service lot or shoreline");
                }
            ++suburbanHomes[district];
        }
        if (city.highway().reserves(building.center,std::hypot(building.halfWidth,building.halfDepth))) {
            std::ostringstream message;
            message<<"Building in a highway corridor at "<<building.center.x<<", "<<building.center.z;
            throw std::runtime_error(message.str());
        }
        if (building.rearWing) {
            const auto& wing=*building.rearWing;
            require(!city.highway().reserves(wing.center,std::hypot(wing.halfWidth,wing.halfDepth)) &&
                rf::dot(wing.center-building.center,building.front)<-building.halfDepth+.12f,
                "A rear building wing extends across its parcel");
            ++rearWings;
        }
    }
    require(largeComplexes>=6u && largestComplex>=2200.f,"Glassport is missing its large, street-accessible complexes");
    std::cout<<largeComplexes<<" large urban complexes, largest footprint "<<largestComplex<<" square metres\n";
    std::ranges::sort(facadeSeeds);
    require(std::ranges::adjacent_find(facadeSeeds)==facadeSeeds.end(),"Generated buildings reuse a facade seed");
    std::cout<<facadeSeeds.size()<<" distinct generated building facade seeds\n";
    require(std::ranges::all_of(suburbanHomes,[](unsigned count){return count>=80u;}),
        "A sector outside the Beltway is missing small houses");
    const auto outerHomes=suburbanHomes[0]+suburbanHomes[1]+suburbanHomes[2]+suburbanHomes[3];
    require(worldArt.residentialYards>=outerHomes,"A surveyed suburban house is missing its pair of yards");
    std::cout<<outerHomes<<" small houses outside the Beltway and "<<worldArt.residentialYards
        <<" properties with a front and back garden\n";
    require(rearWings>=50u,"Glassport lost its low-rise rear wings and farm annexes");
    for (const auto& fuel:city.fuelSites()) {
        for (float lateral=-FuelSite::halfWidth;lateral<=FuelSite::halfWidth;lateral+=.65f) {
            for (float along=-FuelSite::depth;along<=fuel.apron;along+=.65f) {
                const auto point=fuel.at(lateral,along);
                if (city.highway().contact(point+V3{0,80.f,0}))
                    throw std::runtime_error(std::string(fuel.name)+" overlaps a motorway deck");
            }
        }
    }
    {
        auto& racer=race_->racers.front();
        auto& player=racer.vehicle;
        const auto initial=player.state.position;
        const auto heading=rf::transformVector(player.pose(1.f),{0,0,1});
        Input interact;
        interact.ui.accept=true;
        const auto regional=std::span(city.garages()).subspan(unsigned(Facility::Count));
        require(regional.size()>=12 && city.fuelSites().size()>=12,
            "The regional service network is incomplete");
        for (const auto& site:regional) {
            require(std::ranges::any_of(layout_.waypoints(),[&](const Waypoint& pin) {
                return pin.facility==site.kind && pin.name==site.label() && rf::flatDistance(pin.position,site.stall())<.05f;
            }),"A regional workshop is missing its map destination");
            player.place(race_->world(),site.stall(),site.outward);
            tick(1.f/60.f,interact);
            const auto expected=site.kind==Facility::Repair?Screen::Repair:
                site.kind==Facility::BodyWorks?Screen::PaintShop:Screen::Garage;
            require(screen_==expected,"A regional service bay did not open its workshop");
            goBack();
            require(screen_==Screen::Race && site.parked(player.state.position),
                "A regional workshop returned the player to the wrong service location");
        }
        player.place(race_->world(),{initial.x,city.elevation(initial.x,initial.z),initial.z},heading);
        racer.progress.relocate(race_->track,player.state.position);
        std::cout<<regional.size()<<" regional workshops and "<<city.fuelSites().size()<<" fuel stops verified\n";
    }
    require(std::ranges::all_of(districtBuildings,[](unsigned count){return count>=80u;}),
        "A metropolitan district is missing its new buildings");
    const auto infill=districtBuildings[0]+districtBuildings[1]+districtBuildings[2]+districtBuildings[3];
    std::cout<<scene_.cityArt().mapBuildings.size()<<" highway-clear building footprints and "
        <<infill<<" new buildings across the metropolitan districts\n";
    {
        std::vector<unsigned> facadeTextures;
        std::vector<unsigned> visibleFacadeTextures;
        std::vector<unsigned> litRooms,darkRooms;
        const auto& art=scene_.cityArt();
        for (const auto texture:art.facadeAtlases)
            facadeTextures.push_back(texture.value);
        for (const auto& batch:art.batches) {
            const auto& material=batch.material;
            if (batch.layer==SceneryLayer::Skyline)
                require(batch.windowEmission && material.emissiveTexture.value,
                    "A skyline batch is missing its distance-faded window mask");
            if (batch.ledDisplay || batch.lampDiffuser)
                require(!batch.windowEmission,"A sign or lamp was marked for window light fading");
            if (batch.facadeAtlas) {
                require(material.albedoTexture.value && material.normalTexture.value &&
                    material.ormTexture.value && material.emissiveTexture.value,
                    "A building facade is missing a material map");
                require(batch.windowEmission,"A building facade is missing window light fading");
                visibleFacadeTextures.push_back(material.albedoTexture.value);
            }
            if (material.interiorDepthMetres>0.f && material.albedoTexture.value) {
                require(batch.windowEmission==batch.fixture,"Only occupied interior windows should have faded light");
                (batch.fixture?litRooms:darkRooms).push_back(material.albedoTexture.value);
            }
        }
        const auto countTextures=[](std::vector<unsigned>& textures) {
            std::ranges::sort(textures);
            return std::ranges::unique(textures).begin()-textures.begin();
        };
        const auto facades=countTextures(facadeTextures);
        const auto occupied=countTextures(litRooms),unoccupied=countTextures(darkRooms);
        std::cout<<facades<<" registered building facade materials, "<<countTextures(visibleFacadeTextures)
            <<" represented in startup batches, with "<<occupied<<" occupied and "<<unoccupied
            <<" dark room styles\n";
        require(facades==120,"Glassport did not load all 120 facade material sets");
        require(!visibleFacadeTextures.empty(),"The starting district is missing building facade batches");
        require(occupied==36 && unoccupied==36,
            "Glassport room interiors are missing occupied or dark windows");
    }
    auto weather=race_->weather();
    weather.hours=16.3f;
    weather.cloud=.15f;
    weather.fog=.04f;
    race_->setWeather(weather);
    {
        const auto& art=scene_.cityArt();
        const auto* firstEntry=verifyMotorwaySigns(city,art);
        const auto board=motorwayEntryBoard(city.highway(),firstEntry->exitRamp,firstEntry->station).value();
        const auto fixture=std::ranges::min(art.highwaySignLights,{},[&](const auto& light) {
            return rf::distance(light.position,board.center);
        });
        require(rf::distance(fixture.position,board.center)<1.70f &&
            rf::dot(rf::normalized(board.center-fixture.position),fixture.direction)>.99f,
            "The ramp direction panel is missing its lighting fixture");
        struct SignLight final : gfx::SceneObserver {
            V3 position;
            bool lit{};
            void lightSubmitted(const gfx::Light& light) override {
                if (light.type==gfx::LightType::Spot && rf::distance(light.position,position)<.001f)
                    lit=light.intensity>0.f && light.radius<8.f;
            }
        } lights;
        lights.position=fixture.position;
        const auto forward=rf::normalized(V3{fixture.direction.x,0.f,fixture.direction.z});
        const auto position=board.support-forward*18.f-rf::cross(V3{0,1,0},board.normal)*3.75f+V3{0,1.65f,0};
        const auto target=board.center;
        const gfx::Camera signView{position,rf::normalized(target-position),42.f,.075f,std::nullopt};
        renderer_.observe(&lights);
        const auto captureSign=[&](WeatherFrame conditions,std::string_view filename) {
            lights.lit=false;
            race_->setWeather(conditions);
            scene_.cameraCut();
            for (int i=0;i<3;++i) {
                scene_.race(*race_,effects_,CameraView::Chase,1.f,1.f/60.f,{},&signView);
                renderer_.end();
            }
            renderer_.validateFrame();
            renderer_.screenshot(out/filename);
            return lights.lit;
        };
        auto noon=weather,night=weather;
        noon.hours=12.4f;
        night.hours=23.f;
        const bool litAtNoon=captureSign(noon,"beltway-signs-day.ppm");
        const bool litAtNight=captureSign(night,"beltway-signs-night.ppm");
        renderer_.observe(nullptr);
        require(!litAtNoon && litAtNight,"The highway spotlights did not follow daylight and darkness");
        race_->setWeather(weather);
    }
    {
        std::array<unsigned,unsigned(CitySignType::Count)> counts{};
        unsigned beltwayDistricts=0,largeBillboardDistricts=0;
        unsigned workshopCampaigns=0,highwayCampaigns=0,airportExpressAds=0;
        const auto sections=city.highway().sections();
        std::vector<unsigned> motorwayAds(sections.size());
        const auto& signs=scene_.cityArt().signs;
        for (const auto& sign:signs) {
            ++counts[unsigned(sign.type)];
            if (sign.workshop<unsigned(WorkshopBranch::Count)) workshopCampaigns|=1u<<sign.workshop;
            if (sign.type==CitySignType::StreetPoster)
                require(sign.width<1.3f && sign.height<1.9f && city.roadClearance(sign.center)>2.f,
                    "A sidewalk poster is oversized or extends into vehicle traffic");
            if (sign.type==CitySignType::DistrictBoard)
                require(sign.width>=4.5f && sign.width<7.f &&
                    city.sidewalkClearance(sign.center)>1.f,"A district board infringes on the street");
            if (sign.type==CitySignType::IlluminatedBillboard) {
                largeBillboardDistricts|=1u<<unsigned((sign.center.x>0.f?1:0)+(sign.center.z>0.f?2:0));
                const auto across=rf::cross(V3{0,1,0},sign.normal);
                for (float end:{-.5f,0.f,.5f}) {
                    const auto p=sign.center+across*(end*sign.width);
                    require(city.sidewalkClearance(p)>.7f && !city.highway().reserves(p,5.f),
                        "A large LED billboard infringes on a street or ramp");
                }
                require(sign.width>=8.6f && sign.width<13.6f && sign.height>=4.3f && sign.approachView &&
                    city.roadClearance(*sign.approachView)<0.f,"A large LED billboard lacks a valid road approach");
                require(rf::dot(rf::normalized(*sign.approachView-sign.center),sign.normal)>.40f,
                    "A large LED billboard is outside the planned proportions");
                const auto approach=city.nearestRoad(*sign.approachView);
                airportExpressAds+=city.streets()[approach.street].airportExpress?1u:0u;
            }
            if (sign.type==CitySignType::BeltwayBillboard) {
                require(sign.motorway<sections.size() && sections[sign.motorway].mainline(),
                    "A highway billboard has no legal mainline approach");
                ++motorwayAds[sign.motorway];
                if (sign.workshop<unsigned(WorkshopBranch::Count)) ++highwayCampaigns;
                beltwayDistricts|=1u<<unsigned((sign.center.x>0.f?1:0)+(sign.center.z>0.f?2:0));
                const auto across=rf::cross(V3{0,1,0},sign.normal);
                for (float end:{-.5f,0.f,.5f})
                    require(!city.highway().reserves(sign.center+across*(end*sign.width),5.f),
                        "A billboard extends into the highway recovery area");
                require(sign.width>10.f && sign.width<=14.5f && sign.height<4.4f,
                    "A beltway billboard is outside the planned proportions");
            }
        }
        require(counts[unsigned(CitySignType::StreetPoster)]>=12u &&
            counts[unsigned(CitySignType::DistrictBoard)]>=8u &&
            counts[unsigned(CitySignType::IlluminatedBillboard)]>=12u && std::popcount(largeBillboardDistricts)>=3 &&
            counts[unsigned(CitySignType::BeltwayBillboard)]>=9u && std::popcount(beltwayDistricts)==4,
            "City or beltway advertising coverage is incomplete");
        require(std::popcount(workshopCampaigns)==int(WorkshopBranch::Count) && highwayCampaigns>=8u,
            "Workshop campaigns are missing in the city or along the highways");
        for (unsigned index=0;index<sections.size();++index)
            if (sections[index].mainline()) require(motorwayAds[index]>0u,"A highway has no illuminated advertising");
        require(airportExpressAds>=2u,"The airport expressway is missing illuminated advertising");
        for (const auto& [type,name]:std::array{
            std::pair{CitySignType::StreetPoster,"advertising-sidewalk.ppm"},
            std::pair{CitySignType::DistrictBoard,"advertising-avenue.ppm"},
            std::pair{CitySignType::BeltwayBillboard,"advertising-beltway.ppm"},
            std::pair{CitySignType::IlluminatedBillboard,"advertising-led-night.ppm"}
        }) {
            const auto sign=std::ranges::find_if(signs,[&](const auto& ad) {
                return ad.type==type && ad.workshop<unsigned(WorkshopBranch::Count);
            });
            require(sign!=signs.end(),"Missing workshop campaign for a city advertising display type");
            const V3 across=rf::cross({0,1,0},sign->normal);
            const V3 approach=sign->approachView.value_or(sign->center+sign->normal*(sign->width*2.56f)+
                across*(sign->width*.39f)-V3{0,sign->height*.91f,0});
            const V3 position=rf::mix(sign->center,approach,
                std::min(1.f,(sign->width*3.1f)/rf::distance(approach,sign->center)));
            const gfx::Camera view{position,rf::normalized(sign->center-position),46.f,.065f,std::nullopt};
            auto conditions=weather;
            if (type==CitySignType::IlluminatedBillboard) conditions.hours=22.75f;
            race_->setWeather(conditions);
            scene_.cameraCut();
            for (unsigned frame=0;frame<4u;++frame) {
                scene_.race(*race_,effects_,CameraView::Chase,1.f,1.f/60.f,{},&view);
                renderer_.end();
            }
            renderer_.validateFrame();
            renderer_.screenshot(out/name);
        }
        race_->setWeather(weather);
        std::cout<<counts[unsigned(CitySignType::StreetPoster)]<<" sidewalk posters, "
            <<counts[unsigned(CitySignType::DistrictBoard)]<<" district boards and "
            <<counts[unsigned(CitySignType::BeltwayBillboard)]<<" beltway billboards, "
            <<counts[unsigned(CitySignType::IlluminatedBillboard)]<<" large LED billboards verified across "
            <<std::ranges::count_if(motorwayAds,[](unsigned ads){return ads!=0u;})<<" motorway routes, plus "
            <<airportExpressAds<<" illuminated boards on the airport expressway\n";
    }
    {
        const auto& signs=scene_.cityArt().advanceSigns;
        verifyAdvanceSigns(city,scene_.cityArt());
        const auto& sign=*std::ranges::find_if(signs,[](const AdvanceDirectionSign& guide) {
            return guide.entrance!=~0u && guide.entrance!=guide.branches[0];
        });
        const V3 right=rf::cross(V3{0,1,0},sign.normal);
        const auto eye=sign.position+sign.normal*15.f-right*4.5f+V3{0,1.65f,0};
        const auto looking=sign.position+V3{0,3.15f,0};
        const gfx::Camera view{eye,rf::normalized(looking-eye),40.f,.065f,std::nullopt};
        scene_.cameraCut();
        scene_.race(*race_,effects_,CameraView::Chase,1.f,1.f/60.f,{},&view);
        renderer_.end();
        renderer_.screenshot(out/"advance-directions.ppm");
    }
    for (unsigned i=0;i<3;++i) {
        if (i==2) {
            auto dusk=weather;
            dusk.hours=18.41f;
            dusk.cloud=.38f;
            dusk.fog=.11f;
            dusk.wetness=.90f;
            race_->setWeather(dusk);
        }
        const float distance=std::array{.22f,.484f,.074f}[i]*ring.length();
        const auto at=ring.at(distance);
        const auto direction=rf::normalized(ring.at(distance+6.f).center-at.center);
        const auto ground=at.at(-Highway::laneCenter(1));
        auto& player=race_->racers.front().vehicle;
        player.place(race_->world(),ground,direction);
        require(race_->terrain().elevationAt(ground+V3{0,.4f,0})>ground.y-.05f,"Car cannot reach the elevated deck");
        constexpr float settleStep=1.f/120.f;
        const Control parked{0.f,.85f,0.f};
        for (unsigned step=0;step<48;++step) {
            player.apply(race_->world(),race_->terrain(),parked,settleStep);
            race_->world().step(settleStep);
            player.finishTick(race_->world());
        }
        const V3 position=ground+direction*5.75f-at.right*4.25f+V3{0,1.34f,0};
        const V3 target=ground-at.right*.85f+V3{0,.74f,0};
        const auto camera=gfx::Camera{position,rf::normalized(target-position),43.f,.055f,std::nullopt};
        scene_.cameraCut();
        for (int frame=0;frame<8;++frame) {
            scene_.race(*race_,effects_,CameraView::Chase,1.f,1.f/60.f,{},&camera);
            renderer_.end();
        }
        renderer_.check();
        renderer_.validateFrame();
        renderer_.screenshot(out/("beltway-"+std::to_string(i)+".ppm"));
    }
    {
        auto optics=menu_.graphics;
        optics.streetReflections=StreetReflections::Basic;
        scene_.setGraphics(optics);
        auto& car=race_->racers.front().vehicle;
        const auto station=ring.at(.074f*ring.length());
        const auto forward=rf::normalized(ring.at(station.distance+4.f).center-station.center);
        const auto ground=station.at(-Highway::laneCenter(1));
        car.place(race_->world(),ground,forward);
        const auto eye=ground-forward*7.f+V3{0,2.4f,0};
        const gfx::Camera camera{eye,rf::normalized(ground+forward*11.f+V3{0,.45f,0}-eye),52.f,.065f,std::nullopt};
        const auto previousLights=race_->carLights;
        race_->carLights=true;
        struct OpticsState final : gfx::SceneObserver {
            unsigned lowBeams{};
            float roadFilm{},paintFilm{};
            void lightSubmitted(const gfx::Light& light) override {
                if (light.spotPattern==gfx::SpotPattern::LowBeam && light.intensity>0.f && light.direction.y<.03f &&
                    std::abs(light.radius-195.f)<.01f)
                    ++lowBeams;
            }
            void submitted(const gfx::Draw& draw) override {
                if (!draw.drawInCamera) return;
                if (draw.material.receivesTireDecals) roadFilm=std::max(roadFilm,draw.material.wetness);
                if (draw.objectId>=(1ull<<46) && draw.objectId<(1ull<<46)+256u &&
                    draw.material.clearcoat>0.f && !draw.material.surfaceWorld && draw.material.detail.cellsPerMetre>0.f)
                    paintFilm=std::max(paintFilm,draw.material.wetness);
            }
        } submitted;
        const auto exposed=[&](BenchmarkSurface surface) {
            auto condition=BenchmarkPass{GraphicsPreset::High,true,surface}.weather(122.);
            condition.fog=.036f;
            race_->setWeather(condition);
            car.bodyWetness=.72f*condition.wetness;
            scene_.cameraCut();
            for (unsigned frame=0;frame<4;++frame) {
                submitted={};
                scene_.race(*race_,effects_,CameraView::Chase,1.f,1.f/60.f,{},&camera);
                renderer_.end();
            }
            renderer_.validateFrame();
            return std::pair{renderer_.captureRgba(),submitted};
        };
        renderer_.observe(&submitted);
        const auto [dry,dryOptics]=exposed(BenchmarkSurface::Dry);
        const auto [wet,wetOptics]=exposed(BenchmarkSurface::Wet);
        renderer_.observe(nullptr);
        require(dryOptics.lowBeams==2 && wetOptics.lowBeams==2,"The two player low beams did not retain their night range");
        require(wetOptics.roadFilm>dryOptics.roadFilm+.1f && wetOptics.paintFilm>dryOptics.paintFilm+.1f,
            "Wet weather did not reach the pavement and automotive paint finishes");
        require(dry.width==wet.width && dry.height==wet.height,"Weather changed the internal capture size");
        unsigned changed=0;
        for (int y=dry.height/2;y<dry.height*9/10;++y) for (int x=dry.width/8;x<dry.width*7/8;++x) {
            const std::size_t green=(std::size_t(y)*dry.width+x)*4u+1u;
            changed+=std::abs(int(dry.rgba[green])-int(wet.rgba[green]))>=2;
        }
        require(changed>unsigned(dry.width*dry.height/250),"Dry and wet headlight response did not separate");
        race_->carLights=previousLights;
        car.bodyWetness=0.f;
        scene_.setGraphics(menu_.graphics);
        std::cout<<"Matched dry and wet motorway headlight, road and clear-coat frames verified\n";
    }
    race_->setWeather(weather);
    auto& boostCar=race_->racers.front().vehicle;
    const float savedNitrous=boostCar.nitrousKg;
    auto withoutKit=activeTune_;
    withoutKit.parts[unsigned(UpgradePart::Nitrous)]=UpgradeTier::Factory;
    boostCar.applyTune(withoutKit);
    const auto renderBoostView=[&](CameraView view=CameraView::Chase) {
        const auto camera=scene_.race(*race_,effects_,view,1.f,.10f,{});
        renderer_.end();
        return camera;
    };
    scene_.cameraCut();
    const auto parkedCamera=renderBoostView();
    require(!renderer_.statistics().speedEffectsApplied,"Nitrous post-processing ran at rest");
    // Keep the position fixed to compare identical scenery through the
    // ordinary and boosted lenses at the same motorway velocity.
    const auto savedVelocity=boostCar.state.velocity;
    const auto savedSpeed=boostCar.speed;
    const auto nose=rf::transformVector(boostCar.pose(1.f),{0,0,1});
    boostCar.speed=64.f;
    boostCar.state.velocity=rf::normalized(V3{nose.x,0.f,nose.z})*boostCar.speed;
    scene_.cameraCut();
    const auto base=renderBoostView();
    require(base.fovDegrees<parkedCamera.fovDegrees-1.f,"Motorway speed did not narrow the chase lens");
    boostCar.overdrive=boostCar.nitrousFlow=1.f;
    const auto stock=renderBoostView();
    require(std::abs(stock.fovDegrees-base.fovDegrees)<.001f && !renderer_.statistics().speedEffectsApplied,
        "A car without a nitrous kit got a boost camera or post-processing effect");
    auto withKit=withoutKit;
    withKit.parts[unsigned(UpgradePart::Nitrous)]=UpgradeTier::Performance;
    boostCar.applyTune(withKit);
    boostCar.overdrive=1.f;
    renderBoostView();
    const auto powered=renderBoostView();
    require(std::abs(powered.fovDegrees-base.fovDegrees)<.001f && !renderer_.statistics().speedEffectsApplied,
        "Overdrive without injection altered the speed lens");
    renderer_.screenshot(out/"nitrous-before.ppm");
    boostCar.nitrousFlow=1.f;
    renderBoostView();
    const auto nitrous=renderBoostView();
    require(renderer_.statistics().speedEffectsApplied,"Nitrous did not reach the HDR post-processing pass");
    const auto subject=boostCar.state.position+V3{0,.35f,0};
    const auto projectedScale=[&](const gfx::Camera& shot) {
        return rf::dot(subject-shot.position,shot.direction)*std::tan(shot.fovDegrees*rf::pi/360.f);
    };
    const float framing=projectedScale(nitrous)/projectedScale(powered);
    require(rf::distance(nitrous.position,subject)<rf::distance(powered.position,subject)+.05f &&
        framing>.78f && framing<.97f,"Nitrous did not magnify the motorway scene in place");
    const auto& spec=boostCar.spec();
    const auto boostUp=rf::normalized(rf::cross(nitrous.direction,rf::cross(V3{0,1,0},nitrous.direction)));
    const auto rearCorner=rf::transformPoint(boostCar.pose(1.f),{0.f,-spec.ride+.035f,-spec.length*.49f-spec.massCenter()});
    const auto rearFromCamera=rearCorner-nitrous.position;
    const float lowerEdge=rf::dot(rearFromCamera,nitrous.direction)*std::tan(nitrous.fovDegrees*rf::pi/360.f);
    require(rf::dot(rearFromCamera,boostUp)>-.96f*lowerEdge,"Nitrous cropped the rear bumper");
    renderer_.screenshot(out/"nitrous-boost.ppm");
    boostCar.overdrive=boostCar.nitrousFlow=0.f;
    const auto easing=renderBoostView();
    require(nitrous.fovDegrees<powered.fovDegrees-2.f && nitrous.fovDegrees>base.fovDegrees-12.f &&
        easing.fovDegrees<base.fovDegrees-.5f && easing.fovDegrees>nitrous.fovDegrees &&
        renderer_.statistics().speedEffectsApplied,
        "Boost camera and post-processing do not ease in and out");
    scene_.race(*race_,effects_,CameraView::Chase,1.f,.10f,{},&base);
    renderer_.end();
    require(!renderer_.statistics().speedEffectsApplied,"Nitrous effects leaked into a cinematic camera");
    for (const CameraView view:{CameraView::Hood,CameraView::Cockpit}) {
        scene_.cameraCut();
        const auto ordinary=renderBoostView(view);
        boostCar.nitrousFlow=1.f;
        const auto boosted=renderBoostView(view);
        require(boosted.fovDegrees<ordinary.fovDegrees-.8f && renderer_.statistics().speedEffectsApplied,
            "Nitrous did not tighten the first-person lens");
        boostCar.nitrousFlow=0.f;
    }
    scene_.cameraCut();
    boostCar.nitrousFlow=1.f;
    renderBoostView();
    boostCar.applyTune(withoutKit);
    const auto removed=renderBoostView();
    require(std::abs(removed.fovDegrees-base.fovDegrees)<.001f && !renderer_.statistics().speedEffectsApplied,
        "The camera retained boost effects after removing the nitrous kit");
    boostCar.applyTune(activeTune_);
    boostCar.nitrousKg=savedNitrous;
    boostCar.state.velocity=savedVelocity;
    boostCar.speed=savedSpeed;
    scene_.cameraCut();
    unsigned mergeCaptures=0;
    for (const auto& ramp:city.highway().sections()) {
        if (ramp.mainline() || ramp.connector() || ramp.mergeHighway!=0u || !ramp.entrance) continue;
        const auto at=ramp.stations[ramp.levelStart];
        const auto target=ring.at(ramp.mergeDistance).center;
        const V3 position=at.center+V3{0,16.f,0}+at.right*12.f;
        const gfx::Camera camera{position,rf::normalized(target-position),52.f,.1f,std::nullopt};
        boostCar.place(race_->world(),at.center,rf::normalized(target-at.center));
        scene_.cameraCut();
        for (unsigned frame=0;frame<6;++frame) {
            scene_.race(*race_,effects_,CameraView::Chase,1.f,1.f/60.f,{},&camera);
            renderer_.end();
        }
        renderer_.validateFrame();
        renderer_.screenshot(out/("beltway-merge-"+std::to_string(mergeCaptures)+".ppm"));
        if (++mergeCaptures==2u) break;
    }
    const auto& highway=city.highway();
    const auto& sections=highway.sections();
    const auto supports=highway.supportPlan(city);
    std::array<unsigned,3> mainlineBents{};
    unsigned rampBents=0;
    for (const auto& support:supports) {
        require(support.footCount>0u && support.footCount<=support.feet.size(),"A motorway support has no footing");
        if (support.section<mainlineBents.size()) ++mainlineBents[support.section];
        else ++rampBents;
    }
    require(std::ranges::all_of(mainlineBents,[](unsigned count){return count>=8u;}) && rampBents>=16u,
        "Elevated motorway spans are missing supports");
    std::cout<<supports.size()<<" motorway support bents with clear foundations\n";
    const auto captureRoad=[&](V3 position,V3 target,std::string_view filename) {
        const gfx::Camera camera{position,rf::normalized(target-position),52.f,.1f,std::nullopt};
        scene_.cameraCut();
        for (unsigned frame=0;frame<4u;++frame) {
            scene_.race(*race_,effects_,CameraView::Chase,1.f,1.f/60.f,{},&camera);
            renderer_.end();
        }
        renderer_.validateFrame();
        renderer_.screenshot(out/filename);
    };
    for (unsigned trunk:{1u,2u}) {
        const auto ramp=std::ranges::find_if(sections,[trunk](const HighwaySection& section) {
            return !section.mainline() && !section.connector() && section.entrance && section.mergeHighway==trunk;
        });
        require(ramp!=sections.end(),"A cross-city motorway has no local entrance");
        const auto foot=ramp->stations.front().center;
        const auto merge=ramp->stations.back().center;
        const auto target=rf::mix(foot,merge,.48f);
        const auto approach=rf::normalized(merge-foot);
        captureRoad(target-approach*95.f+V3{0,95.f,0},target,
            trunk==1u?"motorway-north-south-access.ppm":"motorway-east-west-access.ppm");
    }
    const auto terminal=std::ranges::find_if(sections,[](const HighwaySection& section) {
        return section.connector() && section.mergeHighway==0u;
    });
    require(terminal!=sections.end(),"The cross-city motorways do not connect back to the beltway");
    const auto link=terminal->at(terminal->length()*.50f);
    const auto alongLink=rf::cross(link.right,V3{0,1,0});
    captureRoad(link.center-alongLink*145.f+link.right*30.f+V3{0,125.f,0},link.center,"motorway-beltway-link.ppm");
    require(!highway.medianOpenings().empty(),"The motorways have no marked median crossovers");
    const auto& opening=highway.medianOpenings().front();
    const auto center=sections[opening.section].at((opening.start+opening.end)*.5f);
    const auto tangent=rf::cross(center.right,V3{0,1,0});
    captureRoad(center.center-tangent*13.f+center.right*8.f+V3{0,5.f,0},center.center,"motorway-median-crossover.ppm");
    const auto& pier=supports.front();
    const auto deck=sections[pier.section].at(pier.distance);
    const auto ground=pier.feet.front().ground;
    const auto pierView=ground+deck.right*16.f-rf::cross(deck.right,V3{0,1,0})*13.f+V3{0,3.8f,0};
    captureRoad(pierView,rf::mix(ground,deck.center,.55f),"motorway-piers.ppm");
    const auto building=std::ranges::find_if(scene_.cityArt().mapBuildings,[&](const MapBuilding& plot) {
        return plot.sourceStreet && city.streets()[*plot.sourceStreet].plannedNeighborhood;
    });
    require(building!=scene_.cityArt().mapBuildings.end(),"The metropolitan streets have no new facades");
    const auto frontage=building->center+building->front*building->halfDepth;
    captureRoad(frontage+building->front*15.f+building->right*5.f+V3{0,4.f,0},
        frontage+V3{0,3.2f,0},"metropolitan-facade.ppm");
    if (renderer_.settings().effective.reflections>=gfx::Quality::Medium) {
        const auto station=city.river().size()*47/100;
        const auto eye=city.riverBank(station,-1.12f)+V3{0,8.0f,0};
        const auto target=city.riverBank(station,1.4f)+V3{0,6.f,0};
        const gfx::Camera waterfront{eye,rf::normalized(target-eye),54.f,.08f,std::nullopt};
        auto sunset=weather;
        sunset.hours=17.76f;
        sunset.cloud=.26f;
        sunset.fog=.09f;
        sunset.wetness=.84f;
        race_->setWeather(sunset);
        scene_.cameraCut();
        unsigned captures=0;
        for (unsigned frame=0;frame<4;++frame) {
            scene_.race(*race_,effects_,CameraView::Chase,1.f,1.f/60.f,{},&waterfront);
            renderer_.end();
            captures+=renderer_.statistics().planarReflectionCaptures;
        }
        require(captures>0,"The sunset waterfront did not render a planar reflection");
        renderer_.check();
        renderer_.validateFrame();
        renderer_.screenshot(out/"waterfront-sunset.ppm");
        race_->setWeather(weather);
        scene_.cameraCut();
    }
    Controls keyboard(platform_);
    const auto key=[&](int code,bool down,bool map=false,bool repeat=false,int symbol=0,U16 modifiers=0,
                       std::string_view text={}) {
        SDL_Event event{};
        event.key.type=down?vl::sdl::keyDown:vl::sdl::keyUp;
        event.key.keysym={code,symbol,modifiers,0};
        event.key.repeat=repeat?1:0;
        require(SDL_PushEvent(&event)==1,"Could not submit test key");
        if (!text.empty()) {
            SDL_Event typed{};
            typed.text.type=vl::sdl::textInput;
            std::copy(text.begin(),text.end(),typed.text.text);
            require(SDL_PushEvent(&typed)==1,"Could not submit the resolved layout symbol");
        }
        return keyboard.poll(false,!map,map);
    };
    require(!key(vl::sdl::key::controlLeft,true).frontView,"Ctrl activated look-back");
    const auto look=key(vl::sdl::key::c,true);
    require(look.frontView && !look.camera && !key(vl::sdl::key::c,false).frontView,"Hold C look-back failed");
    const auto horn=key(sdl::keyF,true);
    require(horn.horn && !horn.ui.fastTravel && keyboard.poll(false,true,false).horn &&
        !key(sdl::keyF,false).horn,"Hold F did not control the horn");
    const auto mapF=key(sdl::keyF,true,true);
    require(mapF.ui.fastTravel && !mapF.horn,"F honked with the map open");

    const auto screenshotInput=key(vl::sdl::key::f12,true);
    require(screenshotInput.screenshot && !key(vl::sdl::key::f12,true,false,true).screenshot,
        "F12 did not trigger exactly once");
    render(1.f/60.f,screenshotInput,false);
    require(screenshotToastTime_>2.f,"F12 did not trigger a screenshot confirmation");
    const auto folder=persistence_/"screenshots";
    const auto files=std::filesystem::directory_iterator(folder);
    require(files!=std::filesystem::directory_iterator{},"F12 did not save a screenshot");
    const auto png=files->path();
    const auto saved=jsd::loadImage(png);
    const auto withHud=renderer_.captureRgba();
    require(png.extension()==".png" && saved.width==withHud.width && saved.height==withHud.height,
        "F12 screenshot is not an output-size PNG");
    std::size_t changed=0;
    for (std::size_t i=0;i<saved.rgba.size();i+=4)
        changed+=std::abs(int(saved.rgba[i])-int(withHud.rgba[i]))>12;
    require(changed>100,"The saved scene included the driving overlay");
    // Sample the toast's accent, well inside the flat edge of the panel.
    const auto toast=(std::size_t(saved.height*371/720)*saved.width+saved.width*38/1280)*4;
    int toastChange=0;
    for (unsigned channel=0;channel<3;++channel)
        toastChange+=std::abs(int(withHud.rgba[toast+channel])-int(saved.rgba[toast+channel]));
    require(int(withHud.rgba[toast+1])-int(withHud.rgba[toast+2])>75 && toastChange>55,
        "Screenshot confirmation was missing or included in the saved frame");
    std::filesystem::copy_file(png,out/"f12-clean.png",std::filesystem::copy_options::overwrite_existing);

    const auto toggleRadio=key(sdl::keyT,true);
    const auto addSong=key(sdl::keypadPlus,true);
    const auto changeStation=key(32,true,false,false,'3',sdl::shiftMod,"#");
    require(toggleRadio.radioToggle && !toggleRadio.transmission && addSong.radioNext && changeStation.radioStation &&
        key(49,true,false,false,'#',0,"#").radioStation &&
        key(48,true,false,false,'+',0,"+").radioNext &&
        key(sdl::keyEquals,true,false,false,'=',sdl::shiftMod,"+").radioNext &&
        !key(32,true,false,false,'3',sdl::shiftMod,"\xc2\xa7").radioStation &&
        !key(49,true,false,false,'#',sdl::shiftMod,"'").radioStation &&
        !key(56,true,false,true,'-',0,"-").radioMute &&
        key(sdl::keyT,true,false,false,'t',sdl::shiftMod).transmission &&
        key(sdl::keyEquals,true,true,false,'+').ui.mapZoom==1,
        "Music shortcuts conflict with shifting gears or map zoom");
    if (audio_.available()) {
        const auto expected=audio_.radioInfo();
        require(menu_.radioOn && menu_.radioAvailable && !expected.station.empty() && !expected.track.empty(),
            "The radio did not start enabled with the installed catalogue");
        updateMusic({});
        updateMusic(toggleRadio);
        require(!menu_.radioOn && !loadPreferences(persistence_).menu.radioOn,
            "Turning the radio off did not cancel the carryover or save the listener's choice");
        updateMusic(toggleRadio);
        require(menu_.radioOn && radioToast_.station==expected.station && radioToast_.track==expected.track,
            "T did not display the initial radio station and song");
        updateMusic(addSong);
        const auto song=audio_.radioInfo();
        require(radioToastTime_>2.f && song.station==expected.station && song.track!=expected.track &&
            radioToast_.station==song.station && radioToast_.track==song.track,
            "Skipping the song did not show the current track");
        updateMusic(changeStation);
        const auto station=audio_.radioInfo();
        require(radioToastTime_>2.f && station.station!=song.station && radioToast_.station==station.station &&
            radioToast_.track==station.track,
            "Changing the radio channel did not show the station and song");
        render(1.f/60.f,{},false);
        renderer_.screenshot(out/"radio-toast.ppm");
        radioToastTime_=0.f;
        render(1.f/60.f,{},false);
        renderer_.screenshot(out/"radio-display-on.ppm");
        updateMusic(toggleRadio);
        require(!menu_.radioOn && radioToast_.station=="Radio off","T did not turn the radio off");
        radioToastTime_=0.f;
        render(1.f/60.f,{},false);
        renderer_.screenshot(out/"radio-display-off.ppm");
        updateMusic(toggleRadio);
        const auto saved=menu_.audio.radio;
        menu_.audio.radio=1u;
        show(Screen::Audio);
        act({2,-1});
        show(Screen::Race);
        updateMusic(toggleRadio);
        updateMusic(addSong);
        updateMusic(changeStation);
        const auto muted=audio_.radioInfo();
        require(menu_.audio.radio==0u && menu_.radioOn && radioToastTime_==0.f &&
            station.station==muted.station && station.track==muted.track,
            "Radio shortcuts remained active or power was lost with radio volume at zero");
        menu_.audio.radio=saved;
        syncAudioSettings();
        savePrefs();
        std::cout<<"Radio controls, saved power, toasts and zero-volume lockout verified\n";
    }

    setMap(true);
    const auto mapCapture=key(vl::sdl::key::f12,true,true);
    require(mapCapture.screenshot,"F12 ignored the map menu");
    render(1.f/60.f,mapCapture,false);
    renderer_.screenshot(out/"beltway-map.ppm");
    {
        const auto division=careerCarRating(activeModel_,activeTune_).raceClass;
        const auto& places=layout_.waypoints();
        const auto allowed=std::ranges::find_if(places,[&](const Waypoint& place) {
            return place.event && raceAllows(*place.event,division);
        });
        const auto excluded=std::ranges::find_if(places,[&](const Waypoint& place) {
            return place.event && !raceAllows(*place.event,division);
        });
        const auto ramp=std::ranges::find_if(places,[](const Waypoint& place) { return place.ramp; });
        require(allowed!=places.end() && excluded!=places.end() && ramp!=places.end(),
            "The map filter fixture needs eligible and ineligible events and a legacy ramp waypoint");
        const int excludedIndex=int(excluded-places.begin()), rampIndex=int(ramp-places.begin());
        const auto position=race_->racers.front().vehicle.state.position;
        Input choose;
        choose.ui.accept=true;
        mapFocus_=excludedIndex;
        render(1.f/60.f,choose,false);
        require(mapFocus_!=excludedIndex && (!navigation_.target() || navigation_.target()->event!=excluded->event),
            "The map exposed an incompatible race");
        fastTravelToEvent(*excluded->event);
        require(mapOpen_ && rf::distance(race_->racers.front().vehicle.state.position,position)<.01f,
            "Fast Travel moved a car to a locked race");
        mapFocus_=int(allowed-places.begin());
        render(1.f/60.f,choose,false);
        require(navigation_.target() && navigation_.target()->event==allowed->event,
            "The class filter prevented routing to an eligible event");
        renderer_.screenshot(out/"map-class-filter.ppm");
        navigation_.select(cityLayout(),position,*ramp);
        setMap(false);
        setMap(true);
        mapFocus_=rampIndex;
        render(1.f/60.f,{},false);
        require(mapFocus_!=rampIndex && navigation_.target() && navigation_.target()->ramp,
            "The map exposed a legacy ramp entry or lost its saved route");
        render(1.f/60.f,key(sdl::keyDelete,true,true),false);
        require(!navigation_.target(),"A hidden ramp route could not be cleared");
        std::cout<<"Map class filter, raw waypoint IDs and hidden ramp routes verified\n";
    }
    const auto& destinations=layout_.waypoints();
    const auto eligible=[&](const Waypoint& destination) {
        return destination.event && routeAvailable(destination);
    };
    const auto firstEvent=std::find_if(destinations.begin(),destinations.end(),eligible);
    require(firstEvent!=destinations.end(),"The map travel fixture needs an eligible event");
    const auto secondEvent=std::find_if(std::next(firstEvent),destinations.end(),eligible);
    const auto lockedEvent=std::ranges::find_if(destinations,[&](const Waypoint& destination) {
        return destination.event && !eligible(destination);
    });
    require(secondEvent!=destinations.end() && lockedEvent!=destinations.end(),
        "The map travel fixture needs two eligible events and one locked event");
    const auto firstVenue=*firstEvent->event, secondVenue=*secondEvent->event;
    {
        auto& car=race_->racers.front().vehicle;
        const auto originalPosition=car.state.position;
        render(1.f/60.f,key(sdl::keyF,true,true),false);
        require(mapOpen_ && rf::distance(car.state.position,originalPosition)<.01f,
            "Fast Travel moved a car with no selected event");
        const auto& places=layout_.waypoints();
        auto select=[&](Venue venue) {
            const auto place=std::find_if(places.begin(),places.end(),[&](const Waypoint& p) { return p.event==venue; });
            require(place!=places.end(),"The event is missing from the map");
            mapFocus_=int(place-places.begin());
            Input input;
            input.ui.accept=true;
            render(1.f/60.f,input,false);
            require(mapOpen_ && navigation_.target() && navigation_.target()->event==venue,
                "Selecting a map event did not set the waypoint");
        };
        car.fuel=17.f;
        car.damage.body=.21f;
        select(firstVenue);
        renderer_.screenshot(out/"map-fast-travel.ppm");
        Input click;
        click.ui.click=true;
        click.ui.x=1033.f;
        click.ui.y=616.f;
        render(1.f/60.f,click,false);
        const auto arrived=[&](Venue venue) {
            const auto& arrival=layout_.event(venue);
            const auto& player=race_->racers.front().vehicle;
            return race_->freeDrive() && !mapOpen_ && !navigation_.target() &&
                rf::flatDistance(player.state.position,arrival.position)<.02f &&
                rf::dot(rf::transformVector(player.pose(1.f),{0,0,1}),arrival.forward)>.99f &&
                player.speed==0.f && player.fuel==17.f && player.damage.body==.21f;
        };
        require(arrived(firstVenue),"Fast Travel button failed to preserve the city car at the event");
        setMap(true);
        select(secondVenue);
        render(1.f/60.f,key(sdl::keyF,true,true),false);
        require(arrived(secondVenue),"F did not travel to the selected event");
        loadSession(false);
        require(arrived(secondVenue),"Continue did not restore the fast-traveled car");
    }
    Input enter;
    enter.ui.accept=true;
    for (Facility facility:{Facility::MotorExchange,Facility::SelectMotors,Facility::GrandTouring,Facility::Signature}) {
        const auto& site=city.facility(facility);
        race_->racers.front().vehicle.place(race_->world(),site.stall(),site.outward);
        tick(1.f/60.f,enter);
        require(screen_==Screen::Dealer && showroom_==facility && !showroomCars_.empty(),
                "Dealer could not open from its entrance");
        const auto first=showroomCar();
        act({0,1});
        require(showroomCars_.size()==1u || showroomCar()!=first,"Dealer preview did not change model");
        for (int frame=0;frame<9;++frame) render(1.f/60.f,{},false);
        renderer_.screenshot(out/("showroom-"+std::to_string(unsigned(site.tier()))+".ppm"));
        goBack();
    }
    const auto& denied=layout_.event(*lockedEvent->event);
    race_->racers.front().vehicle.place(race_->world(),denied.position,denied.forward);
    const auto* cityRace=race_.get();
    require(layout_.nearbyEvent(race_->racers.front().vehicle.state.position)==lockedEvent->event,
        "The locked race fixture is missing its entry point");
    tick(1.f/60.f,enter);
    require(race_.get()==cityRace && race_->openWorld() && screen_==Screen::Race,"A car entered a locked event");
    const auto& allowed=layout_.event(firstVenue);
    auto& cityCar=race_->racers.front().vehicle;
    cityCar.place(race_->world(),allowed.position,allowed.forward);
    cityCar.fuel=17.f;
    cityCar.damage.body=.21f;
    cityCar.damage.tires[2]=.32f;
    tick(1.f/60.f,enter);
    require(!race_->openWorld() && race_->track.venue()==firstVenue &&
        race_->racers.front().vehicle.fuel==17.f && race_->racers.front().vehicle.damage.body==.21f,
        "Entering a race discarded the city car condition");
    for (int i=0;i<485;++i) race_->tick(1.f/120.f,{});
    auto& player=race_->racers.front();
    player.progress.finish=race_->elapsed();
    player.progress.best=race_->elapsed();
    player.vehicle.fuel=15.f;
    player.vehicle.damage.body=.37f;
    const auto elapsed=race_->elapsed();
    tick(1.f/60.f,enter);
    const auto classified=race_->classified();
    require(screen_==Screen::Results && race_->elapsed()==elapsed &&
        std::count(classified.begin(),classified.end(),true)==1,
        "Enter advanced opponents instead of opening results immediately");
    loadSession(false);
    require(race_->openWorld() && race_->racers.front().vehicle.fuel==15.f &&
        race_->racers.front().vehicle.damage.body==.37f && race_->racers.front().vehicle.damage.tires[2]>=.32f,
        "Continue discarded the finish-line condition");
    std::cout<<"Beltway walls, daytime signs and nighttime spotlights, Custom graphics, C look-back, F12, fast travel, showrooms and race return verified\n";
}

} // namespace relay::app
