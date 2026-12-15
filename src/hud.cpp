#include "hud/hud_detail.hpp"

#include <cctype>
#include <cstdio>
#include <jsd/asset_package.hpp>
#include <sstream>

namespace relay {

using namespace hud_detail;

namespace {
constexpr int glyphPadding=8;
}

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

Interface::Interface(gfx::Renderer& renderer,const std::filesystem::path& path) : renderer_(renderer) {
    if (!jsd::assetFileExists(path/"type.rlf")) return;
    const auto bytes=jsd::readAssetFile(path/"type.rlf",2u*1024u*1024u);
    std::istringstream file(std::string(bytes.begin(),bytes.end()));
    char magic[4]{};
    if (!file.read(magic,4) || std::string_view(magic,4)!="RLF1")
        return;
    const auto value=[&]() {
        std::array<unsigned char,2> raw{};
        file.read(reinterpret_cast<char*>(raw.data()),2);
        return int(unsigned(raw[0])+256u*unsigned(raw[1]));
    };
    for (auto& f:fonts_) {
        f.size=value();f.line=value();
        if (f.size<12 || f.size>128 || f.line<f.size || f.line>196)
            return;
        for (auto& g:f.glyphs) {
            g.width=value();g.height=value();
            g.x=static_cast<int16_t>(value()); g.y=static_cast<int16_t>(value());
            g.advance=float(value())/64.f;
            if (g.width>152 || g.height>174 || std::abs(g.x)>64 || std::abs(g.y)>160 || !file)
                return;
            g.data.resize(std::size_t(g.width*g.height));
            file.read(reinterpret_cast<char*>(g.data.data()),static_cast<std::streamsize>(g.data.size()));
        }
    }
    if (!file) return;
    constexpr int atlasWidth=1024;
    int x=glyphPadding,y=glyphPadding,row=0;
    for (auto& font:fonts_) for (auto& g:font.glyphs) {
        if (g.width==0 || g.height==0) continue;
        if (x+g.width+glyphPadding>atlasWidth) {
            x=glyphPadding;
            y+=row+glyphPadding*2;
            row=0;
        }
        g.region={float(x),float(y),float(x+g.width),float(y+g.height)};
        row=std::max(row,g.height);
        x+=g.width+glyphPadding*2;
    }
    const int atlasHeight=y+row+glyphPadding;
    if (atlasHeight>2048) return;
    std::vector<unsigned char> rgba(std::size_t(atlasWidth)*atlasHeight*4,255);
    for (std::size_t i=3;i<rgba.size();i+=4) rgba[i]=0;
    for (auto& font:fonts_) for (auto& g:font.glyphs) {
        if (g.width==0 || g.height==0) continue;
        const int left=int(g.region.u0),top=int(g.region.v0);
        for (int j=0;j<g.height;++j) for (int i=0;i<g.width;++i)
            rgba[(std::size_t(top+j)*atlasWidth+left+i)*4+3]=g.data[std::size_t(j)*g.width+i];
        g.region={float(left-glyphPadding)/atlasWidth,float(top-glyphPadding)/atlasHeight,
            float(left+g.width+glyphPadding)/atlasWidth,float(top+g.height+glyphPadding)/atlasHeight};
        std::vector<unsigned char>{}.swap(g.data);
    }
    fontAtlas_=renderer_.createTexture(atlasWidth,atlasHeight,rgba,false);
    usableFont_=true;
}
Interface::~Interface() {
    if (careerRosterPhoto_.value) renderer_.destroyTexture(careerRosterPhoto_);
    for (const auto texture:careerPortraitAtlases_)
        if (texture.value) renderer_.destroyTexture(texture);
    if (fontAtlas_.value) renderer_.destroyTexture(fontAtlas_);
    if (titleShade_.value) renderer_.destroyTexture(titleShade_);
}
const Interface::Glyph& Interface::glyph(Face face,char c) const {
    const auto code=static_cast<unsigned char>(c);
    return fonts_[face].glyphs[(code>=32 && code<127)?std::size_t(code-32):std::size_t('?' - 32)];
}
float Interface::measure(std::string_view text,float size,Face face) const {
    if (!usableFont_) return float(text.size())*size*.61f;
    float w=0;
    for (char c:text) w+=glyph(face,c).advance;
    return w*size/float(fonts_[face].size);
}
void Interface::label(std::string_view text,float x,float y,float size,Color color,Face face) {
    if (text.empty()) return;
    if (!usableFont_) {
        renderer_.text(x,y+size*.24f,text,size*.107f,color);
        return;
    }
    const float scale=size/float(fonts_[face].size);
    for (char c:text) {
        const auto& g=glyph(face,c);
        if (g.width>0 && g.height>0)
            renderer_.imageRegion(fontAtlas_,x+float(g.x-glyphPadding)*scale,y+float(g.y-glyphPadding)*scale,
                float(g.width+glyphPadding*2)*scale,float(g.height+glyphPadding*2)*scale,g.region,color);
        x+=g.advance*scale;
    }
}
void Interface::mono(std::string_view text,float x,float y,float size,Color color) {
    label(text,x,y,size,color,Mono);
}
void Interface::right(std::string_view text,float x,float y,float size,Color color,Face face) {
    label(text,x-measure(text,size,face),y,size,color,face);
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
Choice Interface::buttons(std::span<const Button> rows,Rect rect,float step,const UiInput& input,int& focus) {
    if (rows.empty()) return {};
    const int count=int(rows.size());
    focus=std::clamp(focus,0,count-1);
    if (!rows[unsigned(focus)].enabled || input.navigate) {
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
        if (hover && (input.moved || input.click) && row.enabled) focus=i;
        if (hover && input.click && row.enabled && !row.adjust) clicked={i};
    }
    for (const auto& row:rows) {
        const int i=int(&row-rows.data());
        const float y=rect.y+float(i)*step;
        const bool selected=i==focus && row.enabled;
        if (selected) {
            renderer_.roundedRect(rect.x,y,rect.w,rect.h,5.f,{.132f,.179f,.101f,.98f});
            renderer_.roundedRect(rect.x+4.f,y+5.f,3.f,rect.h-10.f,1.5f,lime);
        } else {
            renderer_.roundedRect(rect.x,y,rect.w,rect.h,5.f,{ink.r,ink.g,ink.b,.84f});
        }
        label(row.name,rect.x+15,y+rect.h*.5f-12.f,19.f,row.enabled?(selected?white:muted):faint);
        if (row.adjust) {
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
    if (clicked.row>=0) return clicked;
    if (rows[unsigned(focus)].enabled && input.adjust && rows[unsigned(focus)].adjust)
        return {focus,input.adjust};
    if (input.accept && rows[unsigned(focus)].enabled)
        return {focus,1};
    return {};
}
void Interface::header(std::string_view eyebrow,std::string_view heading) {
    const float height=careerStatusVisible_?102.f:90.f;
    renderer_.rect(0,0,1280,height,{.016f,.022f,.028f,.95f});
    renderer_.rect(0,height-1.f,1280,1,rule);
    const float top=careerStatusVisible_?59.f:31.f;
    renderer_.line(42,top+28.f,57,top,lime,4);
    renderer_.line(54,top+28.f,69,top,lime,4);
    label("APEX RELAY",83,top,careerStatusVisible_?21.f:23.f,white,Display);
    renderer_.rect(263,careerStatusVisible_?50.f:25.f,1,44,rule);
    label(eyebrow,280,careerStatusVisible_?49.f:16.f,careerStatusVisible_?11.f:12.f,lime,Mono);
    label(heading,278,careerStatusVisible_?64.f:34.f,careerStatusVisible_?27.f:32.f,white,Display);
}
void Interface::footer(std::string_view message) {
    renderer_.rect(0,674,1280,46,{.017f,.022f,.028f,.91f});
    renderer_.rect(0,674,1280,1,rule);
    label(message,43,687,13,muted,Mono);
    right("APEX RELAY",1234,685,18,lime,Display);
}
} // namespace relay
