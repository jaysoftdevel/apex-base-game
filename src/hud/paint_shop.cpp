#include "hud_detail.hpp"
#include "paint_finishes.hpp"

namespace relay {
using namespace hud_detail;

Choice Interface::paintShop(const MenuState& menu,const BodyProgress& progress,unsigned category,unsigned preview,
                            const UiInput& input,int& focus,unsigned level,const WorkshopAccess& access) {
    constexpr Color accent{.42f,.83f,.96f,1.f};
    const auto& spec=carSpec(menu.model);
    const bool paint=category==0u;
    const auto part=paint?BodyPart::Count:bodyKitParts[category-1u];
    const auto finish=paint?BodyKit{paintFinishes[preview].name,{},paintUnlockLevel(preview),paintFinishes[preview].price}:
        bodyKit(part,preview);
    const unsigned installed=paint?progress.installed.paint:progress.installed[part];
    const auto installedName=paint?paintFinishes[installed].name:bodyKit(part,installed).name;
    const bool owned=!paint && progress.has(part,preview);
    const auto stage=paint?paintWorkshopStage(finish.level):UpgradeTier(preview);
    const bool stocked=access.stocks(stage);
    const bool unlocked=access.permits(level) && stocked && (owned || level>=finish.level);
    const unsigned price=owned?0u:finish.price;
    const bool affordable=!menu.careerMode || menu.careerFunds>=price;
    const auto value=preview==installed?"FITTED":!stocked?"HIGHER-GRADE SHOP":
        !unlocked?"LEVEL "+std::to_string(std::max(finish.level,access.enterLevel)):
        !affordable?"NEED "+dollars(price-menu.careerFunds):price?dollars(price):owned?"OWNED":"FREE";
    header(access.name.empty()?"REFINISHING":access.name,menu.careerMode?"Body workshop":"Paint studio");
    panel({43,123,338,menu.careerMode?465.f:404.f},ink,accent);
    const auto nameSize=std::min(23.f,23.f*294.f/std::max(1.f,measure(spec.name,23.f,Display)));
    label(spec.name,60,141,nameSize,white,Display);
    const auto current=careerCarRating(menu.model,menu.tune,progress.installed);
    auto candidate=progress.installed;
    if (paint) candidate.paint=static_cast<unsigned char>(preview);
    else candidate.options[unsigned(part)]=static_cast<unsigned char>(preview);
    const auto next=careerCarRating(menu.model,menu.tune,candidate);
    label("CLASS "+std::to_string(current.raceClass)+" / SCORE "+std::to_string(current.score)+
        (next.score==current.score?"":" > "+std::to_string(next.score)),61,173,12,accent,Mono);
    label("FITTED  "+std::string(installedName),61,207,14,muted);
    if (menu.careerMode) label("LEVEL "+std::to_string(level)+"  /  "+dollars(menu.careerFunds),61,231,12,accent,Mono);
    if (paint) renderer_.rect(61,273,298,18,paintColor(preview,spec.color));
    else {
        const auto description=finish.description;
        constexpr float detailSize=13.f;
        auto split=description.size();
        while (split>0 && measure(description.substr(0,split),detailSize,Regular)>298.f) {
            const auto previous=description.rfind(' ',split-1u);
            if (previous==description.npos) break;
            split=previous;
        }
        label(description.substr(0,split),61,255,detailSize,muted);
        if (split<description.size()) label(description.substr(split+1u),61,274,detailSize,muted);
    }
    const std::array<Button,4> rows{{
        {"Part",paint?"Paint":std::string(bodyPartName(part)),true},
        {paint?"Finish":"Kit",std::string(finish.name),true},
        {paint?"Apply finish":"Fit kit",value,false,installed!=preview && unlocked && affordable},
        {"Back",""}
    }};
    constexpr std::array actions{PaintCategory,PaintSelect,PaintApply,PaintBack};
    const unsigned first=menu.careerMode?0u:1u;
    auto choice=buttons(std::span(rows).subspan(first),{58,311,308,37},43.f,input,focus);
    if (choice.row>=0) choice.row=actions[first+unsigned(choice.row)];
    if (menu.careerMode) label(upper(access.grade)+" SHOP  /  "+upper(upgradeTiers[unsigned(access.highest)])+" KITS",61,494,10,muted,Mono);
    if (!menu.status.empty()) label(menu.status,61,menu.careerMode?514.f:469.f,14,accent);
    footer("LEFT / RIGHT  PREVIEW    SCROLL  ZOOM    RIGHT DRAG  PAN    MIDDLE DRAG  ORBIT    ESC  BACK");
    return choice;
}
}
