#include "../src/app/drive_inspection.hpp"
#include <cmath>
#include <iostream>
#include <stdexcept>
using namespace relay::app::drive;
namespace {
void require(bool ok) {
    if (!ok) throw std::runtime_error("Benchmark inspection regression");
}
void keysAndClock() {
    require(benchmarkKey(44,32)==Action::Pause);
    require(benchmarkKey(79,0)==Action::Forward && benchmarkKey(80,0)==Action::Back);
    require(benchmarkKey(54,0)==Action::Less && benchmarkKey(55,0)==Action::More);
    require(benchmarkKey(0,',')==Action::Less && benchmarkKey(0,'.')==Action::More);
    require(!benchmarkKey(69,0));
    LayerToast toast;
    using namespace std::chrono_literals;
    const auto start=LayerToast::Clock::time_point{}+10s;
    require(!toast.present(start));
    toast.show(start);
    require(toast.present(start+2999ms) && !toast.needsClear(start+2999ms));
    toast.show(start+2999ms);
    require(toast.present(start+3s) && toast.needsClear(start+5999ms));
    require(!toast.present(start+5999ms) && !toast.needsClear(start+6s));
    Inspection s;
    double t=0.;
    const auto press=[&](Action a){t=s.press(a,t,0.).value_or(t);};
    press(Action::Forward);
    require(t==0. && !s.paused && s.stage==Stage::Full);
    press(Action::Pause);
    press(Action::Back);
    require(s.paused && t==0.);
    for (unsigned i=1;i<=10000;++i) {
        press(Action::Forward);
        require(tickAt(t,240)==i*12u/5u);
    }
    for (unsigned i=10000;i>0;--i) {
        press(Action::Back);
        require(tickAt(t,240)==(i-1)*12u/5u);
    }
    double fixed=.010;
    for (unsigned i=1;i<=360000;++i) {
        fixed=nextFixed(fixed,8,240);
        require(tickAt(fixed,240)==i*8u+2u);
    }
    t=7.2031;
    require(*s.press(Action::Back,t,7.2)==7.2);
    press(Action::Forward);
    press(Action::Back);
    require(std::abs(t-7.2031)<1.e-10);
    for (int j=0;j<20;++j) press(Action::Less);
    require(s.stage==Stage::Wireframe && s.paused && s.changes==8);
    press(Action::Pause);
    for (int j=0;j<20;++j) press(Action::More);
    require(!s.paused && s.stage==Stage::Full && s.changes==16 && s.pauses==1);
}
void history() {
    struct Frame { double at; int index; };
    History<Frame> h;
    for (int i=0;i<6000;++i) h.record(double(i)/30.,i);
    require(h.origin()==0. && h.recent.size()<=25 && h.older.size()<=26);
    for (double t:{199.81,199.80,190.,17.344,12.,.01,0.}) {
        const auto& base=h.rewind(t);
        require(base.at<=t && base.index==int(std::round(base.at*30.)));
        require(h.boundaries.back()<=t);
        h.record(t,9999);
    }
    h.clear();
    h.record(207.2,0);
    require(h.origin()==207.2);
}
void lateGpuSamples() {
    LayerTimings timings;
    rf::gfx::Statistics frame;
    frame.frameId=411;
    timings.record(Stage::Lighting,frame,10.,11.);
    ++frame.frameId;
    frame.gpuTimingFrameId=411;
    frame.gpuMilliseconds=7.5;
    timings.record(Stage::Vertex,frame,2.,{});
    timings.collect(frame);
    timings.collect(frame); // Same query during a paused redraw.
    frame.gpuTimingFrameId=413; // Untimed switch frame.
    timings.collect(frame);
    const auto& lit=timings.results[4];
    require(lit.frames==1 && lit.wall==10. && lit.cpu==11. && lit.gpuFrames==1 && lit.gpu==7.5);
    require(!timings.results[2].gpuFrames && !timings.results[2].cpuFrames);
}
void layers() {
    using namespace rf::gfx;
    GraphicsSettings original;
    original.shadows=original.ambientOcclusion=original.motionBlur=original.depthOfField=
        original.volumetricFog=original.bloom=Quality::High;
    original.antiAliasing=AntiAliasing::TAA;
    original.globalIllumination=GlobalIllumination::Hybrid;
    original.temperature=.21f;
    original.renderScale=.75f;
    original.gpuProfiling=true;
    original.visibilityBuffer=original.bindlessTextures=true;
    Environment e;
    e.daylightGrade.strength=.6f;
    e.rainIntensity=.9f;
    e.speedEffects.radialBlur=.4f;
    e.useReflectionGeometry=true;
    for (unsigned i=1;i<=9;++i) {
        RenderInspection r{Stage(i)};
        auto s=r.settings(original);
        auto env=r.environment(e);
        require(env.inspectionStage==Stage(i));
        require(s.visibilityBuffer==(i>=7) && s.bindlessTextures==(i>=4));
        require((env.speedEffects.radialBlur>0.f)==(i==9));
        if (i<5) require(env.sunIntensity==0.f && env.ambientIntensity==0.f);
        Draw shadow{};
        shadow.drawInCamera=false;
        shadow.material.castShadow=true;
        require(r.filter(shadow)==(i>=5));
        require(s.renderScale==original.renderScale && s.gpuProfiling);
        require(s.wireframe==(i==1));
        require((s.shadows!=Quality::Off)==(i>=5));
        require((s.volumetricFog!=Quality::Off)==(i>=6));
        require((env.rainIntensity>0)==(i>=6));
        require((s.ambientOcclusion!=Quality::Off)==(i>=7));
        require((s.antiAliasing==AntiAliasing::TAA)==(i>=7));
        require(env.useReflectionGeometry==(i>=7));
        require((s.bloom!=Quality::Off)==(i>=8));
        require((env.daylightGrade.strength>0)==(i>=8));
        require((s.depthOfField!=Quality::Off)==(i==9));
        require((s==original)==(i==9));
        Draw d{};
        d.mesh.value=123;
        d.material.albedoTexture.value=7;
        d.material.normalTexture.value=8;
        d.material.windStrength=.3f;
        d.material.emissiveTexture.value=9;
        d.tireContact.radius=.3f;
        auto split=d,other=d;
        split.mesh.value=124;
        other.mesh.value=125;
        require(r.filter(d) && d.mesh.value==123);
        require(r.filter(split,d.mesh) && split.mesh.value==124);
        require(r.filter(other) && other.mesh.value==125);
        require(split.material.emissive.b==d.material.emissive.b);
        require((other.material.emissive.b!=d.material.emissive.b)==(i==2));
        require((d.tireContact.radius>0)==(i>=3));
        require((d.material.windStrength>0)==(i>=3));
        require((d.material.albedoTexture.value!=0)==(i>=4));
        require((d.material.normalTexture.value!=0)==(i>=4));
        require((d.material.emissiveTexture.value!=0)==(i>=5));
        Draw glass{};
        glass.material.alphaMode=AlphaMode::Blend;
        require(r.filter(glass)==(i>=6));
    }
}
}
int main() {
    lateGpuSamples();
    keysAndClock();
    history();
    layers();
    std::cout<<"Benchmark inspection tests passed\n";
}
