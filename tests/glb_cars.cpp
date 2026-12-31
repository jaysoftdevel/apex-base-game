// Verify the same files, matrices, plate fitting and optical geometry used by VehicleArt.
#include "vehicle.hpp"
#include "scene/traffic_stream.hpp"
#include "installed_finishes.hpp"
#include "career.hpp"
#include <sstream>
#include "vehicle_fitment.hpp"
#include "vehicle/contact_skin.hpp"
#include "vehicle_lamps.hpp"
#include "scene/vehicle_rear_optics.hpp"
#include <frontier/punctual.hpp>
#include "vehicle_shadow.hpp"
#include "scene/registration.hpp"
#include "scene/fitted_cockpit.hpp"
#include <jsd/asset_package.hpp>
#include <jsd/filesystem.hpp>
#include <jsd/rigid_batches.hpp>
#include <cstring>
#include <algorithm>
#include <iostream>
#include <stdexcept>
#include <set>
#include <string>

namespace {
void checkCornerContact() {
    using namespace relay;
    using vehicle_detail::contactSkin;
    constexpr auto model=CarClass::Chiron300Plus;
    const auto& car=carSpec(model);
    const V3 edge{car.width*.474f,0.f,car.length*.46f+car.massCenter()};
    // Only the bevel has paint. Both orthogonal rays from the square
    // collision-box edge miss this panel.
    jsd::SceneAsset asset;
    asset.nodes.emplace_back().name="LOD0/body";
    asset.nodes.back().meshes.push_back(0);
    asset.materials.emplace_back().name="Paint";
    auto& mesh=asset.meshes.emplace_back();
    mesh.material=0;
    for (float y:{-.15f,.15f}) {
        mesh.vertices.emplace_back().p=edge+V3{-.22f,y,-.08f};
        mesh.vertices.emplace_back().p=edge+V3{-.08f,y,-.22f};
    }
    mesh.indices={0,1,2,2,1,3};
    const VehicleFitment fit(model,asset);
    for (auto inward:{V3{-1,0,0},V3{0,0,-1}}) {
        const auto mark=contactSkin(fit,car,edge,inward);
        if (!mark || mark->y!=edge.y || rf::distance(*mark,edge+V3{-.15f,0,-.15f})>.02f)
            throw std::runtime_error("Corner scrape failed to land on the bumper bevel");
        if (contactSkin(fit,car,edge+V3{0,.23f,0},inward) ||
            contactSkin(fit,car,{0,0,edge.z},inward) || contactSkin(fit,car,{edge.x,0,0},inward))
            throw std::runtime_error("A missing panel acquired corner damage");
    }
}

void checkTrafficStreaming() {
    using namespace relay;
    using scene_detail::TrafficStream;
    const auto require=[](bool pass) { if (!pass) throw std::runtime_error("Traffic streaming regression"); };
    const auto empty=TrafficStream::representatives(productionCar,false,false);
    for (auto item:empty) require(!item);
    const auto parked=TrafficStream::representatives(productionCar,false,true);
    require(parked[0] && !parked[1] && !parked[2] && !parked[3]);
    const auto moving=TrafficStream::representatives(productionCar,true,true);
    for (unsigned i=unsigned(CarClass::GritlineCompact);i<carModelCount;++i) {
        const auto model=CarClass(i);
        if (!installedTraffic(model)) continue;
        const auto group=TrafficStream::role(model);
        require(moving[group] && TrafficStream::role(*moving[group])==group);
        const auto& a=carSpec(model);
        const auto& b=carSpec(*moving[group]);
        auto fit=TrafficStream::fit(Mat4::identity(),a,b);
        for (const float side:{-.5f,.5f}) {
            const auto corner=rf::transformPoint(fit,{side*b.width,-b.ride,side*b.length-b.massCenter()});
            require(rf::distance(corner,{side*a.width,-a.ride,side*a.length-a.massCenter()})<.0001f);
        }
    }
    TrafficStream jobs;
    jobs.request(CarClass::Portliner,215.f);
    jobs.request(productionCar,16.f);
    jobs.request(CarClass::GritlineLorry,26.f);
    require(jobs.next==productionCar);
    require(jobs.useStandIn(false,1u,10.f,true));
    jobs.begin();
    require(!jobs.next && jobs.useStandIn(true,1u,9.f,true));
    require(!jobs.useStandIn(true,2u,9.f,true));
    jobs.begin();
    require(!jobs.useStandIn(true,1u,60.f,true));
    jobs.request(productionCar,3.f);
    jobs.cut();
    require(!jobs.next && !jobs.useStandIn(true,1u,6.f,true));
}

void checkLightRig() {
    using namespace rf;
    using namespace relay;
    using namespace rf::gfx;
    const auto require=[](bool pass) { if (!pass) throw std::runtime_error("Punctual light regression"); };
    jsd::SceneAsset asset;
    asset.nodes.resize(3);
    asset.nodes[0].translation={1,0,0};
    asset.nodes[0].scale={2,2,2};
    asset.nodes[1].parent=0;
    asset.nodes[1].translation={0,1,-1};
    asset.nodes[2].parent=0;
    require(!VehicleLightRig(asset).authored());
    Light l;
    l.falloff=LightFalloff::Punctual;
    l.color={.24f,.43f,.99f,1};
    l.type=LightType::Spot;
    l.direction={0,0,-1}; l.intensity=0.f;
    l.innerCone=.12f; l.outerCone=.72f; l.radius=0.f;
    asset.lights.push_back({1,l,"Headlight L",{}});
    const auto identity=Mat4::identity();
    VehicleLampState all{true,true,true,3u};
    const VehicleLightRig dark(asset);
    require(dark.authored() && dark.size()==1 && dark.sample(0,identity,all).intensity==0.f);
    asset.lights[0].light.intensity=1243.5f;
    asset.lights.push_back({2,l,"",R"({"vehicleLight":{"role":"indicator","control":"turn_left","onIntensityCd":37.5}})"});
    l.type=LightType::Directional; l.intensity=2.3f;
    asset.lights.push_back({1,l,"Sun",{}});
    const VehicleLightRig rig(asset);
    const auto root=rf::compose({2,3,4},{0,1,0,0});
    const auto spot=rig.sample(0,root,all);
    require(rig.size()==3 && spot.intensity==1243.5f && spot.color.r==.24f && spot.color.b==.99f);
    require(length(spot.position-V3{1,5,6})<.0001f && length(spot.direction-V3{0,0,1})<.0001f);
    require(spot.innerCone==.12f && spot.outerCone==.72f && spot.radius==0.f);
    require(rig.sample(0,root,{}).intensity==0.f && rig.sample(1,root,{}).intensity==0.f);
    require(rig.sample(1,root,all).intensity==37.5f && rig.sample(2,root,{}).intensity==2.3f);
    require(punctualWeight(spot,{1,5,8})==.25f && punctualWeight(spot,{1,5,4})==0.f);
    const auto half=(std::cos(.12f)+std::cos(.72f))*.5f;
    require(std::abs(punctualWeight(spot,spot.position+V3{std::sqrt(1-half*half),0,half})-.25f)<.00001f);
    l.type=LightType::Point; l.radius=4;
    require(punctualWeight(l,{0,0,2})==.234375f && punctualWeight(l,{0,0,4})==0.f);
    require(punctualWeight(rig.sample(2,root,all),{1,100,800})==1.f);

    // A ribbon illuminates its ends but leaves equally distant points
    // above/below it dark. Its profile converges to the authored cone.
    Light strip;
    strip.type=LightType::Spot;
    strip.falloff=LightFalloff::Punctual;
    strip.radius=0.f;
    strip.intensity=16.f;
    strip.direction={0,0,-1};
    strip.innerCone=.15f;
    strip.outerCone=.3f;
    require(punctualWeight(strip,{.11f,0,-.02f})==0.f);
    strip.sourceSpan={.14f,0,0};
    strip.sourceCrossSpan={0,.004f,0};
    require(punctualWeight(strip,{.11f,0,-.02f})>0.f && punctualWeight(strip,{0,.11f,-.02f})==0.f);
    require(punctualWeight(strip,{0,0,-10.f})==.01f);
    asset.lights[0].light=strip;
    asset.lights[0].extras=R"({"vehicleLight":{"role":"headlight","element":"drl"}})";
    asset.lights.push_back({1,strip,"stop",R"({"vehicleLight":{"role":"brake","element":"stop"}})"});
    asset.lights.push_back({1,strip,"tail",R"({"vehicleLight":{"role":"tail","element":"guide"}})"});
    const VehicleLightRig leds(asset);
    const auto mounted=leds.sample(0,root,all);
    require(length(mounted.sourceSpan-V3{-.28f,0,0})<1.e-6f);
    require(length(mounted.sourceCrossSpan-V3{0,.008f,0})<1.e-6f);
    require(mounted.intensity==strip.intensity && mounted.outerCone==strip.outerCone);
    VehicleLampState night{true,false,false,0},brake{false,true,false,0};
    require(leds.lens(VehicleLampKind::Tail,1,night,LensCircuit::Brake).r==0.f);
    require(leds.lens(VehicleLampKind::Tail,1,brake,LensCircuit::Tail).r==0.f);
    require(leds.lens(VehicleLampKind::Tail,1,brake,LensCircuit::Brake).r>0.f);
    require(leds.lens(VehicleLampKind::Tail,1,night,LensCircuit::Tail).r>0.f);

    // Each bank keeps its luminous energy when tiny LED sources merge.
    // The high stop remains independent and cannot trigger a daytime tail.
    jsd::SceneAsset traffic;
    traffic.nodes.resize(4);
    for (unsigned j=0;j<4;++j) {
        traffic.nodes[j].translation={j==3u?0.f:.40f+.08f*float(j),j==3u?1.2f:.7f,-2.f};
        strip.color={1.f,.04f,.02f,1.f};
        strip.intensity=j==0u?3.f:j==1u?5.f:16.f;
        traffic.lights.push_back({j,strip,"",j<2u?R"({"vehicleLight":{"role":"tail","element":"guide"}})":
            j==2u?R"({"vehicleLight":{"role":"brake","element":"stop"}})":
                R"({"vehicleLight":{"role":"brake","element":"stopBar"}})"});
    }
    const VehicleLightRig npc(traffic);
    require(npc.rearBank(0,all).intensity==0.f && npc.rearBank(1,{}).intensity==0.f);
    require(npc.rearBank(2,night).intensity==0.f && npc.rearBank(2,brake).intensity==16.f);
    require(npc.rearBank(1,brake).intensity==16.f && npc.rearBank(1,all).intensity==24.f);
    const auto& bank=npc.rearBank(1,night);
    require(bank.intensity==8.f && std::abs(bank.position.x-.45f)<1.e-5f && bank.sourceSpan.x>.17f);
    using namespace relay::scene_detail;
    // The wider brake halo follows the pedal. The running profile and
    // the traffic profile keep their original size and gain.
    const auto released=rearHalo(0.f,true),halfBrake=rearHalo(.5f,true);
    const auto fullBrake=rearHalo(1.f,true),trafficBrake=rearHalo(1.f,false);
    require(released.brake==0.f && trafficBrake.brake==1.f && fullBrake.brake>trafficBrake.brake);
    for (float thickness:{.003f,.025f,.12f}) {
        const float base=std::clamp(.047f+1.6f*thickness,.066f,.22f);
        require(released.radius(thickness)==base && trafficBrake.radius(thickness)==base);
        require(halfBrake.radius(thickness)>base && fullBrake.radius(thickness)>halfBrake.radius(thickness));
        require(fullBrake.radius(thickness)<=.30f);
    }
    for (unsigned quality=0;quality<4;++quality) {
        for (const float mist:{.04f,.56f,.93f}) {
            const float edge=npcRearRange(470.f,mist);
            float prev=1.f;
            for (float distance=0.f;distance<=edge;distance+=.5f) {
                const float vis=npcRearVisibility(distance,mist,470.f);
                const float farBank=npcRearBankBlend(distance,quality);
                float energy=farBank*vis*bank.intensity;
                for (unsigned j=0;j<2;++j)
                    energy+=npc.rendered(j,identity,night,true,(1.f-farBank)*vis,1.f,0.f).intensity;
                require(vis<=prev && prev-vis<.02f && std::abs(energy-vis*bank.intensity)<1.e-5f);
                prev=vis;
            }
            require(npcRearVisibility(edge,mist,470.f)==0.f && prev<.001f);
        }
    }
    const auto hit=rearMirror(bank.position,{0,1.3f,-365.f},{},{0,1,0});
    require(hit.range>78.f && npcMirrorReach(1.f,hit.range)>hit.range && npcMirrorReach(0.f,hit.range)==0.f);

    // Auxiliary cones must never produce a second ground pattern. Retain
    // all authored data for inspection and the DRL for visible emission.
    jsd::SceneAsset beams;
    beams.nodes.resize(2);
    for (unsigned j=0;j<2;++j) {
        beams.nodes[j].translation={j?.70f:-.70f,.65f,2.f};
        Light optic=strip;
        optic.direction=normalized({0,-.06f,1.f});
        optic.radius=96.f;
        optic.color={1,1,1,1};
        optic.intensity=16000.f;
        optic.sourceSpan=optic.sourceCrossSpan={};
        beams.lights.push_back({j,optic,"Apron",R"({"vehicleLight":{"role":"headlight"}})"});
        optic.intensity=14000.f;
        beams.lights.push_back({j,optic,"",R"({"vehicleLight":{"role":"headlight","element":"projector"}})"});
        optic.intensity=18000.f;
        beams.lights.push_back({j,optic,"",R"({"vehicleLight":{"role":"headlight","element":"spread"}})"});
        optic.intensity=16.f;
        optic.sourceSpan={.24f,0,0};
        optic.sourceCrossSpan={0,.004f,0};
        beams.lights.push_back({j,optic,"",R"({"vehicleLight":{"role":"headlight","element":"drl"}})"});
    }
    const VehicleLightRig fan(beams);
    require(fan.size()==8);
    for (unsigned i=0;i<8;++i) {
        const auto raw=fan.sample(i,identity,night);
        const auto source=fan.rendered(i,identity,night,false);
        require(raw.intensity>0.f && raw.radius==96.f && raw.outerCone==strip.outerCone);
        require(fan.rendered(i,identity,{},false).intensity==0.f);
        if (i%4u==0 || i%4u==2) { require(source.intensity==0.f); continue; }
        validatePunctual(source);
        require(length(source.position-beams.nodes[i/4u].translation)<1.e-5f);
        if (i%4u==3) {
            require(source.intensity==16.f && source.radius==.24f && !vehicleLowBeam(source));
            continue;
        }
        require(source.intensity==14000.f && source.spotPattern==SpotPattern::LowBeam);
        const auto passing=fan.rendered(i,identity,night,true,1.f,.5f);
        require(passing.intensity==7000.f && passing.spotPattern==SpotPattern::TrafficLowBeam);
        require(std::abs(360.f*source.outerCone/pi-76.5f)<.0001f);
        require(passing.outerCone==source.outerCone);
        const auto fitted=lowBeamLightCandela(source.position,source.direction,14000.f,96.f);
        require(fitted.outerCone==source.outerCone && fitted.spotPattern==SpotPattern::LowBeam);
        const auto fittedNpc=lowBeamLightCandela(source.position,source.direction,660.f,118.f,
                                                 {1.f,1.f,1.f,1.f},SpotPattern::TrafficLowBeam);
        require(fittedNpc.outerCone==source.outerCone);
        for (float sign:{-1.f,1.f}) {
            const auto response=[&](float angle) {
                return lowBeamWeight(normalized({sign*std::tan(angle*pi/180.f),-.03f,1.f}),
                                     source.direction,std::cos(source.outerCone));
            };
            require(response(0)>.8f && response(12)>.72f*response(0));
            require(response(12)>response(30) && response(30)>response(35));
            require(response(35)>response(37) && response(37)>0.f && response(37)<.01f);
            require(response(38.25f)<1.e-6f && response(39)==0.f);
        }
        require(lowBeamWeight({0,0,1},source.direction,std::cos(source.outerCone))==0.f);
    }

    // Check distance in metres, including projectors without a KHR range.
    // These weights multiply the inverse-square and native range response.
    require(lowBeamRangeWeight(0.f,96.f)==1.f && lowBeamRangeWeight(0.f,0.f)==1.f);
    require(lowBeamRangeWeight(55.f*55.f,0.f)==.5f);
    for (float range:{0.f,48.f,96.f,118.f,195.f}) {
        float previous=1.f;
        for (int step=1;step<=880;++step) {
            const float distance=.25f*float(step);
            const float weight=lowBeamRangeWeight(distance*distance,range);
            require(std::isfinite(weight) && weight>=0.f && weight<=previous && previous-weight<.02f);
            require((weight>0.f)==(range==0.f || distance<range));
            previous=weight;
        }
    }
    const auto focused=fan.rendered(1,identity,night,false);
    const auto ray=normalized(V3{0.f,-.03f,1.f});
    const float angular=lowBeamWeight(ray,focused.direction,std::cos(focused.outerCone));
    for (float metres:{8.f,25.f,55.f,75.f,92.f}) {
        const float q=metres*metres/(focused.radius*focused.radius);
        const float estimate=punctualWeight(focused,focused.position+ray*metres)*metres*metres;
        require(std::abs(estimate-angular*(1.f-q*q)*lowBeamRangeWeight(metres*metres,focused.radius))<.00002f);
    }

    // Two bands in the same primitive must leave a hollow middle.
    jsd::SceneAsset bands;
    bands.nodes.resize(1);
    bands.nodes[0].name="LOD0/taillamp_pos";
    bands.nodes[0].meshes.push_back(0);
    bands.materials.resize(1);
    bands.materials[0].name="Tail lens";
    bands.meshes.resize(1);
    auto& mesh=bands.meshes[0];
    mesh.material=0;
    for (float y:{.65f,.73f}) {
        for (auto v:{V3{.4f,y,-2},V3{.7f,y,-2},V3{.7f,y+.01f,-2},V3{.4f,y+.01f,-2}})
            mesh.vertices.emplace_back().p=v;
    }
    mesh.indices={0,1,2,2,3,0,4,5,6,6,7,4};
    const auto geometry=readBrakeLenses(bands,0.f);
    const auto& lamp=geometry[0].side[1];
    require(lamp.count>4 && lamp.patchCount>=4);
    for (unsigned i=0;i<lamp.count;++i)
        require(std::abs(lamp.sections[i].point.y-.695f)>.03f);
    for (float detail:{0.f,.25f,.75f,1.f}) {
        float total=0.f;
        lamp.emit({},detail,[&](const BrakeLens::Patch& patch,unsigned id) {
            total+=patch.weight;
            if (id) require(std::abs(patch.point.y-.695f)>.03f && length(patch.crossSpan)<.006f);
        });
        require(std::abs(total-1.f)<.00001f);
    }
    // A tall housing with widely separated horizontal bars must not
    // collapse into one source between them when compacting the profile.
    for (unsigned i=0;i<8;++i) {
        const float base=i<4?.32f:.80f;
        mesh.vertices[i].p.y=base+((i%4)>=2?.032f:0.f);
    }
    const auto sparse=readBrakeLenses(bands,0.f);
    const auto& bars=sparse[0].side[1];
    bool upper=false,lower=false;
    for (unsigned i=0;i<bars.patchCount;++i) {
        const float y=bars.patches[i].point.y;
        require(y<.36f || y>.79f);
        upper|=y>.79f;
        lower|=y<.36f;
    }
    require(upper && lower);

    // Author a separate brake strip between the two running guides.
    // Its tint and location must both follow the stop circuit.
    traffic.nodes.emplace_back().name="LOD0/taillamp_pos";
    traffic.nodes.back().meshes={0,1};
    traffic.materials=bands.materials;
    traffic.materials.emplace_back().name="Stop lens";
    traffic.meshes=bands.meshes;
    auto& cells=traffic.meshes.emplace_back();
    cells.material=1;
    for (auto v:{V3{.4f,.55f,-2},V3{.7f,.55f,-2},V3{.7f,.57f,-2},V3{.4f,.57f,-2}})
        cells.vertices.emplace_back().p=v;
    cells.indices={0,1,2,2,3,0};
    const auto segmented=readBrakeLenses(traffic,0.f);
    const auto& stops=segmented[0].side[1];
    require(stops.count>0 && segmented[0].brakeTint[0].r==0.f);
    require(segmented[0].brakeTint[1].g==.04f && segmented[0].brakeTint[2].r==1.f);
    for (unsigned j=0;j<stops.count;++j)
        require(std::abs(stops.sections[j].point.y-.56f)<.001f);
    traffic.lights[2].light.intensity=0.f;
    const auto unpowered=readBrakeLenses(traffic,0.f);
    require(unpowered[0].brakeTint[1].r==0.f && unpowered[0].brakeTint[2].r==1.f);
}

void checkBatches(jsd::MeshAsset& input) {
    using Vertex = rf::gfx::Vertex;
    static_assert(sizeof(Vertex) == 12 * sizeof(float));
    const auto count = input.indices.empty() ? input.vertices.size() : input.indices.size();
    std::size_t next = 0, batches = 0;
    // Borrow even the fast path buffers. Check the original triangle stream
    // including seams, vertex colors and winding, independently of the GPU.
    jsd::detail::stageRigidTriangles(input, [&](const std::vector<Vertex>& v, const std::vector<unsigned>& ix) {
        const auto n = ix.empty() ? v.size() : ix.size();
        if (!n || n % 3 || v.size()*sizeof(Vertex)+ix.size()*sizeof(unsigned)>3u*1024u*1024u)
            throw std::runtime_error("Invalid staged vehicle mesh batch");
        ++batches;
        for (std::size_t k=0; k<n; ++k,++next) {
            const auto& expected=input.vertices.at(input.indices.empty()?next:input.indices.at(next));
            const auto& observed=v.at(ix.empty()?k:ix[k]);
            if (std::memcmp(&expected,&observed,sizeof(Vertex)))
                throw std::runtime_error("Vehicle upload changed a vertex or its triangle order");
        }
    });
    if (next!=count || !batches) throw std::runtime_error("Incomplete vehicle upload");
    if (input.vertices.size()*sizeof(Vertex)+input.indices.size()*sizeof(unsigned)<=jsd::detail::rigidBatchBytes
        && batches!=1) throw std::runtime_error("Small mesh was needlessly split");
}

void checkBodyEngineIntegrity() {
    relay::Damage wear;
    wear.tires.fill(1.f);
    wear.aero=1.f;
    wear.alignment=-.9f;
    if (wear.bodyEngineIntegrity()!=1.f)
        throw std::runtime_error("Wear alone triggered a HUD damage warning");
    wear.body=.25f;
    if (wear.bodyEngineIntegrity()!=.75f)
        throw std::runtime_error("Body damage did not affect HUD status");
    wear.engine=.875f;
    if (wear.bodyEngineIntegrity()!=.125f)
        throw std::runtime_error("Critical engine damage was hidden by body status");
    wear.engine=.98f;
    if (wear.bodyEngineIntegrity()!=0.f)
        throw std::runtime_error("Failed engine did not register as wrecked");
    wear.engine=0.f;
    wear.body=.995f;
    if (wear.bodyEngineIntegrity()!=0.f)
        throw std::runtime_error("Destroyed body did not register as wrecked");
}

void checkPaint() {
    using namespace relay;
    using namespace relay::vehicle_material;
    const auto pigment=bodyPigment("Paint atlas 0d5ab3");
    if (!pigment.imported || !pigment.mixed || pigment.reference!=0x0d5ab3u ||
        bodyPigment("Tyre").imported || bodyPigment("Tail lens").imported ||
        bodyPigment("Paint panel zz0000").imported || validPaint(paintCount))
        throw std::runtime_error("Invalid paint material classification");
    Career career;
    constexpr Color source{.68f,.12f,.09f,1.f};
    constexpr Color modelDefault{.25f,1.f,.0625f,1.f};
    const auto initial=career.car().body.installed;
    const auto black=paintColor(blackPaintCode,source,modelDefault);
    if (initial.paint!=0u || paintPrice(initial.paint)!=0u || paintPrice(blackPaintCode)!=0u ||
        black.r>.01f || black.g>.01f || black.b>.01f ||
        paintColor(initial.paint,source,modelDefault).r!=modelDefault.r ||
        paintColor(vehiclePaint(0u,true),source,modelDefault).r!=source.r || partFinishColor(1u,source).r!=source.r)
        throw std::runtime_error("Player default, NPC livery or factory part color changed");
    for (const auto slot:glb::players) {
        const auto& spec=carSpec(CarClass(slot));
        const auto color=paintColor(0u,spec.color,spec.defaultPaint);
        if (!spec.stats || spec.stats->defaultColor.empty()) {
            if (color.r!=jetBlack.r || color.g!=jetBlack.g || color.b!=jetBlack.b)
                throw std::runtime_error("Lost legacy player paint fallback");
            continue;
        }
        const auto srgb=[](float x) {
            return unsigned(std::lround(255.f*(x<=.0031308f?12.92f*x:1.055f*std::pow(x,1.f/2.4f)-.055f)));
        };
        const auto rgb=(srgb(color.r)<<16u)|(srgb(color.g)<<8u)|srgb(color.b);
        if (rgb!=std::stoul(std::string(spec.stats->defaultColor.substr(1)),nullptr,16) || color.a!=1.f)
            throw std::runtime_error("Model paint does not match the compiled sRGB default");
    }
    const auto panel=[&](unsigned code,float dirt,BodyPigment mask={}) {
        BodyStyle style;
        style.paint=static_cast<unsigned char>(code);
        rf::gfx::Material m;
        m.albedo=source;
        installedPaint(m,paintColor(code,source,modelDefault),style,CrashPart::Count,0.f,dirt,mask);
        return m;
    };
    const auto clean=panel(blackPaintCode,0.f), dusty=panel(blackPaintCode,1.f);
    const auto matte=panel(selectPaint(blackSwatch,unsigned(Coating::Matte)),0.f);
    const auto satin=panel(selectPaint(blackSwatch,unsigned(Coating::Satin)),0.f);
    if (clean.clearcoat<.99f || clean.indirectSpecular<.99f || clean.roughness>.20f || clean.clearcoatRoughness>.09f ||
        clean.clearcoatRoughness>=dusty.clearcoatRoughness || clean.clearcoat<=dusty.clearcoat ||
        matte.clearcoat>.05f || satin.clearcoat>.35f || matte.roughness<satin.roughness)
        throw std::runtime_error("Invalid lacquer, dirt or low-gloss response");
    for (const auto mask:{pigment,bodyPigment("Paint panel ffffff")}) {
        const auto m=panel(blackPaintCode,0.f,mask);
        const auto flags=unsigned(m.refinish[3])>>8u;
        if ((flags&8u) || bool(flags&4u)!=mask.mixed || m.refinish[1]!=clean.refinish[1] ||
            m.refinish[2]!=clean.refinish[2] || (unsigned(m.refinish[3])&255u)>23u)
            throw std::runtime_error("Imported panel did not receive the black pigment and polished coat");
        for (unsigned mode=0;mode<paintModes.size();++mode) {
            const auto body=panel(selectPaint(defaultSwatch,mode),0.f,mask);
            if (body.refinish[0]!=float(mask.reference) || body.refinish[1]!=float(0x80ff40u) ||
                (unsigned(body.refinish[3])>>8u&8u) || body.albedo.r!=source.r ||
                body.albedo.g!=source.g || body.albedo.b!=source.b)
                throw std::runtime_error("Default respray must retain the original GLB substrate");
        }
    }
    std::set<std::array<float,4>> modes;
    for (unsigned code=0;code<paintCount;++code) {
        auto& style=career.car().body.installed;
        style.paint=static_cast<unsigned char>(code);
        std::stringstream save;
        career.write(save);
        if (Career::read(save).car().body.installed.paint!=code ||
            selectPaint(paintBase(code),paintMode(code))!=code ||
            paintUnlockLevel(code)!=paintUnlockLevel(paintBase(code)))
            throw std::runtime_error("Paint code did not round-trip");
        rf::gfx::Material m;
        m.albedoTexture={5}; m.normalTexture={8}; m.ormTexture={3};
        installedPaint(m,paintColor(code,{1,1,1,1},modelDefault),style,CrashPart::Count,0.f,0.f,pigment);
        if (code && code<63u && (paintMode(code)!=code/9u || paintBase(code)!=(code%9u?code%9u:factorySwatch)))
            throw std::runtime_error("Existing color or coating ID changed");
        if (code>=64u && code<=69u && (paintBase(code)!=blackSwatch || paintMode(code)!=code-63u))
            throw std::runtime_error("Saved black coating changed to the model default");
        if ((m.refinish[3]!=0.f)!=(code!=factoryPaintCode) || m.albedoTexture.value!=5 ||
            m.normalTexture.value!=8 || m.ormTexture.value!=3)
            throw std::runtime_error("Paint changed the source atlas");
        if (paintBase(code)==5 && paintMode(code)) modes.insert(m.refinish);
    }
    if (modes.size()!=6) throw std::runtime_error("Missing or identical coating response");
}

void checkBoundaries() {
    jsd::MeshAsset test;
    test.vertices.resize(3);
    test.vertices[1].u=1.f;
    test.vertices[2].n.x=-1.f;
    const auto capacity=(jsd::detail::rigidBatchBytes-3*sizeof(rf::gfx::Vertex))/sizeof(unsigned);
    for (std::size_t i=0;i<capacity;++i) test.indices.push_back(unsigned(i%3));
    checkBatches(test);
    test.indices.insert(test.indices.end(),{1,1,2});
    checkBatches(test);
    test.indices.back()=3;
    bool caught=false;
    try {
        jsd::detail::stageRigidTriangles(test,[](const auto&,const auto&){});
    } catch (const std::out_of_range&) { caught=true; }
    if (!caught) throw std::runtime_error("Bad staged index was accepted");
    test.indices.clear();
    test.vertices.resize(65538);
    test.vertices.back().v=.5f;
    checkBatches(test);
}
}

int main(int argc,char** argv) try {
    using namespace relay;
    checkCornerContact();
    checkTrafficStreaming();
    checkLightRig();
    checkBoundaries();
    checkBodyEngineIntegrity();
    checkPaint();
    if (argc!=2 && argc!=3) throw std::invalid_argument("Provide the vehicle asset root and optional package");
    const auto root=jsd::utf8_path(argv[1]);
    if (argc==3) jsd::mountAssetPackages(root,{jsd::utf8_path(argv[2])},{'A','R','P','A','K','M','1',0});
    unsigned tested=0;
    std::set<std::string> stems;
    const auto requireAsset=[&](CarClass model) {
        const auto stem=std::string(vehicleAssetStem(model));
        if (!jsd::assetFileExists(root/"vehicles"/(stem+".glb")))
            throw std::runtime_error("Missing runtime car "+stem);
        return stem;
    };
    for (unsigned i=unsigned(CarClass::GritlineCompact);i<carModelCount;++i)
        requireAsset(availableModel(CarClass(i)));
    std::vector<CarClass> fleet(playableCars.begin(),playableCars.end());
    for (unsigned i=firstNpc;i<carModelCount;++i) {
        if (playableCar(CarClass(i)) || !installedTraffic(CarClass(i)))
            throw std::runtime_error("NPC vehicle leaked into player slots");
        fleet.push_back(CarClass(i));
    }
    for (const auto model:fleet) {
        const auto stem=requireAsset(model);
        if (!stems.insert(stem).second) throw std::runtime_error("Duplicate car "+stem);
        const auto& spec=carSpec(model);
        if (!activeGlbCar(model)) continue;
        const auto& row=vehicleEntry(model);
        if (!(spec.mass>0.f && spec.torque>0.f && spec.powerKw>0.f) ||
            (row.massKg>0.f && row.massKg!=spec.mass) ||
            (row.torqueNm>0.f && row.torqueNm!=spec.torque) ||
            (row.powerKw>0.f && row.powerKw!=spec.powerKw))
            throw std::runtime_error("Incorrect vehicle ratings for "+stem);
        std::cout<<"Loading "<<stem<<'\n';
        auto asset=jsd::loadGltf(root/"vehicles"/(stem+".glb"),{},jsd::MeshStorage::Indexed,jsd::GltfBudget::LargeIndexedGlb);
        const VehicleLightRig rig(asset);
        if (rig.authored()!=!asset.lights.empty() || rig.size()!=asset.lights.size())
            throw std::runtime_error("Lost punctual lights on "+stem);
        for(size_t index=0;index<rig.size();++index) {
            const auto& input=asset.lights[index].light;
            const auto light=rig.sample(index,rf::Mat4::identity(),{true,true,true,3u});
            if ((input.intensity>0 && input.intensity!=light.intensity) || light.radius!=input.radius ||
                light.innerCone!=input.innerCone || light.outerCone!=input.outerCone || input.type!=light.type)
                throw std::runtime_error("Modified light profile on "+stem);
        }
        std::cout<<"Authored light nodes "<<rig.size()<<'\n';
        scene_detail::finishRegistration(asset,30);
        const VehicleFitment fit(model,asset);
        if (!fit.body().valid || (!npcGlb(model) && !importedCarPrice(model))) throw std::runtime_error("Missing body or price");
        const auto lamps=readVehicleLamps(asset,spec.massCenter());
        const auto brakes=readBrakeLenses(asset,spec.massCenter(),rig);
        for (unsigned i=0;i<4;++i)
            if (!fit.wheel(i).tyre.valid) throw std::runtime_error("Missing tyre bounds");
        for (unsigned i=0;i<vehicleMeshLods;++i) {
            for (const auto part:{"body","wheel0","wheel1","wheel2","wheel3"}) {
                const auto name="LOD"+std::to_string(i)+"/"+part;
                if (std::ranges::none_of(asset.nodes,[&](const auto& n){ return n.name==name && !n.meshes.empty(); }))
                    throw std::runtime_error("Missing "+name);
            }
            if (lamps[i][0][0].normal.z<.1f || lamps[i][1][1].normal.z>-.1f)
                throw std::runtime_error("Light direction reversed");
            std::cout<<"LOD "<<i<<" brake lens samples "<<brakes[i].side[0].count<<' '<<brakes[i].side[1].count<<'\n';
        }
        if (playableCar(model)) {
            // Check the fitted opening in driver space for every imported body.
            // Neither the A-pillars nor the crown may cut the forward sightline.
            const auto eye=alignCockpit(model,asset,fit).eyes;
            const auto pane=scene_detail::fittedGlass(eye,spec.width);
            const auto rim=scene_detail::fittedRim(eye);
            const auto crown=rf::transformPoint(rim.chassis,{0,rim.halfHeight,0});
            const auto above=[&](V3 p){ return (p.y-eye.y)+.10f*(p.z-eye.z); };
            if (!(pane[0].x<eye.x && eye.x<pane[1].x && pane[2].x<eye.x && eye.x<pane[3].x &&
                  pane[0].z>eye.z+.034f && pane[2].z>pane[0].z &&
                  above(pane[0])>0.f && above(pane[2])<0.f &&
                  crown.z>eye.z+.034f && above(crown)<-.04f))
                throw std::runtime_error("Obstructed cockpit sightline for "+stem);
        }
        auto shadow=vehicle_shadow::withCasters(std::move(asset),fit.body().min.z,fit.body().max.z,playableCar(model));
        if (shadow.nodes.empty() || shadow.nodes.back().name!=vehicle_shadow::tyreNode)
            throw std::runtime_error("Cannot build shadow mesh");
        for (auto& node:shadow.nodes) if (node.name.starts_with("LOD0/"))
            for (const auto index:node.meshes) checkBatches(shadow.meshes.at(index));
        ++tested;
    }
    if (tested!=glb::active+glb::npc.size()) throw std::runtime_error("Catalog mismatch");
    std::cout<<tested<<" GLB vehicles passed\n";
    return 0;
} catch (const std::exception& e) {
    std::cerr<<e.what()<<'\n';
    return 1;
}
