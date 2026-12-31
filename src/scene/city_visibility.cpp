#include "scene.hpp"
#include "grove_lod.hpp"
#include "compact_visibility.hpp"
#include "city/stadium.hpp"
#include "stream_roots.hpp"
#include "city_shadows.hpp"
#include "view_bounds.hpp"
#include "stream_window.hpp"
#include "draw_helpers.hpp"
#include "industrial_smoke.hpp"
#include "street_lighting.hpp"
#include "wet_reflections.hpp"
#include "window_light.hpp"

#include <algorithm>
#include <chrono>
#include <bit>
#include <frontier/detail/light_bounds.hpp>
#include <frontier/detail/reflection_extent.hpp>
#include <limits>
#include <unordered_map>

namespace relay {

using namespace scene_detail;

void WorldArt::indexBatches() {
    facadeVisibility.build(unsigned(opaqueFacades.size()),[&](unsigned index) {
        const auto& face=opaqueFacades[index];
        const auto half=(face.horizontal+face.vertical)*.5f;
        const auto extent=V3{std::abs(face.horizontal.x)+std::abs(face.vertical.x),
            std::abs(face.horizontal.y)+std::abs(face.vertical.y),std::abs(face.horizontal.z)+std::abs(face.vertical.z)}*.5f;
        return rf::VisibilityBounds{face.corner+half,extent};
    });
    lampVisibility.build(unsigned(streetLights.size()),[&](unsigned index) {
        return streetLampBounds(lights[streetLights[index]]);
    });
    tunnelLightVisibility.build(unsigned(tunnelLights.size()),[&](unsigned index) {
        return streetLampBounds(tunnelLights[index]);
    });
    balanceStreetLampPools(*this);
    walkwayLightVisibility.build(unsigned(walkwayLights.size()),[&](unsigned index) {
        return streetLampBounds(lights[walkwayLights[index]]);
    });
    plazaLightVisibility.build(unsigned(plazaLights.size()),[&](unsigned index) {
        return streetLampBounds(lights[plazaLights[index]]);
    });
    monumentLightVisibility.build(unsigned(monumentSpots.size()),[&](unsigned index) {
        const auto& light=monumentSpots[index].light;
        const auto [center,radius]=gfx::detail::spotInfluence(light.position,light.direction,light.radius,light.outerCone);
        return rf::VisibilityBounds{center,{radius,radius,radius}};
    });
    signalVisibility.build(unsigned(signalHeads.size()),[&](unsigned index) {
        return rf::VisibilityBounds{signalHeads[index].position,{2.38f,2.57f,2.38f}};
    });
    fixtureLights.clear();
    fixtureLights.reserve(lights.size()-std::min(lights.size(),streetLights.size()+walkwayLights.size()+plazaLights.size()+entryLights.size()));
    auto lamp=streetLights.begin();
    auto walkway=walkwayLights.begin();
    auto plaza=plazaLights.begin();
    auto doorway=entryLights.begin();
    for (unsigned index=0;index<lights.size();++index) {
        if (lamp!=streetLights.end() && *lamp==index) ++lamp;
        else if (plaza!=plazaLights.end() && *plaza==index) ++plaza;
        else if (walkway!=walkwayLights.end() && *walkway==index) ++walkway;
        else if (doorway!=entryLights.end() && *doorway==index) ++doorway;
        else fixtureLights.push_back(index);
    }
    airportLampVisibility.build(unsigned(airportLamps.size()),[&](unsigned index) {
        return rf::VisibilityBounds{airportLamps[index].position,{1.f,1.f,1.f}};
    });
    airportSpotVisibility.build(unsigned(airportSpots.size()),[&](unsigned index) {
        const auto& spot=airportSpots[index];
        const auto [center,radius]=gfx::detail::spotInfluence(spot.position,spot.direction,spot.radius,spot.outerCone);
        return rf::VisibilityBounds{center,{radius,radius,radius}};
    });
    fixtureVisibility.build(unsigned(fixtureLights.size()),[&](unsigned index) {
        const auto& light=lights[fixtureLights[index]];
        return rf::VisibilityBounds{light.position,{light.radius,light.radius,light.radius}};
    });
    entryLightVisibility.build(unsigned(entryLights.size()),[&](unsigned index) {
        return streetLampBounds(lights[entryLights[index]]);
    });
    indexedLights_=unsigned(lights.size());
    indexedEntryLights_=unsigned(entryLights.size());
    indexedPlazaLights_=unsigned(plazaLights.size());
    fixtureIndexAppends_=entryIndexAppends_=plazaIndexAppends_=0u;
    visibility.clear();
    visibilityRoots.clear();
    planarWaterBatches.clear();
    for (auto& prop:roadsideSigns) prop.firstBatch=~0u;
    indexedVents_=ventIndexAppends_=0u;
    ventVisibility={};
    indexedBatches_=0;
    indexNewBatches();
}

void WorldArt::indexNewFixtures() {
    // Scenery jobs append fixtures after the initial city build. Keep stable
    // light IDs and compact the appended trees periodically.
    const auto first=unsigned(fixtureLights.size());
    const auto end=unsigned(lights.size());
    for (unsigned id=indexedLights_;id<end;++id) {
        if (std::binary_search(entryLights.begin(),entryLights.end(),id) ||
            std::binary_search(plazaLights.begin(),plazaLights.end(),id) ||
            std::binary_search(walkwayLights.begin(),walkwayLights.end(),id) ||
            std::binary_search(streetLights.begin(),streetLights.end(),id)) continue;
        fixtureLights.push_back(id);
    }
    indexedLights_=end;
    const auto append=[](auto& index,unsigned& appends,unsigned begin,unsigned last,const auto& bounds) {
        if (begin==last) return;
        const bool seal=++appends==32u;
        index.append(begin,last,bounds,seal);
        if (seal) appends=0u;
    };
    append(ventVisibility,ventIndexAppends_,indexedVents_,unsigned(manholeVents.size()),[&](unsigned index) {
        // Include downwind drift and the maximum radius of the cooling plume.
        return rf::VisibilityBounds{manholeVents[index]+V3{0,.92f,0},{1.58f,1.05f,1.58f}};
    });
    indexedVents_=unsigned(manholeVents.size());
    append(fixtureVisibility,fixtureIndexAppends_,first,unsigned(fixtureLights.size()),[&](unsigned index) {
        const auto& light=lights[fixtureLights[index]];
        return rf::VisibilityBounds{light.position,{light.radius,light.radius,light.radius}};
    });
    append(plazaLightVisibility,plazaIndexAppends_,indexedPlazaLights_,unsigned(plazaLights.size()),[&](unsigned index) {
        return streetLampBounds(lights[plazaLights[index]]);
    });
    indexedPlazaLights_=unsigned(plazaLights.size());
    append(entryLightVisibility,entryIndexAppends_,indexedEntryLights_,unsigned(entryLights.size()),[&](unsigned index) {
        return streetLampBounds(lights[entryLights[index]]);
    });
    indexedEntryLights_=unsigned(entryLights.size());
}

void WorldArt::indexNewBatches() {
    indexNewFixtures();
    const unsigned batchEnd=unsigned(batches.size());
    if (indexedBatches_==batchEnd) return;
    const auto construct=[&](auto&& build,unsigned begin,unsigned end)->unsigned {
        V3 lo=batches[begin].center-batches[begin].halfExtent;
        V3 hi=batches[begin].center+batches[begin].halfExtent;
        bool casts=false,reflects=false,hasBuildings=false,hasRidge=false,hasStructure=false;
        for (unsigned i=begin;i<end;++i) {
            const auto& item=batches[i];
            const V3 a=item.center-item.halfExtent,b=item.center+item.halfExtent;
            lo={std::min(lo.x,a.x),std::min(lo.y,a.y),std::min(lo.z,a.z)};
            hi={std::max(hi.x,b.x),std::max(hi.y,b.y),std::max(hi.z,b.z)};
            hasBuildings|=buildingLayer(item.layer);
            hasRidge|=item.layer==SceneryLayer::Ridge;
            if (opaquePass(item.material)) {
                casts|=item.material.castShadow;
                hasStructure|=item.material.castShadow && structuralLayer(item.layer);
                reflects|=reflectionLayer(item.layer);
            }
        }
        const unsigned id=unsigned(visibility.size());
        visibility.push_back({(lo+hi)*.5f,(hi-lo)*.5f,begin,end,0,0,casts,reflects,hasBuildings,hasRidge,hasStructure});
        if (end-begin>8) {
            const unsigned middle=begin+(end-begin)/2;
            const float V3::*axis=hi.x-lo.x>hi.z-lo.z?&V3::x:&V3::z;
            std::nth_element(batches.begin()+begin,batches.begin()+middle,batches.begin()+end,
                [axis](const StaticBatch& a,const StaticBatch& b){return a.center.*axis<b.center.*axis;});
            visibility[id].left=build(build,begin,middle);
            visibility[id].right=build(build,middle,end);
            auto& node=visibility[id];
            const auto& left=visibility[node.left];
            const auto& right=visibility[node.right];
            node.mergeMasks(left,right);
        } else {
            auto& node=visibility[id];
            for (unsigned i=begin;i<end;++i) {
                if (distantCityBatch(*this,batches[i])) node.distantMask|=std::uint8_t(1u<<(i-begin));
                indexCompactBatch(node,i-begin,batches[i]);
            }
        }
        return id;
    };
    // Keep published batches in place so their render IDs and detail selection persist.
    const auto root=construct(construct,indexedBatches_,batchEnd);
    publishCityTree(visibility,visibilityRoots,root);
    const auto collect=[](auto& textures,gfx::TextureId texture) {
        if (texture.value && std::ranges::find(textures,texture)==textures.end()) textures.push_back(texture);
    };
    for (unsigned i=indexedBatches_;i<batchEnd;++i) {
        auto& batch=batches[i];
        if (batch.buildingLod!=~0u && batch.layer!=SceneryLayer::Skyline) {
            auto& tile=buildingLods[batch.buildingLod];
            const auto& m=batch.material;
            if (m.interiorDepthMetres>0.f && m.albedoTexture.value) {
                // Lit and dark variants share colour, relief and roughness.
                // Keep one entry even when an unlit room was indexed first.
                auto found=std::ranges::find(tile.interiors,m.albedoTexture,&BuildingLod::Interior::color);
                if (found==tile.interiors.end())
                    tile.interiors.push_back({m.albedoTexture,m.emissiveTexture,m.normalTexture,m.ormTexture});
                else if (m.emissiveTexture.value) found->light=m.emissiveTexture;
            } else {
                // Keep the first view of the actual wall independent of trim,
                // storefronts and relief maps sharing this tile.
                if (batch.facadeAtlas && batch.layer==SceneryLayer::Buildings)
                    collect(tile.facadePreviews,m.albedoTexture);
                collect(tile.colorTextures,m.albedoTexture);
                if (!batch.facadeAtlas) collect(tile.emissionTextures,m.emissiveTexture);
                collect(tile.surfaceTextures,m.normalTexture);
                collect(tile.surfaceTextures,m.ormTexture);
            }
        }
        if (batch.reflection==ReflectiveSurface::Waterway &&
            std::abs(batch.center.y-CityLayout::waterLevel)<.18f)
            planarWaterBatches.push_back(i);
        if (batch.roadsideSign==~0u) continue;
        auto& first=roadsideSigns[batch.roadsideSign].firstBatch;
        batch.nextRoadsideBatch=first;
        first=i;
    }
    indexedBatches_=batchEnd;
}

void Scene::primeCityView(const ViewBounds& view) {
    if (!cityViewNeedsPrime_) return;
    cityViewNeedsPrime_=false;
    constexpr float reach=94.f;
    constexpr unsigned maxMeshes=96;
    struct NearbyMesh { float distanceSquared; gfx::MeshId mesh; };
    std::array<NearbyMesh,maxMeshes> nearest{};
    unsigned count=0;
    const auto visit=[&](auto&& self,unsigned index)->void {
        const auto& node=city_->visibility[index];
        const float distance=boundsDistanceSquared(view.origin,node.center,node.halfExtent);
        if (distance>=reach*reach || (count==nearest.size() && distance>=nearest.back().distanceSquared)) return;
        if (node.left) {
            self(self,node.left);
            self(self,node.right);
            return;
        }
        for (unsigned i=node.begin;i<node.end;++i) {
            const auto& batch=city_->batches[i];
            if (!batch.streamed || batch.coarse.value || !structuralLayer(batch.layer)) continue;
            const float distanceSquared=boundsDistanceSquared(view.origin,batch.center,batch.halfExtent);
            if (distanceSquared>=reach*reach || (distanceSquared>30.f*30.f &&
                !view.sees(batch.center,batch.halfExtent,reach,2.f))) continue;
            const auto where=std::upper_bound(nearest.begin(),nearest.begin()+count,distanceSquared,
                [](float value,const NearbyMesh& candidate) { return value<candidate.distanceSquared; });
            if (where==nearest.end()) continue;
            if (count<nearest.size()) ++count;
            std::move_backward(where,nearest.begin()+count-1,nearest.begin()+count);
            *where={distanceSquared,batch.mesh};
        }
    };
    for (const auto root:city_->visibilityRoots) visit(visit,root);
    std::array<gfx::MeshId,maxMeshes> meshes{};
    for (unsigned i=0;i<count;++i) meshes[i]=nearest[i].mesh;
    if (count) renderer_.preloadMeshes(std::span(meshes).first(count));
}
namespace {
V3 planar(V3 v) { return {v.x,0.f,v.z}; }

bool extendedStreaming(const gfx::Renderer& renderer) {
    const auto& caps=renderer.capabilities();
    const auto& graphics=renderer.settings().effective;
    return caps.nativeDirect3D12 && caps.dedicatedVideoMemoryBytes>=6ull*1024ull*1024ull*1024ull &&
        gfx::textureEdgeLimit(graphics.textureQuality)>=2048;
}

struct StreetContinuation {
    const CityStreet* road{};
    bool forward{};
};

StreetContinuation continuation(const CityLayout& city,const CityStreet& road,bool forward) {
    const auto junction=road.junctions[forward];
    const auto heading=road.heading(forward?road.length:0.f,forward);
    StreetContinuation next;
    float best=.18f;
    for (const auto id:city.junctions()[junction].streets) {
        const auto& candidate=city.streets()[id];
        const bool exitsForward=candidate.junctions[0]==junction;
        if (&candidate==&road || candidate.access!=CityStreet::AirportAccess::Public ||
            (candidate.travelDirection() && exitsForward!=(candidate.travelDirection()>0))) continue;
        const float alignment=rf::dot(heading,candidate.heading(exitsForward?0.f:candidate.length,exitsForward));
        if (alignment<=best) continue;
        best=alignment;
        next={&candidate,exitsForward};
    }
    return next;
}

struct StreetForecast {
    StreetContinuation leg;
    float start{},completed{},offset{};

    V3 at(const CityLayout& city,float travel) {
        for (;;) {
            const auto& street=*leg.road;
            const float available=leg.forward?street.length-start:start;
            const float remaining=travel-completed;
            const float sign=leg.forward?1.f:-1.f;
            if (remaining<=available) return street.at(start+remaining*sign,offset);
            const auto next=continuation(city,street,leg.forward);
            const float end=leg.forward?street.length:0.f;
            if (!next.road) return street.at(end,offset)+street.heading(end,leg.forward)*(remaining-available);
            completed+=available;
            leg=next;
            start=leg.forward?0.f:leg.road->length;
            offset=(leg.forward?1.f:-1.f)*std::min(std::abs(offset),leg.road->halfWidth-.5f);
        }
    }
};

void traceRoadAhead(std::span<V3> output,V3 car,V3 heading,float reach,const Navigation* navigation) {
    output.front()=car;
    const auto sample=[&](auto&& pointAt) {
        for (std::size_t i=1;i<output.size();++i)
            output[i]=pointAt(forecastStation(reach,float(i)/float(output.size()-1u)));
    };
    if (navigation && navigation->target() && navigation->remaining()>2.f) {
        const auto points=navigation->plannedPath();
        const auto stations=navigation->stations();
        if (points.size()>1 && stations.size()==points.size()) {
            const float progress=navigation->progress();
            const auto routeAt=[&](float travel) {
                const float along=std::min(stations.back(),progress+travel);
                const auto next=std::upper_bound(stations.begin()+1,stations.end(),along);
                if (next==stations.end()) return points.back();
                const auto i=std::size_t(next-stations.begin());
                return rf::mix(points[i-1u],points[i],rf::clamp((along-stations[i-1u])/(*next-stations[i-1u])));
            };
            const auto start=routeAt(0.f);
            const auto routeDirection=rf::normalized(planar(routeAt(12.f)-start));
            if (rf::flatDistance(start,car)<17.f && std::abs(start.y-car.y)<5.f &&
                rf::dot(heading,routeDirection)>.65f) {
                sample(routeAt);
                return;
            }
        }
    }
    const auto& layout=cityLayout();
    if (const auto deck=layout.highway().contact(car,1.8f);deck && car.y-deck->height<2.8f) {
        const auto direction=rf::dot(rf::normalized(planar(deck->direction)),heading);
        if (std::abs(direction)>.65f) {
            const auto& sections=layout.highway().sections();
            unsigned index=deck->section;
            float start=deck->distance,completed=0.f,offset=deck->offset;
            float sign=std::copysign(1.f,direction);
            std::optional<StreetForecast> feeder;
            sample([&](float travel) {
                if (feeder) return feeder->at(layout,travel);
                for (;;) {
                    const auto& road=sections[index];
                    const float remaining=travel-completed;
                    const auto terminal=road.mainline() && !road.ring()?
                        std::ranges::find_if(sections,[&](const HighwaySection& branch) {
                            return branch.sourceHighway==index && branch.sourceTerminal &&
                                Highway::travelSign(branch.sourceMergeSide)==sign;
                        }):sections.end();
                    const float end=terminal!=sections.end()?terminal->sourceMergeDistance:
                        (sign>0.f?road.length():0.f);
                    const float available=std::max(0.f,(end-start)*sign);
                    if (road.ring() || remaining<=available)
                        return road.atRouteDistance(start+sign*remaining).at(offset);
                    if (!road.mainline() && sign>0.f) {
                        completed+=available;
                        index=road.mergeHighway;
                        start=road.mergeDistance;
                        offset=road.mergeSide*Highway::laneCenter(2u);
                        sign=Highway::travelSign(road.mergeSide);
                        continue;
                    }
                    if (!road.mainline() && !road.connector()) {
                        const auto& street=layout.streets()[road.street];
                        feeder=StreetForecast{{&street,false},street.length,completed+available,-std::abs(offset)};
                        return feeder->at(layout,travel);
                    }
                    if (terminal!=sections.end()) {
                        completed+=available;
                        index=static_cast<unsigned>(terminal-sections.begin());
                        start=std::clamp((start-end)*sign,0.f,terminal->length());
                        offset=0.f;
                        sign=1.f;
                        continue;
                    }
                    const auto last=road.at(end);
                    const auto forward=rf::cross(last.right,V3{0,1,0})*sign;
                    return last.at(offset)+forward*(remaining-available);
                }
            });
            return;
        }
    }
    const auto pavement=layout.paving(car.x,car.z);
    if (const auto* road=pavement.street;road && pavement.road<1.6f && std::abs(car.y-pavement.elevation)<2.6f) {
        const auto where=road->project(car);
        const float direction=rf::dot(rf::normalized(planar(road->tangent(where.along))),heading);
        if (std::abs(direction)>.65f) {
            StreetForecast street{{road,direction>0.f},std::clamp(where.along,0.f,road->length),0.f,where.offset};
            sample([&](float travel) { return street.at(layout,travel); });
            return;
        }
    }
    sample([&](float travel) { return car+heading*travel; });
}

constexpr int roadTextureEdge(float metres,int fullEdge,bool rich,bool maximum,float scale) {
    if (maximum) {
        const float distance=metres/scale;
        return std::min(fullEdge,distance<48.f?fullEdge:distance<86.f?2048:
            distance<154.f?1024:distance<290.f?512:256);
    }
    return metres<48.f && rich?fullEdge:metres<110.f?1024:metres<290.f?512:256;
}

constexpr int pavingTextureEdge(float metres,int fullEdge,float scale) {
    const float distance=metres/scale;
    return std::min(fullEdge,distance<18.f?fullEdge:distance<41.f?2048:
        distance<79.f?1024:distance<146.f?512:distance<232.f?256:128);
}

static_assert(roadTextureEdge(62.f,4096,true,true,1.f)==2048 &&
              roadTextureEdge(62.f,4096,true,false,1.f)==1024 &&
              pavingTextureEdge(22.f,4096,1.f)==2048 && pavingTextureEdge(8.f,512,1.f)==512);

struct CityProbeCoverage {
    const std::array<const gfx::ReflectionProbe*,2>& active;
    bool refined;
    static constexpr float skylineLimit=768.f;

    bool local(const rf::VisibilityBounds& bounds,float range) const {
        for (const auto* probe:active) if (probe) {
            const float reach=std::min({range,72.f,probe->halfExtent.x*.65f});
            if (bounds.distanceSquared(probe->position)<reach*reach) return true;
        }
        return false;
    }

    bool skyline(const rf::VisibilityBounds& bounds,float reach) const {
        for (const auto* probe:active) if (probe &&
            buildingStreetDistanceSquared(probe->position,bounds)<reach*reach) return true;
        return false;
    }

    bool intersectsNode(const rf::VisibilityBounds& bounds,float range,bool hasBuildings) const {
        // A node may contain just one floor, so its vertical span cannot bound a tower.
        return refined && hasBuildings?skyline(bounds,std::min(range,skylineLimit)):local(bounds,range);
    }

    bool includes(const rf::VisibilityBounds& bounds,float range,SceneryLayer layer,
                  const BuildingLod* tile) const {
        if (!refined || !buildingLayer(layer)) return local(bounds,range);
        // Keep a full block of low buildings. Beyond it a tower six times its
        // height away still covers about 21 texels on a 256px cubemap face.
        // Use the tile height for both LODs, even for an isolated roof batch.
        const float height=2.f*(tile?tile->halfExtent.y:bounds.halfExtent.y);
        return skyline(bounds,std::min(range,std::clamp(height*6.f,144.f,skylineLimit)));
    }
};

} // namespace

void Scene::forecastRoadAhead(V3 car,V3 velocity,float dt,const Navigation* navigation) {
    const bool textured=renderer_.inspectionStage()>=gfx::InspectionStage::Surface;
    const auto horizontalVelocity=planar(velocity);
    const float measured=rf::length(horizontalVelocity);
    auto& forecast=roadReadAhead_;
    auto& current=forecast.current;
    const auto revision=navigation?navigation->revision():0u;
    const auto heading=measured>=2.f?horizontalVelocity/measured:forecast.heading;
    const bool continuous=forecast.speed>0.f && revision==forecast.routeRevision &&
        rf::flatDistance(forecast.points.front(),car)<40.f && rf::dot(forecast.heading,heading)>.65f;
    auto& corner=forecast.corner;
    corner.advance(car,dt);
    const bool local=city_ && forecast.speed>0.f && revision==forecast.routeRevision &&
        rf::flatDistance(forecast.points.front(),car)<40.f;
    // A rapid loss of speed gives the loader a few frames before either
    // side of the junction can rotate into view.
    const bool braking=(measured<2.f && forecast.momentum.hold>=.89f) ||
        (forecast.speed>measured+3.5f && measured<36.f && corner.remaining<=0.f);
    if (!city_ || revision!=forecast.routeRevision) corner={};
    else if (local && (braking || !continuous) && (!corner.count || corner.remaining<.62f)) {
        corner.begin(car);
        for (const auto& entry:std::span(current.meshes).first(current.meshCount)) {
            const auto& part=city_->batches[entry.batch];
            if (entry.arrival<154.f && structuralLayer(part.layer) && !part.coarse.value &&
                renderer_.meshResident(part.mesh)) corner.keep(entry.batch);
            if (corner.count==corner.batches.size()) break;
        }
    }
    const float speed=forecast.momentum.update(measured,dt,continuous);
    if (!city_ || speed<=0.f) {
        // Once stopped, discard the moving prediction but keep the legal
        // exits warm. Parked frames reuse the same tile intersections.
        if (!city_) forecast.junctions={};
        else if (forecast.speed>0.f || !forecast.junctions.current(car)) {
            forecast.junctions.reset(cityLayout(),car,{});
            forecast.buildingArrival.clear();
        }
        forecast.speed=0.f;
        forecast.delay=0.f;
        current.meshCount=current.surfaceCount=0;
        forecast.scan.reset();
        return;
    }
    forecast.delay-=std::clamp(dt,0.f,.10f);
    const bool extended=extendedStreaming(renderer_);
    const bool redirected=!continuous || rf::dot(forecast.heading,heading)<.96f;
    if (redirected || rf::flatDistance(forecast.points.front(),car)>16.f ||
        std::abs(forecast.speed-speed)>12.f || (forecast.delay<=0.f && !forecast.scan.active())) {
        forecast.heading=heading;
        forecast.speed=speed;
        forecast.routeRevision=revision;
        forecast.delay=extended?.12f:.16f;
        // A reversal must stop requesting the old road immediately. On a
        // straight, keep warming the previous list until the next is ready.
        forecast.publishPartial=redirected || forecast.scan.active() || (!current.meshCount && !current.surfaceCount);
        if (forecast.publishPartial) current.meshCount=current.surfaceCount=0;
        forecast.pending.meshCount=forecast.pending.surfaceCount=0;
        forecast.scan.reset(unsigned(city_->batches.size()));
        forecast.buildingArrival.clear();
        const float reach=extended?std::clamp(460.f+speed*15.f,1400.f,2150.f):
            std::clamp(speed*12.f+320.f,1000.f,1600.f);
        traceRoadAhead(forecast.points,car,heading,reach,navigation);
        forecast.junctions.reset(cityLayout(),car,forecast.points);
    }
    if (!forecast.scan.active()) return;
    auto& requests=forecast.pending;
    const float scanSpeed=forecast.speed;
    std::array<ForecastSegment,RoadReadAhead::sampleCount-1u> segments{};
    const auto path=forecastSegments(forecast.points,segments);
    const float corridor=extended?std::clamp(48.f+scanSpeed*.32f,48.f,84.f):
        std::clamp(34.f+scanSpeed*.22f,36.f,53.f);
    const auto capacity=extended?requests.meshes.size():48u;
    const float lead=std::min(scanSpeed*.4f+14.f,48.f);
    const ForecastBounds envelope(forecast.points,corridor);
    const auto firstUse=[&](V3 center,V3 half)->std::optional<float> {
        const auto main=envelope.overlaps(center,half)?
            forecastArrival(path,center,half,corridor,lead):std::nullopt;
        if (!forecast.junctions.count || (main && *main<=88.f)) return main;
        const float across=forecast.junctions.arrival(center,half);
        if (across==JunctionForecast::missed || (main && *main<=across)) return main;
        return across;
    };
    const auto visit=[&](const StaticNode& node) {
        const auto arrival=firstUse(node.center,node.halfExtent);
        if (!arrival || (requests.meshCount==capacity && requests.surfaceCount==requests.roadSurfaces.size() &&
            *arrival>std::max(requests.meshes[capacity-1u].rank,requests.roadSurfaces.back().rank))) return false;
        if (node.left) return true;
        for (unsigned i=node.begin;i<node.end;++i) {
            const auto& part=city_->batches[i];
            // Building tiles request their structural meshes as one group below.
            const bool paving=part.reflection==ReflectiveSurface::StreetFilm &&
                part.layer==SceneryLayer::Main && (part.halfExtent.x+part.halfExtent.z)>12.f;
            const bool road=(part.reflection==ReflectiveSurface::Asphalt || paving) && part.material.albedoTexture.value;
            if ((!part.streamed && !road) || (part.layer==SceneryLayer::Buildings && part.buildingLod!=~0u) ||
                (part.terrainFallbackTile && city_->fineTerrainTiles[part.terrainFallbackTile-1u]))
                continue;
            const bool structure=structuralLayer(part.layer) && !part.coarse.value;
            const bool terrain=(part.layer==SceneryLayer::Main || part.layer==SceneryLayer::Ridge) &&
                part.coarse.value && options_.terrainDetail;
            const bool architecture=(part.layer==SceneryLayer::ArchitectureDetail && options_.materialDetail) ||
                (part.layer==SceneryLayer::CloseDetail && options_.materialDetail>=2u);
            const bool street=part.layer==SceneryLayer::Billboard || (options_.materialDetail &&
                (part.layer==SceneryLayer::Advertising || part.layer==SceneryLayer::PublicSpace));
            if (!road && !structure && !terrain && !architecture && !street) continue;
            const auto first=firstUse(part.center,part.halfExtent);
            if (!first) continue;
            if (road && !part.streamed && !textured) continue;
            if (road && textured) {
                // A long motorway can have hundreds of identical batches.
                // Keep the nearest use of each map set, including repairs.
                auto& surfaces=requests.roadSurfaces;
                auto& count=requests.surfaceCount;
                const auto& m=part.material;
                const auto end=surfaces.begin()+count;
                auto slot=std::find_if(surfaces.begin(),end,[&](const auto& entry) {
                    const auto& other=city_->batches[entry.batch].material;
                    return m.albedoTexture.value==other.albedoTexture.value &&
                        m.normalTexture.value==other.normalTexture.value && m.ormTexture.value==other.ormTexture.value;
                });
                const bool append=slot==end && count<surfaces.size();
                if (append) ++count;
                else if (slot==end) --slot;
                // Identical maps can still belong to separate streamed meshes.
                if (append || slot->arrival>*first) {
                    *slot={i,*first,*first};
                    while (slot!=surfaces.begin() && slot->arrival<(slot-1)->arrival) {
                        std::iter_swap(slot,slot-1);
                        --slot;
                    }
                }
                if (!part.streamed) continue;
            }
            // Reserve structural retention. A ready detail must not displace
            // missing meshes on a side road or farther along the same route.
            if (!structure && renderer_.meshResident(part.mesh) &&
                (!textured || !part.material.albedoTexture.value || renderer_.textureMipReady(part.material.albedoTexture,512))) continue;
            const float kindPenalty=structure?0.f:part.roadMarking?24.f:street?104.f:69.f;
            const float cost=*first+rf::flatDistance(forecast.points.front(),part.center)*.20f+kindPenalty;
            const auto where=std::upper_bound(requests.meshes.begin(),
                requests.meshes.begin()+requests.meshCount,cost,
                [](float value,const RoadReadAhead::MeshRequest& request) { return value<request.rank; });
            if (where==requests.meshes.begin()+static_cast<std::ptrdiff_t>(capacity)) continue;
            if (requests.meshCount<capacity) ++requests.meshCount;
            std::move_backward(where,requests.meshes.begin()+requests.meshCount-1u,
                               requests.meshes.begin()+requests.meshCount);
            *where={i,*first,cost};
        }
        return false;
    };
    forecast.scan.advance(city_->visibility,city_->visibilityRoots,forecast.points.front(),visit);
    if (forecast.publishPartial || !forecast.scan.active()) current=requests;
}
Scene::CityResidency Scene::cityResidency(V3 center,float radius) const {
    CityResidency result;
    if (!city_) return result;
    std::unordered_map<unsigned,unsigned> meshes,textures;
    std::array<ForecastSegment,RoadReadAhead::sampleCount-1u> segments{};
    const auto path=roadReadAhead_.speed>0.f?forecastSegments(roadReadAhead_.points,segments):
        std::span<const ForecastSegment>{};
    const ForecastBounds envelope(roadReadAhead_.points,160.f);
    const float squaredRadius=radius*radius;
    for (const auto& batch:city_->batches) {
        if (batch.terrainFallbackTile && city_->fineTerrainTiles[batch.terrainFallbackTile-1u]) continue;
        const rf::VisibilityBounds bounds{batch.center,batch.halfExtent};
        const bool nearby=buildingStreetDistanceSquared(center,bounds)<=squaredRadius;
        const bool ahead=!path.empty() && envelope.overlaps(batch.center,batch.halfExtent) &&
            forecastArrival(path,batch.center,batch.halfExtent,160.f,0.f).has_value();
        const unsigned scope=1u|(nearby?2u:0u)|(ahead?4u:0u);
        for (const auto mesh:{batch.mesh,batch.coarse}) if (mesh.value) meshes[mesh.value]|=scope;
        const auto& m=batch.material;
        for (const auto texture:{m.albedoTexture,m.normalTexture,m.ormTexture,m.emissiveTexture})
            if (texture.value) textures[texture.value]|=scope;
    }
    const std::array scopes{&result.registered,&result.nearby,&result.ahead};
    const auto add=[&](const auto& handles,auto lookup,bool geometry) {
        for (const auto& [id,flags]:handles) {
            const auto part=lookup(id);
            if (!part.targetBytes) continue;
            for (unsigned index=0;index<scopes.size();++index) {
                if (!(flags&(1u<<index))) continue;
                auto& scope=*scopes[index];
                auto& bytes=geometry?scope.meshes:scope.textures;
                bytes.readyBytes+=part.readyBytes;
                bytes.targetBytes+=part.targetBytes;
                if (geometry) {
                    ++scope.meshCount;
                    scope.readyMeshes+=part.readyBytes!=0u;
                } else {
                    ++scope.textureCount;
                    scope.textureAtTarget+=part.readyBytes>=part.targetBytes;
                }
            }
        }
    };
    add(meshes,[&](unsigned id) { return renderer_.meshFootprint({id}); },true);
    add(textures,[&](unsigned id) { return renderer_.textureFootprint({id}); },false);
    return result;
}

bool Scene::vehicleOccluded(const VehicleArt& art,const Mat4& pose,float distance) const {
    // Stay conservative near the camera and during streaming. Enclose
    // the measured shell AND the catalog dimensions, including the
    // displacement from the asset origin to the physical centre of mass.
    if (!cityOcclusion_ || distance<16.f) return false;
    const auto& box=art.fitment().body();
    if (!box.valid) return false;
    const auto& spec=carSpec(art.model());
    const V3 lo{std::min(box.min.x,-.5f*spec.width),std::min(box.min.y,-spec.ride),
                std::min(box.min.z,-.5f*spec.length)};
    const V3 hi{std::max(box.max.x,.5f*spec.width),std::max(box.max.y,spec.height-spec.ride),
                std::max(box.max.z,.5f*spec.length)};
    // Include tyre travel, steering, mirrors, wings and local deformation.
    const float margin=std::max(.75f,std::max(spec.radius(true),spec.radius(false))+.35f);
    return cityOcclusion_->hidesTransformed(pose,{(lo+hi)*.5f-V3{0,0,spec.massCenter()},
                                               (hi-lo)*.5f+V3{margin,margin,margin}});
}

void Scene::drawWorld(WorldArt& world,const gfx::Camera& camera,const ViewBounds& view,
                      float time,V3 reflectionAnchor,const OutdoorLight* outdoor,float fixtureGain) {
    sceneSprites_.clear();
    const auto stage=renderer_.inspectionStage();
    const bool textured=stage>=gfx::InspectionStage::Surface;
    const bool litScene=stage>=gfx::InspectionStage::Lighting;
    const bool showFx=stage>=gfx::InspectionStage::Effects;
    const auto& settings=renderer_.settings().effective;
    using Timer=std::chrono::steady_clock;
    const bool profiling=outdoor && settings.gpuProfiling;
    auto checkpoint=profiling?Timer::now():Timer::time_point{};
    const auto stageTime=[&] {
        const auto now=Timer::now();
        const auto elapsed=std::chrono::duration<double,std::milli>(now-checkpoint).count();
        checkpoint=now;
        return elapsed;
    };
    auto& pool=renderer_.preparationJobs();
    auto& prep=cityPreparation_;
    const auto& caps=renderer_.capabilities();
    const bool capturesReflectionViews=!caps.nativeDirect3D12 && !caps.nativeDirect3D11;
    const bool compact=outdoor && settings.textureQuality==gfx::TextureQuality::Lowest &&
        !options_.geometry && (!options_.materialDetail || minimalPreset_);
    const float limit=outdoor?std::max(cityMinimumViewDistance,settings.viewDistance):settings.viewDistance;
    const bool richMaterials=options_.materialDetail>=3;
    // Retain the full road network and at least a kilometre of city. Distant
    // skyline meshes, street furniture and facade trim have separate budgets.
    const float buildingLimit=compact?limit*1.25f:outdoor?buildingViewDistance(limit,richMaterials):limit;
    const float ridgeLimit=outdoor?std::max(limit,ridgeViewDistance):limit;
    const V3 eye=camera.position;
    const int fullEdge=gfx::textureEdgeLimit(settings.textureQuality);
    // DX12 can cap the size of its attachments while retaining the display
    // resolution and requested scale. Use the same extent as the raster pass.
    const unsigned renderHeight=caps.nativeDirect3D12?
        gfx::detail::direct3DSceneExtent(unsigned(viewportWidth_),unsigned(viewportHeight_),settings.renderScale,
            unsigned(caps.maxTextureSize),settings.reflections!=gfx::Quality::Off && !settings.wireframe).second:
        std::max(1u,unsigned(float(viewportHeight_)*settings.renderScale+.5f));
    const float screenScale=textureDetailScale(camera.fovDegrees,int(renderHeight));
    const bool farLens=outdoor && camera.optics && camera.optics->distanceBlurPixels>0.f &&
        settings.depthOfField!=gfx::Quality::Off && settings.maximumBlur*camera.optics->defocusScale>.58f &&
        !settings.wireframe && camera.optics->distanceBlurPixels*camera.optics->defocusScale*float(renderHeight)>.58f*1080.f;
    const auto facadeEdge=[&](float metres) {
        return drivingFacadeEdge(metres,fullEdge,screenScale,farLens);
    };
    const bool maximum=outdoor && richMaterials && options_.geometry==3u &&
        options_.renderer.textureQuality==gfx::TextureQuality::Ultra;
    // Keep fine road relief in the foreground. Wider lenses still retain
    // the original close-up range, while long lenses resolve it farther.
    const float detailScale=maximum?std::max(1.f,screenScale):1.f;
    const auto emissionMip=[&](float metres,int edge) {
        return windowTextureEdge(metres,edge,screenScale);
    };
    const auto asphaltMip=[&](float metres) {
        return roadTextureEdge(metres,fullEdge,richMaterials,maximum,detailScale);
    };
    // Sample the previous completed frame before clearing its counters.
    // Yield optional work to missing on-screen textures and structures.
    const bool uploadPressure=cityStreamingStats_.visibleStructuresPending!=0u ||
        cityStreamingStats_.visibleMipsPending>12u;
    // Keep resources warm past the screen edge. Geometry only needs to cover the viewport and TAA jitter.
    const auto rasterMatrix=rf::cameraVisibilityMatrix(eye,view.forward,camera.fovDegrees,aspect_,
        camera.nearPlane,view.farDistance,rf::rasterGuardScale(
            unsigned(std::max(1.f,float(renderHeight)*aspect_)),renderHeight));
    const rf::CullingFrustum viewport(rasterMatrix,eye,view.forward,view.farDistance);
    const auto window=streamWindow(outdoor?roadReadAhead_.speed:0.f,
        outdoor && roadReadAhead_.corner.remaining>0.f,outdoor && uploadPressure,outdoor && outdoor->preloadView);
    const auto warmGuard=window.scale>rf::cameraGuardScale?
        rf::CullingFrustum(rf::cameraVisibilityMatrix(eye,view.forward,camera.fovDegrees,aspect_,
            camera.nearPlane,view.farDistance,window.scale),eye,view.forward,view.farDistance):view.frustum;
    const auto textureFrame=++worldTextureFrame_;
    if (outdoor) {
        cityStreamingStats_={};
        profiledCityMeshes_.clear();
        cityStreamingStats_.horizonMetres=limit;
        const auto& points=roadReadAhead_.points;
        if (roadReadAhead_.speed>0.f)
            for (std::size_t i=1;i<points.size();++i)
                cityStreamingStats_.predictionMetres+=rf::flatDistance(points[i-1u],points[i]);
    }
    const auto textureDemand=[&](gfx::TextureId texture)->WorldTextureDemand& {
        if (worldTextureDemands_.size()<=texture.value)
            worldTextureDemands_.resize(std::size_t(texture.value)+1u);
        return worldTextureDemands_[texture.value];
    };
    const auto requestTexture=[&](gfx::TextureId texture,int edge,float distance) {
        if (!textured || !texture.value) return;
        auto& current=textureDemand(texture);
        edge=std::min(edge,fullEdge);
        if (!current.edge) {
            if (!current.prepareEdge) pendingWorldTextures_.push_back(texture);
            current.edge=edge;
            current.distance=distance;
        } else {
            current.edge=std::max(current.edge,edge);
            current.distance=std::min(current.distance,distance);
        }
    };
    const auto prefetchTexture=[&](gfx::TextureId texture,int edge,float rank,unsigned& slots,int refinement=0) {
        if (!textured || !texture.value || (outdoor && outdoor->preloadView)) return;
        auto& current=textureDemand(texture);
        edge=std::min(edge,fullEdge);
        const int prepare=std::min(std::max(edge,refinement),fullEdge);
        if (prepare<=current.edge || renderer_.textureMipReady(texture,prepare)) return;
        if (!current.prepareEdge) {
            if (!slots) return;
            --slots;
            if (!current.edge) pendingWorldTextures_.push_back(texture);
            current.prefetchDistance=rank;
        } else current.prefetchDistance=std::min(current.prefetchDistance,rank);
        current.prepareEdge=std::max(current.prepareEdge,prepare);
        if (edge>current.edge && !renderer_.textureMipReady(texture,edge))
            current.prefetchEdge=std::max(current.prefetchEdge,edge);
    };
    if (outdoor) {
        const auto detailRanges=richMaterials?richBuildingRanges:
            std::array{110.f,164.f,234.f,295.f};
        const float detailDistance=std::min(limit,compact?82.f:detailRanges[options_.geometry]);
        const bool extended=extendedStreaming(renderer_);
        const int previewEdge=std::min(fullEdge,extended?512:256);
        const bool prefetchFacades=fullEdge>128;
        const bool litWindows=outdoor->fixtures>.01f;
        const bool surfaceMaps=options_.materialDetail>=2u;
        const float speed=roadReadAhead_.speed;
        const float lead=std::clamp(168.f+speed*7.f,230.f,750.f);
        // Separate CPU preparation from the shorter window for GPU uploads.
        // A fast approach can queue upcoming facade maps without filling VRAM
        // with their finest mips a full district in advance.
        const float uploadLead=extended?std::clamp(72.f+speed*5.2f,72.f,520.f):
            std::clamp(48.f+speed*3.25f,48.f,271.f);
        const float preparationLead=extended?std::clamp(184.f+speed*10.4f,184.f,1100.f):
            std::clamp(128.f+speed*7.6f,128.f,630.f);
        const float prepareDistance=buildingPreparationReach(
            std::min(buildingLimit,std::max(extended?1720.f:1000.f,detailDistance*1.20f+lead)),
            detailDistance,outdoor->preloadView);
        const float routeCorridor=extended?std::clamp(detailDistance*.58f,82.f,190.f):
            std::clamp(detailDistance*.45f,64.f,140.f);
        cityStreamingStats_.cpuLeadMetres=preparationLead;
        cityStreamingStats_.uploadLeadMetres=uploadLead;
        constexpr float unreachable=std::numeric_limits<float>::max();
        auto& arrivalByTile=roadReadAhead_.buildingArrival;
        const bool predictBuildings=(speed>0.f || roadReadAhead_.junctions.count) && !outdoor->preloadView;
        const bool updateArrivals=predictBuildings &&
            (arrivalByTile.size()!=world.buildingLods.size() || roadReadAhead_.buildingCorridor!=routeCorridor);
        std::array<ForecastSegment,RoadReadAhead::sampleCount-1u> segments{};
        const auto route=speed>0.f && (updateArrivals || (maximum && !outdoor->preloadView))?
            forecastSegments(roadReadAhead_.points,segments):std::span<const ForecastSegment>{};
        const ForecastBounds envelope(updateArrivals && !route.empty()?std::span<const V3>(roadReadAhead_.points):
            std::span<const V3>{},routeCorridor);
        std::size_t firstArrival=world.buildingLods.size();
        if (updateArrivals) {
            // City clusters append their tiles. Reuse earlier intersections
            // until the path or its corridor changes.
            firstArrival=roadReadAhead_.buildingCorridor==routeCorridor &&
                arrivalByTile.size()<world.buildingLods.size()?arrivalByTile.size():0u;
            roadReadAhead_.buildingCorridor=routeCorridor;
            arrivalByTile.resize(world.buildingLods.size());
        }
        const bool sweeping=roadReadAhead_.corner.remaining>0.f && !outdoor->preloadView;
        const float neighborhood=sweeping?detailDistance+30.f:
            std::array{135.f,170.f,212.f,244.f}[options_.geometry]+std::min(speed*1.6f,76.f);
        struct ApproachingTile { const BuildingLod* tile; float uploadDistance,prepareDistance,rank; };
        std::array<ApproachingTile,72> approachingMaterials{};
        std::array<ApproachingTile,72> approachingMeshes{};
        std::array<ApproachingTile,72> residentGroups{};
        const auto tileLimit=extended?approachingMaterials.size():sweeping?48u:32u;
        unsigned materialCount=0,meshCount=0,residentCount=0;
        const auto queueTile=[tileLimit](auto& queue,unsigned& count,ApproachingTile candidate) {
            const auto where=std::upper_bound(queue.begin(),queue.begin()+count,candidate.rank,
                [](float value,const ApproachingTile& item) { return value<item.rank; });
            if (where==queue.begin()+static_cast<std::ptrdiff_t>(tileLimit)) return;
            if (count<tileLimit) ++count;
            std::move_backward(where,queue.begin()+count-1u,queue.begin()+count);
            *where=candidate;
        };
        // Route prediction and building LOD each have one writer per tile.
        // Do both in a single pool dispatch before the ordered residency pass.
        prep.tiles.resize(world.buildingLods.size());
        const auto classifyTile=[&](std::size_t n) {
            auto& tile=world.buildingLods[n];
            if (n>=firstArrival) {
                const float primary=!route.empty() && envelope.overlaps(tile.center,tile.halfExtent)?
                    forecastArrival(route,tile.center,tile.halfExtent,routeCorridor,0.f).value_or(unreachable):unreachable;
                const auto branch=roadReadAhead_.junctions.arrival(tile.center,tile.halfExtent);
                arrivalByTile[n]={std::min(primary,branch),branch};
            }
            const rf::VisibilityBounds bounds{tile.center,tile.halfExtent};
            const float distanceSquared=bounds.distanceSquared(eye);
            if (distanceSquared>=prepareDistance*prepareDistance) {
                tile.detailed=false;
                tile.detailHoldSeconds=tile.detailBlend=0.f;
                prep.tiles[n]={distanceSquared,0.f,false,false,false};
                return;
            }
            // Only visible tiles get the foreground upload priority. Keep
            // the wider frustum and the route predictor for prefetch.
            const bool ahead=viewport.intersects(bounds);
            const bool inGuard=ahead || (cityStreamGuard_ &&
                cityStreamGuard_->intersects(buildingGuardBounds(bounds,speed)));
            const float carDistanceSquared=buildingStreetDistanceSquared(reflectionAnchor,bounds);
            const bool aroundCar=carDistanceSquared<neighborhood*neighborhood;
            const float reach=buildingDetailReach(detailDistance,tile.halfExtent.y);
            const bool visibleSoon=ahead || (!outdoor->preloadView && warmGuard.intersects(bounds));
            const bool wantsGeometry=wantsBuildingDetail(tile,distanceSquared,reach,visibleSoon,
                aroundCar?roadReadAhead_.corner.remaining:0.f,outdoor->deltaSeconds);
            prep.tiles[n]={distanceSquared,carDistanceSquared,ahead,inGuard,wantsGeometry};
        };
        cityStreamingStats_.tileWorkers=pool.parallelFor(prep.tiles.size(),768,[&](std::size_t first,std::size_t end) {
            for (auto n=first;n<end;++n) classifyTile(n);
        });
        for (std::size_t n=0;n<prep.tiles.size();++n) {
            const auto [distanceSquared,carDistanceSquared,ahead,inGuard,wantsGeometry]=prep.tiles[n];
            if (distanceSquared>=prepareDistance*prepareDistance) continue;
            auto& tile=world.buildingLods[n];
            const bool aroundCar=carDistanceSquared<neighborhood*neighborhood;
            const rf::VisibilityBounds bounds{tile.center,tile.halfExtent};
            const float distance=std::sqrt(distanceSquared);
            const float rankBias=ahead || distance<95.f?44.f:0.f;
            const float reach=buildingDetailReach(detailDistance,tile.halfExtent.y);
            const bool retain=showFx && !outdoor->preloadView && retainFacade(tile,distance,reach);
            resolveBuildingDetail(tile,wantsGeometry || retain,[&](auto mesh) {
                return renderer_.requestMesh(mesh,std::max(0.f,distance-rankBias));
            });
            // Request a small visible preview even while geometry is in flight.
            // Never wait on the CPU or withhold the mesh requests above.
            bool colorReady=true;
            if (showFx && ahead && wantsGeometry && tile.detailBlend<.32f && !outdoor->preloadView) {
                const int edge=facadePreviewEdge(facadeEdge(distance),uploadPressure);
                for (auto texture:tile.facadePreviews) if (!renderer_.textureMipReady(texture,edge)) {
                    requestTexture(texture,edge,.24f*distance);
                    colorReady=false;
                }
            }
            tile.detailBlend=tile.detailed?facadeHandoff(tile.detailBlend,wantsGeometry?distance:reach,
                reach,outdoor->deltaSeconds,outdoor->preloadView,colorReady):0.f;
            if (wantsGeometry) {
                if (tile.detailed) ++cityStreamingStats_.buildingTilesDetailed;
                else ++cityStreamingStats_.buildingTilesWaiting;
            }
            if (outdoor->preloadView) continue;
            const float arrival=predictBuildings?arrivalByTile[n].nearest:unreachable;
            const bool alongRoute=arrival<unreachable;
            if (!inGuard && !alongRoute && !aroundCar) continue;
            // A navigation turn can bring an off-axis tile into view before
            // the nearest tile down a straight sightline will need detail.
            const float untilDetail=std::max(0.f,distance-reach);
            const float routeLead=alongRoute?std::max(0.f,arrival-.75f*reach):1.e6f;
            const float aroundRank=aroundCar?28.f+.24f*std::sqrt(carDistanceSquared):1.e6f;
            const float rank=std::min({inGuard?untilDetail+(ahead?0.f:53.f):1.e6f,routeLead,aroundRank})+
                .09f*distance;
            const float routeDistance=alongRoute?arrival+routeCorridor*.54f:distance;
            const float nearbyDistance=aroundCar?std::sqrt(carDistanceSquared):distance;
            const float approach=std::min({distance,nearbyDistance,routeDistance});
            const float uploadDistance=std::max(0.f,approach-uploadLead);
            const float cpuDistance=std::max(0.f,approach-preparationLead);
            // The frustum, camera guard, and turn retention still predict
            // structural meshes. Restrict only speculative texture work.
            const auto textureDistance=[&](float rough,float horizon) {
                if (!maximum) return rough;
                const float nearest=std::min(std::sqrt(carDistanceSquared),distance);
                const float margin=sweeping?24.f:12.f;
                const auto branch=predictBuildings?arrivalByTile[n].branch:unreachable;
                return std::max(rough,approachTextureDistance(route,bounds,nearest,horizon,margin,branch,screenScale));
            };
            const bool candidate=textured && (materialCount<tileLimit || rank<approachingMaterials[tileLimit-1u].rank);
            const float cpuTextureDistance=candidate?textureDistance(cpuDistance,preparationLead):cpuDistance;
            const int desiredEdge=facadeEdge(cpuTextureDistance);
            const auto needsMip=[&](const auto& textures,int edge) {
                return std::ranges::any_of(textures,[&](auto texture) { return !renderer_.textureMipReady(texture,edge); });
            };
            const auto needsRoom=[&] {
                const int edge=interiorTextureEdge(cpuTextureDistance,fullEdge,screenScale);
                if (edge<=64) return false;
                return std::ranges::any_of(tile.interiors,[&](const auto& room) {
                    const auto missing=[&](gfx::TextureId texture) {
                        return texture.value && !renderer_.textureMipReady(texture,edge);
                    };
                    return missing(room.color) || (litWindows && missing(room.light)) ||
                        (surfaceMaps && (missing(room.normal) || missing(room.orm)));
                });
            };
            const bool texturesAhead=candidate && prefetchFacades &&
                (needsMip(tile.colorTextures,desiredEdge) ||
                 (outdoor->fixtures>.01f && needsMip(tile.emissionTextures,emissionMip(cpuTextureDistance,desiredEdge))) ||
                 (options_.materialDetail>=2u && cpuTextureDistance<reach &&
                  needsMip(tile.surfaceTextures,facadeSurfaceEdge(cpuTextureDistance,desiredEdge,screenScale))) ||
                 needsRoom());
            if (texturesAhead) queueTile(approachingMaterials,materialCount,
                {&tile,textureDistance(uploadDistance,uploadLead),cpuTextureDistance,rank});
            // Resident groups should not crowd out pending uploads. Keep
            // imminent off-axis groups warm even when no GPS route is set.
            if (!wantsGeometry && !retain && uploadDistance<reach+lead*.55f && !tile.streamedMeshes.empty()) {
                const ApproachingTile entry{&tile,uploadDistance,cpuDistance,rank};
                if (std::ranges::any_of(tile.streamedMeshes,[&](auto mesh) { return !renderer_.meshResident(mesh); }))
                    queueTile(approachingMeshes,meshCount,entry);
                else if (uploadDistance<reach)
                    queueTile(residentGroups,residentCount,entry);
            }
        }
        const unsigned lookAheadMeshBudget=sweeping?(extended?72u:44u):
            extended?std::clamp(28u+unsigned(speed*.55f),28u,72u):
            std::clamp(18u+unsigned(speed*.31f),18u,38u);
        unsigned missingMeshes=0;
        std::size_t keepBytes=(extended?24u:6u)*1024u*1024u;
        unsigned keepCount=extended?64u:24u;
        const auto retain=[&](gfx::MeshId mesh,float rank) {
            if (!keepCount) return;
            const auto bytes=renderer_.meshFootprint(mesh).readyBytes;
            if (bytes && bytes<=keepBytes) {
                renderer_.requestMesh(mesh,30.f+rank);
                keepBytes-=bytes;
                --keepCount;
                ++cityStreamingStats_.routeBuildingMeshesRetained;
            }
        };
        for (const auto& item:std::span(approachingMeshes).first(meshCount)) {
            if (missingMeshes>=lookAheadMeshBudget) break;
            const float reach=buildingDetailReach(detailDistance,item.tile->halfExtent.y);
            for (const auto mesh:item.tile->streamedMeshes) {
                if (renderer_.meshResident(mesh)) {
                    // Protect partially uploaded tiles through a turn, including
                    // the resident parts after the last requested missing mesh.
                    if (item.uploadDistance<reach) retain(mesh,item.rank);
                } else if (missingMeshes<lookAheadMeshBudget) {
                    renderer_.requestMesh(mesh,30.f+item.rank);
                    ++missingMeshes;
                }
            }
        }
        for (const auto& item:std::span(residentGroups).first(residentCount)) {
            if (!keepCount || !keepBytes) break;
            for (const auto mesh:item.tile->streamedMeshes) retain(mesh,item.rank);
        }
        // Give continuous color and window lighting their own request slots.
        // Finest mips and normal maps can prepare on the CPU in parallel.
        // Keep the original aggregate budget. Allocate a separate slice
        // to rooms so the wider library cannot monopolise wall previews.
        const bool interiors=std::ranges::any_of(std::span(approachingMaterials).first(materialCount),
            [&](const auto& item) { return !item.tile->interiors.empty() && item.prepareDistance<128.f*screenScale; });
        unsigned previewTextures=extended?40u:24u;
        unsigned roomTextures=interiors?(extended?20u:10u):0u;
        unsigned facadeTextures=(extended?40u:24u)-roomTextures/2u;
        unsigned surfaceTextures=(extended?32u:16u)-roomTextures/2u;
        // Use the existing budget for low-cost wall previews before auxiliary
        // maps. Keep decoding the fine levels while visible requests drain.
        for (const auto& item:std::span(approachingMaterials).first(materialCount)) {
            const int edge=facadePreviewEdge(facadeEdge(item.uploadDistance),uploadPressure);
            for (auto texture:item.tile->facadePreviews)
                prefetchTexture(texture,edge,5.f+item.rank,previewTextures);
        }
        for (const auto& item:std::span(approachingMaterials).first(materialCount)) {
            const int covered=std::min(uploadPressure?128:previewEdge,facadeEdge(item.uploadDistance));
            const auto rank=10.f+item.rank;
            for (const auto color:item.tile->colorTextures)
                prefetchTexture(color,covered,rank,previewTextures);
            if (outdoor->fixtures>.01f)
                for (const auto emission:item.tile->emissionTextures)
                    prefetchTexture(emission,emissionMip(item.uploadDistance,covered),rank+2.f,previewTextures);
        }
        for (const auto& item:std::span(approachingMaterials).first(materialCount)) {
            const int refinement=facadeEdge(item.prepareDistance);
            const int upload=std::min(uploadPressure?256:fullEdge,facadeEdge(item.uploadDistance));
            const auto rank=22.f+item.rank;
            for (const auto color:item.tile->colorTextures)
                prefetchTexture(color,renderer_.textureMipReady(color,previewEdge)?upload:std::min(previewEdge,upload),
                    rank,facadeTextures,refinement);
            if (outdoor->fixtures>.01f)
                for (const auto emission:item.tile->emissionTextures) {
                    // Once the preview exists, let the window lights sharpen
                    // with the facade instead of waiting for an on-screen miss.
                    const int target=renderer_.textureMipReady(emission,previewEdge)?upload:std::min(previewEdge,upload);
                    prefetchTexture(emission,emissionMip(item.uploadDistance,target),rank+6.f,facadeTextures,
                        emissionMip(item.prepareDistance,refinement));
                }
            if (options_.materialDetail>=2u && item.prepareDistance<detailDistance)
                for (const auto surface:item.tile->surfaceTextures)
                prefetchTexture(surface,facadeSurfaceEdge(item.uploadDistance,
                        item.uploadDistance<detailDistance?upload:std::min(upload,256),screenScale),
                        rank+20.f,surfaceTextures,facadeSurfaceEdge(item.prepareDistance,refinement,screenScale));
        }
        // Prepare the room silhouettes and lights before relief. A preview
        // can be refined during the approach even if geometry is still in flight.
        for (const bool relief:{false,true}) {
            if (!roomTextures || (relief && !surfaceMaps)) break;
            for (const auto& item:std::span(approachingMaterials).first(materialCount)) {
                if (!roomTextures) break;
                const int prepared=interiorTextureEdge(item.prepareDistance,fullEdge,screenScale);
                if (prepared<=64) continue;
                const int target=interiorTextureEdge(item.uploadDistance,fullEdge,screenScale);
                const auto stage=[&](gfx::TextureId id,float bias) {
                    if (!id.value) return;
                    const int edge=target>128 && !renderer_.textureMipReady(id,128)?128:target;
                    prefetchTexture(id,edge,item.rank+bias,roomTextures,prepared);
                };
                for (const auto& room:item.tile->interiors) {
                    if (!roomTextures) break;
                    if (relief) {
                        stage(room.normal,58.f);
                        stage(room.orm,61.f);
                    } else {
                        stage(room.color,33.f);
                        if (litWindows) stage(room.light,34.f);
                    }
                }
            }
        }
        cityStreamingStats_.buildingLookAheadMeshes=missingMeshes;
        unsigned surfaceSlots=compact?0u:extended?18u:9u;
        const unsigned available=surfaceSlots;
        for (const auto& entry:std::span(roadReadAhead_.current.roadSurfaces).first(roadReadAhead_.current.surfaceCount)) {
            if (!textured || !surfaceSlots || entry.arrival>preparationLead+290.f) break;
            const auto& m=world.batches[entry.batch].material;
            const float rank=9.f+entry.arrival*.42f;
            const auto roadEdge=[&](float margin) {
                const float distance=std::max(0.f,entry.arrival-margin);
                return asphaltMip(distance);
            };
            const int cpu=roadEdge(preparationLead),gpu=roadEdge(uploadLead);
            const auto queue=[&](gfx::TextureId map,int edgeLimit,float penalty) {
                if (!map.value) return;
                const int preview=renderer_.textureMipReady(map,512)?gpu:std::min(gpu,512);
                prefetchTexture(map,std::min(preview,edgeLimit),rank+penalty,surfaceSlots,std::min(cpu,edgeLimit));
            };
            queue(m.albedoTexture,fullEdge,0.f);
            if (options_.materialDetail>=2u) {
                queue(m.normalTexture,fullEdge,2.f);
                queue(m.ormTexture,2048,4.f);
            }
        }
        cityStreamingStats_.routeMaterialsPrepared=available-surfaceSlots;
        unsigned roadMeshes=0,roadTextures=compact?0u:extended?22u:12u;
        const unsigned roadMeshBudget=extended?std::clamp(14u+unsigned(speed*.27f),14u,36u):
            std::clamp(8u+unsigned(speed*.16f),8u,18u);
        unsigned retained=0;
        const unsigned retentionLimit=extended?24u:8u;
        const float retentionReach=extended?std::clamp(150.f+speed*4.2f,150.f,640.f):
            std::clamp(96.f+speed*2.7f,96.f,370.f);
        for (const auto& item:std::span(roadReadAhead_.current.meshes).first(roadReadAhead_.current.meshCount)) {
            const auto& part=world.batches[item.batch];
            if (part.terrainFallbackTile && world.fineTerrainTiles[part.terrainFallbackTile-1u]) continue;
            const float rank=52.f+item.rank;
            const bool routeStructure=structuralLayer(part.layer) && !part.coarse.value;
            // Resident structures get a small independent retention budget.
            // New uploads cannot exhaust it on a fast approach to a flyover.
            if (routeStructure && item.arrival<retentionReach && retained<retentionLimit && renderer_.meshResident(part.mesh)) {
                renderer_.requestMesh(part.mesh,rank);
                ++retained;
            } else if (roadMeshes<roadMeshBudget && !renderer_.requestMesh(part.mesh,rank)) {
                ++roadMeshes;
                if (routeStructure) ++cityStreamingStats_.routeStructuresQueued;
            }
            const int edge=item.arrival<std::clamp(speed*1.55f+25.f,64.f,150.f)?512:256;
            const int asphaltEdge=part.reflection==ReflectiveSurface::Asphalt && item.arrival<uploadLead?
                (richMaterials?fullEdge:1024):edge;
            if (roadTextures && !part.facadeAtlas) prefetchTexture(part.material.albedoTexture,asphaltEdge,rank,roadTextures);
            if (options_.materialDetail>=2u) {
                prefetchTexture(part.material.normalTexture,asphaltEdge,rank+4.f,roadTextures);
                prefetchTexture(part.material.ormTexture,std::min(asphaltEdge,512),rank+6.f,roadTextures);
            }
            if (roadMeshes==roadMeshBudget && !roadTextures && retained==retentionLimit) break;
        }
        cityStreamingStats_.routeStructuresRetained=retained;
        const auto& turn=roadReadAhead_.corner;
        const auto carry=std::min(turn.count,extended?20u:8u);
        for (const auto batch:std::span(turn.batches).first(carry)) {
            if (batch>=world.batches.size()) continue;
            const auto& part=world.batches[batch];
            if (renderer_.meshResident(part.mesh)) {
                renderer_.requestMesh(part.mesh,230.f);
                ++cityStreamingStats_.cornerStructuresRetained;
            }
        }
    }
    if (profiling) cityStreamingStats_.planningMs=stageTime();
    const auto* race=outdoor?outdoor->race:nullptr;
    const auto broken=[&](unsigned appearance) {
        const auto* prop=race && appearance!=~0u?race->roadsideProp(appearance):nullptr;
        return prop && prop->broken;
    };
    const auto brokenLight=[&](unsigned light) {
        return light<world.roadsideLightOwners.size() && broken(world.roadsideLightOwners[light]);
    };
    struct Local { const gfx::Light* light; float strength, distance; };
    const auto insert=[]<class T,std::size_t N>(std::array<T,N>& entries,unsigned& size,unsigned capacity,T candidate) {
        const auto where=std::upper_bound(entries.begin(),entries.begin()+size,candidate.distance,
            [](float distance,const T& local){return distance<local.distance;});
        if (where==entries.begin()+capacity) return;
        const unsigned next=std::min(capacity,size+1u);
        std::move_backward(where,entries.begin()+next-1u,entries.begin()+next);
        *where=candidate;
        size=next;
    };
    // DX11 billboards take a diameter. Match the integrated coverage of
    // their squared smoothstep with the other backends' two Gaussian lobes.
    const float roofSpriteScale=caps.nativeDirect3D11?1.756f:1.f;
    const float roofPixelSlope=2.f*view.vertical/float(renderHeight);
    const auto addGlow=[&](V3 p,Color color,float radius,float strength,float distance,float reach=lightVisibility) {
        if (!showFx) return;
        color.a=strength*(1.f-smooth(reach*(554.f/640.f),reach,distance));
        if (color.a<.004f) return;
        sceneSprites_.push_back({p,{},color,radius,0.f,0.f,.10f,0.f,gfx::ParticleStyle::Light,{}});
    };
    const auto pools=fixtureBudgetFor(options_.localLights,runtimeBudget_);
    const bool economyLamps=outdoor && (options_.localLights<=1 || runtimeBudget_.active());
    const FixtureOptics optics{view,sceneSprites_,opticRange(options_.localLights),
        outdoor?airExtinction(outdoor->weather):0.f};
    const auto lampInView=[&](const rf::VisibilityBounds& bounds){return optics.visible(bounds);};
    const bool lampShadows=outdoor && capturesReflectionViews && options_.localLights>=3 &&
        settings.shadows>=gfx::Quality::Medium;
    StreetShadows streetShadows;
    if (outdoor) {
        drawAirport(world,view,*outdoor,limit);
        drawMetro(world,view,*outdoor,limit);
    }
    if (outdoor && litScene) {
        const auto tier=options_.localLights;
        drawTunnelLights(world,optics,tier,showFx,[&](const gfx::Light& strip) { renderer_.light(strip); },runtimeBudget_);
        const float lampStrength=outdoor->streetLamps;
        // Pedestrian and heritage accents use inexpensive pools around their fixtures.
        const auto submitAccent=[&](std::span<const Local> candidates,unsigned slots,float fade) {
            const float edge=candidates.size()>slots?candidates[slots].distance:1.e6f;
            for (const auto& candidate:candidates.first(std::min(candidates.size(),std::size_t(slots)))) {
                auto light=*candidate.light;
                light.intensity*=candidate.strength*smooth(0.f,fade,edge-candidate.distance);
                if (light.intensity<.001f) continue;
                light.castShadow=false;
                light.contactShadowReach=0.f;
                FixtureOptics::filter(light,candidate.distance,pools.reach,economyLamps);
                renderer_.light(light);
            }
        };
        const float monumentPower=1.f-smooth(-.11f,.095f,outdoor->sunDirection.y);
        if (monumentPower>0.f) {
            // Silhouette lights keep their slots as the camera passes the smaller architectural accents.
            constexpr unsigned keySlots=2u;
            const unsigned accentSlots=pools.accents;
            const float distanceLimit=std::array{112.f,112.f,148.f,178.f}[tier];
            constexpr float signReach=465.f;
            const float detailLimit=tier==3u?94.f:72.f;
            std::array<Local,keySlots+1u> keys{};
            std::array<Local,5u> accents{};
            // The projector row is a single installation. Nearest-two
            // selection would make patches of light chase the camera.
            std::array<Local,9u> ridgeLamps{};
            unsigned keyCount=0,accentCount=0,ridgeCount=0;
            world.monumentLightVisibility.queryFrustum(view.frustum,view.origin,optics.reach,
                [&](unsigned index,const rf::VisibilityBounds&) {
                const auto& fixture=world.monumentSpots[index];
                if (showFx) optics.emit(fixture.light,monumentPower,fixture.ridge?.30f:.65f);
                if ((fixture.accent && !accentSlots) || (fixture.ridge && !pools.ridge)) return;
                const auto& spot=fixture.light;
                const float distance=rf::distance(eye,spot.position);
                const float spotReach=fixture.ridge?signReach:fixture.accent?detailLimit:distanceLimit;
                const float strength=monumentPower*(1.f-smooth(spotReach*.74f,spotReach,distance));
                if (strength<=0.f) return;
                if (fixture.ridge) {
                    // Lower presets keep the distance-graded enamel alone.
                    if (ridgeCount<ridgeLamps.size())
                        ridgeLamps[ridgeCount++]={&spot,strength,distance};
                } else if (fixture.accent) insert(accents,accentCount,accentSlots+1u,{&spot,strength,distance});
                else insert(keys,keyCount,keySlots+1u,{&spot,strength,distance});
            });
            submitAccent(std::span(ridgeLamps).first(ridgeCount),ridgeCount,5.f);
            submitAccent(std::span(keys).first(keyCount),keySlots,5.f);
            submitAccent(std::span(accents).first(accentCount),accentSlots,4.f);
        }
        if (lampStrength>0.f) {
            const unsigned slots=pools.paths;
            const float walkReach=pools.reach;
            std::array<Local,8> paths{};
            unsigned count=0;
            // Share the existing nearest-light budget without treating fixed
            // station fixtures as destructible roadside furniture.
            const auto considerPath=[&](unsigned source) {
                const auto& light=world.lights[source];
                const float distance=std::sqrt(lightDistanceSquared(eye,light.position));
                if (slots && distance<walkReach) {
                    const float strength=lampStrength*(1.f-smooth(walkReach*.72f,walkReach,distance));
                    insert(paths,count,slots+1u,{&light,strength,distance});
                }
                if (showFx && light.type==gfx::LightType::Spot) optics.emit(light,lampStrength);
                else if (view.frustum.intersects({light.position,{.45f,.45f,.45f}}))
                    addGlow(light.position,colored(light.color,3.5f),std::max(.19f,.0012f*distance),
                        lampStrength*.38f*smooth(5.f,32.f,distance),distance,optics.reach);
            };
            world.walkwayLightVisibility.queryFrustum(view.frustum,view.origin,optics.reach,
                [&](unsigned index,const rf::VisibilityBounds&) {
                const auto source=world.walkwayLights[index];
                if (!brokenLight(source)) considerPath(source);
            });
            world.plazaLightVisibility.queryFrustum(view.frustum,view.origin,optics.reach,
                [&](unsigned index,const rf::VisibilityBounds&) {
                considerPath(world.plazaLights[index]);
            });
            submitAccent(std::span(paths).first(count),slots,7.f);
            // Entry optics are independent of streamed door trim and
            // pool selection. Include one spare to blend at a rank change.
            const unsigned doorwaySlots=pools.doors;
            const float entryReach=pools.reach;
            std::array<Local,13> entries{};
            unsigned entryCount=0;
            const FixtureOptics homes{view,sceneSprites_,std::min(houseOpticRange(tier),buildingLimit),
                optics.extinction};
            world.entryLightVisibility.queryFrustum(view.frustum,view.origin,homes.reach,
                [&](unsigned index,const rf::VisibilityBounds&) {
                const auto id=world.entryLights[index];
                if (brokenLight(id)) return;
                const auto& light=world.lights[id];
                const bool home=std::binary_search(world.houseLights.begin(),world.houseLights.end(),id);
                const float distance=std::sqrt(lightDistanceSquared(eye,light.position));
                if (showFx && home) homes.emit(light,lampStrength*houseApproach(distance,homes.reach),2.34f);
                else if (showFx) optics.emit(light,lampStrength,1.22f);
                const float pool=home?pools.houseReach:entryReach;
                if (distance>=pool) return;
                const float power=home?houseApproach(distance,pool):1.f-smooth(pool*.52f,pool,distance);
                insert(entries,entryCount,doorwaySlots+1u,{&light,lampStrength*power,distance});
            });
            submitAccent(std::span(entries).first(entryCount),doorwaySlots,21.f);
        }
        if (lampStrength>0.f && airport::contains(eye,optics.reach)) {
            const auto slots=pools.airportSpots;
            const auto reach=pools.airportReach;
            std::array<Local,13> spots{};
            unsigned count=0;
            world.airportSpotVisibility.queryFrustum(view.frustum,view.origin,optics.reach,
                [&](unsigned index,const rf::VisibilityBounds&) {
                const auto& spot=world.airportSpots[index];
                if (showFx) optics.emit(spot,lampStrength);
                const float distance=rf::distance(eye,spot.position);
                const float strength=lampStrength*(1.f-smooth(reach*.70f,reach,distance));
                if (strength>0.f) insert(spots,count,slots+1u,{&spot,strength,distance});
            });
            submitAccent(std::span(spots).first(count),slots,10.f);
        }
        streetShadows=drawStreetLights(renderer_,world,view,race,tier,lampStrength,lampShadows,outdoor->weather,
            sceneSprites_,runtimeBudget_);
    }
    const auto& shadowInfluences=streetShadows.volumes;
    const auto shadowCount=streetShadows.count;
    // Keep uploaded geometry warm through the exit hysteresis without
    // drawing it underneath a fully opaque skyline.
    const auto solidLayer=[](const BuildingLod* tile,bool skyline) {
        return tile && tile->detailBlend<=0.f?skyline:selectedBuildingLayer(tile,skyline);
    };
    const auto facadeOverlay=[](const BuildingLod* tile,bool skyline) {
        return skyline && tile && tile->detailed && tile->detailBlend>0.f && tile->detailBlend<1.f;
    };
    // Rebuild every frame, including wireframe. Inspection changes raster
    // style, not the physical visibility of a street behind a solid wall.
    // Reuse the sealed grid for vehicles in the same camera pass.
    auto& occlusion=cityOcclusion_.emplace(rasterMatrix,camera.nearPlane);
    if (outdoor) world.facadeVisibility.queryFrustum(
        viewport,eye,std::min(limit,OcclusionGrid::reachMetres),[&](unsigned index,const rf::VisibilityBounds& bounds) {
        const auto& face=world.opaqueFacades[index];
        // A detailed wall is not an occluder while its simpler skyline shell
        // is on screen. The two representations can have different outlines.
        const auto* tile=face.buildingLod==~0u?nullptr:&world.buildingLods[face.buildingLod];
        if (solidLayer(tile,face.skyline))
            occlusion.add(face,eye,limit,bounds.center,rf::length(bounds.halfExtent));
    });
    occlusion.seal();
    const uint64_t drawId=outdoor?200000u:700000u;
    const auto street=streetReflections(options_,settings);
    const WetSurfaceFilm wet{outdoor?outdoor->weather.wetness:1.f,outdoor?outdoor->weather.rain:0.f,
        outdoor && options_.materialDetail>=3 && options_.streetReflections==StreetReflections::Hybrid &&
        options_.renderer.reflections==gfx::Quality::Ultra};
    const float swell=outdoor?std::clamp(.56f+rf::length(outdoor->weather.wind)*.088f,.61f,1.25f):0.f;
    const float displayOutput=outdoor?rf::mix(maximum?1.12f:.84f,1.16f,smooth(-.025f,.465f,outdoor->sunDirection.y)):1.f;
    const auto gi=settings.globalIllumination;
    std::array<const gfx::ReflectionProbe*,2> active{};
    std::array<float,2> activeDistance{1e30f,1e30f};
    const bool needsIndirectProbe=gi==gfx::GlobalIllumination::Hybrid || gi==gfx::GlobalIllumination::ProbeLite;
    // D3D12 reflections use camera buffers and the city's resident ray geometry.
    // Reflection captures on the OpenGL path also need off-camera batches.
    if (capturesReflectionViews && (needsIndirectProbe || settings.reflections!=gfx::Quality::Off)) {
        const auto probeFocus=outdoor?rf::mix(reflectionAnchor,eye+camera.direction*8.0f,.30f):reflectionAnchor;
        for (const auto& probe:world.probes) {
            const V3 distance=probe.position-probeFocus;
            const float squared=distance.x*distance.x+distance.z*distance.z;
            const float reach=std::max(probe.halfExtent.x,probe.halfExtent.z)+28.f;
            if (squared>=reach*reach) continue;
            const bool existing=std::find(world.selectedProbes.begin(),world.selectedProbes.end(),probe.id)!=world.selectedProbes.end();
            const float rank=std::sqrt(squared)-(existing?14.f:0.f);
            if (rank>=activeDistance.back()) continue;
            if (rank<activeDistance.front()) {
                active.back()=active.front();
                activeDistance.back()=activeDistance.front();
                active.front()=&probe;
                activeDistance.front()=rank;
            } else {
                active.back()=&probe;
                activeDistance.back()=rank;
            }
        }
        if (gi!=gfx::GlobalIllumination::Hybrid)
            active.back()=nullptr;
        for (const auto* probe:active) if (probe) {
            auto capture=*probe;
            capture.resolution=gi==gfx::GlobalIllumination::Hybrid && settings.reflections>=gfx::Quality::High?256u:
                options_.materialDetail>=2?128u:64u;
            renderer_.reflectionProbe(capture);
        }
    }
    for (unsigned i=0;i<active.size();++i) world.selectedProbes[i]=active[i]?active[i]->id:0u;
    const float terrainRange=std::array{0.f,31.f,76.f,153.f}[options_.terrainDetail];
    const float materialRange=std::array{0.f,32.f,124.f,275.f}[options_.materialDetail];
    const float microRange=std::array{0.f,11.f,18.f,27.f}[options_.materialDetail];
    const float clutterRange=std::array{0.f,33.f,90.f,147.f}[options_.clutter]*float(options_.clutterRange)*.01f;
    const V3 sun=outdoor?outdoor->sunDirection:world.environment.sunDirection;
    const float neighborhoodCasterRange=(sun.y<.28f?48.f:31.f)*
        (settings.shadows==gfx::Quality::Ultra?1.5f:settings.shadows==gfx::Quality::High?1.19f:1.f);
    const bool sunShadows=settings.shadows!=gfx::Quality::Off &&
        (outdoor?outdoor->shadowDistance>0.f:world.environment.sunIntensity>.001f);
    std::optional<CityShadowView> shadowView;
    if (outdoor && sunShadows)
        shadowView.emplace(camera,aspect_,sun,outdoor->shadowDistance,outdoor->shadowReceiverLead,
            std::min(reflectionAnchor.y,eye.y));
    const auto nearShadowCaster=[&](const rf::VisibilityBounds& bounds,float eyeDistanceSquared,
                                    bool structure,bool acceptsLocal=true) {
        // Keep a pole's casters in its own world-space influence as the camera passes.
        if (acceptsLocal) for (const auto& [center,radius]:std::span(shadowInfluences).first(shadowCount))
            if (bounds.distanceSquared(center)<=radius*radius) return true;
        // Follow a bridge deck or roof all the way to its receivers.
        // Clutter keeps its short radius even inside a mixed BVH node.
        if (!sunShadows || ((!structure || !shadowView) &&
            eyeDistanceSquared>=neighborhoodCasterRange*neighborhoodCasterRange)) return false;
        if (shadowView) return shadowView->intersects(bounds);
        // A caster can sit outside the camera and still darken the street in front of it.
        const float drop=std::max(0.f,bounds.center.y+bounds.halfExtent.y-reflectionAnchor.y+24.f);
        const V3 travel=sun*(-std::min(limit,drop/std::max(.02f,sun.y)));
        const V3 sweep{std::abs(travel.x)*.5f,std::abs(travel.y)*.5f,std::abs(travel.z)*.5f};
        return view.frustum.intersects({bounds.center+travel*.5f,bounds.halfExtent+sweep});
    };
    std::optional<ViewBounds> mirror;
    if (capturesReflectionViews && outdoor && outdoor->planarWater) {
        auto reflected=camera;
        reflected.position.y=2.f*CityLayout::waterLevel-eye.y;
        reflected.direction.y=-reflected.direction.y;
        mirror.emplace(reflected,aspect_);
    }
    const CityProbeCoverage probes{active,maximum && active.front()};
    const auto inMirror=[&](const rf::VisibilityBounds& bounds,float squared) {
        return mirror && squared<190.f*190.f && bounds.center.y+bounds.halfExtent.y>=CityLayout::waterLevel-.08f &&
            mirror->frustum.intersects(bounds);
    };
    const bool adaptive=outdoor && runtimeBudget_.active();
    const auto distances=adaptive?CompactDistances::forView(runtimeBudget_.minimal(),screenScale,
        runtimeBudget_.pressure()):CompactDistances{1.f,1.f};
    const auto groveLod=grove::lod(options_.geometry,screenScale,outdoor && runtimeBudget_.minimal(),
        outdoor && runtimeBudget_.performance(),runtimeBudget_.pressure());
    const float nearLimit=fullDetailLimit(clutterRange,maximum);
    const float furnitureRange=streetFurnitureRange(camera.fovDegrees,viewportHeight_);
    const float closeDetailRange=std::array{0.f,32.f,56.f,86.f}[std::min(options_.materialDetail,3u)];
    const float architectureRange=compact?38.f:architectureDetailRange(options_.geometry);
    constexpr V3 boundsPadding{.14f,.10f,.14f};
    constexpr int outside=rf::CullingFrustum::outside;
    using CameraMasks=CityPreparation::Masks;
    const auto clipCamera=[&](const rf::VisibilityBounds& bounds,CameraMasks masks) {
        masks.viewport=viewport.clip(bounds,masks.viewport);
        if (masks.viewport==outside) {
            masks.guard=window.slots?warmGuard.clip(bounds,masks.guard):outside;
            return masks;
        }
        if (masks.viewport==0) masks.guard=0;
        if (occlusion.hides(bounds)) {
            // Moving past a wall can expose the next street in one frame.
            // Retain a short, bounded upload-only corridor, including when
            // the occluded object is a whole branch of the hierarchy.
            if (window.reveal>0.f && bounds.distanceSquared(eye)<window.reveal*window.reveal)
                return CameraMasks{outside,warmGuard.clip(bounds,masks.guard)};
            return CameraMasks{outside,outside};
        }
        return masks;
    };
    const float skylineWindowLight=outdoor?1.f-smooth(-.015f,.37f,outdoor->sunDirection.y):0.f;
    const float daylightGlass=outdoor?smooth(.012f,.33f,outdoor->sunDirection.y):0.f;
    const float signPower=outdoor?1.f-smooth(-.054f,.105f,outdoor->sunDirection.y):0.f;
    unsigned pavementTextures=9u;
    struct OffscreenMesh { float distance; gfx::MeshId mesh; };
    std::array<OffscreenMesh,StreamWindow::capacity> offscreenStorage{};
    auto offscreenMeshes=std::span(offscreenStorage).first(window.slots);
    unsigned offscreenCount=0;
    const float offscreenReach=window.reach;
    const auto warmOffscreen=[&](gfx::MeshId mesh,float distance) {
        if (offscreenMeshes.empty() || distance>=offscreenReach ||
            (offscreenCount==offscreenMeshes.size() && distance>=offscreenMeshes.back().distance) ||
            renderer_.meshResident(mesh)) return;
        // Shared meshes occupy a single slot at their closest distance.
        auto end=offscreenMeshes.begin()+offscreenCount;
        const auto same=std::find_if(offscreenMeshes.begin(),end,
            [&](const OffscreenMesh& candidate) { return candidate.mesh==mesh; });
        if (same!=end) {
            if (same->distance<=distance) return;
            std::move(same+1,end,same);
            --offscreenCount;
        }
        const auto where=std::upper_bound(offscreenMeshes.begin(),offscreenMeshes.begin()+offscreenCount,
            distance,[](float rank,const OffscreenMesh& candidate) { return rank<candidate.distance; });
        if (offscreenCount<offscreenMeshes.size()) ++offscreenCount;
        std::move_backward(where,offscreenMeshes.begin()+offscreenCount-1u,offscreenMeshes.begin()+offscreenCount);
        *where={distance,mesh};
    };
    // Open galleries expose the back rows even at street level. Individual
    // chairs disappear only when the permanent stepped decks represent them.
    const auto toStands=eye-stadium::origin;
    const float bowlDistance=std::sqrt(rf::dot(toStands,toStands))/std::max(.65f,screenScale);
    const float chairRange=stadium::roofX+std::array{240.f,340.f,460.f,590.f}[options_.geometry];
    const bool hideSeats=outdoor && rf::dot(toStands,toStands)>chairRange*chairRange;
    const auto selectBatch=[&](CityPreparation::Selection& selected,unsigned i,CameraMasks masks,
                              bool shadow,bool reflection,const Mat4* relocation=nullptr,
                              const RoadsideSign* displaced=nullptr) {
        auto& batch=world.batches[i];
        if (hideSeats && batch.layer==SceneryLayer::StadiumInterior) return;
        const bool skyline=batch.layer==SceneryLayer::Skyline;
        const auto* tile=outdoor && batch.buildingLod!=~0u?&world.buildingLods[batch.buildingLod]:nullptr;
        const bool overlay=facadeOverlay(tile,skyline);
        if (!overlay && !solidLayer(tile,skyline)) return;
        if (!displaced && broken(batch.roadsideSign)) return;
        bool furniture=outdoor && !displaced && smallStreetPart(world,batch);
        if (outdoor && batch.roadsideSign!=~0u) {
            const auto& prop=world.roadsideSigns[batch.roadsideSign];
            if (prop.lod!=RoadsideLod::None) {
                bool proxy=prop.proxySelected;
                if (prop.lodFrame!=textureFrame) {
                    // Resolve all parts of one prop together. Leave a small deadband
                    // so camera bounce near the switch distance cannot alternate meshes.
                    const float reach=roadsideDetailRange(prop.lod,options_.geometry)*distances.proxyScale*
                        (prop.proxySelected?.94f:1.04f);
                    const auto p=relocation?rf::transformPoint(*relocation,prop.position):prop.position;
                    proxy=lightDistanceSquared(eye,p)>=reach*reach;
                    selected.props.push_back({batch.roadsideSign,proxy});
                }
                if (proxy!=batch.roadsideProxy) return;
                furniture=true;
            }
        }
        if (displaced && displaced->kind==RoadsideKind::BusShelter && batch.material.glassIOR>0.f) return;
        if (batch.terrainFallbackTile && world.fineTerrainTiles[batch.terrainFallbackTile-1u]) return;
        if (batch.layer==SceneryLayer::SurfaceDetail && !options_.decals) return;
        if (batch.reflection==ReflectiveSurface::Pools && wet.pools<=0.f) return;
        const bool vegetation=batch.layer==SceneryLayer::VegetationDetail;
        if (vegetation && options_.clutter<2u) return;
        const bool building=buildingLayer(batch.layer);
        const bool buildingSurface=outdoor && !skyline && (building || batch.buildingLod!=~0u ||
            batch.layer==SceneryLayer::ArchitectureDetail || batch.layer==SceneryLayer::CloseDetail);
        const bool ridge=batch.layer==SceneryLayer::Ridge;
        const float layerLimit=ridge?ridgeLimit:building?buildingLimit:limit;
        float range=batch.detailRange>0.f?std::min(layerLimit,batch.detailRange):layerLimit;
        if (batch.layer==SceneryLayer::Clutter) range=std::min(range,clutterRange);
        if (batch.layer==SceneryLayer::CloseDetail) range=std::min(range,closeDetailRange);
        if (vegetation) range=std::min(clutterRange,range*(options_.clutter==3u?1.f:.74f));
        if (outdoor && batch.layer==SceneryLayer::ArchitectureDetail) range=std::min(range,architectureRange);
        if (furniture) range=std::min(range,furnitureRange);
        if (compact && !displaced && !ridge) {
            // At the compact scene resolution a 15 cm stripe beyond 300 m
            // covers a fraction of one pixel. Keep the surface and signage
            // at their normal range and preserve long motorway approaches.
            if (batch.roadMarking) range=std::min(range,batch.motorwayPaint?480.f:315.f);
            if (batch.layer==SceneryLayer::PublicSpace) range=std::min(range,150.f);
            if (batch.layer==SceneryLayer::Advertising) range=std::min(range,245.f);
            // Keep navigation signs and distant light sprites. The tiny meshes
            // that support them need not travel as far as the lights themselves.
            if (!building && !batch.highwayPanel && !batch.ledDisplay && !batch.motorwayPaint && batch.roofLighting==~0u &&
                (batch.fixture || batch.roadsideSign!=~0u)) range=std::min(range,285.f);
        }
        if (range<=0.f) return;
        // Batches with no replacement mesh can use the same hysteresis as
        // paired terrain and foliage. Only decorative layers participate.
        // A hysteretic range changes when a batch is first selected. Keep
        // the fade band fixed instead so its first sample stays transparent.
        const bool fadingTrim=showFx && tile && facadeTrim(batch);
        // Only shorten attachments with an opaque wall and an existing
        // crossfade. Preserve the wall, openings, road surfaces and signs.
        if (adaptive && fadingTrim && range>28.f && !batch.fixture && !batch.ledDisplay &&
            !batch.highwayPanel && batch.roofLighting==~0u)
            range=std::max(28.f,range*distances.trimScale);
        const bool fineLayer=maximum && !fadingTrim && !displaced && hasFineHistory(batch);
        const float exitScale=fineLayer && batch.fineSelected?fineLayerExitScale:1.f;
        if (fineLayer) range=std::min(layerLimit,range*exitScale);
        const float radius=relocation?rf::length(batch.halfExtent):0.f;
        const auto extent=relocation?V3{radius,radius,radius}:batch.halfExtent;
        const auto center=relocation?rf::transformPoint(*relocation,batch.center):batch.center;
        const rf::VisibilityBounds bounds{center,extent+boundsPadding};
        const float squared=bounds.distanceSquared(eye);
        if (outdoor && !fadingTrim && !building && !ridge && !displaced && !batch.fixture && batch.roadsideSign==~0u &&
            batch.reflection==ReflectiveSurface::None && squared>85.f*85.f) {
            const float size=std::max({extent.x,extent.y,extent.z});
            const float angularRadius=std::array{.0075f,.0045f,.0028f,.0016f}[options_.geometry]/
                (fineLayer?detailScale*exitScale:1.f);
            if (size<3.f && size*size<angularRadius*angularRadius*squared) {
                if (fineLayer) batch.fineSelected=false;
                return;
            }
        }
        const float surfaceSquared=buildingSurface?buildingStreetDistanceSquared(eye,bounds):squared;
        const float rangeSquared=buildingSurface && batch.detailRange>0.f && !relocation?surfaceSquared:squared;
        if (fineLayer) batch.fineSelected=rangeSquared<range*range;
        masks=rangeSquared<range*range?clipCamera(bounds,masks):CameraMasks{outside,outside};
        const bool inView=masks.viewport!=outside;
        const bool inGuard=inView || masks.guard!=outside;
        if (overlay && !inView) return;
        if (!showFx && (overlay || !opaquePass(batch.material))) return;
        const bool solid=!overlay && opaquePass(batch.material);
        const bool nearbyCaster=!inView && shadow && solid && batch.material.castShadow &&
            nearShadowCaster(bounds,squared,structuralLayer(batch.layer),batch.material.castLocalShadow);
        // The six faces are accumulated across frames. Looking down a road
        // must not admit kilometres of extra scenery into just one face.
        // Keep shrub crowns and trees in probe silhouettes. Individual blades
        // and petals resolve only in the main view and its screen reflections.
        const bool fineGroundCover=vegetation && batch.detailRange>0.f && batch.detailRange<=52.f;
        const bool eligible=reflection && solid && !fineGroundCover && reflectionLayer(batch.layer);
        const bool inProbe=eligible && (!inView || probes.refined) && probes.includes(bounds,range,batch.layer,tile);
        const bool reflected=!inView && eligible && (inProbe || inMirror(bounds,squared));
        if (!inView && !nearbyCaster && !reflected) {
            if (!inGuard || !batch.streamed || (outdoor && squared>=offscreenReach*offscreenReach)) return;
            if (tile && batch.layer==SceneryLayer::Buildings) return; // handled by tile streaming
        }
        const float distance=std::sqrt(squared);
        const float surfaceDistance=surfaceSquared==squared?distance:std::sqrt(surfaceSquared);
        const float fine=batch.fineRange>0.f?batch.fineRange*detailScale*
            (batch.groveBand>0?groveLod.canopyScale:1.f):terrainRange;
        if (batch.coarse.value) batch.fineSelected=fine>0.f && distance<fine*(batch.fineSelected?1.10f:1.f);
        selected.candidates.push_back({i,distance,surfaceDistance,range,inView,reflected,inProbe,
            nearbyCaster,fineGroundCover,buildingSurface});
    };
    const float groveDistance=groveLod.impostorDistance;
    // Modulate the existing vertex wind, which is shared by depth, velocity
    // and colour. Root anchors and static building materials stay still.
    const float gust=outdoor?std::clamp(.37f+.104f*rf::length(outdoor->weather.wind),.37f,1.52f)*
        (1.f+.17f*std::sin(time*1.41f)+.09f*std::sin(time*3.13f)):1.f;
    const gfx::Material shadowDefaults{};
    const auto submitBatch=[&](const CityPreparation::Candidate& candidate,const Mat4* relocation,
                               const RoadsideSign* displaced) {
        const auto [i,distance,surfaceDistance,range,inView,reflected,inProbe,
            nearbyCaster,fineGroundCover,buildingSurface]=candidate;
        auto& batch=world.batches[i];
        if (batch.groveBand) {
            const auto group=static_cast<unsigned>(std::abs(batch.groveBand));
            if (group>=prep.distantGroves.size()) prep.distantGroves.resize(group+1u);
            auto& far=prep.distantGroves[group];
            far=grove::useImpostor(far!=0,distance,groveDistance,outdoor && showFx && !settings.wireframe);
            if ((far!=0)!=(batch.groveBand<0)) return;
        }
        const bool skyline=batch.layer==SceneryLayer::Skyline;
        const bool building=buildingLayer(batch.layer);
        const auto* tile=outdoor && batch.buildingLod!=~0u?&world.buildingLods[batch.buildingLod]:nullptr;
        const bool wantDetail=!batch.coarse.value || batch.fineSelected;
        const bool tileMeshReady=tile && batch.layer==SceneryLayer::Buildings;
        if (!inView && !reflected && !nearbyCaster) {
            if (wantDetail && batch.streamed && !tileMeshReady) {
                if (outdoor) warmOffscreen(batch.mesh,distance);
                else renderer_.requestMesh(batch.mesh,distance+28.f);
            }
            return;
        }
        const bool uncovered=inView && !batch.coarse.value && structuralLayer(batch.layer);
        const float meshRank=uncovered?std::min(6.f,distance*.012f):distance+(inView?0.f:nearbyCaster?12.f:28.f);
        const bool resident=wantDetail && (!batch.streamed || tileMeshReady || renderer_.requestMesh(batch.mesh,meshRank));
        // Only a visible structure without a fallback can justify a blocking
        // draw. The request above still loads an optional prop asynchronously.
        const bool waitForUpload=!resident && uncovered;
        if (outdoor && waitForUpload) {
            ++cityStreamingStats_.visibleStructuresPending;
            profiledCityMeshes_.push_back(batch.mesh);
        }
        // The upload pass runs before draw lists resolve mesh handles. Queue
        // the material and draw now for uncovered geometry only.
        const auto mesh=resident || waitForUpload?batch.mesh:batch.coarse;
        const bool trim=showFx && tile && facadeTrim(batch);
        if (!mesh.value) {
            if (trim) batch.detailReveal=0.f;
            return;
        }
        float opacity=1.f;
        if (trim && inView) {
            const float metres=batch.detailRange>0.f && !relocation?surfaceDistance:distance;
            opacity=tile->detailBlend*trimHandoff(batch.detailReveal,metres,range,
                outdoor->deltaSeconds,outdoor->preloadView);
        }
        // Initialise the final draw once. Adapt its material in place so
        // a full PBR record does not travel through a temporary per batch.
        const auto& baseMaterial=textured && !inView && !reflected?shadowDefaults:batch.material;
        gfx::Draw draw{mesh,{},baseMaterial,drawId+i,batch.model,!fineGroundCover && (inView || reflected)};
        if (relocation) draw.modelMatrix=*relocation*draw.modelMatrix.value_or(Mat4::identity());
        auto& material=draw.material;
        const auto submit=[&] {
            if (probes.refined || fineGroundCover) draw.captureInProbes=inProbe;
            if (draw.material.windWeightFromAlpha && draw.material.windStrength>0.f)
                draw.material.windStrength*=gust;
            draw.drawInCamera=inView;
            draw.staticTransform=relocation==nullptr;
            if (facadeOverlay(tile,skyline)) {
                // A tiny contraction about the eye preserves screen coordinates
                // while separating coplanar walls. No second depth/shadow pass.
                const float bias=std::min(.012f,.62f/std::max(1.f,distance));
                const float k=1.f-bias;
                draw.modelMatrix=rf::compose(eye*bias,{},V3{k,k,k})*draw.modelMatrix.value_or(Mat4::identity());
                draw.staticTransform=false;
                draw.captureInProbes=draw.captureInReflections=false;
                draw.material.alphaMode=gfx::AlphaMode::Blend;
                draw.material.albedo.a=1.f-tile->detailBlend;
                draw.material.castShadow=false;
                draw.material.castLocalShadow=false;
                draw.material.temporalReactive=true;
            } else if (opacity<1.f) {
                if (opacity<=0.f) return;
                // The wall underneath retains depth. Transparency belongs
                // only to these decorative attachments during the transition.
                draw.captureInProbes=draw.captureInReflections=false;
                fadeFacadeTrim(draw.material,opacity);
            }
            if (outdoor && (building || range>settings.viewDistance)) draw.viewDistanceOverride=range;
            renderer_.submit(draw);
        };
        if (!textured) {
            submit();
            return;
        }
        if (adaptive && batch.roadsideProxy && !displaced && (inView || reflected)) {
            // Art::roadsideProp bakes the entire silhouette and colour into
            // one shared opaque mesh per prop type. No map or glass is used.
            // Distance fades on unused fields would split identical GL keys.
            material.normalScale=material.glassThickness=0.f;
            submit();
            return;
        }
        const int textureEdge=batch.ledDisplay?(distance<53.f?(richMaterials?fullEdge:1024):512):
            buildingSurface && batch.material.interiorDepthMetres>0.f?
                interiorTextureEdge(surfaceDistance,fullEdge,screenScale):
            buildingSurface?facadeEdge(surfaceDistance):
            batch.reflection==ReflectiveSurface::Asphalt?asphaltMip(distance):
            maximum && (batch.reflection==ReflectiveSurface::StreetFilm || batch.roadMarking)?
                pavingTextureEdge(distance,fullEdge,detailScale):
            distance<18.f && richMaterials?fullEdge:
            distance<26.f?1024:distance<68.f?512:distance<135.f?256:128;
        const float textureDistance=(buildingSurface?rf::mix(surfaceDistance,distance,.28f):
            distance*(batch.ledDisplay?.62f:1.f))+(inView?0.f:55.f);
        const auto windowContrast=[&](float previous) {
            if (!tile) return previous;
            // Use one distance curve for detailed and proxy windows, even
            // when the proxy is temporarily visible during a mesh upload.
            const float metres=std::sqrt(buildingStreetDistanceSquared(eye,{tile->center,tile->halfExtent}));
            return rf::mix(.89f,.63f,smooth(73.f,366.f,metres))-.085f*smooth(366.f,1120.f,metres);
        };
        const auto windowLight=[&] {
            // Use one point for the detailed and skyline meshes of a tile so
            // switching detail does not change its distance attenuation.
            const auto location=batch.buildingLod==~0u?
                (relocation?rf::transformPoint(*relocation,batch.center):batch.center):
                world.buildingLods[batch.buildingLod].center;
            const auto offset=location-eye;
            return windowLightFalloff(rf::dot(offset,offset));
        };
        if (!inView && !reflected) {
            const auto& source=batch.material;
            if (!nearbyCaster) return;

            // Shadow draws only need the silhouette and displacement. The canonical material also
            // lets equal meshes share a shadow draw even when their full PBR finishes differ.
            auto& depth=draw.material;
            depth.castLocalShadow=source.castLocalShadow;
            depth.doubleSided=source.doubleSided;
            depth.windStrength=source.windStrength;
            depth.windWeightFromAlpha=source.windWeightFromAlpha;
            depth.depthBias=source.depthBias;
            depth.waterMotion=source.waterMotion;
            depth.waveStrength=source.waveStrength;
            if (outdoor && source.waterMotion!=gfx::WaterMotion::Still)
                depth.waveStrength=source.waterMotion==gfx::WaterMotion::Swell?swell:wet.rippleStrength(distance);
            if (source.alphaMode==gfx::AlphaMode::Mask) {
                depth.alphaMode=gfx::AlphaMode::Mask;
                depth.alphaCutoff=source.alphaCutoff;
                depth.albedo.a=source.albedo.a;
                depth.albedoTexture=source.albedoTexture;
                depth.projection=source.projection;
                depth.textureScale=source.textureScale;
                requestTexture(depth.albedoTexture,std::min(textureEdge,256),textureDistance);
            }
            submit();
            return;
        }
        if (skyline) {
            // Reduce subpixel window contrast continuously as projection
            // shrinks. Keep the same lit windows and the same night phase.
            const float contrast=rf::mix(.79f,.57f,smooth(200.f,1750.f,distance/std::max(.65f,screenScale)));
            resolveWindowLight(material,skylineWindowLight,windowLight()*windowContrast(contrast),true);
            submit();
            return;
        }
        const float finishDistance=buildingSurface?surfaceDistance:distance;
        const float finishRange=buildingSurface && options_.materialDetail>=2u?materialRange*1.34f:materialRange;
        const float materialFade=finishRange>0.f?1.f-smooth(finishRange*(buildingSurface?.57f:.84f),finishRange,finishDistance):0.f;
        const bool detailedMaterial=materialFade>0.f;
        const int colorEdge=inView?textureEdge:std::min(textureEdge,256);
        const int surfaceEdge=inView?(buildingSurface?facadeSurfaceEdge(surfaceDistance,textureEdge,screenScale):
            textureEdge):std::min(textureEdge,128);
        const auto& source=batch.material;
        if (outdoor && inView && batch.reflection==ReflectiveSurface::Asphalt && distance<240.f) {
            // Warm shared asphalt before the next stretch comes into range.
            // Max reserves the 4K request for approaching pavement instead
            // of promoting every repair visible within a 240 m radius.
            const float pavementLead=std::clamp(24.f+roadReadAhead_.speed*2.5f,24.f,136.f);
            const int asphaltEdge=maximum?asphaltMip(std::max(0.f,distance-pavementLead)):
                std::min(fullEdge,richMaterials?fullEdge:1024);
            prefetchTexture(source.albedoTexture,asphaltEdge,36.f,pavementTextures);
            if (options_.materialDetail>=2u) {
                prefetchTexture(source.normalTexture,asphaltEdge,40.f,pavementTextures);
                prefetchTexture(source.ormTexture,std::min(asphaltEdge,2048),42.f,pavementTextures);
            }
        }
        const int seedEdge=facadePreviewEdge(colorEdge,uploadPressure);
        const bool seeding=inView && tile && batch.facadeAtlas && source.albedoTexture.value &&
            !outdoor->preloadView && !renderer_.textureMipReady(source.albedoTexture,seedEdge);
        // Keep the first upload small after a turn. Already resident walls
        // continue requesting their original full-resolution levels.
        requestTexture(source.albedoTexture,seeding?seedEdge:colorEdge,textureDistance);
        if (detailedMaterial && !seeding) requestTexture(source.normalTexture,surfaceEdge,textureDistance+3.f);
        const bool streetFinish=batch.reflection==ReflectiveSurface::Asphalt ||
            batch.reflection==ReflectiveSurface::StreetFilm || batch.roadMarking;
        const int ormLimit=buildingSurface?surfaceEdge:
            maximum && inView && streetFinish && distance<86.f*detailScale?2048:
            richMaterials && inView && distance<22.f &&
            batch.reflection==ReflectiveSurface::Asphalt?2048:
            richMaterials && inView && distance<48.f?1024:512;
        if (!compact && !seeding) requestTexture(source.ormTexture,std::min(surfaceEdge,ormLimit),textureDistance+6.f);
        const int emissionEdge=outdoor && batch.windowEmission?emissionMip(surfaceDistance,colorEdge):colorEdge;
        if (litScene && !batch.facadeAtlas && (!outdoor || !batch.windowEmission || skylineWindowLight>0.f))
            requestTexture(source.emissiveTexture,emissionEdge,textureDistance+3.f);
        if (displaced) {
            material.emissive={0,0,0,1};
            material.emissiveTexture={};
        } else if (batch.ledDisplay)
            material.emissive=colored(material.emissive,displayOutput);
        else if (batch.highwayPanel)
            material.emissive={.21f*signPower,.21f*signPower,.21f*signPower,1.f};
        else if (outdoor && batch.fixture) {
            const auto e=material.emissive;
            const float chroma=std::max({e.r,e.g,e.b})-std::min({e.r,e.g,e.b});
            // Lamp cores already have a depth-tested glow. Reserve energy
            // for coloured signage without bleaching neutral diffusers.
            const float trim=batch.lampDiffuser && batch.layer==SceneryLayer::ArchitectureDetail?
                1.f-smooth(.52f*range,range,distance):1.f;
            const float gain=batch.lampDiffuser?1.48f:1.f+1.09f*smooth(.28f,1.13f,chroma);
            material.emissive=colored(e,trim*(batch.lampDiffuser?outdoor->streetLamps:outdoor->fixtures)*
                rf::mix(1.f,gain,signPower));
        }
        if (showFx && outdoor && batch.roofLighting!=~0u) {
            const float filtered=filteredRoofWeight(distance);
            if (inView && filtered>0.f) {
                appendRoofLighting(sceneSprites_,world.roofLighting[batch.roofLighting],view,
                    roofPixelSlope,buildingLimit,material.emissive,filtered,roofSpriteScale);
            }
            if (filtered>=1.f) return;
            material.emissive=colored(material.emissive,1.f-filtered);
        }
        // The ridge landmark reads as pale enamel at distance. Raise the
        // floodlit channel faces gradually as the player reaches the viewpoint.
        if (batch.layer==SceneryLayer::Ridge && batch.lampDiffuser && outdoor && !displaced) {
            // Adjacent roof sectors must agree even if their batch centres
            // are different distances from the camera. Use one bowl-wide
            // exposure curve and soften the subpixel highlights gradually.
            const bool bowl=rf::flatDistance(batch.center,stadium::origin)<stadium::roofX+16.f;
            const float intensity=bowl?rf::mix(1.f,.23f,smooth(290.f,1420.f,bowlDistance)):
                rf::mix(1.06f,.093f,smooth(215.f,935.f,distance));
            material.emissive=colored(material.emissive,intensity);
        }
        if (outdoor && batch.windowEmission) {
            const float contrast=rf::mix(.89f,.65f,smooth(73.f,342.f,finishDistance));
            resolveWindowLight(material,skylineWindowLight,windowLight()*windowContrast(contrast),batch.facadeAtlas);
        }
        if (compact) {
            // A facade's metalness of one is a multiplier for the packed
            // map. Without it masonry and glass must remain dielectrics.
            if (batch.facadeAtlas) material.metallic=0.f;
            material.ormTexture={};
            material.parallaxDepthMetres=0.f;
        }
        if (batch.reflection==ReflectiveSurface::Asphalt && outdoor) {
            wet.coatAsphalt(material,street,options_.materialDetail<3?0.f:
                1.f-smooth(15.f*detailScale,28.f*detailScale,distance),distance);
        } else if (batch.reflection==ReflectiveSurface::StreetFilm) {
            wet.coatPaving(material,street,outdoor!=nullptr,distance);
        } else if (batch.reflection==ReflectiveSurface::Pools) {
            wet.coatPools(material,street,distance);
        } else if (batch.reflection==ReflectiveSurface::Waterway && street==StreetReflections::Off) {
            material.roughness=.36f;
            material.wetness=.25f;
            material.clearcoat=.12f;
        } else if (batch.reflection==ReflectiveSurface::None && outdoor && material.wetness>0.f) {
            // Porous ground, road paint and outdoor hardware darken when wet without adding a mirror.
            material.wetness*=wet.soil;
            material.normalScale*=1.f-.12f*wet.soil;
        }
        if (outdoor && outdoor->planarWater && batch.reflection==ReflectiveSurface::Waterway &&
            std::abs(batch.center.y-CityLayout::waterLevel)<.18f)
            material.planarReflection=true;
        material.interiorDepthMetres*=options_.materialDetail<2?0.f:
            1.f-smooth(78.f*detailScale,92.f*detailScale,finishDistance);
        const float microReach=buildingSurface?microRange*1.45f:streetFinish?microRange*detailScale:microRange;
        const float surfaceFade=microReach>0.f?1.f-smooth(microReach*.72f,microReach,finishDistance):0.f;
        // Metre-scale colour survives after the fine pores and grain stop resolving.
        if (material.macroVariation>0.f) {
            const float macroRange=2.8f*microRange*(streetFinish?detailScale:1.f);
            material.macroVariation*=macroRange>0.f?1.f-smooth(macroRange*.70f,macroRange,finishDistance):0.f;
        }
        if (surfaceFade==0.f) material.detail={};
        else {
            material.detail.color*=surfaceFade;
            material.detail.relief*=surfaceFade;
            material.detail.roughness*=surfaceFade;
        }
        material.normalScale*=materialFade;
        if (buildingSurface && source.alphaMode==gfx::AlphaMode::Opaque) {
            // Widen unresolved highlights while preserving the original
            // finish. Glass and metal retain reflection energy in the shell.
            const float facades=smooth(80.f,292.f,finishDistance);
            const float r=material.roughness;
            material.roughness=std::sqrt(std::min(1.f,r*r+facades*.055f));
            material.clearcoatRoughness=std::min(1.f,material.clearcoatRoughness+facades*.09f);
            material.indirectSpecular*=1.f-facades*.11f;
            // In daylight a uniform sky reflection hides the darker floors
            // behind coated glass. Keep the pane mask, mullions and emissive
            // windows separate. Fade to the original distant material.
            const float glazing=daylightGlass*(1.f-facades)*smooth(.06f,.24f,source.glassReflectance);
            material.indirectSpecular*=1.f-.27f*glazing;
            material.occlusionStrength=rf::mix(material.occlusionStrength,1.f,.46f*glazing);
        }
        if (!detailedMaterial) {
            material.surface=gfx::SurfaceKind::Textured;
            material.normalTexture={};
        }
        if (material.glassThickness>0.f) material.glassThickness*=1.f-smooth(18.f,26.f,distance);
        if (outdoor && material.waterMotion!=gfx::WaterMotion::Still) {
            material.waveStrength=material.waterMotion==gfx::WaterMotion::Swell?swell:wet.rippleStrength(distance);
        }
        submit();
    };
    const auto commitProps=[&](const CityPreparation::Selection& selected) {
        for (const auto& change:selected.props) {
            auto& prop=world.roadsideSigns[change.index];
            prop.proxySelected=change.proxy;
            prop.lodFrame=textureFrame;
        }
    };
    const auto emit=[&](const CityPreparation::Selection& selected,const Mat4* relocation=nullptr,
                        const RoadsideSign* displaced=nullptr) {
        for (const auto& candidate:selected.candidates) submitBatch(candidate,relocation,displaced);
    };
    if (profiling) cityStreamingStats_.lightingMs=stageTime();
    constexpr int allPlanes=rf::CullingFrustum::allPlanes;
    if (!world.visibility.empty()) {
        prep.work.clear();
        const auto visit=[&](auto&& node,unsigned index,CameraMasks masks,bool shadow,bool reflection,
                             CityPreparation::Selection* output,bool classified=false)->void {
            const auto& item=world.visibility[index];
            // Clip the large branches once. The published roots and their
            // children partition the batch indices, so a worker owns every
            // fineSelected bit in its subtree exclusively.
            const bool schedule=!output && item.end-item.begin<=512u;
            if (schedule && !outdoor) {
                prep.work.push_back({index,masks,shadow,reflection});
                return;
            }
            const rf::VisibilityBounds bounds{item.center,item.halfExtent+boundsPadding};
            const float squared=bounds.distanceSquared(eye);
            if (!classified) {
                const float nodeRange=std::max(item.hasBuildings?buildingLimit:limit,item.hasRidge?ridgeLimit:limit);
                masks=squared<nodeRange*nodeRange?clipCamera(bounds,masks):CameraMasks{outside,outside};
                shadow=shadow && item.casts && nearShadowCaster(bounds,squared,item.hasStructure);
                reflection=reflection && item.reflects && (inMirror(bounds,squared) ||
                    probes.intersectsNode(bounds,limit,item.hasBuildings));
            }
            // Only nearby off-screen meshes use the guard for prefetch.
            // Keep shadow and reflection traversal independent of that limit.
            if (masks.viewport==outside && !shadow && !reflection &&
                (masks.guard==outside || (outdoor && squared>=offscreenReach*offscreenReach))) return;
            // Skip far leaf entries without touching their full materials or
            // following pointers to prop and building records. Keep draw order.
            const bool distant=outdoor && !shadow && !reflection && (!item.left || !item.distantMask) &&
                squared>=furnitureRange*furnitureRange &&
                buildingStreetDistanceSquared(eye,bounds)>=furnitureRange*furnitureRange;
            unsigned mask=distant?item.distantMask:0xffu;
            if (adaptive && !shadow && !reflection)
                mask&=compactCameraMask(item,masks.viewport==outside,squared,bounds,eye);
            else if (outdoor && !adaptive)
                mask&=fullDetailMask(item,masks.viewport==outside,squared,bounds,eye,nearLimit,
                    maximum,shadow,reflection);
            if (!mask) return;
            // Cull the task root before allocating work for outdoor views.
            // Workers inherit its classification, including the upload-only
            // corridor behind a wall after a quick turn. No history is reused.
            if (schedule) {
                prep.work.push_back({index,masks,shadow,reflection});
                return;
            }
            if (item.left) {
                node(node,item.left,masks,shadow,reflection,output);
                node(node,item.right,masks,shadow,reflection,output);
            } else if (mask!=0xffu) {
                for (unsigned bits=mask;bits;bits&=bits-1u)
                    selectBatch(*output,item.begin+unsigned(std::countr_zero(bits)),masks,shadow,reflection);
            } else for (unsigned i=item.begin;i<item.end;++i) selectBatch(*output,i,masks,shadow,reflection);
        };
        for (const auto root:world.visibilityRoots)
            visit(visit,root,{allPlanes,allPlanes},sunShadows || shadowCount>0,mirror || active.front(),nullptr);
        const auto workers=prep.dispatch(pool,[&](const CityPreparation::Subtree& task,auto& output) {
            visit(visit,task.index,task.masks,task.shadow,task.reflection,&output,outdoor!=nullptr);
        },emit);
        // Different branches can read the same prop's previous LOD. Do
        // not update it until all workers finish reading the snapshot.
        for (const auto& selected:std::span(prep.results).first(prep.work.size())) commitProps(selected);
        if (outdoor) cityStreamingStats_.visibilityWorkers=workers;
    }
    if (profiling) cityStreamingStats_.visibilitySubmitMs=stageTime();
    if (race) {
        const auto props=race->roadsideSigns();
        CityPreparation::Selection displaced;
        for (const auto index:race->fallenRoadsideSigns()) {
            const auto& prop=props[index];
            if (prop.appearance>=world.roadsideSigns.size()) continue;
            const auto& art=world.roadsideSigns[prop.appearance];
            const auto state=race->roadsideState(prop,outdoor->alpha);
            const auto movement=rf::compose(state.position,state.rotation)*rf::inverse(objectBasis(art.position,art.yaw));
            displaced.reset();
            for (auto batch=art.firstBatch;batch!=~0u;batch=world.batches[batch].nextRoadsideBatch)
                selectBatch(displaced,batch,{allPlanes,allPlanes},sunShadows || shadowCount>0,mirror || active.front(),
                    &movement,&prop);
            commitProps(displaced);
            emit(displaced,&movement,&prop);
        }
    }
    if (textured && outdoor && !compact && !outdoor->preloadView && cityStreamGuard_ && !world.visibilityRoots.empty()) {
        constexpr auto& ranges=cityTextureBands;
        constexpr std::array nodesPerBand{144u,112u,96u,96u};
        constexpr std::array texturesPerBand{5u,4u,3u,3u};
        const auto& guard=*cityStreamGuard_;
        const bool scanningTurn=roadReadAhead_.corner.remaining>0.f;
        const bool busy=uploadPressure || cityStreamingStats_.visibleStructuresPending;
        auto& scan=cityTextureScan_;
        // Every node and remaining batch is tested against the latest
        // frustum on consumption. Resetting to root zero each 96 m would
        // starve later blocks at motorway speeds. Compare successive poses.
        const auto change=textureScanChange(scan.world!=&world,eye-scan.position,
            rf::dot(scan.direction,view.forward));
        if (change!=ScanChange::Continue) {
            for (auto& cursor:scan.bands) {
                cursor.pending.clear();
                if (change==ScanChange::Restart) cursor.nextRoot=0;
                cursor.nextBatch=cursor.endBatch=0;
            }
        }
        scan.world=&world;
        scan.position=eye;
        scan.direction=view.forward;
        const auto farthestSquared=[&](const rf::VisibilityBounds& bounds) {
            const auto delta=bounds.center-eye;
            const auto far=V3{std::abs(delta.x),std::abs(delta.y),std::abs(delta.z)}+bounds.halfExtent;
            return rf::dot(far,far);
        };
        // A separate spatial scan keeps every distance band moving even when a
        // dense close-up fills the mip budget. It submits no geometry.
        for (std::size_t band=0;band<ranges.size();++band) {
            const float range=ranges[band],inner=band?ranges[band-1u]:0.f;
            const bool buildingsOnly=range>cityTextureReach;
            auto& cursor=scan.bands[band];
            // The nearest ring also covers the rear approach during braking.
            // Keep the BVH cursor moving through a pan instead of repeatedly
            // starting at the first street. This adds no offscreen draws.
            const bool surround=scanningTurn && band==0u;
            // Prepare uncovered structure on all sides BEFORE a turn. Reuse
            // the existing scan and mesh slots, never widen the draw frustum.
            const float behind=band==0u && !busy?72.f:0.f;
            // Do not turn a reversal into a second wave of speculative
            // uploads while the new view still needs its own resources.
            const unsigned nodes=scanVisits(surround && !busy?384u:nodesPerBand[band],
                roadReadAhead_.speed,outdoor->deltaSeconds);
            unsigned slots=surround && !busy?12u:texturesPerBand[band];
            const auto queue=[&](const StaticBatch& batch,int colorEdge,int surfaceEdge,float rank) {
                const auto& material=batch.material;
                prefetchTexture(material.albedoTexture,colorEdge,rank,slots);
                if (litScene && !batch.facadeAtlas && (outdoor->fixtures>.01f || !batch.windowEmission))
                    prefetchTexture(material.emissiveTexture,colorEdge,rank+4.f,slots);
                if (surfaceEdge && options_.materialDetail>=2u) {
                    prefetchTexture(material.normalTexture,surfaceEdge,rank+7.f,slots);
                    prefetchTexture(material.ormTexture,surfaceEdge,rank+10.f,slots);
                }
            };
            const auto consider=[&](const StaticBatch& batch) {
                if (batch.layer==SceneryLayer::Skyline) return;
                if (buildingsOnly && batch.layer!=SceneryLayer::Buildings) return;
                if (batch.terrainFallbackTile && world.fineTerrainTiles[batch.terrainFallbackTile-1u]) return;
                if ((batch.layer==SceneryLayer::SurfaceDetail && !options_.decals) ||
                    (batch.layer==SceneryLayer::VegetationDetail && options_.clutter<2u) ||
                    (batch.layer==SceneryLayer::CloseDetail && !options_.materialDetail)) return;
                const rf::VisibilityBounds part{batch.center,batch.halfExtent};
                const float squared=part.distanceSquared(eye);
                float detailReach=batch.detailRange>0.f?std::min(range,batch.detailRange+96.f):range;
                if (batch.layer==SceneryLayer::ArchitectureDetail)
                    detailReach=std::min(detailReach,architectureRange+96.f);
                if (squared<inner*inner || squared>detailReach*detailReach) return;
                if (squared<behind*behind && batch.streamed && !batch.coarse.value &&
                    structuralLayer(batch.layer) && batch.buildingLod==~0u &&
                    !broken(batch.roadsideSign) && !viewport.intersects(part))
                    warmOffscreen(batch.mesh,std::sqrt(squared));
                if (!surround && !guard.intersects(part)) return;
                if (surround) {
                    const auto distance=std::max(0.f,std::sqrt(squared)-9.f);
                    const bool wall=batch.buildingLod!=~0u || buildingLayer(batch.layer) ||
                        batch.layer==SceneryLayer::ArchitectureDetail || batch.layer==SceneryLayer::CloseDetail;
                    const int color=batch.material.interiorDepthMetres>0.f?
                        interiorTextureEdge(distance,fullEdge,screenScale):
                        wall?facadeEdge(distance):distance<26.f?1024:distance<72.f?512:256;
                    const int surface=wall?facadeSurfaceEdge(distance,color,screenScale):std::min(512,color);
                    queue(batch,color,surface,13.f+distance*.58f);
                    return;
                }
                const bool ahead=viewport.intersects(part);
                const int colorEdge=batch.material.interiorDepthMetres>0.f?
                    interiorTextureEdge(std::sqrt(squared),fullEdge,screenScale):
                    buildingsOnly?128:band==0?(ahead?256:128):band==1?128:64;
                const int surfaceEdge=band==0?(ahead?128:64):band==1 && ahead?64:0;
                const float rank=9000.f+std::sqrt(squared)+(ahead?0.f:120.f);
                queue(batch,colorEdge,surfaceEdge,rank);
            };
            for (unsigned visited=0;visited<nodes && slots;++visited) {
                if (cursor.nextBatch<cursor.endBatch) {
                    consider(world.batches[cursor.nextBatch++]);
                    continue;
                }
                if (cursor.pending.empty()) {
                    if (cursor.nextRoot>=world.visibilityRoots.size()) {
                        cursor.nextRoot=0;
                        break;
                    }
                    cursor.pending.push_back(world.visibilityRoots[cursor.nextRoot++]);
                }
                const auto& node=world.visibility[cursor.pending.back()];
                cursor.pending.pop_back();
                if (buildingsOnly && !node.hasBuildings) continue;
                const rf::VisibilityBounds bounds{node.center,node.halfExtent};
                const auto squared=bounds.distanceSquared(eye);
                if (squared>range*range || farthestSquared(bounds)<inner*inner ||
                    (!surround && squared>=behind*behind && !guard.intersects(bounds))) continue;
                if (node.left) {
                    const auto& a=world.visibility[node.left];
                    const auto& b=world.visibility[node.right];
                    const bool leftFirst=boundsDistanceSquared(eye,a.center,a.halfExtent)<=
                        boundsDistanceSquared(eye,b.center,b.halfExtent);
                    cursor.pending.push_back(leftFirst?node.right:node.left);
                    cursor.pending.push_back(leftFirst?node.left:node.right);
                } else {
                    cursor.nextBatch=node.begin;
                    cursor.endBatch=node.end;
                }
            }
        }
    }
    // Keep resources just beyond the viewport warm without submitting a
    // distance-sorted request for every hidden batch along the full horizon.
    if (!outdoor || !cityStreamingStats_.visibleStructuresPending)
        for (const auto& candidate:offscreenMeshes.first(offscreenCount))
            renderer_.requestMesh(candidate.mesh,candidate.distance+62.f);
    for (const auto texture:pendingWorldTextures_) {
        auto& demand=worldTextureDemands_[texture.value];
        const bool present=!demand.edge || renderer_.textureMipReady(texture,demand.edge);
        if (outdoor && demand.edge) {
            ++cityStreamingStats_.visibleTextureRequests;
            if (!present) ++cityStreamingStats_.visibleMipsPending;
        }
        // A ready visible mip can be refined within the reserved look-ahead budget.
        if (!present || demand.prefetchEdge<=demand.edge) {
            demand.prefetchEdge=0;
            if (demand.edge) renderer_.requestTexture(texture,demand.edge,demand.distance);
        }
    }
    for (const auto texture:pendingWorldTextures_) {
        auto& demand=worldTextureDemands_[texture.value];
        if (demand.prefetchEdge) {
            if (outdoor) ++cityStreamingStats_.lookAheadTextureRequests;
            renderer_.requestTexture(texture,demand.prefetchEdge,demand.prefetchDistance,gfx::TexturePriority::LookAhead);
        }
        // The CPU can prepare upcoming refinements while a coarse visible mip
        // waits for its GPU budget. Preparation alone cannot promote a texture.
        if (demand.prepareEdge>std::max(demand.edge,demand.prefetchEdge))
            renderer_.prepareTexture(texture,demand.prepareEdge,demand.prefetchDistance,gfx::TexturePriority::LookAhead);
        demand.edge=0;
        demand.prefetchEdge=0;
        demand.prepareEdge=0;
    }
    pendingWorldTextures_.clear();
    const unsigned localFixtureBudget=outdoor?pools.exterior:
        std::array{0u,4u,8u,12u}[options_.localLights];
    const bool airportForeground=outdoor && airport::contains(eye,90.f);
    const unsigned fixtureBudget=airportForeground && !runtimeBudget_.active()?std::max(3u,localFixtureBudget):localFixtureBudget;
    if (outdoor) {
        // Subpixel mast lamps use the depth-tested emitter batch. Maintain
        // one small filtered footprint as the physical lens recedes.
        if (showFx && signPower>0.f) for (const V3 tip:world.obstructionLights) {
            if (!view.sees(tip,{1,1,1},buildingLimit)) continue;
            const float metres=rf::length(tip-eye);
            const float footprint=2.45f*roofPixelSlope*rf::dot(tip-eye,view.forward);
            const float radius=std::max(std::clamp(.00148f*metres,.28f,1.10f),footprint);
            const float red=mastRadiance(metres);
            addGlow(tip,{red,.0162f*red,.0046f*red,1},radius*roofSpriteScale,signPower,metres,buildingLimit);
        }
        const float signRange=std::min(limit,228.f);
        if (litScene && signPower>0.f) for (std::size_t i=0;i<world.highwaySignLights.size();++i) {
            if (broken(world.highwaySignLightOwners[i])) continue;
            const auto& fixture=world.highwaySignLights[i];
            if (showFx) optics.emit(fixture,signPower,.68f);
            const V3 extent{fixture.radius,fixture.radius,fixture.radius};
            const float distanceSquared=boundsDistanceSquared(eye,fixture.position,extent);
            if (distanceSquared>=signRange*signRange || !viewport.intersects({fixture.position,extent+V3{.5f,.5f,.5f}})) continue;
            auto light=fixture;
            light.intensity*=signPower*(1.f-smooth(signRange*.75f,signRange,std::sqrt(distanceSquared)));
            FixtureOptics::filter(light,std::sqrt(distanceSquared),signRange,economyLamps);
            renderer_.light(light);
        }
        constexpr std::array<Color,3> signals{{{1.f,.007f,.003f,1},{1.f,.36f,.009f,1},{.012f,.99f,.21f,1}}};
        const float range=std::min(limit,142.f);
        const float inactiveRange=std::min(range,compact?36.f:maximum?74.f:54.f);
        const float aerosol=std::max(outdoor->weather.rain,.86f*outdoor->weather.fog);
        const float roadFilm=smooth(.12f,.88f,outdoor->weather.wetness);
        const float scatter=settings.bloom==gfx::Quality::Off?0.f:
            rf::clamp(settings.bloomStrength*8.f)*rf::mix(.07f+.12f*aerosol,1.f,signPower)*(1.f+.55f*aerosol);
        // A signal's direct spill must survive when the lens leaves the top
        // of the frame. Use the same state and position as the visible lens.
        struct SignalSpill { V3 origin,face; unsigned aspect; float distance; };
        std::array<SignalSpill,9> spills{};
        unsigned spillCount=0;
        const unsigned slots=pools.signals;
        // The beam illuminates dry surfaces too. Keep daylight contribution
        // only on a wet film and ramp it with the same solar altitude as the lens.
        const float spillPower=litScene && slots?rf::mix(.105f*roadFilm,.23f+.77f*roadFilm,signPower):0.f;
        world.signalVisibility.query([&](const rf::VisibilityBounds& bounds) {
            return (spillPower>0.f && bounds.distanceSquared(reflectionAnchor)<42.f*42.f) ||
                lampInView(bounds);
        },[&](unsigned index,const rf::VisibilityBounds& bounds) {
            const auto& head=world.signalHeads[index];
            if (broken(head.roadsideSign)) return;
            const V3 toEye=eye-head.position;
            const float squared=rf::dot(toEye,toEye);
            const V3 face{std::sin(head.yaw),0,std::cos(head.yaw)};
            const auto aspect=signalAspect(outdoor->weather,head.junction,head.stage,head.stageCount,head.overnightFlash);
            const auto bright=unsigned(aspect);
            const V3 lensAxis=head.horizontal?V3{face.z,0,-face.x}:V3{0,1,0};
            const V3 source=head.position+face*.16f+lensAxis*(.29f-.29f*float(bright));
            if (spillPower>0.f && aspect!=SignalAspect::Dark) {
                const auto metres=rf::length(head.position-reflectionAnchor);
                if (metres<42.f) insert(spills,spillCount,slots+1u,{source,face,bright,metres});
            }
            if (squared>=optics.reach*optics.reach || !viewport.intersects(bounds) ||
                rf::dot(toEye,face)<-.14f) return;
            const float distance=std::sqrt(squared);
            if (showFx && aspect!=SignalAspect::Dark) {
                const float facing=smooth(.04f,.78f,rf::dot(toEye,face)/std::max(distance,.1f));
                const auto color=signals[bright];
                addGlow(source,colored(color,5.25f),std::max(.18f,.0018f*std::min(distance,640.f)+.00085f*std::max(0.f,distance-640.f)),
                    facing*(.36f*scatter+smooth(24.f,92.f,distance))/(1.f+distance*optics.extinction),distance,optics.reach);
                if (scatter>0.f && distance<148.f) {
                    const float halo=facing*scatter*smooth(1.f,7.f,distance)*(1.f-smooth(52.f,148.f,distance));
                    addGlow(source,colored(color,1.46f),.56f+.006f*distance,halo,distance);
                    // Broad veiling belongs to mist. Clear air uses the
                    // optical bloom pass alone for this low-frequency lobe.
                    const float veil=halo*smooth(.065f,.53f,aerosol);
                    if (veil>.008f) addGlow(source,colored(color,.22f),1.58f+.008f*distance,veil,distance);
                }
            }
            if (distance>range) return;
            for (unsigned i=0;i<signals.size();++i) {
                // The permanent dark housing already covers the unlit
                // apertures at distance. Keep every live lens and its ID.
                if (i!=bright && distance>=inactiveRange) continue;
                const float height=.29f-.29f*float(i);
                const auto bulb=signals[i];
                gfx::Material lens{colored(bulb,i==bright?.81f:.082f)};
                lens.emissive=colored(bulb,i==bright?rf::mix(2.45f,8.25f,signPower):0.f);
                lens.roughness=.46f;
                lens.castShadow=false;
                const auto pose=objectBasis(head.position+lensAxis*height,head.yaw)*
                    turnX(rf::pi*.5f)*rf::compose({}, {}, {.236f,.062f,.236f});
                gfx::Draw draw{signalLens_,{},lens,drawId+50000u+index*3u+i,pose};
                if (probes.refined) draw.captureInProbes=probes.local(bounds,range);
                renderer_.submit(draw);
            }
        });
        const float edge=spillCount>slots?spills[slots].distance:46.f;
        for (const auto& lamp:std::span(spills).first(std::min(slots,spillCount))) {
            const float fade=smooth(0.f,4.f,edge-lamp.distance)*(1.f-smooth(30.f,42.f,lamp.distance));
            if (fade<=.001f) continue;
            auto light=gfx::spotLightLumens(lamp.origin,rf::normalized(lamp.face+V3{0,-.47f,0}),
                (lamp.aspect==unsigned(SignalAspect::Red)?69.f:125.f)*fade*spillPower,24.f,.24f,.78f,signals[lamp.aspect]);
            light.sourceRadiusMetres=.115f;
            light.stableDirectLighting=true;
            light.contactShadowReach=light.fogScattering=0.f;
            renderer_.light(light);
        }
    }
    if (!litScene) {
        if (profiling) cityStreamingStats_.finishingMs=stageTime();
        return;
    }
    if (showFx && (settings.volumetricFog!=gfx::Quality::Off || (options_.haze && options_.particles>=2))) {
        std::array<const gfx::FogVolume*,3> closest{};
        std::array<float,3> distanceSquared{};
        distanceSquared.fill(86.f*86.f);
        for (const auto& plume:world.plumes) {
            const auto delta=eye-plume.position;
            const float squared=rf::dot(delta,delta);
            const auto where=std::lower_bound(distanceSquared.begin(),distanceSquared.end(),squared);
            if (where==distanceSquared.end() || !viewport.intersects({plume.position,plume.halfExtent})) continue;
            const auto index=std::size_t(where-distanceSquared.begin());
            std::move_backward(where,distanceSquared.end()-1,distanceSquared.end());
            std::move_backward(closest.begin()+index,closest.end()-1,closest.end());
            distanceSquared[index]=squared;
            closest[index]=&plume;
        }
        for (const auto* source:closest) {
            if (!source) break;
            auto volume=*source;
            if (outdoor) volume.velocity+=outdoor->weather.wind*.14f;
            if (settings.volumetricFog!=gfx::Quality::Off) {
                renderer_.fogVolume(volume);
            } else {
                for (unsigned i=0;i<4;++i) {
                    const float phase=time*.23f+float(i)*.25f;
                    const float age=phase-std::floor(phase);
                    auto& sprite=sceneSprites_.emplace_back();
                    sprite.position=volume.position+V3{.06f*std::sin(phase*20.f),volume.halfExtent.y*(age*1.78f-.89f),0}
                        +volume.velocity*(age*1.7f);
                    sprite.velocity=volume.velocity;
                    sprite.color=volume.albedo;
                    sprite.color.a=.11f*std::sin(age*rf::pi);
                    sprite.size=rf::mix(.31f,volume.halfExtent.x*.84f,age);
                    sprite.rotation=phase*.79f;
                    sprite.age=age;
                    sprite.softness=.84f;
                    sprite.style=gfx::ParticleStyle::Steam;
                }
            }
        }
    }
    if (showFx && outdoor) appendIndustrialSmoke(sceneSprites_,view,world.industrialChimneys,outdoor->weather.wind,time,limit,
        options_.particles);
    std::array<Local,13> fixtures{};
    unsigned fixtureCount=0;
    if (fixtureBudget==0) return;
    const V3 anchor=outdoor || fixtureGain!=1.f?reflectionAnchor:eye;
    const auto fixtureRange=outdoor?pools.reach:entranceRange(options_.localLights);
    const auto considerFixture=[&](const gfx::Light& light,bool pump) {
        const V3 delta=light.position-anchor;
        const float squared=rf::dot(delta,delta);
        const float reach=!outdoor?light.radius+16.f:
            light.type==gfx::LightType::Spot?fixtureRange:std::min(84.f,light.radius*3.4f+16.f);
        const V3 influence{light.radius,light.radius,light.radius};
        if (squared>=reach*reach || (!outdoor && !view.sees(light.position,influence,limit,3.f))) return;
        const float distance=std::sqrt(squared);
        const float power=!outdoor?fixtureGain:pump?rf::mix(.16f,1.f,outdoor->fixtures):outdoor->fixtures;
        insert(fixtures,fixtureCount,fixtureBudget+unsigned(outdoor!=nullptr),
            {&light,power*(1.f-smooth(reach*.72f,reach,distance)),distance});
    };
    // Submit each fixture only once. The spatial index covers both the
    // restricted direct-light budget and the much longer optical range.
    const float range=outdoor?fixtureRange:16.f;
    world.fixtureVisibility.query([&](const rf::VisibilityBounds& bounds) {
        return bounds.distanceSquared(anchor)<range*range || (outdoor && lampInView(bounds));
    },[&](unsigned index,const rf::VisibilityBounds& bounds) {
        const auto id=world.fixtureLights[index];
        const auto& light=world.lights[id];
        const bool near=bounds.distanceSquared(anchor)<range*range;
        if ((!near && light.type!=gfx::LightType::Spot) || brokenLight(id)) return;
        const bool pump=std::binary_search(world.fuelLights.begin(),world.fuelLights.end(),id) ||
            std::binary_search(world.airportFixtureLights.begin(),world.airportFixtureLights.end(),id);
        if (showFx && outdoor && light.type==gfx::LightType::Spot)
            optics.emit(light,pump?rf::mix(.16f,1.f,outdoor->fixtures):outdoor->fixtures,.68f);
        if (!near) return;
        const bool hotel=economyLamps &&
            std::binary_search(world.hotelEntranceLights.begin(),world.hotelEntranceLights.end(),id);
        if (!outdoor || pump || hotel || (!economyLamps && light.type==gfx::LightType::Spot))
            considerFixture(light,pump);
    });
    const float fixtureEdge=outdoor && fixtureCount>fixtureBudget?fixtures[fixtureBudget].distance:1.e6f;
    for (const auto& fixture:std::span(fixtures).first(std::min(fixtureCount,fixtureBudget))) {
        auto light=*fixture.light;
        light.intensity*=fixture.strength*smooth(0.f,8.f,fixtureEdge-fixture.distance);
        if (light.intensity<.001f) continue;
        if (outdoor) FixtureOptics::filter(light,fixture.distance,fixtureRange,economyLamps);
        light.castShadow=light.castShadow && !outdoor && settings.shadows!=gfx::Quality::Off;
        light.contactShadowReach=0.f;
        renderer_.light(light);
    }
    if (profiling) cityStreamingStats_.finishingMs=stageTime();
}

} // namespace relay
