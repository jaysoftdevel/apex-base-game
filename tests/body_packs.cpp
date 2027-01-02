#include "body_pack_asset.hpp"

#include <cmath>
#include <filesystem>
#include <iostream>
#include <set>
#include <stdexcept>
#include <string>

namespace {
using namespace relay;
namespace fs=std::filesystem;
void check(bool valid,const char* why) {
    if (!valid) throw std::runtime_error(why);
}

// Check the actual fitted coordinates after the game importer has split
// the sills and generated the carbon UVs. Every arch style has to match
// both ends of each sill and both sides of each bumper, in any combination.
void checkSeams(const jsd::SceneAsset& pack) {
    using Sample=std::array<float,5>;
    std::array<std::set<Sample>,bodyOptionsFor(BodyPart::Flares)-1> arches;
    const auto visit=[&](const auto& node,auto apply) {
        for (auto index:node.meshes) {
            const auto& mesh=pack.meshes.at(index);
            if (!pack.materials.at(mesh.material).name.starts_with("Paint")) continue;
            for (const auto& v:mesh.vertices)
                apply(Sample{v.p.x,v.p.y,v.p.z,v.u,v.v});
        }
    };
    for (const auto& node:pack.nodes) {
        const auto key=body_pack::choice(node.name);
        if (key.part==BodyPart::Flares)
            visit(node,[&](Sample sample) { arches.at(key.variant-1).insert(sample); });
    }
    for (const auto& node:pack.nodes) {
        const auto part=body_pack::choice(node.name).part;
        const bool sill=part==BodyPart::Skirts;
        if (!sill && part!=BodyPart::FrontBumper && part!=BodyPart::RearBumper) continue;
        for (const auto& arch:arches) {
            std::array<std::set<Sample>,2> contacts;
            visit(node,[&](Sample sample) {
                if (arch.contains(sample)) contacts[sample[sill?2:0]>0.f].insert(sample);
            });
            for (const auto& ring:contacts)
                check(ring.size()>=22,"Missing position or carbon UV on a 22-point arch joint");
        }
    }
}

void checkPack(const fs::path& path,CarClass car) {
    // All six scenes in the source share one node list. Check the game
    // importer sees every slot, including choices absent in the first scene.
    auto pack=jsd::loadGltf(path,{},jsd::MeshStorage::Indexed);
    const auto& spec=carSpec(car);
    const auto bounds=body_pack::prepare(pack,spec);
    check(pack.nodes.size()==24u,"Expected 21 parts plus three separate right sill skins");
    checkSeams(pack);
    for (auto part:bodyAeroParts) {
        const auto& options=bounds[unsigned(part)];
        check(!options[0],"Stock option must not draw an extension");
        for (unsigned option=1;option<bodyOptionsFor(part);++option) {
            const auto& box=options[option];
            check(box && box->min.x<box->max.x && box->min.y<box->max.y &&
                  box->min.z<box->max.z,"Missing or empty workshop bounds");
        }
    }

    BodyStyle mixed;
    for (auto part:bodyAeroParts)
        mixed.options[unsigned(part)]=static_cast<unsigned char>(1u+unsigned(part)%3u);
    mixed.options[unsigned(BodyPart::Hood)]=4;
    check(installedBodyKit(mixed)==customBodyKit,"Mixed parts mistaken for a full kit");
    std::array<unsigned,4> count{};
    unsigned custom=0;
    for (const auto& node:pack.nodes) {
        const auto key=body_pack::choice(node.name);
        custom+=key.selected(mixed);
        for (unsigned kit=0;kit<count.size();++kit) {
            BodyStyle style;
            for (auto part:bodyAeroParts)
                style.options[unsigned(part)]=static_cast<unsigned char>(bodyKitChoice(part,kit));
            count[kit]+=key.selected(style);
        }
        const auto& box=*bounds[unsigned(key.part)][key.variant];
        bool skin=false;
        for (auto index:node.meshes) {
            const auto& mesh=pack.meshes.at(index);
            const bool coated=pack.materials.at(mesh.material).name.starts_with("Paint");
            skin|=coated;
            check(!mesh.indices.empty() && mesh.indices.size()%3u==0,"Invalid triangle count");
            for (auto v:mesh.indices) check(v<mesh.vertices.size(),"Invalid remapped index");
            for (const auto& vertex:mesh.vertices) {
                if (coated) {
                    check(std::isfinite(vertex.u) && std::isfinite(vertex.v),"Non-finite weave coordinates");
                    check(std::abs(rf::length(vertex.n)-1.f)<.002f,"Painted panel has a non-unit normal");
                }
                const auto p=vertex.p+V3{0,spec.ride,0};
                check(p.x>=box.min.x && p.x<=box.max.x && p.y>=box.min.y-.00001f &&
                      p.y<=box.max.y+.00001f && p.z>=box.min.z && p.z<=box.max.z,
                      "Fitted panel misses its camera bounds");
                if (key.part==BodyPart::Skirts)
                    check(key.panel==(p.x>0?CrashPart::RightSkirt:CrashPart::LeftSkirt),
                          "Paired skirts share the same damage panel");
            }
        }
        check(skin,"Body option is missing its paintable skin");
        BodyStyle finish;
        finish.options[unsigned(key.part)]=static_cast<unsigned char>(key.variant);
        check(!finish.carbon(key.part),"Carbon must be opt-in");
        finish.setCarbon(key.part,true);
        check(finish.carbon(key.part) && key.selected(finish),"Carbon changed the selected geometry");
        finish.setCarbon(key.part,false);
        check(!finish.carbon(key.part) && key.selected(finish),"Body colour changed the selected geometry");
    }
    check(count==std::array{0u,7u,7u,7u} && custom==7,"Invalid kit visibility");
}

void checkRejection() {
    for (const auto* bad:{"front_0","rear_4","hood_7","arches_1/pos","bad_2"}) {
        try { body_pack::choice(bad); }
        catch (const std::runtime_error&) { continue; }
        throw std::runtime_error(std::string("Invalid part accepted: ")+bad);
    }
}
void checkPaintSource() {
    jsd::SceneAsset car;
    for (const auto* name:{"Paint atlas 112233","Paint panel 334455","Paint panel 778899","Grille"}) {
        car.materials.emplace_back().name=name;
        car.meshes.emplace_back().material=int(car.materials.size())-1;
    }
    auto& node=car.nodes.emplace_back();
    node.name="LOD0/body";
    node.meshes={0,3};
    check(body_pack::shellPaint(car)==-1,"Copied an atlas or trim onto a painted part");
    car.meshes[1].indices.resize(3);
    car.meshes[2].indices.resize(9);
    node.meshes={0,1,2,3};
    check(body_pack::shellPaint(car)==2,"Dominant body pigment was not selected");
}
}

int main(int argc,char** argv) try {
    if (argc!=2) throw std::runtime_error("Specify the body GLB directory");
    const auto folder=fs::absolute(argv[1]);
    checkRejection();
    checkPaintSource();
    unsigned checked=0;
    for (auto car:playableCars) {
        const auto path=folder/(std::string(vehicleAssetStem(car))+".glb");
        if (!fs::is_regular_file(path)) continue; // User fleet additions may be stock-only.
        try { checkPack(path,car); }
        catch (const std::exception& e) { throw std::runtime_error(path.string()+": "+e.what()); }
        ++checked;
    }
    std::cout<<"Checked "<<checked<<" body packs, "<<checked*21<<" choices and "<<checked*3<<" kits\n";
    return 0;
} catch (const std::exception& e) {
    std::cerr<<e.what()<<'\n';
    return 1;
}
