// Verify the same files, matrices, plate fitting and optical geometry used by VehicleArt.
#include "vehicle.hpp"
#include "installed_finishes.hpp"
#include "career.hpp"
#include <sstream>
#include "vehicle_fitment.hpp"
#include "vehicle_lamps.hpp"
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

void checkPaint() {
    using namespace relay;
    using namespace relay::vehicle_material;
    const auto pigment=bodyPigment("Paint atlas 0d5ab3");
    if (!pigment.imported || !pigment.mixed || pigment.reference!=0x0d5ab3u ||
        bodyPigment("Tyre").imported || bodyPigment("Tail lens").imported ||
        bodyPigment("Paint panel zz0000").imported || validPaint(paintCount))
        throw std::runtime_error("Invalid paint material classification");
    Career career;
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
        installedPaint(m,paintColor(code,{1,1,1,1}),style,CrashPart::Count,0.f,0.f,pigment);
        if ((m.refinish[3]!=0.f)!=(code!=0u) || m.albedoTexture.value!=5 ||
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
    checkLightRig();
    checkBoundaries();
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
        const auto brakes=readBrakeLenses(asset,spec.massCenter());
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
