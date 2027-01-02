#include "career.hpp"
#include "car_expansions.hpp"
#include "body_catalog.hpp"
#include <chrono>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <sstream>

namespace {
using namespace relay;
namespace fs=std::filesystem;
using jsd::project::Json;
using jsd::project::atomicWrite;
void check(bool valid,const char* why) {
    if (!valid) throw std::runtime_error(why);
}

void testMaterials() {
    const auto model=playableCars.front();
    for (unsigned kit=1;kit<=3;++kit) {
        const auto plain=body_shop::quote({},body_shop::full,kit,true,BodyMaterial::BodyColor);
        const auto woven=body_shop::quote({},body_shop::full,kit,true,BodyMaterial::Carbon);
        check(woven.changed && woven.valid && woven.item.price==plain.item.price,"Material charged as an extra kit");
        check(careerCarRating(model,{},plain.proposed.installed).score==
              careerCarRating(model,{},woven.proposed.installed).score,"Material altered car score");
        check(!body_shop::quote(woven.proposed,body_shop::full,kit,true,BodyMaterial::Carbon).changed,
            "Same carbon finish offered twice");
        const auto restore=body_shop::quote(woven.proposed,body_shop::full,kit,true,BodyMaterial::BodyColor);
        check(restore.changed && !restore.item.price && restore.proposed==plain.proposed,"Paint refit failed");
        const auto painted=body_shop::quote(woven.proposed,body_shop::paint,5u,true);
        for (auto part:bodyAeroParts) check(painted.proposed.installed.carbon(part),"Respray removed carbon panels");
        for (unsigned section=2;section<8;++section) {
            const auto part=body_shop::partAt(section,true);
            const auto mixed=body_shop::quote(woven.proposed,section,bodyKitChoice(part,kit),true,BodyMaterial::BodyColor);
            check(mixed.changed && !mixed.item.price && !mixed.proposed.installed.carbon(part),"Individual refit failed");
            check(body_shop::currentMaterial(mixed.proposed.installed,body_shop::full,true)==BodyMaterial::Mixed,
                "Mixed material kit lost its status");
            check(body_shop::quote(mixed.proposed,body_shop::full,kit,true).proposed==mixed.proposed,
                "Opening kit selection overwrote mixed finishes");
            for (unsigned variant=1;variant<bodyOptionsFor(part);++variant) {
                const auto carbon=body_shop::quote(mixed.proposed,section,variant,true,BodyMaterial::Carbon);
                check(carbon.valid && carbon.proposed.installed.carbon(part),"Missing carbon variant");
                const auto stock=body_shop::quote(carbon.proposed,section,0u,true,BodyMaterial::Carbon);
                check(!stock.proposed.installed.finish(part) && !stock.item.price,"Factory part retained carbon");
            }
        }
        // The career, preference and checkpoint loaders share this byte stream.
        std::stringstream in;
        auto old=plain.proposed.installed;
        old.finishes[unsigned(BodyPart::Wing)]=9;
        writePartFinishes(in,old);
        writePartFinishes(in,woven.proposed.installed);
        BodyStyle restored=plain.proposed.installed;
        check(readPartFinishes(in,restored) && restored==old && !restored.carbon(BodyPart::Wing),
            "Legacy finish became carbon");
        check(readPartFinishes(in,restored) && restored==woven.proposed.installed,"Lost saved carbon finish");
        BodyStyle invalid;
        invalid.options[unsigned(BodyPart::Rims)]=1;
        invalid.finishes[unsigned(BodyPart::Rims)]=carbonFinishCode;
        std::stringstream bad;
        writePartFinishes(bad,invalid);
        check(!readPartFinishes(bad,invalid),"Carbon accepted on unsupported slot");
    }
}

void testReports() {
    static_assert(expansions::validOption(BodyPart::Hood,6,65));
    static_assert(!expansions::validOption(BodyPart::Hood,6,1));
    static_assert(!expansions::validOption(BodyPart::Hood,7,129));
    static_assert(!expansions::validOption(BodyPart::Wing,4,17));
    static_assert(!expansions::validOption(BodyPart::RearBumper,1,2));
    const auto model=playableCars.front();
    for (unsigned kit=0;kit<4;++kit) {
        const BodyProgress factory;
        const auto offer=body_shop::quote(factory,body_shop::full,kit,true);
        check(offer.valid && installedBodyKit(offer.proposed.installed)==kit,"Invalid six-part kit");
        expansions::Report report(model);
        for (auto car:playableCars) report.add(car,offer.proposed,{},{});
        const auto saved=Json::parse(report.finish());
        const auto& cars=saved.at("cars");
        check(saved.at("activeVehicle")==vehicleAssetStem(model),"Wrong active vehicle");
        check(cars.size()==playableCars.size() && saved.at("profile").at("mode")=="sandbox","Vehicle key collision");
        for (auto car:playableCars) {
            const auto& entry=cars.at(std::string(vehicleAssetStem(car)));
            check(entry.at("slot")==unsigned(car) && entry.at("kit")==body_shop::kitNames[kit],"Wrong kit or asset");
            const auto& parts=entry.at("bodyParts");
            check(parts.at("hood").at("material")==(kit?"bodyColor":"factory"),"Wrong hood material");
            check(parts.at("hood").at("airIntakes")==bool(kit>=2u),"Hood inlet mismatch");
            for (auto key:{"frontBumper","rearBumper","sideSkirts","rearWing","wheelArches"})
                check(parts.at(key).at("option")==kit && parts.at(key).at("node").is_null()==(kit==0),
                      "Incomplete kit");
            check(parts.at("hood").at("option")==bodyKitChoice(BodyPart::Hood,kit),"Wrong hood for full kit");
            check(entry.at("performanceUpgrades").size()==upgradePartCount,"Performance slot missing");
        }
    }
}

void testCareer(const fs::path& directory) {
    const auto profile=directory/"career.txt";
    const auto mirror=expansions::companion(profile);
    Career first(CareerCharacter::NadiaChen);
    auto& owned=first.car();
    const auto model=first.active();
    check(owned.workshop.apply(model,owned.tune,UpgradePart::Brakes,UpgradeTier::Street),"Brake upgrade failed");
    for (unsigned option=0;option<7u;++option) {
        check(owned.body.apply(BodyPart::Hood,option,20u),"Hood upgrade failed");
        owned.body.installed.setCarbon(BodyPart::Hood,option>=4u);
        first.save(profile);
        const auto restored=Career::load(profile);
        check(restored && restored->car().body==owned.body && restored->car().tune==owned.tune,
              "Career save lost installed hardware or inventory");
    }
    const auto original=expansions::prior(mirror).value();
    const auto report=Json::parse(original);
    const auto& entry=report.at("cars").at(std::string(vehicleAssetStem(model)));
    check(entry.at("kit")=="Custom" && entry.at("bodyParts").at("hood").at("node")=="hood_6",
          "Incorrect custom hood");
    check(entry.at("bodyParts").at("hood").at("material")=="carbon","Missing carbon material");
    check(entry.at("bodyParts").at("rearWing").at("material")=="factory","Factory material misreported");
    check(entry.at("performanceUpgrades").at("brakes").at("stage")=="Street","Wrong brake tier");
    check(report.at("profile").at("characterId")==unsigned(first.character()),"Wrong driver");
    const auto secondProfile=directory/"alternate"/"career.txt";
    Career second(CareerCharacter::OwenMalik);
    second.save(secondProfile);
    check(expansions::prior(mirror)==original,"Player data leaked across save slots");
    const auto other=Json::parse(expansions::prior(expansions::companion(secondProfile)).value());
    check(other.at("cars").at(std::string(vehicleAssetStem(model))).at("kit")=="Factory","Another player inherited parts");
    atomicWrite(mirror,"broken");
    check(Career::load(profile).has_value() && expansions::prior(mirror)==original,"Interrupted mirror not repaired");
    fs::remove(mirror);
    check(Career::load(profile).has_value() && expansions::prior(mirror)==original,"Older save not migrated");
    const auto before=expansions::prior(profile);
    bool failed=false;
    try {
        expansions::commit(profile,"bad","changed",[&](const fs::path& path,std::string_view contents) {
            if (path==profile) throw std::runtime_error("Simulated unavailable profile");
            atomicWrite(path,contents);
        });
    } catch (const std::runtime_error&) { failed=true; }
    check(failed && expansions::prior(profile)==before && expansions::prior(mirror)==original,"Partial commit");
    failed=false;
    try {
        expansions::commit(profile,"bad","changed",[&](const fs::path& path,std::string_view contents) {
            if (path==mirror) throw std::runtime_error("Simulated unavailable JSON");
            atomicWrite(path,contents);
        });
    } catch (const std::runtime_error&) { failed=true; }
    check(failed && expansions::prior(profile)==before && expansions::prior(mirror)==original,
          "A mirror failure overwrote the player save");
}
}

int main() try {
    testMaterials();
    testReports();
    const auto dir=fs::temp_directory_path()/("relay-expansions-"+std::to_string(
        std::chrono::steady_clock::now().time_since_epoch().count()));
    if (!fs::create_directory(dir)) throw std::runtime_error("Test directory already in use");
    try { testCareer(dir); }
    catch (...) {
        fs::remove_all(dir);
        throw;
    }
    fs::remove_all(dir);
    std::cout<<"Expansion save tests passed for "<<relay::playableCars.size()<<" vehicles\n";
} catch (const std::exception& e) {
    std::cerr<<e.what()<<'\n';
    return 1;
}
