#include "hud.hpp"

namespace relay {

void Interface::openingTitles(float seconds,float reveal,float fade,bool showSkip) {
    renderer_.rect(0,0,1280,38,{.008f,.012f,.02f, .94f});
    renderer_.rect(0,660,1280,60,{.008f,.012f,.02f,.94f});
    if (reveal>0.f) {
        const float width=460.f*reveal;
        const float y=318.f+12.f*(1.f-reveal);
        const float size=102.f;
        constexpr std::string_view title="APEX RELAY";
        const float x=(1280.f-measure(title,size,Display))*.5f;
        renderer_.rect(0,277,1280,176,{.007f,.019f,.035f,.43f*reveal});
        renderer_.line(640.f-width*.5f,420.f,640.f+width*.5f,420.f,{.29f,.80f,1.f,.9f*reveal},2.f);
        const float scan=rf::clamp((seconds-25.3f)/1.07f);
        const float pulse=1.f-std::abs(2.f*scan-1.f);
        renderer_.line(640.f-width*.5f+width*scan,420.f,640.f-width*.5f+width*scan+15.f,420.f,
            {.83f,1.f,1.f,pulse*reveal},3.f);
        label(title,x+3.f,y+4.f,size,{.007f,.02f,.046f,.92f*reveal},Display);
        label(title,x,y,size,{.95f,.97f,1.f,reveal},Display);
    }
    if (fade>0.f) renderer_.rect(0,0,1280,720,{0,0,0,fade});
    if (showSkip) right("ENTER / ESC  SKIP",1243,693,12,{.59f,.69f,.78f,.84f},Mono);
}

} // namespace relay
