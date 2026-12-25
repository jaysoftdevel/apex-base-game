#include "hud_detail.hpp"
#include "music_catalog.hpp"
#include <iterator>

// SDL2 desktop ABI, as used in sdl_game.hpp. Open only explicit user selections.
extern "C" int SDL_OpenURL(const char* url);

namespace relay {
using namespace hud_detail;

Choice Interface::musicCredits(const UiInput& in,int& focus) {
    constexpr int count=int(std::size(music_credits::tracks));
    constexpr int stationCount=int(std::size(music_credits::stations));
    constexpr int perStation=15, pageSize=5;
    static_assert(count==(stationCount-1)*perStation+1);
    const int previous=focus;
    focus=std::clamp(focus,0,count-1);
    if (in.navigate) focus=(focus+(in.navigate>0?1:-1)+count)%count;
    const int shift=in.adjust?in.adjust:in.tab;
    if (shift) focus=((focus/perStation+stationCount+(shift>0?1:-1))%stationCount)*perStation;

    // Draw the carons separately because the bundled type.rlf stores ASCII.
    const auto name=[&](std::string_view marked,float x,float y,float maxWidth,float size,Color color,Face face) {
        std::string plain(marked);
        std::erase(plain,'^');
        size=std::min(size,size*maxWidth/std::max(1.f,measure(plain,size,face)));
        label(plain,x,y,size,color,face);
        if (plain.size()==marked.size()) return;
        const float scale=size/float(fonts_[face].size);
        bool caron=false;
        for (char c:marked) {
            if (c=='^') { caron=true; continue; }
            const auto& g=glyph(face,c);
            if (caron) {
                const float cx=x+g.advance*.5f*scale,cy=y+float(g.y)*scale-1.f;
                const float r=size*.13f;
                renderer_.line(cx-r,cy-r,cx,cy,color,1.4f);
                renderer_.line(cx,cy,cx+r,cy-r,color,1.4f);
            }
            x+=g.advance*scale;
            caron=false;
        }
    };
    const auto button=[&](float x,float y,float w,std::string_view title,bool active=false) {
        const bool hot=pointsAt(in,x,y,w,42);
        renderer_.roundedRect(x,y,w,42,6,active?lime:hot?rule:slate);
        name(title,x+15,y+9,w-30,17,active?ink:white,Display);
        return in.click && hot;
    };
    for (int i=0;i<3;++i) {
        const float x=47.f+11.f*float(i);
        renderer_.line(x,60,x+12,39,lime,4);
    }
    label("Music credits",99,22,40,white,Display);
    right("APEX RELAY    /    76 TRACKS    /    24 ARTISTS",1236,42,15,lime,Mono);
    renderer_.rect(44,91,1192,1,rule);
    label("STATIONS",44,116,14,muted,Mono);
    for (int i=0;i<stationCount;++i)
        if (button(44,157.f+50.f*float(i),243,music_credits::stations[i],focus/perStation==i))
            focus=i*perStation;
    const int station=focus/perStation, start=station*perStation;
    const int end=std::min(count,start+perStation);
    const int pages=(end-start+pageSize-1)/pageSize;
    int page=(focus-start)/pageSize;
    if (pages>1) {
        if (button(1002,103,103,"< Prev")) page=(page+pages-1)%pages;
        if (button(1115,103,121,"Next >")) page=(page+1)%pages;
        if (page!=(focus-start)/pageSize) focus=start+page*pageSize;
    }
    label("TRACK",335,116,14,muted,Mono);
    label("ARTIST",748,116,14,muted,Mono);
    if (pages>1) right(std::to_string(page+1)+" / "+std::to_string(pages),980,116,14,lime,Mono);
    const int first=start+page*pageSize;
    for (int i=first;i<std::min(end,first+pageSize);++i) {
        const float y=157.f+float(i-first)*59.f;
        const auto& song=music_credits::tracks[i];
        const bool hover=pointsAt(in,318,y,918,54);
        if (hover && in.click) focus=i;
        const bool selected=i==focus;
        renderer_.roundedRect(318,y,918,54,6,selected?Color{.09f,.19f,.20f,1}:hover?rule:soft);
        if (selected) renderer_.rect(318,y+6,3,42,lime);
        label(std::to_string(i+1),335,y+18,14,selected?lime:muted,Mono);
        name(song.title,377,y+14,355,19,white,Display);
        name(song.artist,748,y+16,302,17,selected?lime:white,Regular);
        right(song.license,1218,y+18,14,muted,Mono);
    }
    if (pages==1) {
        label("The main menu theme",337,260,26,white,Display);
        label("Noise Attack   /   2009   /   ISRC USUAN1100629",337,305,16,muted,Mono);
    }
    const auto& song=music_credits::tracks[focus];
    renderer_.rect(44,471,1192,1,rule);
    label("RECORDING CREDIT",44,496,14,lime,Mono);
    name(song.credit,318,488,918,20,white,Display);
    name(song.edit,318,525,918,16,muted,Regular);
    label("OPEN IN BROWSER",44,577,14,muted,Mono);
    const bool artist=button(318,564,306,std::string("Artist / ")+song.category);
    const bool source=button(636,564,245,"Recording source");
    const bool terms=button(893,564,343,std::string("License / ")+song.license);
    if (previous!=focus) creditLinkFailed_=false;
    if (artist || source || terms || (in.accept && !in.click && !in.back)) {
        const char* url=source?song.source:terms?song.terms:song.profile;
        creditLinkFailed_=SDL_OpenURL(url)!=0;
    }
    if (creditLinkFailed_) label("Browser unavailable. See Apex-Relay-Music-Credits.html for links.",318,616,14,warning);
    renderer_.rect(0,648,1280,72,slate);
    label("UP / DOWN  TRACK     LEFT / RIGHT  STATION     ENTER / A  ARTIST     ESC / B  BACK",44,675,14,muted,Mono);
    if (button(1086,663,150,"< Back")) { creditLinkFailed_=false; return {0}; }
    return {};
}
} // namespace relay
