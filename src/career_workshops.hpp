#pragma once

#include "city_layout.hpp"
#include "workshop.hpp"

namespace relay {

struct WorkshopAccess {
    std::string_view name,grade;
    unsigned enterLevel=1u;
    UpgradeTier highest=UpgradeTier::Racing;

    constexpr bool permits(unsigned driverLevel) const { return driverLevel>=enterLevel; }
    constexpr bool stocks(UpgradeTier stage) const { return stage<=highest; }
};

inline WorkshopAccess workshopAccess(const GarageSite* site,bool careerMode) {
    const auto name=site?site->label():std::string_view{"Garage"};
    if (!careerMode) return {name,"Open inventory"};
    if (!site) return {name,"Independent",1u,UpgradeTier::Street};
    switch (site->workshopBranch()) {
    case WorkshopBranch::CedarPass: case WorkshopBranch::Summit:
    case WorkshopBranch::VineFarm: case WorkshopBranch::BeaconHill:
    case WorkshopBranch::FenCross: case WorkshopBranch::SlateEnd:
        return {name,"Independent",1u,UpgradeTier::Street};
    case WorkshopBranch::NorthShore:
    case WorkshopBranch::Highridge: case WorkshopBranch::Foundry:
    case WorkshopBranch::Canal: case WorkshopBranch::Northwood:
        return {name,"Performance",5u,UpgradeTier::Performance};
    case WorkshopBranch::OrchardGrove:
    case WorkshopBranch::Glasshouse: case WorkshopBranch::EastMill:
        return {name,"Specialist",12u,UpgradeTier::Racing};
    default:
        return {name,"Service"};
    }
}

constexpr UpgradeTier paintWorkshopStage(unsigned unlockLevel) {
    return unlockLevel>=12u?UpgradeTier::Racing:unlockLevel>=5u?UpgradeTier::Performance:UpgradeTier::Street;
}

} // namespace relay
