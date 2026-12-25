// Verify the same files, matrices, plate fitting and optical geometry used by VehicleArt.
#include "vehicle.hpp"
#include "vehicle_fitment.hpp"
#include "vehicle_lamps.hpp"
#include "vehicle_shadow.hpp"
#include "scene/registration.hpp"
#include <jsd/asset_package.hpp>
#include <jsd/filesystem.hpp>
#include <algorithm>
#include <iostream>
#include <stdexcept>
#include <set>
#include <string>

int main(int argc,char** argv) try {
    using namespace relay;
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
    for (const auto model:playableCars) {
        const auto stem=requireAsset(model);
        if (!stems.insert(stem).second) throw std::runtime_error("Duplicate car "+stem);
        const auto& spec=carSpec(model);
        if (!activeGlbCar(model)) continue;
        std::cout<<"Loading "<<stem<<'\n';
        auto asset=jsd::loadGltf(root/"vehicles"/(stem+".glb"),{},jsd::MeshStorage::Indexed,jsd::GltfBudget::LargeIndexedGlb);
        scene_detail::finishRegistration(asset,30);
        const VehicleFitment fit(model,asset);
        if (!fit.body().valid || !importedCarPrice(model)) throw std::runtime_error("Missing body or price");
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
        ++tested;
    }
    if (tested!=glb::active) throw std::runtime_error("Catalog mismatch");
    std::cout<<tested<<" GLB vehicles passed\n";
    return 0;
} catch (const std::exception& e) {
    std::cerr<<e.what()<<'\n';
    return 1;
}
