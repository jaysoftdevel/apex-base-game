// Verify the same files, matrices, plate fitting and optical geometry used by VehicleArt.
#include "vehicle.hpp"
#include "vehicle_fitment.hpp"
#include "vehicle_lamps.hpp"
#include "vehicle_shadow.hpp"
#include "scene/registration.hpp"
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
    checkBoundaries();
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
        auto shadow=vehicle_shadow::withCasters(std::move(asset),fit.body().min.z,fit.body().max.z);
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
