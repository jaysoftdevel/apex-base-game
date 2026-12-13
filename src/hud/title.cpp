#include "hud_detail.hpp"

#include <array>
#include <cmath>

namespace relay {
using namespace hud_detail;

Choice Interface::titleMenu(const MenuState& state,const UiInput& input,int& focus,const BodyStyle& look) {
    // Keep the text readable against the live car shot and its changing highlights.
    if (!titleShade_.value) {
        constexpr unsigned width=256;
        std::array<unsigned char,width*4> rgba{};
        for (unsigned i=0;i<width;++i) {
            const float fraction=float(i)/float(width-1);
            rgba[i*4]=3;
            rgba[i*4+1]=5;
            rgba[i*4+2]=6;
            rgba[i*4+3]=static_cast<unsigned char>(std::lround(246.f*std::pow(1.f-fraction,1.54f)));
        }
        titleShade_=renderer_.createTexture(width,1,rgba,false);
    }
    renderer_.imageRegion(titleShade_,0,0,576,674,{.5f/256.f,0,1.f-.5f/256.f,1});

    renderer_.line(55,61,72,37,lime,4.6f);
    renderer_.line(69,61,86,37,lime,4.6f);
    renderer_.line(86,61,103,37,{.70f,.80f,.58f,1.f},4.6f);
    label("APEX",49,66,103,white,Display);
    label("RELAY",46,152,112,lime,Display);
    renderer_.rect(53,270,341,1,{.58f,.67f,.59f,.64f});

    const std::array<Button,TitleExit+1> rows{{
        {"Continue","",false,state.canContinue},{"Open world",""},{"Garage",""},
        {"Settings",""},{"Controls",""},{"Load game","",false,state.hasManualSave},
        {state.hasCareer?"Career":"New career",""},
        {"Graphics benchmark","24 PASSES"},{"Exit",""}
    }};

    const auto& car=carSpec(state.model);
    constexpr Rect plate{931,550,308,90};
    panel(plate,{.019f,.027f,.032f,.87f},car.color);
    const auto size=std::min(28.f,28.f*271.f/std::max(1.f,measure(car.name,28.f,Display)));
    label(car.name,947,560,size,white,Display);
    renderer_.rect(947,601,276,1,rule);
    label(car.drivetrain,947,612,11,muted,Mono);
    right(ratingLine(careerCarRating(state.model,state.tune,look)),1223,610,12,lime,Mono);
    if (!state.status.empty()) label(state.status,53,639,13,warning);
    footer("ENTER  OPEN    SCROLL  ZOOM    RIGHT DRAG  PAN    MIDDLE DRAG  ORBIT");
    return buttons(rows,{51,288,350,31},36.f,input,focus);
}

}
