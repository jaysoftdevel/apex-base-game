#include "hud_detail.hpp"
#include "career_profile.hpp"
#include "scene/career_intro_detail.hpp"

#include <iostream>

namespace relay {

using namespace hud_detail;

namespace {

Color shade(Color color,float amount) {
    return {color.r*amount,color.g*amount,color.b*amount,color.a};
}

constexpr int portraitsPerRow=2;
constexpr int portraitsPerAtlas=4;
constexpr int portraitWidth=480, portraitHeight=406;
static_assert(careerCharacterCount>portraitsPerAtlas && careerCharacterCount<=2u*portraitsPerAtlas);

} // namespace

void Interface::prepareCareerPortraits() {
    if (careerPortraitsPrepared_) return;
    careerPortraitsPrepared_=true;
    try {
        career_intro::Assets assets(renderer_);
        for (std::size_t atlas=0;atlas<careerPortraitAtlases_.size();++atlas) {
            const unsigned first=unsigned(atlas)*portraitsPerAtlas;
            const unsigned count=std::min(unsigned(portraitsPerAtlas),careerCharacterCount-first);
            std::array<std::vector<gfx::Draw>,portraitsPerAtlas> draws;
            std::array<gfx::MeshPreview,portraitsPerAtlas> previews;
            for (unsigned i=0;i<count;++i) {
                const career_intro::Actor actor(assets,first+i);
                actor.portrait(draws[i]);
                previews[i]={draws[i]};
            }
            careerPortraitAtlases_[atlas]=renderer_.createMeshPreviews(portraitWidth,portraitHeight,
                {.12f,.06f,1.f},std::span(previews).first(count));
        }
    } catch (const std::exception& error) {
        std::cerr<<"Apex Relay could not render the career portraits: "<<error.what()<<'\n';
    }
}

Choice Interface::careerRoster(const UiInput& input,int& focus) {
    constexpr int columns=3, rows=2;
    static_assert(unsigned(columns*rows)==careerCharacterCount);
    const auto card=[](int index) {
        return Rect{43.f+236.f*float(index%columns),116.f+263.f*float(index/columns),224.f,246.f};
    };
    constexpr Rect confirm{773.f,564.f,441.f,46.f};
    focus=std::clamp(focus,0,int(careerCharacterCount)-1);
    if (input.navigate) focus=((focus/columns+1)%rows)*columns+focus%columns;
    const int horizontal=input.adjust?input.adjust:input.tab;
    if (horizontal) focus=(focus+(horizontal>0?1:int(careerCharacterCount)-1))%int(careerCharacterCount);
    if (input.moved || input.click) {
        for (int i=0;i<int(careerCharacterCount);++i) {
            const auto bounds=card(i);
            if (pointsAt(input,bounds.x,bounds.y,bounds.w,bounds.h)) focus=i;
        }
    }

    renderer_.rect(0,0,1280,720,{.022f,.032f,.041f,.92f});
    header("NEW CAREER","Choose your driver");
    for (int i=0;i<int(careerCharacterCount);++i) {
        const auto who=CareerCharacter(i);
        const auto& profile=careerProfile(who);
        const auto bounds=card(i);
        const bool selected=i==focus;
        panel(bounds,selected?slate:ink,selected?profile.accent:rule);
        constexpr float width=202.f,height=171.f;
        const float x=bounds.x+11.f,y=bounds.y+10.f;
        const int atlas=i/portraitsPerAtlas;
        const int tile=i%portraitsPerAtlas;
        if (const auto texture=careerPortraitAtlases_[atlas];texture.value) {
            const int count=std::min(portraitsPerAtlas,int(careerCharacterCount)-atlas*portraitsPerAtlas);
            const int rowsInAtlas=(count+portraitsPerRow-1)/portraitsPerRow;
            constexpr float crop=.79f,left=(1.f-crop)*.5f,top=.07f;
            const float column=float(tile%portraitsPerRow),row=float(tile/portraitsPerRow);
            renderer_.imageRegion(texture,x,y,width,height,
                {(column+left)/float(portraitsPerRow),(row+top)/float(rowsInAtlas),
                 (column+left+crop)/float(portraitsPerRow),(row+top+crop)/float(rowsInAtlas)});
        } else {
            renderer_.roundedRect(x,y,width,height,4.f,shade(profile.accent,.17f));
            const auto space=profile.name.find(' ');
            const char initials[]={profile.name.front(),profile.name[space+1]};
            const std::string_view monogram(initials,sizeof initials);
            label(monogram,x+(width-measure(monogram,46.f,Display))*.5f,y+58.f,46.f,profile.accent,Display);
        }
        if (selected) renderer_.rect(x,y+height-4.f,width,4.f,profile.accent);
        label(profile.name,bounds.x+16,bounds.y+187,22,white,Display);
        label(profile.occupation,bounds.x+17,bounds.y+217,14,selected?profile.accent:muted);
    }

    const auto& profile=careerProfile(CareerCharacter(focus));
    panel({753,116,481,509},ink,profile.accent);
    label(profile.name,774,141,33,white,Display);
    label(upper(profile.occupation)+"  /  AGE "+std::to_string(profile.age),776,186,12,profile.accent,Mono);
    renderer_.rect(775,216,436,1,rule);
    float y=229.f;
    for (auto paragraph:profile.story) {
        while (!paragraph.empty()) {
            std::size_t fit=paragraph.size();
            while (fit && measure(paragraph.substr(0,fit),15.5f,Regular)>435.f) --fit;
            const auto word=paragraph.rfind(' ',fit);
            if (fit<paragraph.size() && word!=std::string_view::npos && word>0) fit=word;
            fit=std::max<std::size_t>(fit,1u);
            label(paragraph.substr(0,fit),775,y,15.5f,white);
            y+=21.f;
            paragraph.remove_prefix(fit);
            if (!paragraph.empty() && paragraph.front()==' ') paragraph.remove_prefix(1);
        }
        y+=9.f;
    }

    const bool hover=pointsAt(input,confirm.x,confirm.y,confirm.w,confirm.h);
    renderer_.roundedRect(confirm.x,confirm.y,confirm.w,confirm.h,5.f,shade(profile.accent,hover?.45f:.31f));
    renderer_.roundedRect(confirm.x+5,confirm.y+7,3,32,1.5f,profile.accent);
    label("Begin career",confirm.x+16,confirm.y+10,20,white,Display);
    right("ENTER / A",confirm.x+confirm.w-15,confirm.y+13,13,profile.accent,Mono);
    footer("ARROWS  BROWSE    ENTER / A  BEGIN CAREER    ESC  BACK");

    return input.accept || (hover && input.click)?Choice{focus}:Choice{};
}

void Interface::careerIntroCaption(CareerCharacter character,float seconds) {
    const auto& profile=careerProfile(character);
    constexpr std::array<std::array<std::string_view,2>,careerCharacterCount> thoughts{{
        {"The last bus left Westbank on Friday.","Rosa would have checked my tire pressures twice."},
        {"First morning in years without a ticket printer.","My sister left the stopwatch in the glove box."},
        {"Rain changed everything at the Eastbank survey.","Today I'll find out what the notebook missed."},
        {"Dad used to test the alternator before breakfast.","He said he'd be at the fence for my first start."},
        {"Someone else has the keys to the tow truck today.","I hope nobody needs it at the first corner."},
        {"I've never watched a starting grid from the inside.","The marshal asked for a photograph from the driver's seat."},
    }};
    const auto credit=[&](std::string_view name,std::string_view location,float first,float last) {
        if (seconds<=first || seconds>=last) return;
        const float opacity=rf::clamp((seconds-first)/.58f)*rf::clamp((last-seconds)/.62f);
        label(name,67,598,26,{0,0,0,opacity*.76f},Display);
        label(name,65,596,26,{white.r,white.g,white.b,opacity},Display);
        label(location,67,634,12,{0,0,0,opacity*.76f},Mono);
        label(location,65,632,12,{white.r,white.g,white.b,opacity*.92f},Mono);
    };
    credit(profile.name,"WILLOW VALLEY ROAD  /  06:12",.55f,3.8f);
    credit("Moorland Safehouse","06:34",29.42f,33.f);
    const auto thought=[&](unsigned line,float start,float end) {
        if (seconds<start || seconds>=end) return;
        const auto text=thoughts[unsigned(character)][line];
        const float opacity=rf::clamp((seconds-start)/.45f)*rf::clamp((end-seconds)/.65f);
        const float width=measure(text,17.f,Regular);
        renderer_.roundedRect(628.f-width*.5f,622.f,width+24.f,30.f,3.f,{.008f,.009f,.012f,opacity*.68f});
        label(text,640.f-width*.5f,627.f,17,{white.r,white.g,white.b,opacity});
    };
    thought(0,4.2f,9.12f);
    thought(1,17.1f,24.5f);
    if (seconds<3.8f || (seconds>=25.f && seconds<28.3f)) return;
    constexpr std::string_view skip="ESC / ENTER / A  SKIP";
    const float opacity=rf::clamp((seconds-3.8f)/.40f);
    right(skip,1221,687,11,{0,0,0,opacity*.84f},Mono);
    right(skip,1220,685,11,{white.r,white.g,white.b,opacity*.84f},Mono);
}

} // namespace relay
