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
    const auto finish=paint?paintQuote(preview):
        bodyKit(part,preview);
    const unsigned installed=paint?progress.installed.paint:progress.installed[part];
    const auto installedName=paint?paintFinishes[paintBase(installed)].name:bodyKit(part,installed).name;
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
    panel({43,123,338,menu.careerMode?493.f:425.f},ink,accent);
    const auto nameSize=std::min(23.f,23.f*294.f/std::max(1.f,measure(spec.name,23.f,Display)));
    label(spec.name,60,141,nameSize,white,Display);
    const auto current=careerCarRating(menu.model,menu.tune,progress.installed);
    auto candidate=progress.installed;
    if (paint) candidate.paint=static_cast<unsigned char>(preview);
    else candidate.options[unsigned(part)]=static_cast<unsigned char>(preview);
    const auto next=careerCarRating(menu.model,menu.tune,candidate);
    label("CLASS "+std::to_string(current.raceClass)+" / SCORE "+std::to_string(current.score)+
        (next.score==current.score?"":" > "+std::to_string(next.score)),61,173,12,accent,Mono);
    auto fitted="FITTED  "+std::string(installedName);
    if (paint) fitted+=" / "+std::string(paintModes[paintMode(installed)].name);
    label(fitted,61,207,std::min(14.f,14.f*298.f/std::max(1.f,measure(fitted,14.f,Regular))),muted);
    if (menu.careerMode) label("LEVEL "+std::to_string(level)+"  /  "+dollars(menu.careerFunds),61,231,12,accent,Mono);
    Choice swatch;
    if (paint) {
        // The GLB factory colour can be a multicolour atlas. Mark that
        // swatch with an F instead of promising a guessed catalogue RGB.
        constexpr float spacing=300.f/paintColorCount;
        for (unsigned i=0;i<paintColorCount;++i) {
            const float x=63.f+spacing*i;
            const bool hovered=input.x>=x && input.x<x+spacing-2.f && input.y>=259.f && input.y<293.f;
            renderer_.rect(x,259,spacing-2.f,34,hovered?accent:i==paintBase(preview)?white:rule);
            if (hovered && input.click) {
                focus=menu.careerMode?1:0;
                swatch={PaintSelect,int(i)-int(paintBase(preview))};
            }
            renderer_.rect(x+2,261,spacing-6.f,30,paintColor(selectPaint(i,0u),slate,spec.defaultPaint));
            if (i==factorySwatch) label("F",x+spacing*.5f-5.f,268,13,white,Mono);
        }
    } else {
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
    std::array<Button,5> rows{};
    std::array<PaintRow,5> actions{};
    unsigned count=0;
    auto add=[&](PaintRow action,Button button) {
        actions[count]=action;
        rows[count++]=std::move(button);
    };
    if (menu.careerMode) add(PaintCategory,{"Part",paint?"Paint":std::string(bodyPartName(part)),true});
    add(PaintSelect,{paint?"Color":"Kit",std::string(finish.name),true});
    if (paint) add(PaintCoating,{"Finish",std::string(paintModes[paintMode(preview)].name),true});
    add(PaintApply,{paint?"Apply":"Fit kit",value,false,installed!=preview && unlocked && affordable});
    add(PaintBack,{"Back",""});
    auto choice=buttons(std::span(rows).first(count),{58,305,308,37},43.f,input,focus);
    if (choice.row>=0) choice.row=actions[unsigned(choice.row)];
    if (menu.careerMode) label(upper(access.grade)+" SHOP  /  "+upper(upgradeTiers[unsigned(access.highest)])+" KITS",61,532,10,muted,Mono);
    if (!menu.status.empty()) label(menu.status,61,menu.careerMode?556.f:495.f,14,accent);
    footer("LEFT / RIGHT  PREVIEW    SCROLL  ZOOM    RIGHT DRAG  PAN    MIDDLE DRAG  ORBIT    ESC  BACK");
    return swatch.row>=0?swatch:choice;
}
}
