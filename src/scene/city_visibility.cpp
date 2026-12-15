#include "scene.hpp"
#include "city_shadows.hpp"
#include "view_bounds.hpp"
#include "draw_helpers.hpp"
#include "industrial_smoke.hpp"
#include "street_lighting.hpp"
#include "wet_reflections.hpp"
#include "window_light.hpp"

#include <algorithm>
#include <frontier/detail/light_bounds.hpp>
#include <limits>

namespace relay {

using namespace scene_detail;

void WorldArt::indexBatches() {
    facadeVisibility.build(unsigned(opaqueFacades.size()),[&](unsigned index) {
        const auto& face=opaqueFacades[index];
        const float radius=(rf::length(face.horizontal)+rf::length(face.vertical))*.5f;
        return rf::VisibilityBounds{face.corner+(face.horizontal+face.vertical)*.5f,{radius,radius,radius}};
    });
    lampVisibility.build(unsigned(streetLights.size()),[&](unsigned index) {
        return streetLampBounds(lights[streetLights[index]]);
    });
    motorwayLampVisibility.build(unsigned(motorwayLamps.size()),[&](unsigned index) {
        return motorwayLampBounds(motorwayLamps[index]);
    });
    walkwayLightVisibility.build(unsigned(walkwayLights.size()),[&](unsigned index) {
        return streetLampBounds(lights[walkwayLights[index]]);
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
    fixtureLights.reserve(lights.size()-std::min(lights.size(),streetLights.size()+walkwayLights.size()));
    auto lamp=streetLights.begin();
    auto walkway=walkwayLights.begin();
    for (unsigned index=0;index<lights.size();++index) {
        if (lamp!=streetLights.end() && *lamp==index) ++lamp;
        else if (walkway!=walkwayLights.end() && *walkway==index) ++walkway;
        else fixtureLights.push_back(index);
    }
    fixtureVisibility.build(unsigned(fixtureLights.size()),[&](unsigned index) {
        const auto& light=lights[fixtureLights[index]];
        return rf::VisibilityBounds{light.position,{light.radius,light.radius,light.radius}};
    });
    visibility.clear();
    visibilityRoots.clear();
    planarWaterBatches.clear();
    for (auto& prop:roadsideSigns) prop.firstBatch=~0u;
    indexedBatches_=0;
    indexNewBatches();
}

void WorldArt::indexNewBatches() {
    const unsigned batchEnd=unsigned(batches.size());
    if (indexedBatches_==batchEnd) return;
    const auto construct=[&](auto&& build,unsigned begin,unsigned end)->unsigned {
        V3 lo=batches[begin].center-batches[begin].halfExtent;
        V3 hi=batches[begin].center+batches[begin].halfExtent;
        bool casts=false,reflects=false,hasBuildings=false;
        for (unsigned i=begin;i<end;++i) {
            const auto& item=batches[i];
            const V3 a=item.center-item.halfExtent,b=item.center+item.halfExtent;
            lo={std::min(lo.x,a.x),std::min(lo.y,a.y),std::min(lo.z,a.z)};
            hi={std::max(hi.x,b.x),std::max(hi.y,b.y),std::max(hi.z,b.z)};
            hasBuildings|=buildingLayer(item.layer);
            if (opaquePass(item.material)) {
                casts|=item.material.castShadow;
                reflects|=reflectionLayer(item.layer);
            }
        }
        const unsigned id=unsigned(visibility.size());
        visibility.push_back({(lo+hi)*.5f,(hi-lo)*.5f,begin,end,0,0,casts,reflects,hasBuildings});
        if (end-begin>8) {
            const unsigned middle=begin+(end-begin)/2;
            const float V3::*axis=hi.x-lo.x>hi.z-lo.z?&V3::x:&V3::z;
            std::nth_element(batches.begin()+begin,batches.begin()+middle,batches.begin()+end,
                [axis](const StaticBatch& a,const StaticBatch& b){return a.center.*axis<b.center.*axis;});
            visibility[id].left=build(build,begin,middle);
            visibility[id].right=build(build,middle,end);
        }
        return id;
    };
    // Keep published batches in place so their render IDs and detail selection persist.
    visibilityRoots.push_back(construct(construct,indexedBatches_,batchEnd));
    const auto collect=[](auto& textures,gfx::TextureId texture) {
        if (texture.value && std::ranges::find(textures,texture)==textures.end()) textures.push_back(texture);
    };
    for (unsigned i=indexedBatches_;i<batchEnd;++i) {
        auto& batch=batches[i];
        if (batch.buildingLod!=~0u && batch.layer!=SceneryLayer::Skyline) {
            auto& tile=buildingLods[batch.buildingLod];
            collect(tile.colorTextures,batch.material.albedoTexture);
            collect(tile.colorTextures,batch.material.emissiveTexture);
            collect(tile.surfaceTextures,batch.material.normalTexture);
            collect(tile.surfaceTextures,batch.material.ormTexture);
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

void Scene::primeCityView(const gfx::Camera& camera) {
    if (!cityViewNeedsPrime_) return;
    cityViewNeedsPrime_=false;
    constexpr float reach=94.f;
    constexpr unsigned maxMeshes=96;
    const ViewBounds view(camera,aspect_);
    struct NearbyMesh { float distanceSquared; gfx::MeshId mesh; };
    std::array<NearbyMesh,maxMeshes> nearest{};
    unsigned count=0;
    const auto visit=[&](auto&& self,unsigned index)->void {
        const auto& node=city_->visibility[index];
        const float distance=boundsDistanceSquared(camera.position,node.center,node.halfExtent);
        if (distance>=reach*reach || (count==nearest.size() && distance>=nearest.back().distanceSquared)) return;
        if (node.left) {
            self(self,node.left);
            self(self,node.right);
            return;
        }
        for (unsigned i=node.begin;i<node.end;++i) {
            const auto& batch=city_->batches[i];
            if (!batch.streamed || batch.coarse.value || !structuralLayer(batch.layer)) continue;
            const float distanceSquared=boundsDistanceSquared(camera.position,batch.center,batch.halfExtent);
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

void traceRoadAhead(std::span<V3> output,V3 car,V3 heading,float reach,const Navigation* navigation) {
    output.front()=car;
    const auto sample=[&](auto&& pointAt) {
        for (std::size_t i=1;i<output.size();++i)
            output[i]=pointAt(reach*float(i)/float(output.size()-1u));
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
            const auto& section=layout.highway().sections()[deck->section];
            sample([&](float travel) {
                const float along=deck->distance+std::copysign(travel,direction);
                const float station=section.station(along);
                const auto point=section.at(station).at(deck->offset);
                if (section.ring() || along==station) return point;
                const auto tangent=planar(section.at(station+2.f).center-section.at(station-2.f).center);
                return point+rf::normalized(tangent)*(along-station);
            });
            return;
        }
    }
    const auto pavement=layout.paving(car.x,car.z);
    if (const auto* road=pavement.street;road && pavement.road<1.6f && std::abs(car.y-pavement.elevation)<2.6f) {
        const auto where=road->project(car);
        const float direction=rf::dot(rf::normalized(planar(road->tangent(where.along))),heading);
        if (std::abs(direction)>.65f) {
            sample([&](float travel) {
                const float along=where.along+std::copysign(travel,direction);
                const float station=std::clamp(along,0.f,road->length);
                auto point=road->at(station,where.offset);
                return point+rf::normalized(planar(road->tangent(station)))*(along-station);
            });
            return;
        }
    }
    sample([&](float travel) { return car+heading*travel; });
}

struct ForecastSegment {
    V3 origin, direction;
    float start, length;
};

std::span<const ForecastSegment> forecastSegments(std::span<const V3> points,std::span<ForecastSegment> segments) {
    std::size_t count=0;
    float start=0.f;
    for (std::size_t i=1;i<points.size();++i) {
        const auto offset=planar(points[i]-points[i-1u]);
        const float length=rf::length(offset);
        if (length<.1f) continue;
        segments[count++]={points[i-1u],offset/length,start,length};
        start+=length;
    }
    return segments.first(count);
}

// Clip against the expanded tile bounds, including wide objects intersecting a road along one edge.
std::optional<float> forecastArrival(std::span<const ForecastSegment> path,V3 center,V3 half,
                                     float corridor,float minimumLead) {
    for (const auto& segment:path) {
        float first=std::max(0.f,minimumLead-segment.start),last=segment.length;
        if (first>last) continue;
        const auto clip=[&](float delta,float direction,float extent) {
            const float reach=extent+corridor;
            if (std::abs(direction)<1.e-5f) return std::abs(delta)<=reach;
            const float a=(delta-reach)/direction,b=(delta+reach)/direction;
            first=std::max(first,std::min(a,b));
            last=std::min(last,std::max(a,b));
            return first<=last;
        };
        if (clip(center.x-segment.origin.x,segment.direction.x,half.x) &&
            clip(center.z-segment.origin.z,segment.direction.z,half.z)) return segment.start+first;
    }
    return {};
}
} // namespace

void Scene::forecastRoadAhead(V3 car,V3 velocity,float dt,const Navigation* navigation) {
    const auto horizontalVelocity=planar(velocity);
    const float speed=rf::length(horizontalVelocity);
    auto& forecast=roadReadAhead_;
    if (!city_ || speed<2.f) {
        forecast.speed=0.f;
        forecast.delay=0.f;
        forecast.meshCount=0;
        return;
    }
    const auto heading=horizontalVelocity/speed;
    const auto revision=navigation?navigation->revision():0u;
    forecast.delay-=std::clamp(dt,0.f,.10f);
    if (forecast.delay<=0.f || revision!=forecast.routeRevision ||
        rf::flatDistance(forecast.points.front(),car)>16.f ||
        rf::dot(forecast.heading,heading)<.96f || std::abs(forecast.speed-speed)>12.f) {
        forecast.heading=heading;
        forecast.speed=speed;
        forecast.routeRevision=revision;
        forecast.delay=.16f;
        forecast.meshCount=0;
        traceRoadAhead(forecast.points,car,heading,std::clamp(speed*4.25f+46.f,72.f,435.f),navigation);
        std::array<ForecastSegment,RoadReadAhead::sampleCount-1u> segments{};
        const auto path=forecastSegments(forecast.points,segments);
        const float corridor=std::clamp(34.f+speed*.22f,36.f,53.f);
        const float lead=std::min(speed*.4f+14.f,48.f);
        const auto visit=[&](auto&& self,unsigned index)->void {
            const auto& node=city_->visibility[index];
            const auto arrival=forecastArrival(path,node.center,node.halfExtent,corridor,lead);
            if (!arrival || (forecast.meshCount==forecast.meshes.size() &&
                *arrival>forecast.meshes.back().arrival)) return;
            if (node.left) {
                self(self,node.left);
                self(self,node.right);
                return;
            }
            for (unsigned i=node.begin;i<node.end;++i) {
                const auto& part=city_->batches[i];
                // Building tiles request their structural meshes as one group below.
                if (!part.streamed || (part.layer==SceneryLayer::Buildings && part.buildingLod!=~0u) ||
                    (part.terrainFallbackTile && city_->fineTerrainTiles[part.terrainFallbackTile-1u]))
                    continue;
                const bool structure=structuralLayer(part.layer) && !part.coarse.value;
                const bool terrain=part.layer==SceneryLayer::Main && part.coarse.value && options_.terrainDetail;
                const bool architecture=(part.layer==SceneryLayer::ArchitectureDetail && options_.materialDetail) ||
                    (part.layer==SceneryLayer::CloseDetail && options_.materialDetail>=2u);
                if (!structure && !terrain && !architecture) continue;
                const auto first=forecastArrival(path,part.center,part.halfExtent,corridor,lead);
                if (!first) continue;
                const float cost=*first+rf::flatDistance(car,part.center)*.20f+(structure?0.f:17.f);
                const auto where=std::upper_bound(forecast.meshes.begin(),
                    forecast.meshes.begin()+forecast.meshCount,cost,
                    [](float value,const RoadReadAhead::MeshRequest& request) { return value<request.arrival; });
                if (where==forecast.meshes.end()) continue;
                if (forecast.meshCount<forecast.meshes.size()) ++forecast.meshCount;
                std::move_backward(where,forecast.meshes.begin()+forecast.meshCount-1u,
                                   forecast.meshes.begin()+forecast.meshCount);
                *where={i,cost};
            }
        };
        for (const auto root:city_->visibilityRoots) visit(visit,root);
    }
}
void Scene::drawWorld(WorldArt& world,const gfx::Camera& camera,float time,V3 reflectionAnchor,const OutdoorLight* outdoor) {
    const auto& settings=renderer_.settings().effective;
    const bool capturesReflectionViews=!renderer_.capabilities().nativeDirect3D12;
    const float limit=settings.viewDistance;
    const bool richMaterials=options_.materialDetail>=3;
    const float buildingLimit=outdoor?buildingViewDistance(limit,richMaterials):limit;
    const V3 eye=camera.position;
    const ViewBounds view(camera,aspect_);
    const int fullEdge=gfx::textureEdgeLimit(settings.textureQuality);
    const auto textureFrame=++worldTextureFrame_;
    const auto textureDemand=[&](gfx::TextureId texture)->WorldTextureDemand& {
        if (worldTextureDemands_.size()<=texture.value)
            worldTextureDemands_.resize(std::size_t(texture.value)+1u);
        return worldTextureDemands_[texture.value];
    };
    const auto requestTexture=[&](gfx::TextureId texture,int edge,float distance) {
        if (!texture.value) return;
        auto& current=textureDemand(texture);
        edge=std::min(edge,fullEdge);
        if (!current.edge) {
            if (!current.prefetchEdge) pendingWorldTextures_.push_back(texture);
            current.edge=edge;
            current.distance=distance;
        } else {
            current.edge=std::max(current.edge,edge);
            current.distance=std::min(current.distance,distance);
        }
    };
    const auto mipReady=[&](gfx::TextureId texture,int edge) {
        if (!texture.value) return true;
        auto& current=textureDemand(texture);
        if (current.inspectedFrame!=textureFrame) {
            const auto [width,height]=renderer_.textureDimensions(texture);
            current.residentEdge=std::max(width,height);
            // A resident atlas can be demoted when it goes unrequested.
            current.inspectedFrame=textureFrame;
        }
        return current.residentEdge>=edge || current.residentEdge==0;
    };
    const auto prefetchTexture=[&](gfx::TextureId texture,int edge,float rank,unsigned& slots,bool survey=false) {
        if (!texture.value) return;
        auto& current=textureDemand(texture);
        edge=std::min(edge,fullEdge);
        if (edge<=current.edge || edge<current.prefetchEdge) return;
        if (edge==current.prefetchEdge) {
            current.prefetchDistance=std::min(current.prefetchDistance,rank);
            return;
        }
        if (!slots && !current.prefetchEdge) return;
        if (survey && edge<=current.lastPreviewEdge && textureFrame-current.lastPreviewFrame<12u) return;
        // Already-resident speculative maps must not become unevictable when
        // a visible material needs the renderer's working set.
        if (mipReady(texture,edge)) return;
        if (!current.prefetchEdge) {
            --slots;
            if (!current.edge) pendingWorldTextures_.push_back(texture);
        }
        current.prefetchEdge=edge;
        current.prefetchDistance=rank;
        if (survey) {
            current.lastPreviewEdge=edge;
            current.lastPreviewFrame=textureFrame;
        }
    };
    if (outdoor) {
        const auto detailRanges=richMaterials?std::array{110.f,175.f,288.f,388.f}:
            std::array{110.f,164.f,234.f,295.f};
        const float detailDistance=std::min(limit,detailRanges[options_.geometry]);
        const int previewEdge=std::min(fullEdge,256);
        const bool prefetchFacades=options_.materialDetail>=2u && fullEdge>128;
        const float speed=roadReadAhead_.speed;
        const float lead=std::clamp(72.f+speed*2.35f,72.f,226.f);
        const float prepareDistance=std::min(buildingLimit,detailDistance+lead);
        const float routeCorridor=std::clamp(detailDistance*.43f,49.f,100.f);
        std::array<ForecastSegment,RoadReadAhead::sampleCount-1u> segments{};
        const auto route=speed>0.f?forecastSegments(roadReadAhead_.points,segments):
            std::span<const ForecastSegment>{};
        struct ApproachingTile { const BuildingLod* tile; float distance,rank; };
        std::array<ApproachingTile,10> approaching{};
        unsigned approachingCount=0;
        for (auto& tile:world.buildingLods) {
            const rf::VisibilityBounds bounds{tile.center,tile.halfExtent};
            const float distanceSquared=bounds.distanceSquared(eye);
            const float reach=detailDistance*(tile.detailed?1.13f:1.f);
            if (distanceSquared>=prepareDistance*prepareDistance) {
                tile.detailed=false;
                tile.detailHoldSeconds=0.f;
                continue;
            }
            const bool ahead=view.frustum.intersects(bounds);
            const bool wantsGeometry=distanceSquared<reach*reach &&
                (distanceSquared<95.f*95.f || ahead);
            // Hold an already detailed tile through a brief look away. Only
            // resident geometry within range is retained, and normal camera
            // culling still decides whether it needs any draw this frame.
            tile.detailHoldSeconds=wantsGeometry?.65f:std::max(0.f,tile.detailHoldSeconds-outdoor->deltaSeconds);
            const bool requestGeometry=wantsGeometry ||
                (tile.detailed && distanceSquared<reach*reach && tile.detailHoldSeconds>0.f);
            tile.detailed=requestGeometry;
            if (requestGeometry) {
                // Every finish has resident color and window emission. Swap in
                // the detailed geometry as soon as its meshes are ready and
                // refine the facade textures independently.
                const float distance=std::sqrt(distanceSquared);
                for (const auto mesh:tile.streamedMeshes) {
                    if (!renderer_.requestMesh(mesh,distance)) tile.detailed=false;
                }
            }
            if (tile.detailed) continue;
            const auto arrival=forecastArrival(route,tile.center,tile.halfExtent,routeCorridor,0.f);
            if (!ahead && !arrival) continue;
            const float distance=std::sqrt(distanceSquared);
            // A navigation turn can bring an off-axis tile into view before
            // the nearest tile down a straight sightline will need detail.
            const float untilDetail=std::max(0.f,distance-detailDistance);
            const float routeLead=arrival?std::max(0.f,*arrival-.48f*detailDistance):1.e6f;
            const float rank=std::min(ahead?untilDetail+22.f:1.e6f,routeLead)+.12f*distance;
            const auto where=std::upper_bound(approaching.begin(),approaching.begin()+approachingCount,
                rank,[](float value,const ApproachingTile& item) { return value<item.rank; });
            if (where==approaching.end()) continue;
            if (approachingCount<approaching.size()) ++approachingCount;
            std::move_backward(where,approaching.begin()+approachingCount-1u,approaching.begin()+approachingCount);
            *where={&tile,distance,rank};
        }
        // The two prediction passes together can add at most twelve missing meshes
        // and twenty-four texture hints. Keep normal render demand ahead of both.
        unsigned missingMeshes=0,meshChecks=0,facadeTextures=16;
        const float refinementLead=std::min(165.f,speed*2.7f);
        for (const auto& item:std::span(approaching).first(approachingCount)) {
            if (prefetchFacades) {
                const float predicted=std::max(0.f,item.distance-refinementLead);
                const int refinement=std::min(1024,buildingTextureEdge(predicted,fullEdge));
                const auto rank=detailDistance+24.f+item.rank;
                for (const auto color:item.tile->colorTextures)
                    prefetchTexture(color,mipReady(color,previewEdge)?refinement:previewEdge,rank,facadeTextures);
            }
            for (const auto mesh:item.tile->streamedMeshes) {
                if (missingMeshes>=8u || meshChecks>=40u) break;
                ++meshChecks;
                if (!renderer_.requestMesh(mesh,detailDistance+12.f+item.rank)) ++missingMeshes;
            }
        }
        if (prefetchFacades) for (const auto& item:std::span(approaching).first(approachingCount)) {
            if (!facadeTextures) break;
            const float predicted=std::max(0.f,item.distance-refinementLead);
            if (predicted>=detailDistance*.86f) continue;
            const int edge=richMaterials && predicted<165.f?512:256;
            for (const auto surface:item.tile->surfaceTextures)
                prefetchTexture(surface,edge,detailDistance+36.f+item.rank,facadeTextures);
        }
        unsigned roadMeshes=0,roadTextures=8;
        for (const auto& item:std::span(roadReadAhead_.meshes).first(roadReadAhead_.meshCount)) {
            const auto& part=world.batches[item.batch];
            if (part.terrainFallbackTile && world.fineTerrainTiles[part.terrainFallbackTile-1u]) continue;
            const float rank=detailDistance+32.f+item.arrival;
            if (roadMeshes<4u && !renderer_.requestMesh(part.mesh,rank)) ++roadMeshes;
            const int edge=item.arrival<std::clamp(speed*1.55f+25.f,64.f,150.f)?512:256;
            if (!part.facadeAtlas) prefetchTexture(part.material.albedoTexture,edge,rank,roadTextures);
            if (options_.materialDetail>=2u) {
                prefetchTexture(part.material.normalTexture,edge,rank+4.f,roadTextures);
                prefetchTexture(part.material.ormTexture,std::min(edge,256),rank+6.f,roadTextures);
            }
            if (roadMeshes==4u && !roadTextures) break;
        }
    }
    const auto* race=outdoor?outdoor->race:nullptr;
    const auto broken=[&](unsigned appearance) {
        const auto* prop=race && appearance!=~0u?race->roadsideProp(appearance):nullptr;
        return prop && prop->broken;
    };
    const auto brokenLight=[&](unsigned light) {
        return light<world.roadsideLightOwners.size() && broken(world.roadsideLightOwners[light]);
    };
    struct Local { const gfx::Light* light; float strength, distance; };
    const auto insert=[](auto& entries,unsigned& size,unsigned capacity,Local candidate) {
        const auto where=std::upper_bound(entries.begin(),entries.begin()+size,candidate.distance,
            [](float distance,const Local& local){return distance<local.distance;});
        if (where==entries.begin()+capacity) return;
        const unsigned next=std::min(capacity,size+1u);
        std::move_backward(where,entries.begin()+next-1u,entries.begin()+next);
        *where=candidate;
        size=next;
    };
    const auto addGlow=[&](V3 p,Color color,float radius,float strength,float distance,float reach=lightVisibility) {
        color.a=strength*(1.f-smooth(reach*(554.f/640.f),reach,distance));
        if (color.a<.004f) return;
        lightSprites_.push_back({p,{},color,radius,0.f,0.f,.10f,0.f,gfx::ParticleStyle::Light,{}});
    };
    const bool economyLamps=outdoor && options_.localLights<=1;
    const bool lampShadows=outdoor && capturesReflectionViews && options_.localLights>=3 &&
        settings.shadows>=gfx::Quality::Medium;
    std::array<std::pair<V3,float>,2> shadowInfluences{};
    unsigned shadowCount=0;
    if (outdoor) {
        lightSprites_.clear();
        const auto tier=options_.localLights;
        unsigned budget=std::array{4u,7u,18u,26u}[tier];
        const float reach=std::array{112.f,138.f,155.f,192.f}[tier];
        const float extendedReach=std::array{290.f,345.f,410.f,480.f}[tier];
        const unsigned farSlots=std::array{2u,3u,4u,6u}[tier];
        const float lampStrength=outdoor->streetLamps;
        // Pedestrian and heritage fixtures share the street-light budget. Their small
        // emitters do not need additional dynamic shadow maps or local contact shadows.
        const auto submitAccent=[&](std::span<const Local> candidates,unsigned slots,float fade) {
            unsigned submitted=0;
            const float edge=candidates.size()>slots?candidates[slots].distance:1.e6f;
            for (const auto& candidate:candidates.first(std::min(candidates.size(),std::size_t(slots)))) {
                auto light=*candidate.light;
                light.intensity*=candidate.strength*smooth(0.f,fade,edge-candidate.distance);
                if (light.intensity<.001f) continue;
                light.castShadow=false;
                light.contactShadowReach=0.f;
                if (economyLamps) {
                    light.sourceSpan={};
                    light.sourceCrossSpan={};
                    light.fogScattering=0.f;
                }
                renderer_.light(light);
                ++submitted;
            }
            return submitted;
        };
        const float monumentPower=1.f-smooth(-.11f,.095f,outdoor->sunDirection.y);
        if (monumentPower>0.f) {
            // Silhouette lights keep their slots as the camera passes the smaller architectural accents.
            constexpr unsigned keySlots=2u;
            const unsigned accentSlots=std::array{0u,0u,2u,4u}[tier];
            const float distanceLimit=std::array{112.f,112.f,148.f,178.f}[tier];
            const float detailLimit=tier==3u?94.f:72.f;
            std::array<Local,keySlots+1u> keys{};
            std::array<Local,5u> accents{};
            unsigned keyCount=0,accentCount=0;
            const auto visible=[&](const rf::VisibilityBounds& bounds) {
                return bounds.distanceSquared(eye)<distanceLimit*distanceLimit && view.frustum.intersects(bounds);
            };
            world.monumentLightVisibility.query(visible,[&](unsigned index,const rf::VisibilityBounds& bounds) {
                if (!visible(bounds)) return;
                const auto& fixture=world.monumentSpots[index];
                if (fixture.accent && !accentSlots) return;
                const auto& spot=fixture.light;
                const float distance=rf::distance(eye,spot.position);
                const float spotReach=fixture.accent?detailLimit:distanceLimit;
                const float strength=monumentPower*(1.f-smooth(spotReach*.74f,spotReach,distance));
                if (strength<=0.f) return;
                if (fixture.accent) insert(accents,accentCount,accentSlots+1u,{&spot,strength,distance});
                else insert(keys,keyCount,keySlots+1u,{&spot,strength,distance});
            });
            budget-=submitAccent(std::span(keys).first(keyCount),keySlots,5.f);
            budget-=submitAccent(std::span(accents).first(accentCount),accentSlots,4.f);
        }
        if (lampStrength>0.f) {
            const unsigned slots=std::array{1u,2u,5u,7u}[tier];
            const float walkReach=std::array{36.f,44.f,54.f,64.f}[tier];
            constexpr float glowRange=255.f;
            std::array<Local,8> paths{};
            unsigned count=0;
            const auto visible=[&](const rf::VisibilityBounds& bounds) {
                return lightBoundsDistanceSquared(eye,bounds)<glowRange*glowRange && view.frustum.intersects(bounds);
            };
            world.walkwayLightVisibility.query(visible,[&](unsigned index,const rf::VisibilityBounds& bounds) {
                const auto source=world.walkwayLights[index];
                if (!visible(bounds) || brokenLight(source)) return;
                const auto& light=world.lights[source];
                const float distance=std::sqrt(lightDistanceSquared(eye,light.position));
                if (distance<walkReach) {
                    const float strength=lampStrength*(1.f-smooth(walkReach*.72f,walkReach,distance));
                    insert(paths,count,slots+1u,{&light,strength,distance});
                }
                if (distance<glowRange && view.frustum.intersects({light.position,{.45f,.45f,.45f}})) {
                    const float glow=.38f*smooth(5.f,32.f,distance)*(1.f-smooth(185.f,glowRange,distance));
                    addGlow(light.position,colored(light.color,3.5f),.19f,lampStrength*glow,distance,glowRange);
                }
            });
            budget-=submitAccent(std::span(paths).first(count),slots,7.f);
        }
        drawMotorwayLights(renderer_,world,view,race,tier,lampStrength);
        std::array<Local,27> lamps{};
        std::array<Local,7> farLamps{};
        unsigned lampCount=0,farCount=0;
        // The indexed bounds include the road footprint. A mast can be above the image while
        // its light is still visible on the road. Range selection uses the camera's XZ plane.
        const auto lampInView=[&](const rf::VisibilityBounds& bounds) {
            return lightBoundsDistanceSquared(eye,bounds)<streetLampVisibility*streetLampVisibility &&
                view.frustum.intersects(bounds);
        };
        const auto addLamp=[&](unsigned index,const rf::VisibilityBounds& bounds) {
            const auto lightIndex=world.streetLights[index];
            if (!lampInView(bounds) || brokenLight(lightIndex)) return;
            const auto& light=world.lights[lightIndex];
            const float distance=std::sqrt(lightDistanceSquared(eye,light.position));
            if (distance<extendedReach) {
                const float power=lampStrength*(1.f-smooth(extendedReach*.78f,extendedReach,distance));
                if (distance<reach) insert(lamps,lampCount,budget+1u,{&light,power,distance});
                else if (farSlots)
                    insert(farLamps,farCount,farSlots+1u,{&light,power,distance});
            }
            if (distance>=streetLampVisibility || !view.frustum.intersects({light.position,{1.f,1.f,1.f}})) return;
            const float strength=.19f+.81f*smooth(9.f,85.f,distance);
            const float size=rf::mix(.29f,.84f,smooth(465.f,streetLampVisibility,distance));
            const float attenuation=rf::mix(1.f,.65f,smooth(465.f,streetLampVisibility,distance));
            addGlow(light.position+V3{0,-.055f,0},colored(light.color,4.8f),size,lampStrength*strength*attenuation,
                distance,streetLampVisibility);
        };
        if (lampStrength>0.f) world.lampVisibility.query(lampInView,addLamp);
        // The extra candidate defines the fade before a lamp leaves the lighting budget.
        const float capacityEdge=lampCount>budget?lamps[budget].distance:1.e6f;
        const auto selected=std::span(lamps).first(std::min(lampCount,budget));
        float shadowEdge=48.f;
        if (lampShadows) {
            unsigned count=0;
            for (const auto& local:selected) {
                if (local.distance>=48.f) break;
                if (local.light->castShadow && ++count==3u) {
                    shadowEdge=local.distance;
                    break;
                }
            }
        }
        for (const auto& local:selected) {
            auto light=*local.light;
            light.intensity*=local.strength*smooth(0.f,14.f,capacityEdge-local.distance);
            if (light.intensity<.001f) continue;
            const float shadow=(1.f-smooth(20.f,42.f,local.distance))*smooth(0.f,10.f,shadowEdge-local.distance);
            light.castShadow=lampShadows && light.castShadow && shadowCount<shadowInfluences.size() && shadow>.001f;
            light.shadowStrength=light.castShadow?shadow:0.f;
            if (light.castShadow)
                shadowInfluences[shadowCount++]=gfx::detail::spotInfluence(light.position,light.direction,light.radius,
                    light.outerCone);
            light.contactShadowReach=0.f;
            const float detail=1.f-smooth(reach*.37f,reach*.92f,local.distance);
            light.sourceSpan=light.sourceSpan*detail;
            light.sourceCrossSpan=light.sourceCrossSpan*detail;
            light.fogScattering*=detail;
            if (economyLamps) {
                light.intensity*=rf::mix(1.f,.70f,detail);
                const auto source=unsigned(local.light-world.lights.data());
                if (!std::ranges::binary_search(world.intersectionLamps,source,{},&IntersectionLamp::light))
                    light.radius=rf::mix(light.radius,std::min(light.radius,tier==0u?30.f:35.f),detail);
                light.fogScattering=0.f;
            }
            renderer_.light(light);
        }
        const float farEdge=farCount>farSlots?farLamps[farSlots].distance:extendedReach;
        for (const auto& candidate:std::span(farLamps).first(std::min(farSlots,farCount))) {
            auto light=*candidate.light;
            light.intensity*=candidate.strength*smooth(0.f,20.f,farEdge-candidate.distance);
            if (light.intensity<.001f) continue;
            light.castShadow=false;
            light.contactShadowReach=light.fogScattering=0.f;
            light.sourceSpan=light.sourceCrossSpan={};
            renderer_.light(light);
        }
    }
    // Keep resources warm past the screen edge. Geometry only needs to cover the viewport and TAA jitter.
    constexpr float jitterMargin=1.008f;
    const rf::CullingFrustum viewport(rf::cameraVisibilityMatrix(eye,view.forward,camera.fovDegrees,aspect_,
        camera.nearPlane,camera.farPlane>0.f?camera.farPlane:gfx::maximumViewDistance,jitterMargin));
    OcclusionGrid occlusion(view.matrix);
    if (outdoor && !settings.wireframe) world.facadeVisibility.query([&](const rf::VisibilityBounds& bounds) {
        const float reach=std::min(limit,190.f);
        return bounds.distanceSquared(eye)<reach*reach && view.frustum.intersects(bounds);
    },[&](unsigned index,const rf::VisibilityBounds& bounds) {
        const auto& face=world.opaqueFacades[index];
        // A detailed wall is not an occluder while its simpler skyline shell
        // is on screen. The two representations can have different outlines.
        if (face.buildingLod==~0u || world.buildingLods[face.buildingLod].detailed)
            occlusion.add(face,eye,limit,bounds.center,bounds.halfExtent.x);
    });
    const uint64_t id=outdoor?200000u:700000u;
    const auto street=streetReflections(options_,settings);
    const WetSurfaceFilm wet{outdoor?outdoor->weather.wetness:1.f,outdoor?outdoor->weather.rain:0.f};
    const float swell=outdoor?std::clamp(.56f+rf::length(outdoor->weather.wind)*.088f,.61f,1.25f):0.f;
    const float displayOutput=outdoor?rf::mix(.43f,1.16f,smooth(-.025f,.465f,outdoor->sunDirection.y)):1.f;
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
                                    bool building,bool acceptsLocal=true) {
        // Keep a pole's casters in its own world-space influence as the camera passes.
        if (acceptsLocal) for (const auto& [center,radius]:std::span(shadowInfluences).first(shadowCount))
            if (bounds.distanceSquared(center)<=radius*radius) return true;
        if (!sunShadows || ((!building || !shadowView) &&
            eyeDistanceSquared>=neighborhoodCasterRange*neighborhoodCasterRange)) return false;
        if (shadowView) return shadowView->intersects(bounds);
        // A caster can sit outside the camera and still darken the street in front of it.
        const float drop=std::max(0.f,bounds.center.y+bounds.halfExtent.y-reflectionAnchor.y+24.f);
        const V3 travel=sun*(-std::min(limit,drop/std::max(.02f,sun.y)));
        const V3 sweep{std::abs(travel.x)*.5f,std::abs(travel.y)*.5f,std::abs(travel.z)*.5f};
        return view.frustum.intersects({bounds.center+travel*.5f,bounds.halfExtent+sweep});
    };
    std::optional<ViewBounds> mirror;
    if (outdoor && outdoor->planarWater) {
        auto reflected=camera;
        reflected.position.y=2.f*CityLayout::waterLevel-eye.y;
        reflected.direction.y=-reflected.direction.y;
        mirror.emplace(reflected,aspect_);
    }
    const auto inReflection=[&](const rf::VisibilityBounds& bounds,float range,float squared) {
        if (mirror && squared<95.f*95.f && bounds.center.y+bounds.halfExtent.y>=CityLayout::waterLevel-.08f &&
            mirror->frustum.intersects(bounds)) return true;
        for (const auto* probe:active) if (probe) {
            const float reach=std::min({range,72.f,probe->halfExtent.x*.65f});
            if (bounds.distanceSquared(probe->position)<reach*reach) return true;
        }
        return false;
    };
    const float closeDetailRange=std::array{0.f,32.f,56.f,86.f}[std::min(options_.materialDetail,3u)];
    constexpr V3 boundsPadding{.14f,.10f,.14f};
    constexpr int outside=rf::CullingFrustum::outside;
    struct CameraMasks { int viewport,guard; };
    const auto clipCamera=[&](const rf::VisibilityBounds& bounds,CameraMasks masks) {
        masks.viewport=viewport.clip(bounds,masks.viewport);
        if (masks.viewport==0) masks.guard=0;
        else if (masks.viewport==outside) masks.guard=view.frustum.clip(bounds,masks.guard);
        if ((masks.viewport!=outside || masks.guard!=outside) && occlusion.hides(bounds))
            return CameraMasks{outside,outside};
        return masks;
    };
    const float skylineWindowLight=outdoor?1.f-smooth(-.015f,.37f,outdoor->sunDirection.y):0.f;
    const float signPower=outdoor?1.f-smooth(-.054f,.105f,outdoor->sunDirection.y):0.f;
    const auto submitBatch=[&](unsigned i,CameraMasks masks,bool shadow,bool reflection,
                              const Mat4* relocation=nullptr,const RoadsideSign* displaced=nullptr) {
        auto& batch=world.batches[i];
        const bool skyline=batch.layer==SceneryLayer::Skyline;
        if (outdoor && batch.buildingLod!=~0u) {
            if (skyline==world.buildingLods[batch.buildingLod].detailed) return;
        }
        if (!displaced && broken(batch.roadsideSign)) return;
        if (displaced && displaced->kind==RoadsideKind::BusShelter && batch.material.glassIOR>0.f) return;
        if (batch.terrainFallbackTile && world.fineTerrainTiles[batch.terrainFallbackTile-1u]) return;
        if (batch.layer==SceneryLayer::SurfaceDetail && !options_.decals) return;
        if (batch.reflection==ReflectiveSurface::Pools && wet.pools<=0.f) return;
        const bool vegetation=batch.layer==SceneryLayer::VegetationDetail;
        if (vegetation && options_.clutter<2u) return;
        const bool building=buildingLayer(batch.layer);
        const bool buildingSurface=outdoor && !skyline && (building || batch.buildingLod!=~0u ||
            batch.layer==SceneryLayer::ArchitectureDetail || batch.layer==SceneryLayer::CloseDetail);
        const float layerLimit=building?buildingLimit:limit;
        const float range=batch.layer==SceneryLayer::Clutter?std::min(limit,clutterRange):
            batch.layer==SceneryLayer::CloseDetail?std::min(limit,closeDetailRange):
            vegetation?std::min(clutterRange,batch.detailRange*(options_.clutter==3u?1.f:.74f)):
            batch.detailRange>0.f?std::min(layerLimit,batch.detailRange):layerLimit;
        if (range<=0.f) return;
        const float radius=relocation?rf::length(batch.halfExtent):0.f;
        const auto extent=relocation?V3{radius,radius,radius}:batch.halfExtent;
        const auto center=relocation?rf::transformPoint(*relocation,batch.center):batch.center;
        const rf::VisibilityBounds bounds{center,extent+boundsPadding};
        const float squared=bounds.distanceSquared(eye);
        const float surfaceSquared=buildingSurface?buildingStreetDistanceSquared(eye,bounds):squared;
        const float rangeSquared=buildingSurface && batch.detailRange>0.f && !relocation?surfaceSquared:squared;
        masks=rangeSquared<range*range?clipCamera(bounds,masks):CameraMasks{outside,outside};
        const bool inView=masks.viewport!=outside;
        const bool inGuard=inView || masks.guard!=outside;
        const bool solid=opaquePass(batch.material);
        const bool nearbyCaster=!inView && shadow && solid && batch.material.castShadow &&
            nearShadowCaster(bounds,squared,building,batch.material.castLocalShadow);
        const bool inProbe=!inView && reflection && solid && reflectionLayer(batch.layer) &&
            inReflection(bounds,range,squared);
        if (!inGuard && !nearbyCaster && !inProbe) return;
        const float distance=std::sqrt(squared);
        const float surfaceDistance=surfaceSquared==squared?distance:std::sqrt(surfaceSquared);
        const float fine=batch.fineRange>0.f?batch.fineRange:terrainRange;
        if (batch.coarse.value) batch.fineSelected=fine>0.f && distance<fine*(batch.fineSelected?1.10f:1.f);
        const bool wantDetail=!batch.coarse.value || batch.fineSelected;
        const bool tileMeshReady=outdoor && batch.buildingLod!=~0u && batch.layer==SceneryLayer::Buildings;
        const bool resident=wantDetail && (!batch.streamed || tileMeshReady || renderer_.requestMesh(batch.mesh,
            distance+(inView?0.f:nearbyCaster?12.f:28.f)));
        const auto mesh=resident?batch.mesh:batch.coarse;
        if (!mesh.value) return;
        const int textureEdge=batch.ledDisplay?(distance<53.f?(richMaterials?fullEdge:1024):512):
            buildingSurface?buildingTextureEdge(surfaceDistance,fullEdge):
            distance<18.f && richMaterials?fullEdge:
            distance<26.f?1024:distance<68.f?512:distance<135.f?256:128;
        const float textureDistance=(buildingSurface?rf::mix(surfaceDistance,distance,.28f):
            distance*(batch.ledDisplay?.62f:1.f))+(inView?0.f:55.f);
        const auto submit=[&](const gfx::Material& material) {
            auto transform=batch.model;
            if (relocation) transform=*relocation*transform.value_or(Mat4::identity());
            gfx::Draw draw{mesh,{},material,id+i,transform,inView || inProbe};
            draw.drawInCamera=inView;
            draw.staticTransform=relocation==nullptr;
            if (building && outdoor) draw.viewDistanceOverride=range;
            renderer_.submit(draw);
        };
        const auto windowLight=[&] {
            // Use one point for the detailed and skyline meshes of a tile so
            // switching detail does not change its distance attenuation.
            const auto location=batch.buildingLod==~0u?center:world.buildingLods[batch.buildingLod].center;
            const auto offset=location-eye;
            return windowLightFalloff(rf::dot(offset,offset));
        };
        if (!inView && !inProbe) {
            const auto& source=batch.material;
            if (!nearbyCaster) return;

            // Shadow draws only need the silhouette and displacement. The canonical material also
            // lets equal meshes share a shadow draw even when their full PBR finishes differ.
            gfx::Material depth;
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
            submit(depth);
            return;
        }
        if (skyline) {
            auto material=batch.material;
            material.emissive=colored(material.emissive,skylineWindowLight*windowLight());
            if (skylineWindowLight<=0.f) material.emissiveTexture={};
            submit(material);
            return;
        }
        const float finishDistance=buildingSurface?surfaceDistance:distance;
        const float finishRange=buildingSurface && options_.materialDetail>=2u?materialRange*1.34f:materialRange;
        const float materialFade=finishRange>0.f?1.f-smooth(finishRange*.84f,finishRange,finishDistance):0.f;
        const bool detailedMaterial=materialFade>0.f;
        const int colorEdge=inView?textureEdge:std::min(textureEdge,256);
        const int surfaceEdge=inView?textureEdge:std::min(textureEdge,128);
        const auto& source=batch.material;
        requestTexture(source.albedoTexture,colorEdge,textureDistance);
        if (detailedMaterial) requestTexture(source.normalTexture,surfaceEdge,textureDistance+3.f);
        const int ormLimit=buildingSurface?surfaceEdge:richMaterials && inView && distance<22.f &&
            batch.reflection==ReflectiveSurface::Asphalt?2048:
            richMaterials && inView && distance<48.f?1024:512;
        requestTexture(source.ormTexture,std::min(surfaceEdge,ormLimit),textureDistance+6.f);
        requestTexture(source.emissiveTexture,colorEdge,textureDistance+3.f);
        auto material=batch.material;
        if (displaced) {
            material.emissive={0,0,0,1};
            material.emissiveTexture={};
        } else if (batch.ledDisplay)
            material.emissive=colored(material.emissive,displayOutput);
        else if (batch.highwayPanel)
            material.emissive={.21f*signPower,.21f*signPower,.21f*signPower,1.f};
        else if (outdoor && batch.fixture)
            material.emissive=colored(material.emissive,batch.lampDiffuser?outdoor->streetLamps:outdoor->fixtures);
        if (outdoor && batch.windowEmission)
            material.emissive=colored(material.emissive,windowLight());
        if (batch.reflection==ReflectiveSurface::Asphalt && outdoor) {
            wet.coatAsphalt(material,street,options_.materialDetail<3?0.f:1.f-smooth(15.f,28.f,distance),distance);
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
        if (capturesReflectionViews && outdoor && outdoor->planarWater && batch.reflection==ReflectiveSurface::Waterway &&
            std::abs(batch.center.y-CityLayout::waterLevel)<.18f)
            material.planarReflection=true;
        material.interiorDepthMetres*=options_.materialDetail<2?0.f:1.f-smooth(78.f,92.f,finishDistance);
        const float microReach=buildingSurface?microRange*1.45f:microRange;
        const float surfaceFade=microReach>0.f?1.f-smooth(microReach*.72f,microReach,finishDistance):0.f;
        // Metre-scale colour survives after the fine pores and grain stop resolving.
        if (material.macroVariation>0.f) {
            const float macroRange=2.8f*microRange;
            material.macroVariation*=macroRange>0.f?1.f-smooth(macroRange*.70f,macroRange,finishDistance):0.f;
        }
        if (surfaceFade==0.f) material.detail={};
        else {
            material.detail.color*=surfaceFade;
            material.detail.relief*=surfaceFade;
            material.detail.roughness*=surfaceFade;
        }
        material.normalScale*=materialFade;
        if (!detailedMaterial) {
            material.surface=gfx::SurfaceKind::Textured;
            material.normalTexture={};
        }
        if (material.glassThickness>0.f) material.glassThickness*=1.f-smooth(18.f,26.f,distance);
        if (outdoor && material.waterMotion!=gfx::WaterMotion::Still) {
            material.waveStrength=material.waterMotion==gfx::WaterMotion::Swell?swell:wet.rippleStrength(distance);
        }
        submit(material);
    };
    constexpr int allPlanes=rf::CullingFrustum::allPlanes;
    if (!world.visibility.empty()) {
        const auto visit=[&](auto&& node,unsigned index,CameraMasks masks,bool shadow,bool reflection)->void {
            const auto& item=world.visibility[index];
            const rf::VisibilityBounds bounds{item.center,item.halfExtent+boundsPadding};
            const float squared=bounds.distanceSquared(eye);
            const float nodeRange=item.hasBuildings?buildingLimit:limit;
            masks=squared<nodeRange*nodeRange?clipCamera(bounds,masks):CameraMasks{outside,outside};
            shadow=shadow && item.casts && nearShadowCaster(bounds,squared,item.hasBuildings);
            reflection=reflection && item.reflects && inReflection(bounds,limit,squared);
            if (masks.viewport==outside && masks.guard==outside && !shadow && !reflection) return;
            if (item.left) {
                node(node,item.left,masks,shadow,reflection);
                node(node,item.right,masks,shadow,reflection);
            } else for (unsigned i=item.begin;i<item.end;++i) submitBatch(i,masks,shadow,reflection);
        };
        for (const auto root:world.visibilityRoots)
            visit(visit,root,{allPlanes,allPlanes},sunShadows || shadowCount>0,mirror || active.front());
    }
    if (race) {
        const auto props=race->roadsideSigns();
        for (const auto index:race->fallenRoadsideSigns()) {
            const auto& prop=props[index];
            if (prop.appearance>=world.roadsideSigns.size()) continue;
            const auto& art=world.roadsideSigns[prop.appearance];
            const auto state=race->roadsideState(prop,outdoor->alpha);
            const auto movement=rf::compose(state.position,state.rotation)*rf::inverse(objectBasis(art.position,art.yaw));
            for (auto batch=art.firstBatch;batch!=~0u;batch=world.batches[batch].nextRoadsideBatch)
                submitBatch(batch,{allPlanes,allPlanes},sunShadows || shadowCount>0,mirror || active.front(),
                    &movement,&prop);
        }
    }
    if (outdoor && cityStreamGuard_ && !world.visibilityRoots.empty()) {
        constexpr auto& ranges=cityTextureBands;
        constexpr std::array nodesPerBand{144u,112u,96u,96u};
        constexpr std::array texturesPerBand{5u,4u,3u,3u};
        const auto& guard=*cityStreamGuard_;
        auto& scan=cityTextureScan_;
        if (scan.world!=&world || rf::length(eye-scan.position)>96.f ||
            rf::dot(scan.direction,view.forward)<.9659f) {
            for (auto& cursor:scan.bands) {
                cursor.pending.clear();
                cursor.nextRoot=0;
                cursor.nextBatch=cursor.endBatch=0;
            }
            scan.world=&world;
            scan.position=eye;
            scan.direction=view.forward;
        }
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
            unsigned slots=texturesPerBand[band];
            const auto queue=[&](const gfx::Material& material,int colorEdge,int surfaceEdge,float rank) {
                prefetchTexture(material.albedoTexture,colorEdge,rank,slots,true);
                prefetchTexture(material.emissiveTexture,colorEdge,rank+4.f,slots,true);
                if (surfaceEdge && options_.materialDetail>=2u) {
                    prefetchTexture(material.normalTexture,surfaceEdge,rank+7.f,slots,true);
                    prefetchTexture(material.ormTexture,surfaceEdge,rank+10.f,slots,true);
                }
            };
            const auto consider=[&](const StaticBatch& batch) {
                if (buildingsOnly && batch.layer!=SceneryLayer::Buildings) return;
                if (batch.terrainFallbackTile && world.fineTerrainTiles[batch.terrainFallbackTile-1u]) return;
                if ((batch.layer==SceneryLayer::SurfaceDetail && !options_.decals) ||
                    (batch.layer==SceneryLayer::VegetationDetail && options_.clutter<2u) ||
                    (batch.layer==SceneryLayer::CloseDetail && !options_.materialDetail)) return;
                const rf::VisibilityBounds part{batch.center,batch.halfExtent};
                const float squared=part.distanceSquared(eye);
                const float detailReach=batch.detailRange>0.f?std::min(range,batch.detailRange+96.f):range;
                if (squared<inner*inner || squared>detailReach*detailReach || !guard.intersects(part)) return;
                const bool ahead=viewport.intersects(part);
                const int colorEdge=buildingsOnly?128:band==0?(ahead?256:128):band==1?128:64;
                const int surfaceEdge=band==0?(ahead?128:64):band==1 && ahead?64:0;
                const float rank=9000.f+std::sqrt(squared)+(ahead?0.f:120.f);
                queue(batch.material,colorEdge,surfaceEdge,rank);
            };
            for (unsigned visited=0;visited<nodesPerBand[band] && slots;++visited) {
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
                if (bounds.distanceSquared(eye)>range*range || farthestSquared(bounds)<inner*inner ||
                    !guard.intersects(bounds)) continue;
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
    for (const auto texture:pendingWorldTextures_) {
        auto& demand=worldTextureDemands_[texture.value];
        // Keep a speculative refinement at its own priority. The two backends
        // merge separate requests for the same texture into one upload target.
        const bool refine=demand.prefetchEdge>demand.edge &&
            (!demand.edge || mipReady(texture,demand.edge));
        if (refine) renderer_.requestTexture(texture,demand.prefetchEdge,demand.prefetchDistance);
        else renderer_.requestTexture(texture,demand.edge,demand.distance);
        demand.edge=0;
        demand.prefetchEdge=0;
    }
    pendingWorldTextures_.clear();
    const unsigned fixtureBudget=outdoor?std::array{1u,2u,4u,6u}[options_.localLights]:
        std::array{0u,4u,8u,12u}[options_.localLights];
    if (outdoor) {
        const float signRange=std::min(limit,228.f);
        if (signPower>0.f) for (std::size_t i=0;i<world.highwaySignLights.size();++i) {
            if (broken(world.highwaySignLightOwners[i])) continue;
            const auto& fixture=world.highwaySignLights[i];
            const V3 extent{fixture.radius,fixture.radius,fixture.radius};
            const float distanceSquared=boundsDistanceSquared(eye,fixture.position,extent);
            if (distanceSquared>=signRange*signRange || !view.sees(fixture.position,extent,signRange,.5f)) continue;
            auto light=fixture;
            light.intensity*=signPower*(1.f-smooth(signRange*.75f,signRange,std::sqrt(distanceSquared)));
            renderer_.light(light);
        }
        constexpr std::array<Color,3> signals{{{1.0f,.038f,.018f,1},{1.f,.53f,.030f,1},{.071f,.98f,.22f,1}}};
        const float range=std::min(limit,142.f);
        world.signalVisibility.query([&](const rf::VisibilityBounds& bounds) {
            return bounds.distanceSquared(eye)<lightVisibility*lightVisibility && view.frustum.intersects(bounds);
        },[&](unsigned index,const rf::VisibilityBounds& bounds) {
            const auto& head=world.signalHeads[index];
            if (broken(head.roadsideSign)) return;
            const V3 toEye=eye-head.position;
            const float squared=rf::dot(toEye,toEye);
            if (squared>=lightVisibility*lightVisibility || !view.frustum.intersects(bounds)) return;
            const V3 face{std::sin(head.yaw),0,std::cos(head.yaw)};
            if (rf::dot(toEye,face)<-.14f) return;
            const auto aspect=signalAspect(outdoor->weather,head.junction,head.alternate,head.overnightFlash);
            const auto bright=unsigned(aspect);
            const float distance=std::sqrt(squared);
            if (aspect!=SignalAspect::Dark) {
                const V3 source=head.position+face*.058f+V3{0,.29f-.29f*float(bright),0};
                addGlow(source,colored(signals[bright],3.2f),.15f,smooth(20.f,91.f,distance),distance);
            }
            if (distance>range) return;
            for (unsigned i=0;i<signals.size();++i) {
                const float height=.29f-.29f*float(i);
                const auto bulb=signals[i];
                gfx::Material lens{colored(bulb,i==bright?.81f:.082f)};
                lens.emissive=colored(bulb,i==bright?(1.18f+.64f*(1.f-outdoor->fixtures)):0.f);
                lens.roughness=.46f;
                lens.castShadow=false;
                const auto pose=objectBasis(head.position+V3{0,height,0},head.yaw)*
                    turnX(rf::pi*.5f)*rf::compose({}, {}, {.236f,.062f,.236f});
                submit(renderer_,signalLens_,lens,pose,id+50000u+index*3u+i);
            }
        });
        if (!lightSprites_.empty()) renderer_.particles(lightSprites_);
    }
    if (settings.volumetricFog!=gfx::Quality::Off || (options_.haze && options_.particles>=2)) {
        std::array<const gfx::FogVolume*,3> closest{};
        std::array<float,3> distanceSquared{};
        distanceSquared.fill(86.f*86.f);
        for (const auto& plume:world.plumes) {
            const auto delta=eye-plume.position;
            const float squared=rf::dot(delta,delta);
            const auto where=std::lower_bound(distanceSquared.begin(),distanceSquared.end(),squared);
            if (where==distanceSquared.end() || !view.sees(plume.position,plume.halfExtent,86.f)) continue;
            const auto index=std::size_t(where-distanceSquared.begin());
            std::move_backward(where,distanceSquared.end()-1,distanceSquared.end());
            std::move_backward(closest.begin()+index,closest.end()-1,closest.end());
            distanceSquared[index]=squared;
            closest[index]=&plume;
        }
        std::array<gfx::ParticleSprite,12> wisps;
        std::size_t count=0;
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
                    auto& sprite=wisps[count++];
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
        if (count) renderer_.particles(std::span(wisps).first(count));
    }
    if (outdoor) drawIndustrialSmoke(renderer_,view,world.industrialChimneys,outdoor->weather.wind,time,limit,
        options_.particles);
    std::array<Local,13> fixtures{};
    unsigned fixtureCount=0;
    if (fixtureBudget==0) return;
    const V3 anchor=outdoor?reflectionAnchor:eye;
    const auto considerFixture=[&](const gfx::Light& light,bool pump) {
        const V3 delta=light.position-anchor;
        const float squared=rf::dot(delta,delta);
        const float reach=outdoor?std::min(84.f,light.radius*3.4f+16.f):light.radius+16.f;
        const V3 influence{light.radius,light.radius,light.radius};
        if (squared>=reach*reach || (!outdoor && !view.sees(light.position,influence,limit,3.f))) return;
        const float distance=std::sqrt(squared);
        const float power=!outdoor?1.f:pump?rf::mix(.16f,1.f,outdoor->fixtures):outdoor->fixtures;
        insert(fixtures,fixtureCount,fixtureBudget+unsigned(outdoor!=nullptr),
            {&light,power*(1.f-smooth(reach*.72f,reach,distance)),distance});
    };
    if (economyLamps) {
        for (const auto index:world.fuelLights) considerFixture(world.lights[index],true);
    } else {
        const float reach=outdoor?84.f:16.f;
        world.fixtureVisibility.query([&](const rf::VisibilityBounds& bounds) {
            return bounds.distanceSquared(anchor)<reach*reach;
        },[&](unsigned index,const rf::VisibilityBounds&) {
            const auto id=world.fixtureLights[index];
            if (brokenLight(id)) return;
            const bool fuel=std::binary_search(world.fuelLights.begin(),world.fuelLights.end(),id);
            const auto& light=world.lights[id];
            if (fuel || !outdoor || (outdoor->fixtures>=.18f && light.type!=gfx::LightType::Point))
                considerFixture(light,fuel);
        });
    }
    const float fixtureEdge=outdoor && fixtureCount>fixtureBudget?fixtures[fixtureBudget].distance:1.e6f;
    for (const auto& fixture:std::span(fixtures).first(std::min(fixtureCount,fixtureBudget))) {
        auto light=*fixture.light;
        light.intensity*=fixture.strength*smooth(0.f,8.f,fixtureEdge-fixture.distance);
        if (light.intensity<.001f) continue;
        light.castShadow=light.castShadow && !outdoor && settings.shadows!=gfx::Quality::Off;
        light.contactShadowReach=0.f;
        renderer_.light(light);
    }
}

} // namespace relay
