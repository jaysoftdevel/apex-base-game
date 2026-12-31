#include <frontier/detail/light_clusters.hpp>
#include "scene_visibility.hpp"
#include "scene/city_detail.hpp"
#include "scene/compact_visibility.hpp"
#include "scene/stream_roots.hpp"
#include "scene/runtime_budget.hpp"
#include "scene/street_lighting.hpp"
#include "scene/traffic_light_budget.hpp"
#include "scene/vehicle_rear_optics.hpp"
#include "scene/asset_pipeline.hpp"
#include "scene/driving_optics.hpp"
#include "scene/stream_window.hpp"
#include "shadow_work.hpp"
#include "traffic_window.hpp"
#include "app/temporal_scale_budget.hpp"
#include "mesh_residency.hpp"
#include <frontier/detail/driving_shutter.hpp>
#include <atomic>
#include <memory>
#include <thread>
#include "parcel_light.hpp"
#include "occlusion_grid.hpp"
#include "scenery/grove_maps.hpp"
#include "weather_synth.hpp"
#include <frontier/object_pool.hpp>

static_assert(relay::scene_detail::buildingPreparationReach(1720.f,388.f,true)<560.f);
static_assert(relay::scene_detail::buildingPreparationReach(1720.f,388.f,true)>
              relay::scene_detail::buildingDetailReach(388.f,200.f)*relay::scene_detail::buildingExitScale);
static_assert(relay::scene_detail::buildingPreparationReach(1720.f,388.f,false)==1720.f);
static_assert(relay::scene_detail::buildingPreparationReach(80.f,110.f,true)==80.f);

#include <cmath>
#include <iostream>
#include <random>
#include <stdexcept>
#include <vector>

namespace {
void require(bool condition,const char* why) {
    if (!condition) throw std::runtime_error(why);
}

void sharedLightRows() {
    using namespace rf::gfx::detail;
    // Two lights exchange at x=32. The list length stays constant, but
    // merging across that boundary would give the wrong light to half a row.
    const std::vector<ProjectedLight> sources{
        {8,{-1,-1,1,1},.1f,40.f}, {2,{-1,-1,-.01f,1},.1f,40.f},
        {6,{-1,-1,1,1},.1f,40.f}, {3,{.01f,-1,1,1},.1f,40.f},
        {7,{-1,-1,1,1},.1f,40.f}, {4,{-.5f,-.49f,.49f,-.01f},2.1f,3.8f},
        {9,{.02f,.01f,.025f,.02f},.1f,40.f}
    };
    std::vector<std::array<unsigned,2>> cells;
    std::vector<unsigned> ids;
    for (bool topDown:{false,true}) for (unsigned slices:{1u,4u}) {
        const auto grid=buildLightGrid(sources,2048,1024,5,slices,topDown,1000000,cells,ids);
        require(grid.columns==64 && grid.rows==32 && grid.slices==slices && grid.shift==5,
                "Sharing changed the grid resolution");
        std::size_t visited=0;
        for (unsigned z=0;z<slices;++z) for (unsigned y=0;y<32;++y) for (unsigned x=0;x<64;++x) {
            const unsigned v=topDown?31-y:y;
            const auto [first,n]=cells[(z*32+y)*64+x];
            const bool strip=(slices==1 || z==1) && x>=16 && x<48 && v>=8 && v<16;
            const bool point=x==32 && v==16;
            require(first+n<=ids.size() && n==4u+strip+point,"Light range or depth mismatch");
            const auto* row=ids.data()+first;
            require(row[0]==8 && row[1]==(x<32?2u:6u) && row[2]==(x<32?6u:3u) &&
                    row[3]==7 && (!strip || row[4]==4) && (!point || row[4]==9),
                    "Light identity or accumulation order changed");
            visited+=n;
        }
        require(grid.references==visited && grid.peakLights==5 && ids.size()<visited/4,
                "Expected shared storage and original logical counts");
        const auto empty=buildLightGrid({},2048,1024,5,1,topDown,1000000,cells,ids);
        require(!empty.references && std::all_of(cells.begin(),cells.end(),
                [](const auto& cell){return cell[1]==0;}),"A later view reused stale grid entries");
    }
}

void fullDetailTraversal() {
    using namespace relay;
    using namespace relay::scene_detail;
    StaticNode leaf{};
    StaticBatch b{};
    b.material.castShadow=false; b.layer=SceneryLayer::Infrastructure;
    indexCompactBatch(leaf,0,b);
    b.layer=SceneryLayer::CloseDetail; b.material.castShadow=true;
    indexCompactBatch(leaf,1,b);
    b.layer=SceneryLayer::SurfaceDetail; b.material.castShadow=false; b.streamed=true;
    indexCompactBatch(leaf,2,b);
    b.streamed=false; b.roadsideSign=0; b.detailRange=96.f;
    indexCompactBatch(leaf,3,b);
    auto mask=[&](V3 center,bool guard,bool maximum,bool shadow=false,bool reflection=false) {
        const rf::VisibilityBounds bounds{center,{2,2,2}};
        return fullDetailMask(leaf,guard,bounds.distanceSquared({}),bounds,{},fullDetailLimit(147.f,maximum),maximum,shadow,reflection);
    };
    require(mask({0,0,320},false,false)==13u,"High keeps visible, streamed and stateful props");
    require(mask({0,0,320},true,false)==12u,"High guard retains streaming and prop history");
    require(mask({0,0,320},true,false,true,false)==14u,"High guard retains shadow casters");
    require(mask({0,0,320},true,false,false,true)==13u,"High guard retains probe candidates");
    require(mask({0,0,320},true,true)==14u,"Max guard retains detail history");
    require(mask({0,340,18},false,true)==0xffu && fullDetailLimit(240.f,true)>240.f*fineLayerExitScale,"Preserve elevated geometry and custom detail ranges");
    StaticNode merged{}; merged.mergeMasks(StaticNode{},leaf);
    require(merged.propMask==8u && merged.fineMask==2u && merged.casterMask==2u && merged.reflectionMask==1u,"Parent node preserves all pass masks");
}

void lampTraversal() {
    using namespace relay;
    using namespace relay::scene_detail;
    std::vector<gfx::Light> lamps(700);
    std::mt19937 rng{32756};
    std::uniform_real_distribution<float> coord(-560.f,560.f);
    for (auto& lamp:lamps) {
        lamp.type=gfx::LightType::Spot;
        lamp.position={coord(rng),30.f+.04f*coord(rng),coord(rng)};
        lamp.radius=25.f;
    }
    const auto get=[&](unsigned i){return streetLampBounds(lamps[i]);};
    SceneVisibility tree;
    tree.build(553,get);
    tree.append(553,unsigned(lamps.size()),get);
    for (unsigned i=0;i<24;++i) {
        gfx::Camera cam{{0,1,0},{std::sin(float(i)),0,std::cos(float(i))},62.f,.1f,std::nullopt};
        cam.farPlane=930.f;
        const ViewBounds view(cam,1.77f);
        const float reach=i%2u?320.f:550.f;
        const auto eligible=[&](const rf::VisibilityBounds& box) {
            return lightBoundsDistanceSquared(view.origin,box)<reach*reach && view.frustum.intersects(box);
        };
        std::vector<unsigned> direct,masked;
        tree.query(eligible,[&](unsigned id,const auto& box) {
            if (eligible(box)) direct.push_back(id);
        });
        queryLampCones(tree,view,reach,[&](unsigned id,int planes) {
            masked.push_back(id);
            const rf::VisibilityBounds bulb{lamps[id].position,{1,1,1}};
            require((view.frustum.clip(bulb,planes)!=rf::CullingFrustum::outside)==view.frustum.intersects(bulb),
                    "A lamp mask changed diffuser visibility");
        });
        require(masked==direct,"Changed streetlamp visibility or submission order");
    }
}

void compactTraversal() {
    using namespace relay;
    using namespace relay::scene_detail;
    // The ordering is deliberate. Leaf masks refer to the final, post-BVH
    // batch order and the stream constructor publishes more than one root.
    StaticNode leaf{};
    StaticBatch batch{};
    batch.layer=SceneryLayer::Main;
    indexCompactBatch(leaf,0,batch);
    batch.streamed=true;
    batch.layer=SceneryLayer::Infrastructure;
    indexCompactBatch(leaf,1,batch);
    batch.layer=SceneryLayer::ArchitectureDetail;
    indexCompactBatch(leaf,2,batch);
    batch.layer=SceneryLayer::Buildings;
    batch.buildingLod=0u;
    indexCompactBatch(leaf,3,batch);
    batch.layer=SceneryLayer::Main;
    batch.detailRange=compactNearRange;
    indexCompactBatch(leaf,4,batch);
    batch.detailRange=compactNearRange+1.f;
    indexCompactBatch(leaf,7,batch);
    const auto mask=[&](V3 center,V3 half,bool guard) {
        const rf::VisibilityBounds b{center,half};
        return compactCameraMask(leaf,guard,b.distanceSquared({}),b,{});
    };
    require(mask({0,0,320},{2,2,2},false)==0x8bu,"Far surface or infrastructure dropped");
    require(mask({0,0,320},{2,2,2},true)==0x82u,"Guard visited resident or grouped meshes");
    require(mask({0,0,320},{2,2,140},true)==0x96u,"Long structure lost its near upload");
    require(mask({0,350,18},{2,2,2},true)==0x96u,"Tower height suppressed facade trim");
    leaf.begin=8;
    leaf.end=16;
    std::vector<StaticNode> nodes(3);
    nodes[1]=leaf;
    nodes[2].begin=16;
    nodes[2].end=24;
    nodes[2].prefetchMask=nodes[2].continuationMask=0x20u;
    std::vector<unsigned> roots{0,1};
    publishCityTree(nodes,roots,2);
    require(roots.size()==2 && nodes[roots.back()].prefetchMask==0xb6u &&
            nodes[roots.back()].continuationMask==0xabu,"Stream merge lost camera masks");
    for (bool minimal:{false,true}) for (float scale:{.66f,1.f,1.42f}) {
        const auto free=CompactDistances::forView(minimal,scale,0.f);
        const auto busy=CompactDistances::forView(minimal,scale,1.f);
        require(busy.proxyScale>.64f && busy.proxyScale<free.proxyScale && free.proxyScale<=1.f &&
                busy.trimScale>.7f && busy.trimScale<free.trimScale && free.trimScale<=1.f,
                "Low-preset proxy or trim distance exceeded its bounds");
    }
}

void adaptiveScene() {
    using namespace relay;
    using namespace relay::scene_detail;
    RuntimeBudget budget;
    gfx::Statistics samples{};
    const auto drive=[&](unsigned frames,float ms,bool enabled=true) {
        for (unsigned i=0;i<frames;++i) {
            samples.gpuTimingFrameId=++samples.frameId;
            samples.gpuMilliseconds=ms;
            budget.sample(samples,ms*.001f,enabled);
        }
    };
    for (auto preset:{GraphicsPreset::High,GraphicsPreset::Max,GraphicsPreset::Custom}) {
        budget.configure(preset);
        drive(100,50.f);
        require(!budget.active() && budget.pressure()==0.f,"quality profile lost detail");
    }
    budget.configure(GraphicsPreset::Performance);
    drive(24,16.f);
    drive(1,182.f);
    drive(90,16.f);
    require(!budget.minimal() && budget.performance() && budget.pressure()==0.f,"isolated stall changed LOD");
    drive(60,25.f);
    const auto partial=budget.pressure();
    require(partial>.2f && partial<1.f,"slow performance frames ignored");
    for (int i=0;i<50;++i) budget.sample(samples,.02f,true);
    drive(80,40.f,false);
    require(budget.pressure()==partial,"paused, duplicate or inspection frame changed budget");
    drive(60,50.f);
    require(budget.pressure()==1.f,"unbounded overload");
    drive(60,11.f);
    require(budget.pressure()==1.f,"premature recovery");
    drive(640,11.f);
    require(budget.pressure()==0.f,"budget did not recover");
    budget.configure(GraphicsPreset::Minimal);
    drive(110,25.f);
    require(budget.minimal() && !budget.performance() && budget.pressure()==0.f,"wrong Minimal target");
    samples.gpuMilliseconds=80.;
    samples.frameId+=9;
    for (int i=0;i<100;++i) {
        ++samples.frameId;
        budget.sample(samples,.022f,true);
    }
    require(budget.pressure()==0.f,"stale graphics timer");
    samples.cpuMilliseconds=52.;
    drive(70,20.f);
    require(budget.pressure()>0.f,"slow CPU frames ignored");
    budget.configure(GraphicsPreset::Max);
    require(budget.pressure()==0.f && !budget.active(),"preset transition retained pressure");
}

void lampBudgets() {
    using namespace relay;
    using namespace relay::scene_detail;
    RuntimeBudget budget;
    for (unsigned tier=0;tier<3;++tier) {
        budget.configure(tier?GraphicsPreset::Performance:GraphicsPreset::Minimal);
        const auto normal=lampPools(tier,budget);
        gfx::Statistics samples{};
        for (unsigned i=0;i<80u;++i) {
            samples.gpuTimingFrameId=++samples.frameId;
            samples.gpuMilliseconds=70.;
            budget.sample(samples,.05f,true);
        }
        const auto busy=lampPools(tier,budget);
        require(busy.road<normal.road && normal.road<streetPoolReach(tier) &&
                busy.track<normal.track && normal.track<streetPoolReach(tier,true) &&
                busy.tunnel<normal.tunnel && normal.tunnel<streetPoolReach(tier),
                "Lighting did not reduce work on an economy preset");
        for (float reach:{busy.road,busy.track,busy.tunnel}) {
            require(lampPoolFade(80.f,reach)==1.f && lampPoolFade(reach,reach)==0.f &&
                    lampPoolFade(reach-6.f,reach)>0.f && lampPoolFade(reach-6.f,reach)<1.f,
                    "Near pools must stay bright and fade continuously at distance");
        }
        for (auto preset:{GraphicsPreset::High,GraphicsPreset::Max,GraphicsPreset::Custom}) {
            budget.configure(preset);
            const auto full=lampPools(tier,budget);
            require(full.road==streetPoolReach(tier) && full.track==streetPoolReach(tier,true) &&
                    full.tunnel==streetPoolReach(tier),"Full or custom illumination was reduced");
        }
    }
}

void trafficIllumination() {
    using namespace relay;
    using namespace relay::scene_detail;
    RuntimeBudget runtime;
    gfx::Statistics stats{};
    for (auto preset:{GraphicsPreset::Minimal,GraphicsPreset::Performance,GraphicsPreset::High,
                     GraphicsPreset::Max,GraphicsPreset::Custom}) {
        runtime.configure(preset);
        const auto start=trafficLightBudget(runtime,2u);
        stats.cpuMilliseconds=96.;
        for (unsigned i=0;i<200;++i) {
            ++stats.frameId;
            runtime.sample(stats,.033f,true);
        }
        const auto busy=trafficLightBudget(runtime,2u);
        const bool low=preset==GraphicsPreset::Minimal || preset==GraphicsPreset::Performance;
        if (low) {
            require(busy.activation<start.activation && start.activation<trafficHeadlampActivation &&
                    busy.beamReach<start.beamReach && start.beamReach<trafficLowBeamReach,
                    "Traffic beams did not adapt to load");
            require(busy.floorReach>12.f && busy.floorReach<38.f && busy.tread(12.f)==0.f,
                    "Traffic contacts did not keep near grounding");
            require(npcRearBankBlend(1.f,2u,runtime.active())==1.f,"Expected one spill per rear bank");
        } else {
            require(busy.activation==158.f && busy.beamReach==118.f && busy.floorReach==38.f &&
                    busy.tread(10.f)==1.f && npcRearBankBlend(1.f,2u,runtime.active())==0.f,
                    "A full preset lost traffic detail");
        }
        require(busy.fade(12.f)==1.f && busy.fade(busy.activation*.875f)>.45f &&
                busy.fade(busy.activation*.875f)<.55f && busy.fade(busy.activation)==0.f &&
                npcRearVisibility(busy.activation,0.f,340.f)>0.f,"Unsynchronised traffic lighting");
    }
}

void fixtureBudgets() {
    using namespace relay;
    using namespace relay::scene_detail;
    RuntimeBudget runtime;
    runtime.configure(GraphicsPreset::Minimal);
    const auto minimum=fixtureBudgetFor(0u,runtime);
    require(!minimum.paths && minimum.doors==1u && minimum.houseReach<housePoolRange(0u) &&
            !minimum.signals && minimum.airportSpots==1u,"Minimal direct light budget");
    for (unsigned tier=0;tier<4;++tier) {
        runtime.configure(GraphicsPreset::Custom);
        const auto stock=fixtureBudgetFor(tier,runtime);
        require(stock.exterior==std::array{1u,3u,7u,11u}[tier] &&
                stock.reach==entranceRange(tier) && stock.houseReach==housePoolRange(tier),
                "Custom light ranges changed");
        if (tier==1 || tier==2) {
            runtime.configure(GraphicsPreset::Performance);
            const auto limited=fixtureBudgetFor(tier,runtime);
            require(limited.paths<stock.paths && limited.doors<stock.doors && limited.exterior<stock.exterior &&
                    limited.airportSpots<stock.airportSpots && limited.reach<stock.reach &&
                    limited.houseReach<stock.houseReach && limited.airportReach<stock.airportReach &&
                    !limited.ridge && !limited.accents && limited.signals<=1u,
                    "Performance secondary light budget");
        }
        for (auto preset:{GraphicsPreset::High,GraphicsPreset::Max}) {
            runtime.configure(preset);
            const auto full=fixtureBudgetFor(tier,runtime);
            require(full.exterior==stock.exterior && full.houseReach==stock.houseReach &&
                    full.ridge==stock.ridge && full.airportReach==stock.airportReach &&
                    full.doors==stock.doors && full.paths==stock.paths &&
                    full.signals==stock.signals && full.accents==stock.accents,
                    "Upper presets must retain all fixture lighting");
        }
    }
}

void facadeFades() {
    using namespace relay;
    using namespace relay::scene_detail;
    static_assert(facadePreviewEdge(4096,true)==128 && facadePreviewEdge(4096,false)==256 &&
                  facadePreviewEdge(64,false)==64);
    for (float range:{82.f,110.f,164.f,234.f,295.f,buildingDetailReach(388.f,95.f)}) {
        BuildingLod tile{};
        tile.streamedMeshes={{2u},{5u},{7u}};
        const auto step=[&](float metres,bool preview,bool missed=false) {
            const float dt=1.f/60.f;
            const bool wanted=wantsBuildingDetail(tile,metres*metres,range,true,0.f,dt);
            const float before=tile.detailBlend;
            unsigned requests=0;
            resolveBuildingDetail(tile,wanted || retainFacade(tile,metres,range),[&](gfx::MeshId id) {
                ++requests;
                return !missed || id.value!=5u;
            });
            if (wanted || before>0.f) require(requests==3u,"Incomplete facade residency request");
            tile.detailBlend=tile.detailed?facadeHandoff(before,wanted?metres:range,range,dt,false,preview):0.f;
            require(std::abs(tile.detailBlend-before)<.041f,"Abrupt facade change");
            require(!tile.detailBlend || tile.detailed,"Lost solid backing during facade fade");
        };
        step(5.f,false,true);
        require(!tile.detailBlend && !tile.detailed,"Partial wall replaced skyline");
        step(5.f,false);
        require(tile.detailBlend>0.f && tile.detailBlend<facadeHandoff(0.f,5.f,range,1.f/60.f,false),
                "Cold atlas received no preview time");
        for (int n=0;n<40;++n) step(5.f,true);
        require(tile.detailBlend==1.f,"Late upload never completed its fade");
        // A reversal across the exit threshold must still pin every mesh.
        for (int n=0;n<8;++n) step(range*buildingExitScale+3.f,true);
        require(tile.detailBlend>0.f && tile.detailBlend<1.f,"Fast retreat snapped back to skyline");
        for (int n=0;n<10;++n) step(4.f,true);
        require(tile.detailBlend==1.f,"Reversing the fade lost detail");
        for (int n=0;n<36;++n) step(range*buildingExitScale+3.f,true);
        require(!tile.detailBlend && !tile.detailed,"Completed fade pinned the old district");
        require(facadeHandoff(0.f,0.f,range,0.f,true)==1.f,"Preload left near walls hidden");
    }
    StaticBatch trim{};
    trim.layer=SceneryLayer::ArchitectureDetail;
    require(!facadeTrim(trim),"Unrelated street detail entered the building fade pass");
    trim.buildingLod=2u;
    require(facadeTrim(trim),"Tiled trim did not fade");
    gfx::Material pane;
    pane.glassIOR=1.5f;
    pane.glassReflectance=.2f;
    pane.albedo.a=.4f;
    fadeFacadeTrim(pane,.5f);
    require(pane.alphaMode==gfx::AlphaMode::Blend && pane.glassIOR==1.25f &&
            pane.glassReflectance==.1f && pane.albedo.a==.2f && !pane.castShadow && pane.temporalReactive,
            "Facade glazing reflected before the tint arrived");
    trim.layer=SceneryLayer::Buildings;
    require(!facadeTrim(trim),"Opaque backing wall entered the trim pass");
    float reveal=0.f;
    require(trimHandoff(reveal,145.f,145.f,.016f,false)==0.f &&
            trimHandoff(reveal,5.f,145.f,.016f,false)<.1f,"New trim appeared in a single frame");
    for (unsigned i=0;i<30;++i) trimHandoff(reveal,5.f,145.f,.016f,false);
    require(trimHandoff(reveal,5.f,145.f,.016f,false)==1.f &&
            trimHandoff(reveal,145.f,145.f,.016f,false)==0.f,"Trim endpoints did not converge");
}

void forecastReversal() {
    struct Node { rf::V3 center{},halfExtent{}; unsigned begin,end,left{},right{}; };
    // A turn cancels a forecast midway through an immutable tree. A new
    // root then joins the last two trees as new district meshes arrive.
    constexpr unsigned count=8200u;
    std::vector<unsigned> roots;
    std::vector<Node> nodes;
    for (unsigned i=0;i<count;++i) {
        roots.push_back(i);
        nodes.push_back({{float(i),0,0},{1,1,1},i,i+1});
    }
    relay::scene_detail::RoadForecastScan scan;
    scan.reset(count);
    scan.advance(nodes,roots,{},[](const Node&){return true;});
    require(scan.active(),"forecast did not yield before the end of a large route");
    scan.reset();
    require(!scan.active(),"old forecast survived cancellation");
    std::vector<unsigned> visits(count);
    scan.reset(count);
    const auto visit=[&](const Node& n) {
        if (!n.left) ++visits.at(n.begin);
        return true;
    };
    scan.advance(nodes,roots,{400.f,0,0},visit);
    nodes.push_back({{},{},count,count+1u});
    nodes.push_back({{},{},count-1u,count+1u,count-1u,count});
    roots.back()=count+1u;
    for (unsigned n=0;scan.active() && n<count;++n)
        scan.advance(nodes,roots,{400.f,0,0},visit);
    require(!scan.active() && std::ranges::all_of(visits,[](auto x){return x==1u;}),
            "resuming after a root merge lost or repeated a forecast leaf");
}

void visibility() {
    std::mt19937 rng(991);
    std::uniform_real_distribution<float> coord(-540.f,540.f),radius(.05f,37.f);
    std::vector<rf::VisibilityBounds> boxes;
    for (unsigned i=0;i<4096;++i)
        boxes.push_back({{coord(rng),coord(rng)*.18f,coord(rng)},{radius(rng),radius(rng),radius(rng)}});
    const auto get=[&](unsigned i){return boxes.at(i);};
    relay::SceneVisibility tree;
    tree.build(3001,get);
    for (unsigned i=3001;i<3501;++i) tree.append(i,i+1,get,(i-3000u)%32u==0u);
    tree.append(3501,4096,get);
    for (int view=0;view<32;++view) {
        const rf::V3 eye{coord(rng),7,coord(rng)};
        const auto matrix=rf::cameraVisibilityMatrix(eye,{std::sin(float(view)),0,std::cos(float(view))},
                                                      60,1.77f,.1f,600.f,1.f);
        rf::CullingFrustum frustum(matrix);
        std::vector<unsigned> seen(boxes.size());
        tree.queryFrustum(frustum,eye,320.f,[&](unsigned i,const auto&){++seen.at(i);});
        for (std::size_t i=0;i<boxes.size();++i)
            require(seen[i]==unsigned(frustum.intersects(boxes[i]) && boxes[i].distanceSquared(eye)<=320.f*320.f),
                    "hierarchical clipping diverged from direct test");
    }

    const auto matrix=rf::cameraVisibilityMatrix({},{0,0,1},75,1.77f,.1f,900.f,1.f);
    relay::OcclusionGrid grid(matrix);
    for (int x:{-24,2}) grid.add({{float(x),-15,16},{22,0,0},{0,30,0},{0,0,-1}}, {},300.f);
    const rf::VisibilityBounds gap{{0,0,64},{3,4,1}},behind{{-29,0,64},{12,8,2}};
    require(!grid.hides(gap) && grid.hides(behind),"wall and gap setup");
    const relay::OpaqueFacade wall{{-5,-5,2},{10,0,0},{0,10,0},{0,0,-1}};
    const relay::ParcelLight light({&wall,1});
    const auto shade=light.shade({1,1,1,.25f},{},{0,0,1});
    const auto exposed=light.shade({1,1,1,.25f},{},{0,0,-1});
    require(shade.r<exposed.r && shade.b>0.f && shade.a==.25f,"diffuse wall bake");
    const auto flat=grid;
    grid.seal();
    for (unsigned i=0;i<25000;++i) {
        const rf::VisibilityBounds box{{coord(rng)*.24f,coord(rng)*.14f,coord(rng)*.17f+70.f},
                                       {radius(rng),radius(rng),radius(rng)*.5f}};
        require(flat.hides(box)==grid.hides(box),"tile depth changed the visibility result");
    }
    require(!grid.hides(gap) && grid.hides(behind),"tile swallowed an opening");
    grid.add({{-5,-15,14},{10,0,0},{0,30,0},{0,0,-1}}, {},300.f);
    require(grid.hides(gap),"depth changed after seal");
    grid.seal();
    require(grid.hides(gap) && !grid.hides({{0,0,8},{1,1,1}}),"near geometry was culled");
}

void streetOcclusion() {
    // Side wall crossing the eye plane. Its visible portion covers the
    // right-hand street, including a box with its centre off screen.
    const auto camera=rf::cameraVisibilityMatrix({},{0,0,1},90.f,1.f,.1f,600.f,1.f);
    relay::OcclusionGrid grid(camera);
    const relay::OpaqueFacade wall{{4,-9,-8},{0,0,32},{0,18,0},{-1,0,0}};
    grid.add(wall,{},300.f);
    grid.seal();
    require(grid.hides({{15,0,32},{2,2,2}}),"camera-plane wall lost its visible section");
    require(grid.hides({{33,0,32},{2,1,1}}),"covered edge object reached the draw list");
    require(!grid.hides({{2,0,6},{.4f,1,1}}),"geometry on the near side disappeared");
    require(!grid.hides({{5,0,32},{2,2,2}}),"open corner was sealed");
    require(!grid.hides({{-15,0,32},{2,2,2}}),"wall projected behind the eye");
    require(!grid.hides({{1,0,1},{1,1,1}}),"near-plane crossing must fail open");
    const rf::VisibilityBounds van{{},{1,1,4}};
    const auto upright=rf::compose({10,0,32});
    require(grid.hidesTransformed(upright,van),"hidden van reached the camera");
    const auto across=rf::compose({10,0,32},{0,.7071068f,0,.7071068f},{1,1,1.6f});
    require(!grid.hidesTransformed(across,van),"exposed end of a rotated vehicle disappeared");
    // No depth history survives a camera cut. Reject walls fully behind
    // the camera and walls on the far side of the opening.
    const auto back=rf::cameraVisibilityMatrix({},{0,0,-1},90.f,1.f,.1f,600.f,1.f);
    relay::OcclusionGrid reverse(back);
    reverse.add({{-10,-10,2},{20,0,0},{0,20,0},{0,0,-1}},{},300.f);
    reverse.seal();
    require(!reverse.hides({{0,0,-18},{2,1,1}}),"reversed camera retained stale occlusion");
    relay::OcclusionGrid cut(camera,2.f);
    cut.add({{-10,-10,1},{20,0,0},{0,20,0},{0,0,-1}},{},300.f);
    cut.seal();
    require(!cut.hides({{0,0,18},{2,1,1}}),"near-clipped facade hid a visible street");
}

void horizon() {
    using namespace relay::scene_detail;
    constexpr auto rest=streamWindow(0,false,false,false);
    constexpr auto flat=streamWindow(73,false,false,false);
    constexpr auto bend=streamWindow(73,true,false,false);
    constexpr auto busy=streamWindow(73,true,true,false);
    constexpr auto entry=streamWindow(73,true,false,true);
    static_assert(entry.slots==0 && entry.reach==0);
    static_assert(bend.slots<=StreamWindow::capacity && busy.slots<flat.slots);
    static_assert(bend.scale>flat.scale && flat.scale>rest.scale && flat.reach>rest.reach);
    static_assert(bend.reveal>0 && busy.reveal==0 && rest.reveal==0);
    const auto matrix=[](float scale) {
        return rf::cameraVisibilityMatrix({},{0,0,1},90.f,1.f,.1f,600.f,scale);
    };
    for (unsigned resolution:{320u,720u,1080u,2160u}) {
        const auto vp=matrix(rf::rasterGuardScale(resolution,resolution));
        const rf::CullingFrustum draw(vp);
        const rf::CullingFrustum guard(matrix(bend.scale));
        const auto point=[](float x){ return rf::VisibilityBounds{{x,0,100},{.01f,.01f,.01f}}; };
        require(draw.intersects(point(100.f+200.f/float(resolution))),"clipped one-pixel jitter");
        require(!draw.intersects(point(110)) && guard.intersects(point(110)),"warm-only object drawn");
        require(!draw.intersects(point(136)) && guard.intersects(point(136)),"turn preload lost");
        require(draw.intersects({{118,0,100},{22,1,1}}),"large object clips the viewport edge");
        const auto sun=rf::normalized(rf::V3{1,1,0});
        const rf::gfx::detail::SunReceiverHull receivers(vp,sun,.01f);
        require(receivers.contributes(point(110)),"discarded offscreen sun caster");
        require(!receivers.contributes(point(-110)),"unreachable shadow caster retained");
    }
    const auto matrixFor=[](rf::V3 dir,float scale) {
        return rf::cameraVisibilityMatrix({},dir,69,1.78f,.1f,2400.f,scale);
    };
    // Sweep through sharp turns. The warming set must cover every visible bounds.
    for (int step=0;step<64;++step) {
        const auto angle=float(step)*.2f;
        const rf::V3 dir{std::sin(angle),0,std::cos(angle)};
        const auto window=streamWindow(float(step)*2.f,step%2==0,false,false);
        const rf::CullingFrustum viewport(matrixFor(dir,rf::rasterGuardScale(1280,720)));
        const rf::CullingFrustum guard(matrixFor(dir,window.scale));
        for (int x=-12;x<=12;++x) for (int z=-12;z<=12;++z) {
            const rf::VisibilityBounds bounds{{float(x)*9.f,4,float(z)*9.f},{2,5,4}};
            require(!viewport.intersects(bounds) || guard.intersects(bounds),"visible bounds outside warm guard");
        }
    }
}

void motionWindow() {
    using relay::traffic_detail::window;
    for (bool highway:{false,true}) {
        auto previous=window(highway,0);
        for (int kmh=1;kmh<=400;++kmh) {
            const float speed=float(kmh)/3.6f;
            const auto view=window(highway,speed);
            require(view.body>=previous.body && view.interval<=previous.interval,"inverted traffic lead");
            require(view.forwardStart>view.body+12.f+(speed+28.f)*view.interval,
                "oncoming vehicle can spawn inside current draw interval");
            require(view.forwardStart<view.forwardEnd && view.forwardEnd+35.f<view.retire,
                "invalid traffic replenishment band");
            require(view.reserved<=9u,"unbounded traffic forecast");
            previous=view;
        }
    }
    const auto motorway=window(true,200.f/3.6f);
    const auto ramp=window(false,15.f,motorway.body);
    require(motorway.body>410.f && ramp.body>motorway.body-12.f,"sudden highway traffic cut");
    require(ramp.forwardStart>ramp.body+50.f && ramp.forwardEnd<ramp.retire,"ramp carry");
}

void pressure() {
    using namespace relay::app;
    rf::gfx::Statistics stats{};
    stats.gpuMemoryBudgetBytes=12ull<<30;
    stats.gpuMemoryUsageBytes=stats.gpuMemoryBudgetBytes-(64u<<20);
    stats.gpuMilliseconds=10.;
    TemporalScaleBudget budget;
    const auto initial=budget.reset(1.f,MaxScaleMode::RtxTemporal,3840,2160,12ull<<30);
    auto step=[&](unsigned frame) {
        stats.frameId=stats.gpuTimingFrameId=frame;
        return budget.observe(stats,stats.gpuMilliseconds);
    };
    float scale=initial;
    for (unsigned i=1;i<=360;++i) scale=step(i);
    require(scale==initial,"4K promotion while VRAM is full");
    stats.gpuMemoryUsageBytes=4ull<<30;
    for (unsigned i=361;i<=526;++i) scale=step(i);
    require(scale>initial,"lost recovery on clear road");
    stats.gpuMilliseconds=49.;
    for (unsigned i=527;i<=532;++i) scale=step(i);
    require(scale<=initial,"overloaded resolution did not retreat");
    const auto fallback=scale;
    stats.gpuMilliseconds=10.;
    for (unsigned i=533;i<=850;++i) scale=step(i);
    require(scale==fallback,"allocation retry loop after failed rise");
    for (unsigned i=851;i<=1500;++i) scale=step(i);
    require(scale==1.f,"quality never returned");
    budget.reset(1.f,MaxScaleMode::Fixed,3840,2160);
    stats.gpuMilliseconds=99.;
    for (unsigned i=1501;i<=1900;++i) require(step(i)==1.f,"native target changed");
}

void residency() {
    using Cache=rf::gfx::detail::MeshResidency;
    Cache queue;
    std::vector<Cache::Ticket> slots(8192);
    for (unsigned i=0;i<slots.size();++i) queue.use(slots[i],i,0,128);
    require(!queue.oldest(0) && queue.pinned(0)==slots.size()*128u,"initial residency pins");
    // Interleaved prefetch and draw calls must count a pin only once.
    for (unsigned i=0;i<slots.size();i+=2) {
        queue.use(slots[i],i,1,128);
        queue.use(slots[i],i,1,128);
    }
    require(queue.pinned(1)==slots.size()*64u && queue.pinned(2)==0,"duplicate or stale pins");
    for (unsigned i=1;i<slots.size();i+=2) {
        require(queue.oldest(1)==i,"resident eviction order");
        queue.remove(slots[i],128);
    }
    require(!queue.oldest(1) && queue.size()==slots.size()/2u,"evicted live geometry");
    queue.remove(slots[0],128);
    queue.remove(slots[0],128);
    require(queue.oldest(2)==2u && queue.pinned(1)==queue.size()*128u,"destroying a pinned mesh");
    queue.use(slots[0],0,2,128);
    require(queue.pinned(2)==128u,"restoring a retired mesh");
}

void shutter() {
    using namespace relay::scene_detail;
    using namespace rf::gfx::detail;
    require(!shutterTravel(60,0,0,true) && !shutterTravel(60,1,1,true) &&
            !shutterTravel(80,1,0,false) && !shutterTravel(16,1,0,true),"shutter bypassed off switch");
    float previous=0;
    for (int speed=0;speed<=120;++speed) {
        const float travel=shutterTravel(float(speed),.6f,0,true);
        require(travel>=previous && travel<=1,"non-monotone shutter");
        previous=travel;
        for (bool radialOnly:{false,true}) {
            const float edge=roadShutter(travel,radialOnly);
            const float boost=boostShutter(.6f,1,1,1);
            const float combined=boost+edge*(1-boost);
            require(edge>=0.f && edge<=1.f && combined<=1.f,"radial overdrive");
        }
    }
    require(roadShutter(1,false)>.80f && drivingShutterGain(1,0)>3.70f,"high speed exposure");
    require(shutterPixels(0,1)==0.f && shutterPixels(4,0)==65.f &&
            shutterPixels(4,1)>102.f && shutterFractionLimit(1)>1.79f,"velocity clamp");
}

void assets() {
    using relay::scene_detail::prepareInOrder;
    constexpr std::array<unsigned,4> items{2,5,7,9};
    const auto owner=std::this_thread::get_id();
    std::vector<unsigned> installed;
    std::atomic<int> active{};
    std::atomic<bool> largeDone{};
    prepareInOrder(std::span<const unsigned>(items),[&](unsigned item) {
        require(++active==1,"overlapping decoders");
        if (item==7) require(largeDone.load(),"decoded ahead of an oversized asset");
        --active;
        return std::make_unique<unsigned>(item*3u);
    },[&](unsigned item,std::unique_ptr<unsigned> decoded) {
        require(owner==std::this_thread::get_id() && *decoded==item*3u,"wrong installation thread or payload");
        if (item==5) largeDone=true;
        installed.push_back(item);
    },[](const auto& data){return *data!=15;},[&] { require(owner==std::this_thread::get_id(),"pump thread"); });
    require(std::ranges::equal(installed,items),"out of order or missing install");
    installed.clear();
    bool propagated=false;
    try {
        prepareInOrder(std::span<const unsigned>(items),[](unsigned i) {
            if (i==5) throw std::logic_error("failed decode");
            return i;
        },[&](unsigned i,unsigned) {installed.push_back(i);},[](unsigned){return true;},[]{});
    } catch (const std::logic_error&) { propagated=true; }
    require(propagated && installed==std::vector<unsigned>{2},"failed decode published or swallowed");
}

void clumps() {
    using namespace relay::grove;
    for (unsigned quality=0;quality<4;++quality) {
        const auto d=switchDistance(quality,1.f);
        require(!useImpostor(false,d,d,true) && useImpostor(true,d,d,true),"LOD hysteresis");
        require(!useImpostor(true,165,d,true) && useImpostor(false,1000,d,true),"distance LOD");
        require(!useImpostor(true,1000,d,false),"untextured impostor");
        require(switchDistance(quality,1.5f)>d,"telephoto reach");
        require(trimU(quality,0)>.25f*float(quality) && trimU(quality,1)<.25f*float(quality+1),"trim gutter");
        for (const float scale:{.65f,1.f,1.8f}) {
            const auto full=lod(quality,scale,false,false,1.f);
            require(full.impostorDistance==switchDistance(quality,scale) && full.canopyScale==1.f,
                    "High, Max or Custom lost grove detail");
            for (const bool minimal:{true,false}) {
                const auto idle=lod(quality,scale,minimal,!minimal,0.f);
                const auto busy=lod(quality,scale,minimal,!minimal,1.f);
                require(busy.impostorDistance<idle.impostorDistance && idle.impostorDistance<full.impostorDistance &&
                        busy.canopyScale<idle.canopyScale && idle.canopyScale<1.f,
                        "Grove detail did not follow frame pressure");
                const float release=165.f*busy.canopyScale*1.10f;
                require(!useImpostor(true,release,busy.impostorDistance,true) &&
                        !useImpostor(true,165.f,busy.impostorDistance,true),
                        "Grove impostors displaced nearby branch meshes");
                const float handoff=busy.impostorDistance*1.05f;
                require(useImpostor(false,handoff,busy.impostorDistance,true) &&
                        !useImpostor(false,handoff,busy.impostorDistance,false),
                        "Grove card handoff ignored texture pass");
            }
        }
    }
    require(sky().sample(0,.68f)<sky().sample(0,1.f),"skylight bake");
    const auto crown=crownAtlas(),wood=barkTrims();
    require(crown.rgba==crownAtlas().rgba && wood.rgba==barkTrims().rgba,"non-deterministic maps");
    const auto relief=barkRelief(wood);
    require(relief.normal.rgba.size()==wood.rgba.size() && relief.orm.rgba.size()==wood.rgba.size(),
            "relief map sizes");
    unsigned coverage[4]{};
    for (int y=0;y<512;++y) for (int x=0;x<512;++x) {
        const auto a=(y*512+x)*4+3;
        require(wood.rgba[a]==255,"transparent bark");
        require(relief.normal.rgba[a-1]>127 && relief.orm.rgba[a-1]==0 && relief.orm.rgba[a-2]>200,
                "invalid wood finish");
        coverage[(y/256)*2+x/256]+=unsigned(crown.rgba[a]!=0);
    }
    for (auto count:coverage) require(count>5000 && count<53000,"cutout coverage");
}

void pool() {
    rf::ObjectPool<int> slots(3);
    for (int i=1;i<=3;++i) require(slots.push_back(i),"pool fill");
    require(!slots.push_back(4),"pool overflow");
    auto* recycled=&slots.active()[1];
    slots.eraseIf([](int v){return v==2;});
    require(slots.push_back(5) && recycled==&slots.active()[2],"slot not reused");
    require(slots.active()[0]==1 && slots.active()[1]==3 && slots.active()[2]==5,"sprite order");
    slots.clear();
    slots.resetBudget(1);
    require(slots.size()==0 && slots.push_back(6) && !slots.push_back(7),"density change");
}

void sound() {
    for (unsigned rate:{8000u,44100u,48000u,96000u}) {
        relay::WeatherSynth a,b;
        a.prepare(rate);
        b.prepare(rate);
        require(a.next(0,0,false)==std::array<float,2>{},"calm weather");
        double power=0,stereo=0;
        for (unsigned n=0;n<rate;++n) {
            const bool inside=n>rate/2;
            const auto v=a.next(.088f,.054f,inside);
            require(v==b.next(.088f,.054f,inside),"synthesis is not deterministic");
            require(std::abs(v[0])<.25f && std::abs(v[1])<.25f,"unbounded weather voice");
            power+=v[0]*v[0];
            stereo+=std::abs(v[0]-v[1]);
        }
        require(power>1.e-6*rate && stereo>1.f,"missing stereo detail");
    }
}
}
int main() try {
    horizon();
    motionWindow();
    pressure();
    residency();
    shutter();
    assets();
    sharedLightRows();
    fullDetailTraversal();
    lampTraversal();
    compactTraversal();
    adaptiveScene();
    lampBudgets();
    trafficIllumination();
    fixtureBudgets();
    facadeFades();
    forecastReversal();
    visibility();
    streetOcclusion();
    clumps();
    pool();
    sound();
    std::cout<<"Visibility, lamp selection, light grids, streaming, shutter, ordered decode, depth, groves, pooling and stereo synthesis passed\n";
} catch (const std::exception& e) {
    std::cerr<<e.what()<<'\n';
    return 1;
}
