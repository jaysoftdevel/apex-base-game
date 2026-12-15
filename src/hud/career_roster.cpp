#include "hud_detail.hpp"
#include "career_profile.hpp"
#include "scene/career_portraits.hpp"

#include <frontier/platform.hpp>
#include <jsd/assets.hpp>
#include <iostream>
#include <stdexcept>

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
        const auto image=jsd::loadImage(rf::executableDirectory()/"assets"/"career"/"roster.jpg");
        if (image.width!=1536 || image.height!=1024) throw std::runtime_error("Unexpected career portrait atlas size");
        careerRosterPhoto_=renderer_.createTexture(image.width,image.height,image.rgba,false);
        if (careerRosterPhoto_.value) return;
    } catch (const std::exception& error) {
        std::cerr<<"Apex Relay could not load the career roster photo: "<<error.what()<<'\n';
    }
    try {
        CareerPortraits portraits(renderer_);
        for (std::size_t atlas=0;atlas<careerPortraitAtlases_.size();++atlas) {
            const unsigned first=unsigned(atlas)*portraitsPerAtlas;
            const unsigned count=std::min(unsigned(portraitsPerAtlas),careerCharacterCount-first);
            std::array<std::vector<gfx::Draw>,portraitsPerAtlas> draws;
            std::array<gfx::MeshPreview,portraitsPerAtlas> previews;
            for (unsigned i=0;i<count;++i) {
                portraits.build(first+i,draws[i]);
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
        if (careerRosterPhoto_.value) {
            const float column=float(i%columns),row=float(i/columns);
            constexpr float border=2.f/512.f;
            constexpr float cropBottom=border+(1.f-border*2.f)*height/width;
            renderer_.imageRegion(careerRosterPhoto_,x,y,width,height,
                {(column+border)/float(columns),(row+border)/float(rows),
                 (column+1.f-border)/float(columns),(row+cropBottom)/float(rows)});
        } else if (const auto texture=careerPortraitAtlases_[atlas];texture.value) {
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

} // namespace relay
