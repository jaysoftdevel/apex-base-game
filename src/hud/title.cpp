#include "hud_detail.hpp"
#include "loading_cinema.hpp"

#include <array>
#include <cmath>

namespace relay {
using namespace hud_detail;

void Interface::previewPending(float seconds,bool title) {
    const float x=title?764.f:535.f;
    renderer_.rect(x,459,210,39,{.011f,.021f,.029f,.80f});
    label("LOADING PREVIEW",x+44,470,13,white,Mono);
    for (unsigned i=0;i<3u;++i) {
        const float h=6.f+10.f*(.5f+.5f*std::sin(seconds*7.f-float(i)*1.5f));
        renderer_.rect(x+13.f+float(i)*7.f,478.f-h*.5f,4.f,h,lime);
    }
}

void Interface::loadingStrip(const LoadingCar& car,std::string_view phase,float completion,
                             float seconds,bool cancelable) {
    const auto& spec=carSpec(car.model);
    const auto power=std::to_string(std::lround(units::power(tunedPowerKw(spec,car.setup),units_)))+units::powerSuffix(units_);
    const auto value=rf::clamp(completion);
    const auto percent=std::to_string(value>=1.f?100:int(value*100.f))+"%";
    constexpr Color matte{.011f,.021f,.029f,.96f};
    renderer_.rect(0,0,1280,48,matte);
    renderer_.rect(0,632,1280,88,matte);
    for (int i=0;i<3;++i) {
        const float x=42.f+float(i)*7.f;
        renderer_.line(x,32,x+7.f,15,lime,4.f);
    }
    label("APEX RELAY",77,9,23,white,Display);
    right(cancelable?"ESC  /  B    CANCEL":"GLASSPORT",1237,15,13,muted,Mono);
    const float nameSize=std::min(32.f,32.f*580.f/std::max(1.f,measure(spec.name,32.f,Display)));
    label(spec.name,42,642,nameSize,white,Display);
    label(upper(spec.drivetrain)+"    /    "+power,44,682,14,lime,Mono);
    right(upper(phase),1151,652,14,white,Mono);
    right(percent,1237,646,22,lime,Mono);
    constexpr float x=715.f,width=521.f;
    renderer_.rect(x,685,width,3,{.14f,.19f,.21f,1.f});
    if (value>0.f) renderer_.rect(x,685,width*value,3,lime);
    if (value<1.f) {
        const float head=width*value;
        const float pulse=.55f+.40f*std::sin(seconds*rf::pi*2.f);
        renderer_.rect(x+head-1.f,682,3,9,{.95f,1.f,.92f,pulse});
    }
}

void Interface::hubBackdrop() {
    if (!titleShade_.value) {
        constexpr unsigned width=256;
        std::array<unsigned char,width*4> rgba{};
        for (unsigned i=0;i<width;++i) {
            const float edge=rf::clamp((float(i)/float(width-1)-.37f)/.63f);
            rgba[i*4]=8;
            rgba[i*4+1]=15;
            rgba[i*4+2]=20;
            rgba[i*4+3]=static_cast<unsigned char>(std::lround(250.f*(1.f-edge*edge*(3.f-2.f*edge))));
        }
        titleShade_=renderer_.createTexture(width,1,rgba,false);
    }
    renderer_.imageRegion(titleShade_,0,0,718,674,{.5f/256.f,0,1.f-.5f/256.f,1});
}

void Interface::hubFooter(std::string_view hint) {
    renderer_.rect(0,674,1280,46,{.025f,.039f,.048f,.97f});
    renderer_.rect(0,674,1280,1,{.34f,.45f,.48f,.65f});
    label(hint,43,689,13,muted,Mono);
    right("SCROLL  ZOOM   RIGHT DRAG  PAN   MIDDLE DRAG  ORBIT",1238,689,12,muted,Mono);
}

Choice Interface::hubActions(std::span<const HubAction> cards,const UiInput& input,int& focus) {
    if (cards.empty()) return {};
    const int count=int(cards.size());
    focus=std::clamp(focus,0,count-1);
    if (input.navigate || !cards[unsigned(focus)].enabled) {
        const int direction=input.navigate<0?-1:1;
        for (int i=0;i<count;++i) {
            focus=(focus+direction+count)%count;
            if (cards[unsigned(focus)].enabled) break;
        }
    }
    if (input.adjust && !cards[unsigned(focus)].adjust) {
        const auto origin=cards[unsigned(focus)].bounds;
        float closest=1280.f;
        for (int i=0;i<count;++i) {
            const auto& card=cards[unsigned(i)];
            const auto box=card.bounds;
            const float travel=(box.x+box.w*.5f-origin.x-origin.w*.5f)*float(input.adjust);
            if (card.enabled && std::abs(box.y-origin.y)<1.f && travel>1.f && travel<closest) {
                focus=i;
                closest=travel;
            }
        }
    }
    Choice clicked;
    for (int i=0;i<count;++i) {
        const auto& card=cards[unsigned(i)];
        const auto box=card.bounds;
        if (card.enabled && pointsAt(input,box.x,box.y,box.w,box.h)) {
            if (input.moved || input.click) focus=i;
            if (input.click && !card.adjust) clicked={card.row};
        }
    }
    for (int i=0;i<count;++i) {
        const auto& card=cards[unsigned(i)];
        const auto [x,y,w,h]=card.bounds;
        const bool selected=i==focus && card.enabled;
        const bool featured=card.primary && card.enabled;
        const Color edge=selected?lime:featured?Color{.55f,.70f,.35f,.86f}:Color{.29f,.42f,.45f,.70f};
        const Color fill=featured?(selected?Color{.61f,.84f,.30f,1}:Color{.22f,.33f,.21f,1}):
            selected?Color{.13f,.24f,.25f,.99f}:Color{.069f,.111f,.132f,.93f};
        renderer_.roundedRect(x,y,w,h,9.f,edge);
        renderer_.roundedRect(x+1.f,y+1.f,w-2.f,h-2.f,8.f,fill);
        if (selected && !featured)
            renderer_.roundedRect(x+5.f,y+9.f,2.5f,h-18.f,1.f,lime);
        const Color titleColor=featured && selected?Color{.035f,.055f,.043f,1}:card.enabled?white:faint;
        const Color detailColor=featured && selected?Color{.084f,.13f,.071f,1}:muted;
        const float baseSize=card.primary?std::min(29.f,h*.40f):card.adjust?19.f:17.f;
        const float textSpace=w-(card.adjust?122.f:53.f);
        const float size=std::min(baseSize,textSpace*baseSize/std::max(1.f,measure(card.title,baseSize,Display)));
        label(card.title,x+17.f,y+(card.detail.empty()?(h-size)*.5f-3.f:11.f),size,titleColor,Display);
        if (!card.detail.empty()) {
            const float detailSize=std::min(12.f,textSpace*12.f/std::max(1.f,measure(card.detail,12.f,Mono)));
            label(card.detail,x+17.f,y+h-22.f,detailSize,detailColor,Mono);
        }
        if (card.adjust) {
            if (settingArrow({x+w-77.f,y+(h-26.f)*.5f,28.f,26.f},input,-1,card.enabled)) clicked={card.row,-1};
            if (settingArrow({x+w-42.f,y+(h-26.f)*.5f,28.f,26.f},input,1,card.enabled)) clicked={card.row,1};
        } else if (card.enabled) {
            const float arrowX=x+w-25.f,arrowY=y+h*.5f;
            renderer_.line(arrowX-4.f,arrowY-4.f,arrowX,arrowY,selected?titleColor:muted,1.8f);
            renderer_.line(arrowX,arrowY,arrowX-4.f,arrowY+4.f,selected?titleColor:muted,1.8f);
        }
    }
    if (clicked.row>=0) return clicked;
    const auto& current=cards[unsigned(focus)];
    if (current.enabled && input.accept) return {current.row};
    if (current.enabled && current.adjust && input.adjust) return {current.row,input.adjust};
    return {};
}

Choice Interface::titleMenu(const MenuState& state,const UiInput& input,int& focus) {
    hubBackdrop();
    renderer_.line(49,60,65,41,lime,4.f);
    renderer_.line(61,60,77,41,lime,4.f);
    renderer_.line(73,60,89,41,{.64f,.83f,.31f,1},4.f);
    constexpr float wordmark=68.f;
    label("APEX",42,78,wordmark,white,Display);
    label("RELAY",57.f+measure("APEX",wordmark,Display),78,wordmark,lime,Display);

    const std::array<HubAction,TitleExit+1> actions{{
        {TitleContinue,{43,183,438,78},"Continue",state.canContinue?"Resume your last session":"No autosave",state.canContinue,true},
        {TitleOpenWorld,{43,275,212,59},"Open world","Free roam",true,!state.canContinue},
        {TitleCareer,{269,275,212,59},state.hasCareer?"Career":"New career","Progression and events"},
        {TitleGarage,{43,348,212,57},"Garage","Cars and upgrades"},
        {TitleLoad,{269,348,212,57},"Load game","Manual save",state.hasManualSave},
        {TitleSettings,{43,419,212,48},"Settings"},
        {TitleControls,{269,419,212,48},"Controls"},
        {TitleExit,{43,481,438,48},"Exit"}
    }};
    const auto& car=carSpec(state.model);
    constexpr Rect plate{933,557,305,85};
    renderer_.roundedRect(plate.x,plate.y,plate.w,plate.h,10.f,{.039f,.068f,.085f,.93f});
    renderer_.roundedRect(plate.x+12.f,plate.y+16.f,3.f,plate.h-32.f,1.f,car.color);
    const float nameSize=std::min(26.f,26.f*251.f/std::max(1.f,measure(car.name,26.f,Display)));
    label(car.name,plate.x+27.f,plate.y+14.f,nameSize,white,Display);
    label(car.drivetrain,plate.x+28.f,plate.y+54.f,12.f,muted,Mono);
    if (!state.status.empty()) {
        const float size=std::min(15.f,15.f*435.f/std::max(1.f,measure(state.status,15.f,Regular)));
        label(state.status,44,555,size,warning);
    }
    hubFooter("ARROWS  SELECT   ENTER / A  OPEN");
    return hubActions(actions,input,focus);
}

} // namespace relay
