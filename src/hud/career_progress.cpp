#include "hud_detail.hpp"
#include "career_workshops.hpp"

namespace relay {

using namespace hud_detail;

Choice Interface::careerProgress(const Career& profile,const UiInput& input,int& focus) {
    const unsigned level=profile.level();
    const auto& character=careerProfile(profile.character());
    constexpr Color locked{.27f,.34f,.39f,1};
    header(character.name,"Career progression");
    panel({43,118,1194,170},ink,character.accent);
    label("LEVEL "+std::to_string(level)+" / 20",64,139,23,white,Display);
    label(std::to_string(profile.experience())+" TOTAL XP",65,169,13,muted,Mono);
    const unsigned floor=careerExperienceForLevel(level);
    const unsigned ceiling=careerExperienceForLevel(level+1u);
    right(level==careerMaximumLevel?"MAX LEVEL":std::to_string(ceiling-profile.experience())+" XP TO NEXT LEVEL",
        1216,145,13,character.accent,Mono);
    constexpr float first=79.f, nodeStep=59.f;
    renderer_.line(first,213.f,first+19.f*nodeStep,213.f,locked,3.f);
    const float fraction=level==careerMaximumLevel?0.f:
        float(profile.experience()-floor)/float(ceiling-floor);
    renderer_.line(first,213.f,first+(float(level-1u)+fraction)*nodeStep,213.f,character.accent,3.f);
    for (unsigned node=1;node<=careerMaximumLevel;++node) {
        const float x=first+float(node-1u)*nodeStep;
        const auto color=node<=level?character.accent:locked;
        const float radius=node==level?10.f:6.f;
        renderer_.roundedRect(x-radius,213.f-radius,2.f*radius,2.f*radius,radius,color);
        const auto number=std::to_string(node);
        label(number,x-measure(number,12.f,Mono)*.5f,236.f,12.f,node==level?white:color,Mono);
    }

    std::array<WorkshopAccess,upgradeTiers.size()> grades{};
    for (const auto& site:cityLayout().garages()) {
        if (site.kind!=Facility::Tuning) continue;
        const auto access=workshopAccess(&site,true);
        grades[unsigned(access.highest)]=access;
    }
    for (unsigned tier=1;tier<grades.size();++tier) {
        const auto& access=grades[tier];
        label(upper(access.grade)+" SHOPS  /  LEVEL "+std::to_string(access.enterLevel),
            64.f+401.f*float(tier-1u),263.f,12.f,access.permits(level)?character.accent:locked,Mono);
    }

    const auto branch=[&](float x,std::string_view title,std::span<const std::string_view> stages) {
        panel({x,311,383,280},ink,character.accent);
        label(title,x+19.f,330.f,21.f,white,Display);
        label(stages[0],x+219.f,371.f,11.f,muted,Mono);
        label(stages[1],x+274.f,371.f,11.f,muted,Mono);
        label(stages[2],x+329.f,371.f,11.f,muted,Mono);
    };
    const auto row=[&](float x,unsigned index,std::string_view name,std::array<unsigned,3> levels) {
        const float y=397.f+float(index)*22.5f;
        label(name,x+19.f,y,13.f,white);
        renderer_.line(x+236.f,y+9.f,x+346.f,y+9.f,locked,1.f);
        for (unsigned step=0;step<levels.size();++step) {
            const float node=x+236.f+55.f*float(step);
            const auto inkColor=levels[step]<=level?character.accent:locked;
            renderer_.roundedRect(node-17.f,y-1.f,34.f,20.f,5.f,ink);
            const auto number=std::to_string(levels[step]);
            label(number,node-measure(number,12.f,Mono)*.5f,y,12.f,inkColor,Mono);
        }
    };
    constexpr std::array<std::string_view,3> stages{"BASIC","PERF","RACE"};
    constexpr std::array<std::string_view,3> bodyStages{"STREET","SPORT","CIRCUIT"};
    struct BranchPart { UpgradePart part; std::string_view name; };
    constexpr std::array<BranchPart,4> powertrain{{{UpgradePart::Engine,"Engine"},{UpgradePart::Transmission,"Transmission"},
        {UpgradePart::Supercharger,"Supercharger"},{UpgradePart::Nitrous,"Nitrous"}}};
    constexpr std::array<BranchPart,4> chassis{{{UpgradePart::Tires,"Tires"},{UpgradePart::Brakes,"Brakes"},
        {UpgradePart::Suspension,"Suspension"},{UpgradePart::Aero,"Aerodynamics"}}};
    const auto performance=[&](float x,std::string_view title,std::span<const BranchPart> parts) {
        branch(x,title,stages);
        for (unsigned index=0;index<parts.size();++index) {
            const auto& part=parts[index];
            row(x,index,part.name,{workshopUnlockLevel(part.part,UpgradeTier::Street),
                workshopUnlockLevel(part.part,UpgradeTier::Performance),workshopUnlockLevel(part.part,UpgradeTier::Racing)});
        }
    };
    performance(43.f,"Powertrain",powertrain);
    performance(449.f,"Chassis",chassis);
    branch(854.f,"Bodywork",bodyStages);
    for (unsigned index=0;index<bodyKitParts.size();++index) {
        const auto part=bodyKitParts[index];
        row(854.f,index,bodyPartName(part),{bodyUpgradeUnlockLevel(part,1),bodyUpgradeUnlockLevel(part,2),
            bodyUpgradeUnlockLevel(part,3)});
    }
    const std::array<Button,1> rows{{{"Back to career",""}}};
    footer("ENTER / A  RETURN    ESC  BACK");
    return buttons(rows,{43,617,282,37},43.f,input,focus);
}

} // namespace relay
