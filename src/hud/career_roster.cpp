#include "hud_detail.hpp"
#include "career_profile.hpp"

#include <initializer_list>

namespace relay {

using namespace hud_detail;

namespace {

Color shade(Color color,float amount) {
    return {color.r*amount,color.g*amount,color.b*amount,color.a};
}

struct Portrait {
    gfx::Renderer& renderer;
    float x,y;
    using Point=std::array<float,2>;

    void shape(std::initializer_list<Point> input,Color color) const {
        std::array<Point,10> points;
        std::transform(input.begin(),input.end(),points.begin(),[&](Point point) {
            return Point{point[0]+x,point[1]+y};
        });
        renderer.convexPolygon(std::span(points).first(input.size()),color);
    }

    void rounded(float left,float top,float width,float height,float radius,Color color) const {
        renderer.roundedRect(x+left,y+top,width,height,radius,color);
    }

    void stroke(float x0,float y0,float x1,float y1,float width,Color color) const {
        renderer.line(x+x0,y+y0,x+x1,y+y1,color,width);
    }

    void oval(float center,float top,float width,float height,Color color) const {
        rounded(center-width*.5f,top,width,height,std::min(width,height)*.5f,color);
    }
};

void drawPortrait(Portrait p,CareerCharacter who,const CareerProfile& profile) {
    const auto darkHair=shade(profile.hair,.64f);
    const auto hairLight=shade(profile.hair,1.48f);
    const auto lit=shade(profile.skin,1.09f);
    const auto shadow=shade(profile.skin,.75f);
    p.rounded(-101,0,202,171,4,{.095f,.119f,.137f,1});
    p.shape({{-101,9},{-23,9},{101,137},{101,169},{32,169},{-101,53}},shade(profile.accent,.28f));
    p.shape({{34,5},{101,5},{101,139},{70,117}},shade(profile.accent,.16f));
    p.stroke(-88,140,88,140,1,{.23f,.27f,.30f,.65f});
    p.stroke(-88,151,88,151,1,{.23f,.27f,.30f,.65f});

    if (who==CareerCharacter::MiraSantos || who==CareerCharacter::NadiaChen)
        p.rounded(-43,21,86,113,36,darkHair);
    if (who==CareerCharacter::TessaKovac) {
        p.oval(-35,58,27,64,darkHair);
        p.stroke(-38,75,-44,103,5,hairLight);
    }

    p.shape({{-88,170},{-64,139},{-26,123},{22,123},{59,138},{85,170}},profile.shirt);
    p.shape({{10,130},{58,139},{85,170},{36,170}},shade(profile.shirt,.70f));
    p.shape({{-21,110},{17,110},{21,128},{10,143},{-13,142},{-24,127}},shadow);
    p.shape({{-21,110},{-4,120},{19,122},{12,134},{-10,134},{-24,127}},profile.skin);
    p.shape({{-24,126},{-8,144},{-21,150},{-37,133}},shade(profile.shirt,1.22f));
    p.shape({{22,126},{34,135},{19,151},{5,144}},shade(profile.shirt,1.15f));
    p.stroke(-.5f,146,.8f,169,1.4f,shade(profile.shirt,.61f));
    p.stroke(-59,148,-49,170,2,shade(profile.shirt,.79f));
    p.stroke(57,147,51,169,1.4f,shade(profile.shirt,1.12f));

    p.oval(-34,64,15,26,shadow);
    p.oval(33,64,14,25,profile.skin);
    const float jaw=profile.woman?21.f:27.f;
    p.shape({{-33,44},{-18,27},{20,27},{34,44},{35,75},{jaw,107},{8,116},
        {-12,115},{-jaw,104},{-34,76}},profile.skin);
    p.shape({{-33,47},{-15,35},{-5,57},{-9,90},{-12,112},{-jaw,104},{-34,76}},lit);
    p.shape({{26,45},{34,50},{35,75},{jaw,107},{8,116},{4,105},{22,88}},shadow);
    p.shape({{-4,67},{3,73},{7,91},{-5,93},{-10,88}},lit);
    p.stroke(-5,94,5,94,2,shadow);
    p.stroke(-9,101,9,101,2.1f,shade(profile.skin,.58f));
    p.stroke(-6,103,6,103,1.4f,lit);

    const Color eyes{.14f,.115f,.10f,1};
    for (float side:{-1.f,1.f}) {
        const float eye=side*16.f;
        p.stroke(eye-6,64,eye+6,63,2.4f,darkHair);
        p.stroke(eye-5,73,eye+5,73,2.5f,shade(profile.skin,1.16f));
        p.oval(eye,71,4.7f,4.8f,eyes);
        p.oval(eye+1,71.3f,1.5f,1.7f,{.88f,.86f,.77f,1});
    }

    switch (who) {
        case CareerCharacter::MiraSantos:
            p.oval(-3,12,76,45,profile.hair);
            p.oval(-34,37,19,53,darkHair);
            p.oval(35,42,18,53,darkHair);
            for (float curl:{-28.f,-16.f,-3.f,10.f,23.f}) {
                p.oval(curl,17+std::abs(curl)*.24f,23,22,profile.hair);
                p.oval(curl-2,20+std::abs(curl)*.24f,10,7,hairLight);
            }
            p.oval(-39,83,4.2f,8,profile.accent);
            p.oval(38,83,4.2f,8,profile.accent);
            break;
        case CareerCharacter::JonahReed:
            p.shape({{-34,64},{-39,46},{-31,28},{-11,19},{19,20},{37,33},{38,55},{30,49},{-22,53}},profile.hair);
            p.stroke(-26,38,10,25,2.25f,hairLight);
            p.stroke(-18,43,22,31,2.0f,hairLight);
            p.stroke(-28,92,-20,104,2.0f,shadow);
            break;
        case CareerCharacter::NadiaChen:
            p.shape({{-41,41},{-31,23},{-11,15},{16,15},{35,25},{43,47},{31,57},{-29,51}},profile.hair);
            p.shape({{-41,39},{-31,47},{-34,75},{-40,73}},darkHair);
            p.shape({{36,36},{44,48},{39,78},{32,68}},darkHair);
            p.stroke(-33,40,9,19,2.0f,hairLight);
            p.stroke(25,27,34,49,2.0f,hairLight);
            p.oval(-37,85,5,5,profile.accent);
            break;
        case CareerCharacter::EliasOkafor:
            p.rounded(-36,19,72,37,15,profile.hair);
            p.shape({{-34,37},{29,33},{36,45},{32,58},{25,50},{-26,52},{-33,60}},profile.hair);
            for (int i=0;i<6;++i) {
                const float curl=float(i)*9.1f-23.f;
                p.oval(curl,24+float(i%2)*2.1f,7,5,hairLight);
            }
            p.stroke(-21,107,9,113,2.3f,darkHair);
            break;
        case CareerCharacter::TessaKovac:
            p.shape({{-35,71},{-41,54},{-34,31},{-14,17},{8,15},{31,28},{38,50},{28,62},{22,50},{-19,41}},profile.hair);
            p.stroke(-30,43,-5,21,2.4f,hairLight);
            p.stroke(-21,41,9,25,1.8f,hairLight);
            p.stroke(-24,88,-14,90,1.6f,shadow);
            p.stroke(14,86,23,83,1.6f,shadow);
            break;
        case CareerCharacter::OwenMalik: {
            p.shape({{-35,65},{-40,45},{-32,26},{-2,17},{28,21},{41,35},{28,54},{-22,47}},profile.hair);
            p.stroke(-27,37,17,23,2.2f,hairLight);
            p.stroke(-13,40,32,31,1.8f,hairLight);
            const Color stubble{rf::mix(shadow.r,darkHair.r,.52f),rf::mix(shadow.g,darkHair.g,.52f),
                rf::mix(shadow.b,darkHair.b,.52f),1};
            p.shape({{-25,94},{-13,108},{-9,115},{-22,108}},stubble);
            p.shape({{25,93},{22,109},{9,115},{13,108}},stubble);
            p.shape({{-15,107},{16,107},{8,116},{-10,115}},stubble);
            for (float side:{-1.f,1.f}) {
                p.stroke(side*7,68,side*27,68,1.7f,darkHair);
                p.stroke(side*27,68,side*26,77,1.7f,darkHair);
                p.stroke(side*26,77,side*8,77,1.7f,darkHair);
                p.stroke(side*8,77,side*7,68,1.7f,darkHair);
            }
            p.stroke(-7,70,7,70,1.7f,darkHair);
            break;
        }
        case CareerCharacter::Count:
            break;
    }
}

} // namespace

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
        drawPortrait({renderer_,bounds.x+bounds.w*.5f,bounds.y+10.f},who,profile);
        if (selected) renderer_.rect(bounds.x+11,bounds.y+175,202,4,profile.accent);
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
