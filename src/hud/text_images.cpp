#include "hud.hpp"

#include <cmath>
#include <jsd/asset_package.hpp>
#include <jsd/detail/shell_font.hpp>
#include <sstream>

namespace relay {
namespace {
constexpr int glyphPadding=3;
constexpr std::size_t layoutCacheSize=640;
constexpr std::size_t captionsPerFace=640;
}

Interface::Interface(gfx::Renderer& renderer,const std::filesystem::path& path) : renderer_(renderer) {
    if (!loadFonts(path/"type.rlf")) fallbackFonts();
    atlasWidth_=std::min(renderer_.capabilities().maxTextureSize,2048);
    atlasHeight_=std::min(renderer_.capabilities().maxTextureSize,1024);
    prepareTextAtlas();
}

Interface::~Interface() {
    if (careerRosterPhoto_.value) renderer_.destroyTexture(careerRosterPhoto_);
    for (const auto texture:careerPortraitAtlases_)
        if (texture.value) renderer_.destroyTexture(texture);
    for (const auto& page:captionPages_)
        if (page.texture.value) renderer_.destroyTexture(page.texture);
    if (diagramAtlas_.value) renderer_.destroyTexture(diagramAtlas_);
    if (titleShade_.value) renderer_.destroyTexture(titleShade_);
}

bool Interface::loadFonts(const std::filesystem::path& path) {
    if (!jsd::assetFileExists(path)) return false;
    const auto bytes=jsd::readAssetFile(path,2u*1024u*1024u);
    std::istringstream file(std::string(bytes.begin(),bytes.end()));
    char magic[4]{};
    if (!file.read(magic,4) || std::string_view(magic,4)!="RLF1") return false;
    const auto readU16=[&]() {
        std::array<unsigned char,2> raw{};
        file.read(reinterpret_cast<char*>(raw.data()),2);
        return int(unsigned(raw[0])+256u*unsigned(raw[1]));
    };
    for (auto& f:fonts_) {
        f.size=readU16();
        const int line=readU16();
        if (f.size<12 || f.size>128 || line<f.size || line>196) return false;
        for (auto& g:f.glyphs) {
            g.width=readU16();
            g.height=readU16();
            g.x=static_cast<int16_t>(readU16());
            g.y=static_cast<int16_t>(readU16());
            g.advance=float(readU16())/64.f;
            if (g.width>152 || g.height>174 || std::abs(g.x)>64 || std::abs(g.y)>160 || !file)
                return false;
            g.data.resize(std::size_t(g.width*g.height));
            if (!file.read(reinterpret_cast<char*>(g.data.data()),static_cast<std::streamsize>(g.data.size())))
                return false;
        }
    }
    return true;
}

void Interface::fallbackFonts() {
    using namespace jsd::shell::detail;
    const auto& pixels=fontAtlas();
    for (auto& font:fonts_) {
        font.size=40;
        for (std::size_t i=0;i<font.glyphs.size();++i) {
            auto& g=font.glyphs[i];
            g={};
            g.advance=30.f;
            if (i==0) continue;
            g.width=glyphWidth;
            g.height=glyphHeight;
            g.y=4;
            const auto x=(i%16u)*glyphWidth,y=(i/16u)*glyphHeight;
            for (std::size_t row=0;row<glyphHeight;++row) {
                const auto first=pixels.begin()+(y+row)*atlasWidth+x;
                g.data.insert(g.data.end(),first,first+glyphWidth);
            }
        }
    }
}

std::optional<std::array<int,3>> Interface::textAtlasRegion(int width,int height) {
    if (width>atlasWidth_ || height>atlasHeight_) return {};
    for (std::size_t i=0;i<captionPages_.size();++i) {
        auto& page=captionPages_[i];
        const bool startRow=page.x+width>atlasWidth_;
        const int y=startRow?page.y+page.row:page.y;
        if (y+height>atlasHeight_) continue;
        if (!page.texture.value) page.texture=renderer_.createUiAtlas(atlasWidth_,atlasHeight_);
        if (startRow) {
            page.x=page.row=0;
            page.y=y;
        }
        const int x=page.x;
        page.x+=width;
        page.row=std::max(page.row,height);
        return std::array{x,y,int(i)};
    }
    return {};
}

void Interface::prepareTextAtlas() {
    // All glyphs arrive as bitmaps. Keep a shared image for each glyph so
    // telemetry can change without running the text rasterizer or uploading.
    std::vector<unsigned char> pixels(std::size_t(atlasWidth_)*atlasHeight_*4u,255u);
    for (std::size_t alpha=3;alpha<pixels.size();alpha+=4) pixels[alpha]=0;
    for (auto& font:fonts_) for (auto& g:font.glyphs) {
        if (g.width==0 || g.height==0) continue;
        const int width=g.width+2*glyphPadding,height=g.height+2*glyphPadding;
        const auto place=textAtlasRegion(width,height);
        if (!place || (*place)[2]!=0) throw std::runtime_error("HUD glyph atlas is too small");
        const auto [x,y,page]=*place;
        for (int row=0;row<g.height;++row) for (int column=0;column<g.width;++column)
            pixels[(std::size_t(y+row+glyphPadding)*atlasWidth_+x+column+glyphPadding)*4u+3u]=
                g.data[std::size_t(row)*g.width+column];
        g.region={float(x)/atlasWidth_,float(y)/atlasHeight_,
            float(x+width)/atlasWidth_,float(y+height)/atlasHeight_};
    }
    auto& page=captionPages_.front();
    const int height=page.y+page.row;
    renderer_.uploadUiRegion(page.texture,0,0,atlasWidth_,height,
        std::span(pixels).first(std::size_t(atlasWidth_)*height*4u));
}

const Interface::Glyph& Interface::glyph(Face face,char ch) const {
    const auto code=static_cast<unsigned char>(ch);
    return fonts_[face].glyphs[(code>=32 && code<127)?std::size_t(code-32):std::size_t('?' - 32)];
}

const Interface::TextRun& Interface::textRun(std::string_view text,Face face) const {
    auto& store=textFaces_[face];
    if (const auto found=store.runs.find(text);found!=store.runs.end()) return found->second;
    if (store.last==text) return store.transient;
    TextRun run;
    for (const char ch:text) {
        const auto& g=glyph(face,ch);
        if (g.width && g.height) run.glyphs.push_back({&g,run.advance+float(g.x)});
        run.advance+=g.advance;
    }
    // Long-lived captions and frequently seen numbers share the fixed
    // budget. The most recent overflow entry also serves measure and draw.
    if (store.runs.size()<layoutCacheSize)
        return store.runs.emplace(text,std::move(run)).first->second;
    store.last=text;
    store.transient=std::move(run);
    return store.transient;
}

std::optional<Interface::Caption> Interface::bakeCaption(const TextRun& layout) {
    if (layout.glyphs.empty() || layout.advance>float(atlasWidth_-2*glyphPadding)) return {};
    int left=0,top=0,right=0,bottom=0;
    for (const auto& p:layout.glyphs) {
        const int x=int(std::lround(p.x));
        left=std::min(left,x);
        right=std::max(right,x+p.shape->width);
        top=std::min(top,p.shape->y);
        bottom=std::max(bottom,p.shape->y+p.shape->height);
    }
    left-=glyphPadding;
    top-=glyphPadding;
    const int width=right-left+glyphPadding,height=bottom-top+glyphPadding;
    const auto place=textAtlasRegion(width,height);
    if (!place) return {};
    const auto [x,y,page]=*place;
    std::vector<unsigned char> pixels(std::size_t(width)*height*4u,255u);
    for (std::size_t alpha=3;alpha<pixels.size();alpha+=4) pixels[alpha]=0;
    for (const auto& p:layout.glyphs) {
        const int first=int(std::lround(p.x))-left;
        const auto& g=*p.shape;
        for (int row=0;row<g.height;++row) for (int column=0;column<g.width;++column) {
            auto& to=pixels[(std::size_t(g.y-top+row)*width+first+column)*4u+3u];
            const unsigned ink=g.data[std::size_t(row)*g.width+column];
            to=static_cast<unsigned char>(ink+(unsigned(to)*(255u-ink)+127u)/255u);
        }
    }
    const auto texture=captionPages_[std::size_t(page)].texture;
    renderer_.uploadUiRegion(texture,x,y,width,height,pixels);
    return Caption{texture,{float(x)/atlasWidth_,float(y)/atlasHeight_,float(x+width)/atlasWidth_,
        float(y+height)/atlasHeight_},left,top,width,height};
}

float Interface::measure(std::string_view text,float size,Face face) const {
    return textRun(text,face).advance*size/float(fonts_[face].size);
}

void Interface::label(std::string_view text,float x,float y,float size,Color color,Face face) {
    if (text.empty() || size<=0.f || color.a<=0.f) return;
    const float scale=size/float(fonts_[face].size);
    auto& captions=textFaces_[face].captions;
    auto caption=captions.find(text);
    if (caption==captions.end() && captions.size()<captionsPerFace &&
        text.find_first_of("0123456789")==std::string_view::npos) {
        caption=captions.emplace(text,bakeCaption(textRun(text,face))).first;
    }
    if (caption!=captions.end() && caption->second) {
        const auto& image=*caption->second;
        renderer_.imageRegion(image.texture,x+float(image.x)*scale,y+float(image.y)*scale,
            float(image.width)*scale,float(image.height)*scale,image.region,color);
        return;
    }
    for (const auto& p:textRun(text,face).glyphs) {
        const auto& g=*p.shape;
        renderer_.imageRegion(captionPages_.front().texture,x+(p.x-glyphPadding)*scale,y+(g.y-glyphPadding)*scale,
            float(g.width+glyphPadding*2)*scale,float(g.height+glyphPadding*2)*scale,g.region,color);
    }
}

void Interface::mono(std::string_view text,float x,float y,float size,Color color) {
    label(text,x,y,size,color,Mono);
}
void Interface::right(std::string_view text,float x,float y,float size,Color color,Face face) {
    label(text,x-measure(text,size,face),y,size,color,face);
}

} // namespace relay
