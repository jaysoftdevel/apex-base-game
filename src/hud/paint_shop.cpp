#include "hud_detail.hpp"
#include "paint_finishes.hpp"

namespace relay {
using namespace hud_detail;

Choice Interface::paintShop(const MenuState& menu,unsigned installed,unsigned preview,const UiInput& input,int& focus) {
    constexpr Color accent{.42f,.83f,.96f,1.f};
    const auto& spec=carSpec(menu.model);
    const auto& finish=paintFinishes[preview];
    header("REFINISHING","Paint studio");
    panel({43,123,338,404},ink,accent);
    const auto nameSize=std::min(23.f,23.f*294.f/std::max(1.f,measure(spec.name,23.f,Display)));
    label(spec.name,60,141,nameSize,white,Display);
    label(upper(performanceNames[unsigned(performanceClass(menu.model,menu.tune))])+" CLASS",61,173,12,accent,Mono);
    label("FITTED  "+std::string(paintFinishes[installed].name),61,207,14,muted);
    if (menu.careerMode) label("BALANCE  "+dollars(menu.careerFunds),61,231,12,accent,Mono);
    renderer_.rect(61,273,298,18,paintColor(preview,spec.color));
    const std::array<Button,3> rows{{
        {"Finish",std::string(finish.name),true},
        {"Apply finish",installed==preview?"FITTED":finish.price?dollars(finish.price):"FREE",false,installed!=preview},
        {"Back",""}
    }};
    const auto choice=buttons(rows,{58,311,308,37},43.f,input,focus);
    if (!menu.status.empty()) label(menu.status,61,469,14,accent);
    footer("LEFT / RIGHT  PREVIEW    SCROLL  ZOOM    RIGHT DRAG  PAN    MIDDLE DRAG  ORBIT    ESC  BACK");
    return choice;
}
}
