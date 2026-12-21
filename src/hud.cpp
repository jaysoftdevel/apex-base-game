#include "hud/hud_detail.hpp"

#include <cctype>
#include <cstdio>

namespace relay {

using namespace hud_detail;

namespace hud_detail {
std::string recordTime(unsigned milliseconds) {
    if (!milliseconds) return "--:--.---";
    char text[32];
    std::snprintf(text,sizeof(text),"%u:%02u.%03u",milliseconds/60000u,(milliseconds/1000u)%60u,milliseconds%1000u);
    return text;
}
std::string timeText(float seconds) { return recordTime(timeMilliseconds(seconds)); }
std::string decimal(float number,int precision) {
    char text[32];
    std::snprintf(text,sizeof(text),"%.*f",precision,double(number));
    return text;
}
std::string trackDistance(float metres,UnitSystem system) {
    return units::imperial(system)?decimal(metres/units::metresPerMile,2)+" MI":decimal(metres*.001f,2)+" KM";
}
std::string routeDistance(float metres,UnitSystem system) {
    if (units::imperial(system))
        return metres<units::metresPerMile*.15f?std::to_string(std::lround(metres/.3048f))+" FT":trackDistance(metres,system);
    return metres<1000.f?std::to_string(std::lround(metres))+" M":trackDistance(metres,system);
}
std::string odometer(unsigned km,UnitSystem system) {
    return units::imperial(system)?std::to_string(std::lround(km*1000.f/units::metresPerMile))+" MI":
        std::to_string(km)+" KM";
}
std::string fuelText(float litres,UnitSystem system) {
    return decimal(units::fuel(litres,system))+units::fuelSuffix(system);
}
std::string upper(std::string_view text) {
    std::string out(text);
    for (char& ch:out) ch=char(std::toupper(static_cast<unsigned char>(ch)));
    return out;
}
std::string gearLabel(int gear) { return gear<0?"R":gear==0?"N":std::to_string(gear); }
std::string driverName(unsigned id) { return std::string(driver(id).name); }
}

void Interface::panel(Rect shape,Color background,Color accent) {
    renderer_.roundedRect(shape.x,shape.y,shape.w,shape.h,7,{.22f,.29f,.33f,background.a*.69f});
    renderer_.roundedRect(shape.x+1,shape.y+1,shape.w-2,shape.h-2,6,background);
    renderer_.rect(shape.x+10,shape.y+1,39,2,accent);
}
bool Interface::settingArrow(Rect box,const UiInput& input,int direction,bool enabled) {
    const bool hover=enabled && input.x>=box.x && input.x<box.x+box.w && input.y>=box.y && input.y<box.y+box.h;
    const Color fill=hover?Color{.236f,.321f,.147f,1}:Color{.085f,.123f,.142f,.92f};
    const Color mark=hover?lime:enabled?white:Color{.33f,.42f,.46f,.75f};
    renderer_.roundedRect(box.x,box.y,box.w,box.h,5.f,fill);
    const float x=box.x+box.w*.5f,y=box.y+box.h*.5f,sign=direction<0?-1.f:1.f;
    renderer_.line(x-sign*2.4f,y-4.2f,x+sign*2.1f,y,mark,1.65f);
    renderer_.line(x+sign*2.1f,y,x-sign*2.4f,y+4.2f,mark,1.65f);
    return hover && input.click;
}
Choice Interface::buttons(std::span<const Button> rows,Rect rect,float step,const UiInput& input,int& focus,bool active) {
    if (rows.empty()) return {};
    const int count=int(rows.size());
    if (active) focus=std::clamp(focus,0,count-1);
    if (active && (!rows[unsigned(focus)].enabled || input.navigate)) {
        const int direction=input.navigate<0?-1:1;
        for (int i=0;i<count;++i) {
            focus=(focus+direction+count)%count;
            if (rows[unsigned(focus)].enabled) break;
        }
    }
    Choice clicked;
    for (const auto& row:rows) {
        const int i=int(&row-rows.data());
        const float y=rect.y+float(i)*step;
        const bool hover=input.x>=rect.x && input.x<rect.x+rect.w && input.y>=y && input.y<y+rect.h;
        if (active && hover && (input.moved || input.click) && row.enabled) focus=i;
        if (active && hover && input.click && row.enabled && !row.adjust) clicked={i};
    }
    for (const auto& row:rows) {
        const int i=int(&row-rows.data());
        const float y=rect.y+float(i)*step;
        const bool selected=active && i==focus && row.enabled;
        if (selected) {
            renderer_.roundedRect(rect.x,y,rect.w,rect.h,5.f,{.132f,.179f,.101f,.98f});
            renderer_.roundedRect(rect.x+4.f,y+5.f,3.f,rect.h-10.f,1.5f,lime);
        } else {
            renderer_.roundedRect(rect.x,y,rect.w,rect.h,5.f,{ink.r,ink.g,ink.b,.84f});
        }
        label(row.name,rect.x+15,y+rect.h*.5f-12.f,19.f,row.enabled?(selected?white:muted):faint);
        if (row.toggle.has_value()) {
            const bool on=*row.toggle;
            const float edge=rect.x+rect.w-14.f,center=y+rect.h*.5f;
            right(on?"ON":"OFF",edge-52.f,center-9.5f,14.f,on?lime:muted,Mono);
            renderer_.roundedRect(edge-40.f,center-9.f,40.f,18.f,9.f,on?lime:Color{.22f,.29f,.33f,1.f});
            renderer_.roundedRect(edge-(on?16.f:38.f),center-7.f,14.f,14.f,7.f,on?ink:white);
        } else if (row.adjust) {
            constexpr float arrowWidth=27.f;
            const float end=rect.x+rect.w-7.f,start=end-std::min(290.f,rect.w*.58f);
            const float middle=(start+end)*.5f;
            const float labelSize=std::min(14.f,(end-start-2.f*arrowWidth-10.f)*14.f/
                std::max(1.f,measure(row.value,14.f,Mono)));
            label(row.value,middle-measure(row.value,labelSize,Mono)*.5f,y+(rect.h-labelSize)*.5f-3.f,
                labelSize,selected?lime:row.enabled?muted:faint,Mono);
            if (settingArrow({start,y+4.f,arrowWidth,rect.h-8.f},input,-1,row.enabled)) clicked={i,-1};
            if (settingArrow({end-arrowWidth,y+4.f,arrowWidth,rect.h-8.f},input,1,row.enabled)) clicked={i,1};
        } else if (!row.value.empty()) {
            right(row.value,rect.x+rect.w-32,y+rect.h*.5f-9.5f,14.f,selected?lime:muted,Mono);
        } else if (row.enabled && selected) {
            label(">",rect.x+rect.w-24,y+rect.h*.5f-10.f,16.f,lime,Mono);
        }
    }
    if (!active || clicked.row>=0) return clicked;
    const auto& focused=rows[unsigned(focus)];
    if (focused.enabled && input.adjust && (focused.adjust || focused.toggle.has_value()))
        return {focus,input.adjust};
    if (input.accept && rows[unsigned(focus)].enabled)
        return {focus,1};
    return {};
}
void Interface::header(std::string_view eyebrow,std::string_view heading) {
    constexpr float height=90.f,top=31.f;
    renderer_.rect(0,0,1280,height,{.016f,.022f,.028f,.95f});
    renderer_.rect(0,height-1.f,1280,1,rule);
    renderer_.line(42,top+28.f,57,top,lime,4);
    renderer_.line(54,top+28.f,69,top,lime,4);
    label("APEX RELAY",83,top,23.f,white,Display);
    renderer_.rect(263,25.f,1,44,rule);
    label(eyebrow,280,16.f,12.f,lime,Mono);
    label(heading,278,34.f,32.f,white,Display);
}
void Interface::footer(std::string_view message) {
    renderer_.rect(0,674,1280,46,{.017f,.022f,.028f,.91f});
    renderer_.rect(0,674,1280,1,rule);
    label(message,43,687,13,muted,Mono);
    right("APEX RELAY",1234,685,18,lime,Display);
}
} // namespace relay
