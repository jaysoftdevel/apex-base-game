#include "hud_detail.hpp"

#include <array>
#include <cstdio>
#include <ctime>

namespace relay {
namespace {

std::tm localClock() {
    const auto now=std::time(nullptr);
    std::tm result{};
#ifdef _WIN32
    localtime_s(&result,&now);
#else
    localtime_r(&now,&result);
#endif
    return result;
}

void digit(gfx::Renderer& renderer,float x,float y,int value) {
    // Seven-segment amber LCD with low-contrast unlit segments.
    constexpr std::array<unsigned,10> masks{0x3f,0x06,0x5b,0x4f,0x66,0x6d,0x7d,0x07,0x7f,0x6f};
    constexpr std::array<std::array<float,4>,7> segments{{
        {{3,1,13,1}},{{15,3.8f,15,12}},{{15,17,15,25}},{{3,28,13,28}},
        {{1,17,1,25}},{{1,3.8f,1,12}},{{3,14.5f,13,14.5f}}
    }};
    constexpr Color on{1.f,.67f,.23f,1.f},off{.24f,.16f,.059f,1.f};
    const unsigned mask=masks[std::clamp(value,0,9)];
    for (unsigned i=0;i<segments.size();++i) {
        const auto& segment=segments[i];
        renderer.line(x+segment[0],y+segment[1],x+segment[2],y+segment[3],mask&(1u<<i)?on:off,2.4f);
    }
}

std::size_t nextGlyph(std::string_view text,std::size_t from) {
    do { ++from; } while (from<text.size() && (static_cast<unsigned char>(text[from])&0xc0u)==0x80u);
    return from;
}

}

void Interface::radioDisplay(std::string_view station,std::string_view track,bool muted,bool driving,float elapsed) {
    constexpr Color lcd{.103f,.072f,.033f,.98f},rim{.041f,.036f,.026f,.96f};
    constexpr Color amber{1.f,.69f,.29f,1.f},amberLight{.96f,.80f,.53f,1.f};
    const auto now=localClock();
    const float y=driving?592.f:607.f;
    if (station.empty()) {
        radioDisplayTrack_.clear();
        constexpr std::array<std::string_view,7> weekdays{"SUN","MON","TUE","WED","THU","FRI","SAT"};
        char date[48];
        std::snprintf(date,sizeof(date),"%.3s  %02d.%02d.%04d",weekdays[std::clamp(now.tm_wday,0,6)].data(),
            now.tm_mday,now.tm_mon+1,now.tm_year+1900);
        const float width=measure(date,14.f,Mono)+34.f;
        const float left=(1280.f-width)*.5f;
        renderer_.roundedRect(left,y+12.f,width,30.f,5.f,rim);
        renderer_.roundedRect(left+4.f,y+16.f,width-8.f,22.f,3.f,lcd);
        mono(date,left+17.f,y+17.f,14.f,amberLight);
        return;
    }
    constexpr float x=484.f,w=312.f;
    renderer_.roundedRect(x,y,w,55.f,6.f,rim);
    renderer_.roundedRect(x+4.f,y+4.f,w-8.f,47.f,4.f,lcd);
    const float clockY=y+(muted?7.f:13.f);
    digit(renderer_,x+11.f,clockY,now.tm_hour/10);
    digit(renderer_,x+30.f,clockY,now.tm_hour%10);
    renderer_.rect(x+52.f,clockY+9.f,2.7f,2.7f,amber);
    renderer_.rect(x+52.f,clockY+18.f,2.7f,2.7f,amber);
    digit(renderer_,x+61.f,clockY,now.tm_min/10);
    digit(renderer_,x+80.f,clockY,now.tm_min%10);
    if (muted) mono("MUTE",x+37.f,y+34.f,10.f,amberLight);
    renderer_.rect(x+102.f,y+10.f,1.f,35.f,{.38f,.25f,.095f,.9f});

    if (track!=radioDisplayTrack_) {
        radioDisplayTrack_=track;
        radioDisplayBegan_=elapsed;
    }
    const auto line=[&](std::string_view text,float top,float size,Color color) {
        constexpr float width=194.f;
        if (measure(text,size,Mono)<=width) {
            mono(text,x+112.f,top,size,color);
            return;
        }
        // Hold both ends of a long label before advancing the display again.
        std::size_t last=0;
        unsigned steps=0;
        while (last<text.size() && measure(text.substr(last),size,Mono)>width) {
            last=nextGlyph(text,last);
            ++steps;
        }
        const float phase=std::fmod(std::max(0.f,elapsed-radioDisplayBegan_),4.f+.24f*float(steps));
        const auto skip=std::min(steps,unsigned(std::max(0.f,phase-2.f)/.24f));
        std::size_t start=0;
        for (unsigned i=0;i<skip;++i) start=nextGlyph(text,start);
        std::size_t end=start;
        for (auto next=end;next<text.size();) {
            next=nextGlyph(text,next);
            if (measure(text.substr(start,next-start),size,Mono)>width) break;
            end=next;
        }
        mono(text.substr(start,end-start),x+112.f,top,size,color);
    };
    line(station,y+6.f,14.f,amber);
    line(track,y+28.f,11.5f,amberLight);
}

} // namespace relay
