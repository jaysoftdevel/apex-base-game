#pragma once

#include "geometry.hpp"
#include <array>
#include <cmath>

namespace relay::career_portrait {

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

inline Mesh shirt(bool woman) {
    const float chest=woman?.164f:.189f;
    return sewnVolume(std::array{Section{.508f,.063f,.056f,.019f},Section{.468f,.102f,.082f,.014f},
        Section{.416f,.183f,.099f,.008f},Section{.358f,.204f,.106f,.005f},
        Section{.310f,chest,.126f,.003f},Section{.295f,chest*.98f,.122f}},.015f);
}

} // namespace relay::career_portrait
