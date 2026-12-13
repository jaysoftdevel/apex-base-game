#include "hud_detail.hpp"

#include <array>
#include <chrono>
#include <cstdio>

namespace relay {
namespace {

void digit(gfx::Renderer& renderer,float x,float y,int value) {
    constexpr std::array<unsigned,10> masks{0x3f,0x06,0x5b,0x4f,0x66,0x6d,0x7d,0x07,0x7f,0x6f};
    constexpr std::array<std::array<float,4>,7> segments{{
        {{2.5f,1,9.5f,1}},{{11,3,11,9}},{{11,13,11,19}},{{2.5f,21,9.5f,21}},
        {{1,13,1,19}},{{1,3,1,9}},{{2.5f,11,9.5f,11}}
    }};
    constexpr Color on{.95f,.65f,.30f,1.f},off{.24f,.16f,.059f,.85f};
    const unsigned mask=masks[std::clamp(value,0,9)];
    for (unsigned i=0;i<segments.size();++i) {
        const auto& segment=segments[i];
        renderer.line(x+segment[0],y+segment[1],x+segment[2],y+segment[3],mask&(1u<<i)?on:off,1.8f);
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
    constexpr float width=259.f,height=38.f;
    constexpr Color lcd{.095f,.067f,.037f,.88f},rim{.033f,.029f,.022f,.76f};
    constexpr Color amber{.95f,.68f,.33f,1.f},amberLight{.91f,.76f,.51f,1.f};
    // Keep the road view and the garage preview clear of the display.
    const float x=driving?241.f:978.f,y=driving?608.f:careerStatusVisible_?42.f:26.f;
    renderer_.roundedRect(x,y,width,height,5.f,rim);
    renderer_.roundedRect(x+3.f,y+3.f,width-6.f,height-6.f,3.f,lcd);
    renderer_.rect(x+98.f,y+7.f,1.f,24.f,{.38f,.25f,.095f,.62f});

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
        mono(weekdays[weekday{day}.c_encoding()],x+9.f,y+9.f,13.f,amber);
        mono(formatted,x+106.f,y+9.f,13.f,amberLight);
        return;
    }

    const auto minutes=weather.minuteOfDay();
    const auto hours=minutes/60,remainder=minutes%60;
    const float clockY=y+8.f;
    digit(renderer_,x+9.f,clockY,hours/10);
    digit(renderer_,x+23.f,clockY,hours%10);
    renderer_.rect(x+39.f,clockY+7.f,2.f,2.f,amber);
    renderer_.rect(x+39.f,clockY+14.f,2.f,2.f,amber);
    digit(renderer_,x+46.f,clockY,remainder/10);
    digit(renderer_,x+60.f,clockY,remainder%10);
    if (muted) mutedSpeaker(renderer_,x+78.f,y+14.f,amber);

    const auto line=[&](std::string_view text,float top,float size,Color color) {
        constexpr float textWidth=144.f;
        if (measure(text,size,Mono)>textWidth) {
            const float available=textWidth-measure("...",size,Mono);
            auto end=text.size();
            do {
                do { --end; } while (end && (static_cast<unsigned char>(text[end])&0xc0u)==0x80u);
            } while (end && measure(text.substr(0,end),size,Mono)>available);
            mono(std::string(text.substr(0,end))+"...",x+106.f,top,size,color);
        } else {
            mono(text,x+106.f,top,size,color);
        }
    };
    line(station,y+4.f,11.5f,amber);
    line(track,y+18.f,10.5f,amberLight);
}

} // namespace relay
