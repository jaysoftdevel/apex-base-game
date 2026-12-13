#pragma once

#include "geometry.hpp"
#include <array>
#include <cmath>

namespace relay::career_intro::character_art {

struct FaceShape {
    float width,depth,length,jaw,nose,eyeSpacing,hairVolume;
};

inline constexpr std::array faces{
    FaceShape{.079f,.084f,.117f,.24f,1.00f,.0345f,.017f},
    FaceShape{.084f,.088f,.122f,.16f,1.14f,.0360f,.010f},
    FaceShape{.078f,.081f,.115f,.29f,.83f,.0350f,.012f},
    FaceShape{.089f,.087f,.125f,.13f,.96f,.0385f,.004f},
    FaceShape{.076f,.086f,.119f,.27f,.90f,.0335f,.014f},
    FaceShape{.084f,.094f,.126f,.20f,1.18f,.0355f,.015f}
};
inline constexpr float facialCenter=.008f,eyesY=.023f;

inline float gaussian(float offset,float radius) {
    const float unit=offset/radius;
    return std::exp(-unit*unit);
}
inline float cheekWidth(const FaceShape& f,float y) {
    return 1.f-f.jaw*gaussian(y+.086f,.037f)+.065f*gaussian(y+.017f,.026f);
}
inline float socketDepth(float x,float y,const FaceShape& f) {
    return gaussian(std::abs(x)-f.eyeSpacing,.023f)*gaussian(y-eyesY,.017f);
}
inline float faceRelief(float x,float y,float front,const FaceShape& f) {
    const auto at=[&](float x0,float y0,float w,float h) {
        return gaussian(std::abs(x)-x0,w)*gaussian(y-y0,h);
    };
    const float muzzle=.0048f*at(.0f,-.062f,.047f,.039f);
    const float nose=f.nose*(.015f*at(.0f,-.001f,.014f,.037f)+.016f*at(.0f,-.016f,.018f,.012f)+
        .007f*at(.013f,-.027f,.012f,.008f)-.0058f*at(.012f,-.034f,.006f,.0045f));
    const float orbit=-.0069f*socketDepth(x,y,f)+.0036f*at(f.eyeSpacing,.045f,.030f,.012f);
    const float cheek=.0086f*at(.048f,-.018f,.024f,.026f)-.0031f*at(.049f,-.061f,.019f,.027f);
    const float lips=.0038f*at(0.f,-.053f,.023f,.006f)+.0042f*at(0.f,-.064f,.021f,.0055f)-.0018f*at(0.f,-.059f,.027f,.0018f);
    const float chin=.0070f*at(0.f,-.091f,.035f,.023f);
    return front*(nose+orbit+cheek+muzzle+lips+chin);
}
inline float forwardFace(const FaceShape& f,float x,float y) {
    const float vx=x/(f.width*cheekWidth(f,y)),vy=(y-facialCenter)/f.length;
    const float z=std::sqrt(std::max(0.f,1.f-vx*vx-vy*vy));
    return f.depth*z+faceRelief(x,y,rf::clamp(z*2.7f),f);
}

// A single sewn or sculpted surface, with vertex normals evaluated from its local derivatives.
template<class Point,class Shade>
Mesh surface(unsigned rows,unsigned columns,Point point,Shade shade) {
    std::vector<gfx::Vertex> samples(std::size_t(rows+1u)*(columns+1u));
    const auto index=[&](unsigned row,unsigned col) { return std::size_t(row)*(columns+1u)+col; };
    for (unsigned row=0;row<=rows;++row) for (unsigned col=0;col<=columns;++col) {
        const float u=float(col)/float(columns),v=float(row)/float(rows);
        const V3 pos=point(u,v);
        constexpr float step=.00045f;
        const auto across=point(u+step,v)-point(u-step,v);
        const auto down=point(u,std::min(.99998f,v+step))-point(u,std::max(.00002f,v-step));
        const auto area=rf::cross(down,across);
        const float magnitude=rf::length(area);
        const auto normal=magnitude>1.e-13f?area/magnitude:(v<.5f?V3{0,1,0}:V3{0,-1,0});
        samples[index(row,col)]={pos,normal,shade(u,v,pos),u,v};
    }
    MeshBuilder mesh;
    mesh.vertices.reserve(std::size_t(rows)*columns*6u);
    for (unsigned row=0;row<rows;++row) for (unsigned col=0;col<columns;++col)
        mesh.smoothQuad(samples[index(row,col)],samples[index(row+1u,col)],
            samples[index(row+1u,col+1u)],samples[index(row,col+1u)]);
    return std::move(mesh.vertices);
}

inline Mesh head(unsigned character) {
    const auto f=faces[character];
    const auto point=[&](float u,float v) {
        const float azimuth=u*2.f*rf::pi, polar=rf::mix(.0001f,rf::pi-.0001f,v);
        const float front=std::cos(azimuth), y=facialCenter+f.length*std::cos(polar);
        const float x=f.width*cheekWidth(f,y)*std::sin(polar)*std::sin(azimuth);
        return V3{x,y,f.depth*front*std::sin(polar)+faceRelief(x,y,rf::clamp(front*2.7f),f)};
    };
    const auto shade=[&](float u,float v,V3 p) {
        const float fwd=rf::clamp(std::cos(u*2.f*rf::pi)*2.1f);
        const float pores=.016f*std::sin(181.f*v+4.f*std::cos(281.f*u))*std::cos(315.f*u+6.f*v);
        const float cheek=fwd*gaussian(std::abs(p.x)-.048f,.031f)*gaussian(p.y+.022f,.032f);
        const float mouth=fwd*gaussian(p.x,.0265f)*gaussian(p.y+.059f+.0033f*std::cos(91.f*p.x),.0085f);
        const float fold=fwd*gaussian(p.x,.022f)*gaussian(p.y+.059f+.0017f*std::cos(108.f*p.x),.0019f);
        const float brow=fwd*gaussian(std::abs(p.x)-f.eyeSpacing,.023f)*
            gaussian(p.y-.047f-.004f*std::cos(102.f*(std::abs(p.x)-f.eyeSpacing)),.0035f);
        const float orbit=fwd*socketDepth(p.x,p.y,f);
        const float beard=(character==1u || character==5u)?
            fwd*.15f*gaussian(p.y+.083f,.028f)*(1.f-mouth)*(.78f+6.f*pores):0.f;
        const float freckle=character==4u?.12f*cheek*std::max(0.f,std::sin(1735.f*u)*std::sin(1259.f*v)):0.f;
        const float pigment=1.f+pores-.055f*orbit-.20f*fold-.56f*brow-beard-freckle;
        return Color{pigment-.040f*mouth,pigment-.32f*mouth-.042f*cheek,pigment-.26f*mouth-.029f*cheek,1.f};
    };
    return surface(84u,104u,point,shade);
}

inline Mesh hair(unsigned character) {
    const auto f=faces[character];
    const auto point=[&](float u,float v) {
        const float a=u*rf::pi*2.f,front=std::cos(a);
        const float side=std::abs(std::sin(a));
        constexpr std::array frontLine{1.04f,.93f,1.11f,1.01f,1.07f,.93f};
        constexpr std::array backLine{2.45f,2.08f,2.63f,1.94f,2.23f,2.07f};
        constexpr std::array temple{-.02f,-.21f,.31f,-.17f,-.10f,-.16f};
        constexpr std::array sweep{.03f,.114f,.041f,.010f,.083f,.144f};
        const float edge=rf::mix(backLine[character],frontLine[character],.5f+.5f*front)+temple[character]*side+
            sweep[character]*std::sin(2.f*a+.3f)*std::max(0.f,front)+
            (character==0u?.020f:.005f)*std::sin(19.f*a+.8f)+.0045f*std::sin(31.f*a);
        const float p=std::max(.0001f,v*edge);
        const float layers=.105f*std::sin(4.f*a+2.6f*v)+.077f*std::sin(16.f*a-4.f*v);
        const float curl=character==0u?.0024f:character==3u?.00062f:0.f;
        const float curls=curl*std::cos(30.f*a+32.f*v)*std::sin(26.f*v-9.f*a)*std::sin(rf::pi*v);
        const float volume=f.hairVolume*(.52f+.48f*std::sin(rf::pi*.92f*v))*(1.f+layers)+curls;
        const float y=facialCenter+(f.length+volume+.004f)*std::cos(p);
        const float x=(f.width*cheekWidth(f,y)+volume+.005f)*std::sin(a)*std::sin(p);
        const float z=(f.depth+volume+.006f)*front*std::sin(p);
        return V3{x,y,z};
    };
    const auto shade=[&](float u,float v,V3) {
        const float a=u*rf::pi*2.f;
        const float line=std::sin(a*67.f+4.f*std::sin(7.f*a+v*5.f)+v*16.f);
        const float locks=std::cos(19.f*a-v*4.f)+.56f*std::cos(7.f*a+v*3.f);
        const float cluster=(character==0u || character==3u)?.09f*std::sin(47.f*a+99.f*v):0.f;
        return colored(Color{},.89f+.071f*line+.057f*locks+cluster);
    };
    return surface(36u,140u,point,shade);
}

struct Section { float y,width,depth,offset{}; };

template<std::size_t length>
Mesh sewnVolume(const std::array<Section,length>& sections,float crease) {
    const auto ease=[](float x) { return x*x*(3.f-2.f*x); };
    const auto point=[&](float u,float v) {
        const float row=std::clamp(v,0.f,1.f)*float(length-1u);
        const unsigned at=std::min(unsigned(row),unsigned(length-2u));
        const float t=row-float(at),s=ease(t),angle=u*2.f*rf::pi;
        const auto& a=sections[at];
        const auto& b=sections[at+1u];
        const float folds=1.f+crease*std::sin(7.f*angle+5.f*v)*std::sin(18.f*v+3.f*angle);
        return V3{folds*rf::mix(a.width,b.width,s)*std::sin(angle),rf::mix(a.y,b.y,t),
            rf::mix(a.offset,b.offset,s)+folds*rf::mix(a.depth,b.depth,s)*std::cos(angle)};
    };
    const auto shade=[](float u,float v,V3) {
        const float grain=.014f*std::sin(219.f*u+137.f*v)*std::cos(202.f*v);
        const float seam=.029f*std::pow(std::abs(std::sin(2.f*rf::pi*u)),24.f);
        return colored(Color{},.99f+grain-seam);
    };
    return surface(unsigned(length-1u)*5u,32u,point,shade);
}

// Sections run from the collar to the hem, or from the wrist/cuff to the shoulder.
inline Mesh shirt(bool woman) {
    const float chest=woman?.164f:.189f;
    return sewnVolume(std::array{Section{.482f,.063f,.056f,.019f},Section{.461f,.102f,.082f,.014f},
        Section{.416f,.183f,.099f,.008f},Section{.358f,.204f,.106f,.005f},
        Section{.310f,chest,.126f,.003f},Section{.251f,chest*.94f,.121f,.002f},
        Section{.154f,.145f,.104f},Section{.024f,.155f,.106f},Section{-.058f,.170f,.112f},
        Section{-.094f,.168f,.108f}},.060f);
}
inline Mesh sleeve() {
    return sewnVolume(std::array{Section{1.04f,.27f,.27f},Section{.93f,.31f,.34f},
        Section{.81f,.49f,.50f},Section{.63f,.50f,.47f},Section{.34f,.44f,.42f},
        Section{.06f,.34f,.35f},Section{-.10f,.31f,.33f}},.047f);
}
inline Mesh trouser() {
    return sewnVolume(std::array{Section{1.05f,.28f,.29f},Section{.99f,.41f,.43f},
        Section{.88f,.50f,.49f},Section{.68f,.48f,.47f},Section{.42f,.44f,.40f},
        Section{.10f,.34f,.32f},Section{-.065f,.33f,.32f}},.070f);
}

} // namespace relay::career_intro::character_art
