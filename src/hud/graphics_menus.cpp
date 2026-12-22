#include "hud_detail.hpp"
#include "city_benchmark.hpp"

#include <cmath>

namespace relay {

using namespace hud_detail;

Choice Interface::graphicsMenu(const MenuState& m,const UiInput& input,int& focus) {
    header("SETTINGS","Graphics");
    const auto& actual=renderer_.settings();
    std::vector<Button> rows{{"Graphics preset",upper(presetName(m.preset)),true}};
    for (const auto& row:graphicsRows()) {
        auto value=graphicsValue(row.field,m.graphics,actual);
        bool adjust=true;
        switch (row.field) {
        case GraphicsField::DisplayMode: value=m.fullscreen?"FULLSCREEN":"WINDOWED"; adjust=false; break;
#ifndef _WIN32
        case GraphicsField::Resolution:
            value=m.selectedResolution.width>0?std::to_string(m.selectedResolution.width)+" X "+
                std::to_string(m.selectedResolution.height):"DEFAULT";
            break;
        case GraphicsField::ApplyResolution: adjust=false; break;
#endif
        case GraphicsField::VSync: value=m.vsync?"ON":"OFF"; adjust=false; break;
        default: break;
        }
        rows.push_back({row.name,std::move(value),adjust});
    }
    rows.push_back({"Reset to Performance",""});
    rows.push_back({"Back",""});

    constexpr float rowTop=126.f,rowStep=35.f;
    const float bottom=rowTop+float(rows.size())*rowStep;
    panel({305,110,670,bottom-110.f+39.f},ink,lime);
    auto action=buttons(rows,{321,rowTop,638,31},rowStep,input,focus);
    if (!m.status.empty()) label(m.status,328,bottom+5.f,14,warning);
    else if (rows[unsigned(focus)].value.find(" / ")!=std::string::npos)
        label("Requested / active",328,bottom+5.f,14,muted);
#ifdef _WIN32
    const auto& stats=renderer_.statistics();
    if (stats.outputWidth>0)
        right(std::to_string(stats.outputWidth)+" X "+std::to_string(stats.outputHeight),950,bottom+5.f,12,muted,Mono);
#endif
    footer("UP / DOWN  SELECT    LEFT / RIGHT  ADJUST    ENTER  CONFIRM    ESC  BACK");
    return action;
}
void Interface::graphicsTest(std::string_view condition,float progress) {
    panel({46,40,390,88},soft,lime);
    label("GRAPHICS BENCHMARK",61,50,15,white,Mono);
    label(condition,61,77,15,white);
    label("ESC  CANCEL",348,80,11,muted,Mono);
    renderer_.rect(61,108,359,3,rule);
    renderer_.rect(61,108,359*rf::clamp(progress),3,lime);
}
void Interface::benchmarkStats(const BenchmarkReadout& stats,unsigned targetSamples) {
    panel({46,482,328,204},soft,lime);
    label("PASS STATISTICS",61,494,14,white,Mono);
    if (!stats.frames) {
        label("Warming up",61,531,18,muted);
        return;
    }
    char value[64];
    std::snprintf(value,sizeof(value),"%zu / %u FRAMES",stats.frames,targetSamples);
    right(value,359,495,11,muted,Mono);
    const auto row=[&](std::string_view name,float y,std::string_view content) {
        label(name,61,y,13,muted);
        right(content,359,y,13,white,Mono);
    };
    std::snprintf(value,sizeof(value),"%.1f",stats.fps);
    row("Mean FPS",520,value);
    std::snprintf(value,sizeof(value),"%.2f ms",stats.meanMs);
    row("Mean frame time",541,value);
    std::snprintf(value,sizeof(value),"%u x %u",stats.width,stats.height);
    row("Render resolution",562,value);
    const auto percentage=[&](std::string_view name,float y,std::optional<double> usage) {
        if (usage) std::snprintf(value,sizeof(value),"%.0f%%",*usage);
        row(name,y,usage?value:"Unavailable");
    };
    const auto memory=[&](std::string_view name,float y,std::optional<double> used,std::optional<double> total) {
        if (used && total) std::snprintf(value,sizeof(value),"%.0f / %.0f MiB",*used,*total);
        else if (used) std::snprintf(value,sizeof(value),"%.0f MiB",*used);
        else if (total) std::snprintf(value,sizeof(value),"%.0f MiB total",*total);
        row(name,y,(used || total)?value:"Unavailable");
    };
    const auto& usage=stats.usage;
    percentage("CPU usage",583,usage.cpuPercent);
    percentage("GPU usage",604,usage.gpuPercent);
    memory("RAM peak",625,usage.ramUsedMiB,usage.ramTotalMiB);
    memory("VRAM peak",646,usage.vramUsedMiB,usage.vramTotalMiB);
}
void Interface::fps(double framesPerSecond,bool driving) {
    char info[48];
    if (framesPerSecond>0.)
        std::snprintf(info,sizeof(info),"%5.1f FPS  %5.1f MS",framesPerSecond,1000./framesPerSecond);
    else
        std::snprintf(info,sizeof(info),"   -- FPS     -- MS");
    const float x=driving?minimapLeft:30.f;
    const float y=driving?drivingFpsTop:661.f;
    renderer_.roundedRect(x,y,162,driving?18.f:22.f,6,{.025f,.043f,.054f,driving?.65f:.94f});
    mono(info,x+10.f,y+2.f,11,white);
}
void Interface::screenshotToast(float opacity,bool driving) {
    const float y=driving?drivingCaptureTop:354.f;
    const float x=driving?drivingToastLeft:29.f;
    renderer_.roundedRect(x,y,200,35,7,{.025f,.043f,.054f,(driving?.65f:.94f)*opacity});
    renderer_.roundedRect(x+6.f,y+9.f,6,17,2,{lime.r,lime.g,lime.b,opacity});
    mono("Screenshot saved",x+25.f,y+7.f,14,{white.r,white.g,white.b,opacity});
}

void Interface::radioToast(std::string_view station,std::string_view track,float opacity,bool driving) {
    const float x=driving?drivingToastLeft:456.f,y=driving?drivingSongTop:110.f,w=driving?198.f:368.f;
    renderer_.roundedRect(x,y,w,track.empty()?35.f:56.f,7,{.025f,.043f,.054f,(driving?.65f:.94f)*opacity});
    renderer_.roundedRect(x+6.f,y+9.f,6,17,2,{lime.r,lime.g,lime.b,opacity});
    const auto fitted=[&](std::string_view text,float size) {
        const auto boundary=[&](std::size_t end) {
            while (end && end<text.size() && (static_cast<unsigned char>(text[end])&0xc0u)==0x80u) --end;
            return end;
        };
        auto end=boundary(std::min(text.size(),std::size_t{80}));
        if (end==text.size() && measure(text,size,Mono)<=w-36.f) return std::string(text);
        while (end && measure(text.substr(0,end),size,Mono)>w-60.f) end=boundary(end-1u);
        return std::string(text.substr(0,end))+"...";
    };
    mono(fitted(station,14.f),x+23.f,y+6.f,14,{lime.r,lime.g,lime.b,opacity});
    mono(fitted(track,12.f),x+23.f,y+29.f,12,{white.r,white.g,white.b,opacity});
}

} // namespace relay
