#include "vehicle_diagram.hpp"

#include <stdexcept>

namespace relay::hud_detail {
namespace {
using Part=CrashPart;
struct Point { float x,y; };
constexpr float scale=3.f; // full 4K sampling of the 1280 x 720 logical HUD

// Keep a small gutter between masks. The distance to the nearest point of
// each segment gives a soft edge and rounded joins, even on shallow lines.
struct Plot {
    static constexpr int edge=VehicleDiagram::edge;
    std::vector<unsigned char> rgba=std::vector<unsigned char>(edge*edge*4,255);
    int column{},row{},height{};
    Plot() {
        for (std::size_t i=3;i<rgba.size();i+=4) rgba[i]=0;
    }
    void stroke(VehicleDiagram& diagram,std::span<const Point> path,float width,Part part,
                float metresPerPixel,bool detachedOnly=false) {
        auto [left,right]=std::ranges::minmax(path,{},&Point::x);
        auto [top,bottom]=std::ranges::minmax(path,{},&Point::y);
        const float x=std::floor(left.x)-2.f,y=std::floor(top.y)-2.f;
        const int w=int(std::ceil(right.x)-x)+2,h=int(std::ceil(bottom.y)-y)+2;
        const int sw=w*int(scale),sh=h*int(scale);
        if (column+sw>edge) { row+=height; column=height=0; }
        if (sw>edge || row+sh>edge) throw std::runtime_error("Vehicle outline atlas overflow");
        const auto uv=[](int p){return float(p)/float(edge);};
        const V3 sample{-(left.x+right.x)*.5f*metresPerPixel,0,-(top.y+bottom.y)*.5f*metresPerPixel};
        const float reach=.5f*metresPerPixel*std::hypot(right.x-left.x,bottom.y-top.y);
        diagram.strokes.push_back({x,y,float(w),float(h),{uv(column),uv(row),uv(column+sw),uv(row+sh)},
                                   part,sample,reach,detachedOnly});
        for (std::size_t n=1;n<path.size();++n) {
            const auto a=path[n-1],b=path[n];
            const float dx=b.x-a.x,dy=b.y-a.y,inv=1.f/std::max(.00001f,dx*dx+dy*dy);
            const int x0=std::max(0,int((std::min(a.x,b.x)-x-2.f)*scale));
            const int y0=std::max(0,int((std::min(a.y,b.y)-y-2.f)*scale));
            const int x1=std::min(sw,int(std::ceil((std::max(a.x,b.x)-x+2.f)*scale)));
            const int y1=std::min(sh,int(std::ceil((std::max(a.y,b.y)-y+2.f)*scale)));
            for (int j=y0;j<y1;++j) for (int i=x0;i<x1;++i) {
                const float u=x+(float(i)+.5f)/scale-a.x,v=y+(float(j)+.5f)/scale-a.y;
                const float t=rf::clamp((u*dx+v*dy)*inv);
                const float alpha=rf::clamp(.5f+(width*.5f-std::hypot(u-dx*t,v-dy*t))*1.36f);
                auto& dest=rgba[std::size_t(((row+j)*edge+column+i)*4+3)];
                dest=std::max(dest,static_cast<unsigned char>(255.f*alpha+.5f));
            }
        }
        column+=sw;
        height=std::max(height,sh);
    }
};
}

float VehicleDiagram::Stroke::damage(const Damage& wear) const {
    if (part!=Part::Count && wear.missing(part)) return 1.f;
    if (part>=Part::LeftFrontWheel && part<Part::Count) {
        const auto wheel=unsigned(part)-unsigned(Part::LeftFrontWheel);
        return rf::clamp((wear.tires[wheel]-.15f)/.85f);
    }
    // Old saves may have aggregate body damage without localized impacts.
    float severity=part==Part::Wing?wear.aero:(!wear.scarCount && part==Part::Count?wear.body:0.f);
    for (unsigned i=0;i<wear.scarCount && i<wear.scars.size();++i) {
        const auto& scar=wear.scars[i];
        const float span=std::max(scar.radius,.15f)+std::min(.32f,reach);
        const float distance=std::hypot(sample.x-scar.center.x,sample.z-scar.center.z);
        if (distance>=span) continue;
        const float crush=rf::clamp(rf::length(scar.offset)*4.8f+.38f*scar.abrasion);
        severity=std::max(severity,crush*rf::clamp((span-distance)*2.f/span));
    }
    return rf::clamp(severity);
}

std::vector<unsigned char> VehicleDiagram::trace(CarClass car,const VehicleFitment& fit) {
    const auto& spec=carSpec(car);
    const auto& shell=fit.body();
    const float extent=std::max(shell.max.z,-shell.min.z);
    const float px=50.f/std::max(.1f,extent);
    const float half=spec.width*px*.5f;
    strokes.clear();
    Plot plot;
    const auto draw=[&](Part id,std::initializer_list<Point> path,float weight=1.25f,bool detachedOnly=false) {
        plot.stroke(*this,path,weight,id,1.f/px,detachedOnly);
    };

    // Sample the projected LOD0 body already measured by VehicleFitment.
    // Screen right is negative model X, and the nose (+Z) points up.
    for (float sign:{-1.f,1.f}) {
        const bool neg=sign>0;
        std::array<Point,61> rim{};
        for (int i=0;i<=60;++i) {
            const float z=rf::mix(shell.max.z,shell.min.z,float(i)/60.f);
            int k=120;
            while (k>0 && fit.top(-sign*spec.width*float(k)/200.f,z,-100.f)<-50.f) --k;
            rim[i]={sign*half*float(k)*.01f,-z*px};
        }
        // Filter subpixel seams without straightening the wheel arches.
        const auto raw=rim;
        for (int i=1;i<60;++i) {
            const float centre=std::abs(raw[i].x);
            const float adjacent=.5f*std::abs(raw[i-1].x+raw[i+1].x);
            rim[i].x=sign*(centre<half*.20f?adjacent:.65f*centre+.35f*adjacent);
        }
        rim[0].x=sign*std::min(std::abs(rim[0].x),std::abs(rim[1].x));
        rim[60].x=sign*std::min(std::abs(rim[60].x),std::abs(rim[59].x));
        draw(Part::FrontBumper,{{0,rim.front().y},rim.front()},1.8f);
        draw(Part::RearBumper,{{0,rim.back().y},rim.back()},1.8f);
        for (unsigned i=0;i<60;i+=5) {
            const auto id=i==0?Part::FrontBumper:i==55?Part::RearBumper:
                i>=20 && i<40?(neg?Part::LeftSkirt:Part::RightSkirt):Part::Count;
            plot.stroke(*this,std::span(rim).subspan(i,6),1.8f,id,1.f/px);
        }
        const auto mirror=neg?Part::LeftMirror:Part::RightMirror;
        const auto& support=fit.bounds(mirror);
        if (support.valid) {
            // Some mirror groups include the trim along the whole door.
            const float y=-(support.max.z-std::min(.12f,(support.max.z-support.min.z)*.5f))*px;
            const float u=sign*std::max(half+4.4f,px*std::max(std::abs(support.min.x),std::abs(support.max.x)));
            const auto edgePoint=rim[std::clamp(int(std::lround((y-rim[0].y)*60.f/(rim[60].y-rim[0].y))),0,60)];
            draw(mirror,{{edgePoint.x,y},{u-sign*1.1f,y-1.6f},{u,y+.6f},{edgePoint.x,y+2.2f}},1.4f);
        }
        for (bool front:{true,false}) {
            const auto lamp=front?(neg?Part::LeftHeadlight:Part::RightHeadlight):
                (neg?Part::LeftTaillight:Part::RightTaillight);
            const auto& mount=fit.bounds(lamp);
            if (mount.valid) {
                const float reach=std::clamp(std::abs((mount.max.z+mount.min.z)*px*.5f),42.f,44.f);
                const float y=front?-reach:reach;
                const float u=sign*std::min(half*.73f,std::max(std::abs(mount.max.x),std::abs(mount.min.x))*px);
                draw(lamp,{{u*.54f,y},{u*.85f,y},{u,y+(front?1.7f:-1.5f)}},1.6f);
            }
            const unsigned corner=(front?0u:2u)+(neg?0u:1u);
            const auto wheel=Part(unsigned(Part::LeftFrontWheel)+corner);
            const float y=-spec.axlePosition(front)*px,h=spec.radius(front)*px*.66f;
            const float x=sign*std::min(spec.track(front)*px*.5f-1.6f,half*.79f);
            draw(wheel,{{x,y-h},{x,y+h}},1.75f);
            draw(wheel,{{x-2.1f,y-2.3f},{x+2.1f,y+2.3f}},1.6f,true);
            draw(wheel,{{x+2.1f,y-2.3f},{x-2.1f,y+2.3f}},1.6f,true);
        }
    }

    // Window boundaries can include a panoramic roof in the windshield
    // mesh. Keep its rake but separate the two panes at instrument scale.
    const auto& front=fit.bounds(Part::Windshield);
    const auto& back=fit.bounds(Part::RearWindow);
    const float nose=front.valid?std::clamp(-front.max.z*px,-32.f,-12.f):-21.f;
    const float tail=back.valid?std::clamp(-back.min.z*px,12.f,42.f):31.f;
    const float a=front.valid?std::clamp(-front.min.z*px,nose+8.f,nose+19.f):nose+12.f;
    const float b=back.valid?std::clamp(-back.max.z*px,tail-17.f,tail-5.f):tail-11.f;
    const float fw=front.valid?std::clamp(front.max.x*px,half*.48f,half*.73f):half*.70f;
    const float rw=back.valid?std::clamp(back.max.x*px,half*.44f,half*.69f):half*.62f;
    for (float s:{-1.f,1.f}) {
        const Point c{s*fw*.75f,a},d{s*rw*.79f,b};
        draw(Part::Windshield,{{0,nose},{s*fw*.67f,nose+.7f},{s*fw,nose+2.3f},c,{0,a-1.2f}});
        draw(Part::RearWindow,{{0,tail},{s*rw,tail-1.7f},d,{0,b+.8f}});
        draw(s>0?Part::LeftWindow:Part::RightWindow,{c,d});
        draw(Part::Hood,{{s*fw*.85f,nose-2.f},{s*half*.46f,-38.f}},1.15f);
        if (tail<35.f) draw(Part::RearDeck,{{s*rw*.87f,tail+1.f},{s*half*.49f,38.f}},1.15f);
        else draw(Part::RearDeck,{{0,tail+2.6f},{s*half*.27f,tail+2.f}},1.15f);
    }
    const auto& wing=fit.bounds(Part::Wing);
    if (wing.valid) {
        const float w=wing.max.x*px;
        // Offset the blade slightly behind the deck so the tail lamps
        // remain individually legible underneath at 720p.
        const float y=-shell.min.z*px+3.5f;
        draw(Part::Wing,{{-w,y+1.f},{-w,y-1.f},{0,y},{w,y-1.f},{w,y+1.f}},1.55f);
    }
    model=car;
    return std::move(plot.rgba);
}

} // namespace relay::hud_detail
