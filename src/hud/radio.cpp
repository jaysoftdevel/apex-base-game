#include "hud_detail.hpp"

#include <array>
#include <chrono>
#include <cstdio>

namespace relay {
namespace {

void digit(gfx::Renderer& renderer,float x,float y,int value,float scale) {
    constexpr std::array<unsigned,10> masks{0x3f,0x06,0x5b,0x4f,0x66,0x6d,0x7d,0x07,0x7f,0x6f};
    constexpr std::array<std::array<float,4>,7> segments{{
        {{2.5f,1,9.5f,1}},{{11,3,11,9}},{{11,13,11,19}},{{2.5f,21,9.5f,21}},
        {{1,13,1,19}},{{1,3,1,9}},{{2.5f,11,9.5f,11}}
    }};
    constexpr Color on{.95f,.65f,.30f,1.f},off{.24f,.16f,.059f,.85f};
    const unsigned mask=masks[std::clamp(value,0,9)];
    for (unsigned i=0;i<segments.size();++i) {
        const auto& segment=segments[i];
        renderer.line(x+segment[0]*scale,y+segment[1]*scale,x+segment[2]*scale,y+segment[3]*scale,
            mask&(1u<<i)?on:off,1.8f*scale);
    }
}

void mutedSpeaker(gfx::Renderer& renderer,float x,float y,Color color) {
    renderer.rect(x,y+3.f,3.f,4.f,color);
    const std::array<std::array<float,2>,4> cone{{
        {{x+2.f,y+3.f}},{{x+7.f,y}},{{x+7.f,y+10.f}},{{x+2.f,y+7.f}}
    }};
    renderer.convexPolygon(cone,color);
    renderer.line(x+10.f,y+3.f,x+14.f,y+7.f,color,1.25f);
    renderer.line(x+10.f,y+7.f,x+14.f,y+3.f,color,1.25f);
}

}

void Interface::radioDisplay(std::string_view station,std::string_view track,bool muted,bool driving,
                             const WeatherFrame& weather) {
    const float width=driving?198.f:259.f,height=driving?26.f:38.f;
    constexpr Color lcd{.095f,.067f,.037f,.88f},rim{.033f,.029f,.022f,.76f};
    constexpr Color amber{.95f,.68f,.33f,1.f},amberLight{.91f,.76f,.51f,1.f};
    // Keep the road view and the garage preview clear of the display.
    const float x=driving?29.f:978.f,y=driving?691.f:careerStatusVisible_?42.f:26.f;
    const float divide=driving?72.f:98.f;
    renderer_.roundedRect(x,y,width,height,5.f,rim);
    renderer_.roundedRect(x+3.f,y+3.f,width-6.f,height-6.f,3.f,lcd);
    renderer_.rect(x+divide,y+5.f,1.f,height-10.f,{.38f,.25f,.095f,.62f});

    if (station.empty()) {
        using namespace std::chrono;
        // The simulation's first date is fixed and its day index advances at local midnight.
        constexpr auto firstDate=sys_days{year{2026}/January/1};
        const auto day=firstDate+days{weather.elapsedDays};
        const year_month_day date{day};
        constexpr std::array<std::string_view,7> weekdays{"SUN","MON","TUE","WED","THU","FRI","SAT"};
        char formatted[20];
        std::snprintf(formatted,sizeof(formatted),"%02u.%02u.%04d",
            unsigned(date.day()),unsigned(date.month()),int(date.year()));
        mono(weekdays[weekday{day}.c_encoding()],x+9.f,y+(driving?5.f:9.f),driving?10.5f:13.f,amber);
        mono(formatted,x+divide+7.f,y+(driving?5.f:9.f),driving?10.5f:13.f,amberLight);
        return;
    }

    const auto minutes=weather.minuteOfDay();
    const auto hours=minutes/60,remainder=minutes%60;
    const float clockY=y+(driving?5.f:8.f),scale=driving?.72f:1.f;
    const float clockX=x+(driving?6.f:9.f);
    digit(renderer_,clockX,clockY,hours/10,scale);
    digit(renderer_,clockX+14.f*scale,clockY,hours%10,scale);
    renderer_.rect(clockX+30.f*scale,clockY+7.f*scale,2.f*scale,2.f*scale,amber);
    renderer_.rect(clockX+30.f*scale,clockY+14.f*scale,2.f*scale,2.f*scale,amber);
    digit(renderer_,clockX+37.f*scale,clockY,remainder/10,scale);
    digit(renderer_,clockX+51.f*scale,clockY,remainder%10,scale);
    if (muted) mutedSpeaker(renderer_,x+(driving?55.f:78.f),y+(driving?8.f:14.f),amber);

    const auto line=[&](std::string_view text,float top,float size,Color color) {
        const float textWidth=width-divide-13.f;
        const float start=x+divide+7.f;
        if (measure(text,size,Mono)>textWidth) {
            const float available=textWidth-measure("...",size,Mono);
            auto end=text.size();
            do {
                do { --end; } while (end && (static_cast<unsigned char>(text[end])&0xc0u)==0x80u);
            } while (end && measure(text.substr(0,end),size,Mono)>available);
            mono(std::string(text.substr(0,end))+"...",start,top,size,color);
        } else {
            mono(text,start,top,size,color);
        }
    };
    line(station,y+(driving?2.5f:4.f),driving?9.f:11.5f,amber);
    line(track,y+(driving?13.f:18.f),driving?8.5f:10.5f,amberLight);
}

} // namespace relay
