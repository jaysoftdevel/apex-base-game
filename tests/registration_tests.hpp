#pragma once

#include "../apex-car-models/src/scene/registration.hpp"

namespace relay {
template<class Check>
void verifyRegistration(Check check) {
    jsd::SceneAsset car;
    car.materials.resize(1);
    car.materials[0].name="Plate";
    car.nodes.resize(2);
    car.nodes[0].name="coupe/interior";
    car.nodes[1].name="coupe/rear_deck";
    for (unsigned i=0;i<2;++i) {
        auto& mesh=car.meshes.emplace_back();
        mesh.material=0;
        mesh.vertices.resize(4);
        for (unsigned j=0;j<4;++j)
            mesh.vertices[j].p={j%2?.22f:-.22f,j<2?.06f:-.06f,0.f};
        car.nodes[i].meshes.push_back(int(i));
    }
    const auto original=car;
    scene_detail::finishRegistration(car,11);
    check(car.images.size()==2 && car.materials.size()==2 && car.meshes[0].material==0 &&
          car.meshes[1].material==1 && car.materials[0].albedo==-1 &&
          car.materials[1].albedo==0 && car.materials[1].emissive==1,"Registration paint stays on rear plate");
    const auto& paint=car.images[0];
    const auto red=[&](int x,int y){return paint.rgba[4*(y*paint.width+x)];};
    check(red(251,34)>150 && red(262,61)<45 && red(276,92)>150,"Plate separator has no stray letter strokes");
    const auto& corners=car.meshes[1].vertices;
    check(corners[0].u>corners[1].u && corners[0].v<corners[2].v,"Plate reads from chase camera");
    auto lod=original;
    scene_detail::finishRegistration(lod,11);
    check(car.images[0].rgba==lod.images[0].rgba && car.images[1].rgba==lod.images[1].rgba,
          "Registration stays fixed across mesh detail changes");
    auto npc=original;
    scene_detail::finishRegistration(npc,12);
    check(npc.images[0].rgba!=car.images[0].rgba,"Vehicle model determines registration");
}
}
