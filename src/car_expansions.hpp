#pragma once

// The player's existing save is authoritative. This companion file describes
// installed hardware and inventory for tools without granting parts on import.
#include "workshop.hpp"
#include <jsd/project.hpp>

#include <array>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>

namespace relay::expansions {

constexpr bool validOption(BodyPart part,unsigned installed,unsigned mask) {
    const auto count=bodyOptionsFor(part);
    return installed<count && mask<(1u<<count) && (mask&1u) && (mask&(1u<<installed));
}

class Report {
    using Json=jsd::project::Json;
    Json data_;

    static Json inventory(unsigned mask) {
        auto parts=Json::array();
        for (unsigned i=0;mask;++i,mask>>=1) if (mask&1u) parts.push_back(i);
        return parts;
    }

public:
    Report(CarClass active,std::string_view player={},unsigned character=0) {
        data_={{"schemaVersion",1},{"activeVehicle",vehicleAssetStem(active)},{"cars",Json::object()}};
        if (player.empty()) data_["profile"]={{"mode","sandbox"}};
        else data_["profile"]={{"mode","career"},{"characterId",character},{"driver",player}};
    }

    void add(CarClass car,const BodyProgress& body,const Tune& tune,const WorkshopProgress& workshop) {
        // Hidden slots retain their serialized data. vehicleAssetStem() would
        // map them to the starter car and generate duplicate JSON keys.
        if (!playableCar(car)) return;
        const auto id=std::string(vehicleAssetStem(car));
        const auto& style=body.installed;
        constexpr std::array names{"Factory","Street","Sport","Circuit","Custom"};
        auto& entry=data_["cars"][id];
        entry={{"slot",unsigned(car)},{"kit",names.at(installedBodyKit(style))},{"paint",unsigned(style.paint)},
               {"tuning",{{"power",tune.power},{"aero",tune.aero},{"efficiency",tune.efficiency}}}};
        // Asset node names are local to the vehicle. Factory components
        // have no overlay, so their node is explicitly null.
        struct Slot {BodyPart part; const char* key; const char* node;};
        constexpr std::array<Slot,bodyPartCount> slots{{
            {BodyPart::FrontBumper,"frontBumper","front"}, {BodyPart::RearBumper,"rearBumper","rear"},
            {BodyPart::Skirts,"sideSkirts","skirts"}, {BodyPart::Wing,"rearWing","wing"},
            {BodyPart::Hood,"hood","hood"}, {BodyPart::Flares,"wheelArches","arches"},
            {BodyPart::Exhaust,"exhaust",nullptr}, {BodyPart::Rims,"rims",nullptr},
            {BodyPart::Tint,"tint",nullptr}, {BodyPart::Underglow,"underglow",nullptr},
            {BodyPart::Grille,"grille",nullptr}, {BodyPart::Mirrors,"mirrors",nullptr},
            {BodyPart::Diffuser,"diffuser",nullptr}, {BodyPart::Canards,"canards",nullptr},
            {BodyPart::RoofIntake,"roofIntake",nullptr}, {BodyPart::HoodLatches,"hoodLatches",nullptr},
            {BodyPart::SideVents,"sideVents",nullptr}
        }};
        static_assert(bodyPartCount==17);
        for (const auto& slot:slots) {
            const auto part=slot.part;
            const auto option=style[part];
            const unsigned mask=body.owned[unsigned(part)];
            if (!validOption(part,option,mask)) throw std::runtime_error("Invalid body fitment or inventory");
            auto& target=entry["bodyParts"][slot.key];
            target={{"option",option},{"finish",style.finish(part)},{"owned",inventory(mask)}};
            if (slot.node) {
                target["material"]=!option?"factory":style.carbon(part)?"carbon":"bodyColor";
                target["style"]=names.at(bodyTierFor(part,option));
                target["node"]=nullptr;
                if (option) target["node"]=std::string(slot.node)+"_"+std::to_string(option);
                if (part==BodyPart::Hood) target["airIntakes"]=option>=4;
            }
        }
        constexpr std::array keys{"engine","transmission","brakes","tires","suspension","aerodynamics","nitrous","supercharger"};
        static_assert(keys.size()==upgradePartCount);
        for (unsigned i=0;i<upgradePartCount;++i) {
            const auto tier=unsigned(tune.parts[i]);
            if (tier>=upgradeTiers.size()) throw std::runtime_error("Invalid performance upgrade");
            auto& target=entry["performanceUpgrades"][keys[i]];
            target={{"tier",tier},{"stage",upgradeTiers[tier]},{"owned",inventory(workshop.owned[i] | (1u<<tier))}};
            const auto part=workshopKit(car,UpgradePart(i),tune.parts[i]);
            if (!part.name.empty()) target["name"]=part.name;
        }
    }

    std::string finish() const { return data_.dump(2)+"\n"; }
};

inline std::filesystem::path companion(std::filesystem::path file) {
    file.replace_extension(".expansions.json");
    return file;
}

inline std::optional<std::string> prior(const std::filesystem::path& file) {
    if (!std::filesystem::exists(file)) return std::nullopt;
    constexpr auto maxBytes=16u*1024u*1024u;
    if (!std::filesystem::is_regular_file(file)) throw std::runtime_error("Unexpected car expansion path");
    const auto size=std::filesystem::file_size(file);
    if (size>maxBytes) throw std::runtime_error("Unexpected car expansion file size");
    std::ifstream in(file,std::ios::binary);
    std::string old(static_cast<std::size_t>(size),'\0');
    if (!in.read(old.data(),static_cast<std::streamsize>(old.size())))
        throw std::runtime_error("Cannot read previous car expansions");
    return old;
}

// Install the derived file first and make the profile commit the last write.
// Restore the mirror if the second write fails. A crash between renames is
// repaired on the next validated load, without reading any JSON as game state.
template<class Write>
void commit(const std::filesystem::path& profile,std::string_view state,const std::string& report,Write write) {
    const auto file=companion(profile);
    const auto previous=prior(file);
    const bool changed=!previous || *previous!=report;
    if (changed) write(file,report);
    try {
        write(profile,state);
    } catch (...) {
        if (changed) {
            if (previous) write(file,*previous);
            else std::filesystem::remove(file);
        }
        throw;
    }
}

template<class Build,class Write>
void repair(const std::filesystem::path& profile,Build build,Write write) {
    try {
        const auto file=companion(profile);
        const auto report=build();
        if (prior(file)!=report) write(file,report);
    } catch (const std::exception& error) {
        std::cerr<<"Apex Relay could not refresh car expansions: "<<error.what()<<'\n';
    }
}

} // namespace relay::expansions
