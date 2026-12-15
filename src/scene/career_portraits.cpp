#include "career_portraits.hpp"
#include "career_portrait_mesh.hpp"
#include "career_profile.hpp"

namespace relay {

CareerPortraits::~CareerPortraits() {
    for (auto item:meshes_) renderer_.destroyMesh(item);
}

gfx::MeshId CareerPortraits::mesh(const Mesh& data) {
    const auto indexed=gfx::indexTriangleSoup(data);
    meshes_.push_back(renderer_.createIndexedMesh(indexed.vertices,indexed.indices));
    return meshes_.back();
}

void CareerPortraits::build(unsigned character,std::vector<gfx::Draw>& draws) {
    static_assert(careerHeadAssets.size()==careerCharacterCount);
    heads_.push_back(std::make_unique<CareerHeadArt>(renderer_,character));
    const auto& profile=careerProfiles.at(character);
    gfx::Material shirt{colored(profile.shirt,.81f)};
    shirt.roughness=.92f;
    shirt.surface=gfx::SurfaceKind::FabricWeave;
    shirt.surfaceWorld=false;
    shirt.detail={262.f,.045f,.030f,.18f};
    shirt.sheen=.10f;
    shirt.castLocalShadow=false;
    draws.push_back({mesh(career_portrait::shirt(profile.woman)),{},shirt,11486998u,rf::compose({0,-.593f,0},{})});

    uint64_t id=11487000u;
    for (const auto& part:heads_.back()->parts())
        draws.push_back({part.mesh,{},part.material,++id,Mat4::identity()});
}

} // namespace relay
