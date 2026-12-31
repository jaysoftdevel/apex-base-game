#include <string>
#include "graphics.hpp"
#include "race.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <stdexcept>

namespace relay {
namespace {
using F=GraphicsField;
constexpr std::string_view streetQuality[]{"OFF","BASIC","SCREEN SPACE","HYBRID"};
constexpr std::string_view quality[]{"OFF","LOW","MEDIUM","HIGH","ULTRA"};
constexpr std::string_view detail[]{"OFF","LOW","MEDIUM","HIGH"};
constexpr std::string_view aa[]{"OFF","FXAA","SMAA","MSAA","TEMPORAL"};
constexpr std::string_view indirect[]{"OFF","AMBIENT SKY","SCREEN SPACE","HYBRID PROBES","LOCAL PROBES"};
constexpr std::string_view tone[]{"ACES","REINHARD","NEUTRAL","FILMIC"};
constexpr std::string_view tessellation[]{"AUTOMATIC","MESH","HARDWARE"};
constexpr std::array textureTiers{gfx::TextureQuality::Lowest,gfx::TextureQuality::Low,gfx::TextureQuality::Medium,
                                  gfx::TextureQuality::High,gfx::TextureQuality::Ultra};
constexpr std::string_view textureNames[]{"256 PX","512 PX","1024 PX","2048 PX","4096 PX"};
constexpr GraphicsRow menuRows[]{
    {F::DisplayMode,"Display mode"},
#ifndef _WIN32
    {F::Resolution,"Display resolution"},
    {F::ApplyResolution,"Apply resolution"},
#endif
    {F::VSync,"V-Sync"},
    {F::RenderScale,"Render scale"},
    {F::AntiAliasing,"Anti-aliasing"},
    {F::TextureResolution,"Texture quality"},
    {F::SunShadows,"Shadow quality"},
    {F::Reflections,"Screen-space reflections"},
    {F::ViewDistance,"Draw distance"},
    {F::MotionBlur,"Motion blur"}
};

constexpr bool gfx::GraphicsSettings::* toggleSetting(F field) {
    using S=gfx::GraphicsSettings;
    switch (field) {
    case F::Interpolation: return &S::frameInterpolation;
    case F::Transparency: return &S::orderIndependentTransparency;
    case F::Refraction: return &S::screenSpaceRefraction;
    case F::GpuCulling: return &S::gpuDrivenRendering;
    case F::Meshlets: return &S::meshletCulling;
    case F::Bindless: return &S::bindlessTextures;
    case F::Visibility: return &S::visibilityBuffer;
    case F::PagedShadows: return &S::pagedShadows;
    case F::RayShadows: return &S::worldRayShadows;
    case F::MultiBounce: return &S::multiBounceIllumination;
    case F::WorldVolume: return &S::worldIllumination;
    case F::StochasticLights: return &S::stochasticLighting;
    case F::Reservoirs: return &S::reservoirLighting;
    case F::Wireframe: return &S::wireframe;
    case F::GpuProfiling: return &S::gpuProfiling;
    default: return nullptr;
    }
}

}

GraphicsOptions legacyGraphics(LegacyGraphicsPreset preset,PresetRevision revision) {
    using Q=gfx::Quality;
    using A=gfx::AntiAliasing;
    using G=gfx::GlobalIllumination;
    const bool currentLighting=revision==PresetRevision::LastRelease || revision==PresetRevision::BeforePassOrdering;
    const bool modern=currentLighting || revision==PresetRevision::BeforeLightingUpdate ||
        revision==PresetRevision::BeforeSurfaceUpdate;
    const bool grounded=modern || revision==PresetRevision::BeforeEngineIntegration ||
        revision==PresetRevision::BeforeViewDistance;
    const unsigned i=std::min(unsigned(preset),unsigned(LegacyGraphicsPreset::Max));
    GraphicsOptions result;
    auto& s=result.renderer;
    s=gfx::GraphicsSettings::legacy();
    s.viewDistance=std::array{280.f,403.f,590.f,750.f,800.f}[i];
    s.antiAliasing=std::array{A::Off,A::FXAA,A::SMAA,A::TAA,A::TAA}[i];
    s.renderScale=std::array{.65f,.80f,.90f,1.f,1.f}[i];
    s.textureQuality=textureTiers[std::array{0u,1u,3u,3u,4u}[i]];
    s.anisotropy=std::array{1,2,8,16,16}[i];
    s.shadows=std::array{Q::Off,Q::Low,Q::Medium,Q::High,Q::Ultra}[i];
    s.ambientOcclusion=std::array{Q::Off,Q::Off,Q::Low,Q::Medium,Q::High}[i];
    s.globalIllumination=std::array{G::Off,G::AmbientProbe,G::AmbientProbe,G::ScreenSpace,G::Hybrid}[i];
    s.illuminationQuality=std::array{Q::Off,Q::Low,Q::Medium,Q::Medium,Q::High}[i];
    s.reflections=std::array{Q::Off,Q::Off,Q::Medium,Q::High,Q::Ultra}[i];
    s.bloom=std::array{Q::Off,Q::Low,Q::Low,Q::Medium,Q::High}[i];
    s.depthOfField=std::array{Q::Off,Q::Off,Q::Off,Q::Low,Q::Medium}[i];
    s.motionBlur=i>=3?Q::Low:Q::Off;
    s.volumetricFog=std::array{Q::Off,Q::Off,Q::Off,Q::Low,Q::Medium}[i];
    s.bloomThreshold=1.38f;
    s.bloomStrength=.15f;
    s.exposureCompensation=.29f;
    s.contrast=1.045f;
    s.saturation=1.025f;
    s.vignette=i==0?0.f:.083f;
    s.temporalWeight=.69f;
    s.sharpening=i==2?.23f:i>=3?.27f:.15f;
    s.motionBlurStrength=.22f;
    s.fogDensity=.0036f;
    s.fogHeightFalloff=.19f;
    s.aperture=.58f;
    s.maximumBlur=i>=4?4.f:3.f;
    result.materialDetail=result.terrainDetail=result.clutter=result.particles=result.localLights=result.geometry=
        std::array{0u,1u,2u,3u,3u}[i];
    result.clutterRange=std::array{25u,60u,100u,100u,100u}[i];
    result.decals=i>0;
    if (revision==PresetRevision::Legacy) return result;

    result.streetReflections=i==0?StreetReflections::Off:i==1?StreetReflections::Basic:
        i==2?StreetReflections::ScreenSpace:StreetReflections::Hybrid;
    result.atmosphere=i>=2;
    result.clouds=i>=4?Q::Low:Q::Off;
    s.exposureCompensation=.36f;
    s.contrast=1.075f;
    s.saturation=1.085f;
    s.bloomThreshold=1.27f;
    s.bloomStrength=i<3?.18f:.24f;
    s.renderScale=std::array{.60f,.75f,1.f,1.f,1.f}[i];
    s.viewDistance=std::array{260.f,375.f,550.f,685.f,775.f}[i];
    s.reflections=std::array{Q::Off,Q::Off,Q::Low,Q::Medium,Q::High}[i];
    if (preset==LegacyGraphicsPreset::High || preset==LegacyGraphicsPreset::Max) {
        s.autoFocus=false;
        s.focusDistance=7.1f;
        s.aperture=preset==LegacyGraphicsPreset::High?.33f:.47f;
    }
    if (preset==LegacyGraphicsPreset::Max) {
        s.shadows=Q::High;
        s.textureQuality=gfx::TextureQuality::High;
    }
    if (preset==LegacyGraphicsPreset::Cinematic) {
        s.shadows=Q::Ultra;
        s.reflections=Q::Ultra;
        s.globalIllumination=G::Hybrid;
        s.textureQuality=gfx::TextureQuality::Ultra;
        s.bloom=Q::High;
        s.depthOfField=Q::High;
        s.volumetricFog=Q::High;
        s.motionBlur=Q::Medium;
        s.motionBlurStrength=.28f;
        s.viewDistance=800.f;
        result.clouds=Q::Medium;
    } else if (preset==LegacyGraphicsPreset::Native || preset==LegacyGraphicsPreset::Competitive) {
        const bool native=preset==LegacyGraphicsPreset::Native;
        const bool current=grounded || revision==PresetRevision::BeforeGrounding ||
            revision==PresetRevision::BeforeRendering;
        result=legacyGraphics(LegacyGraphicsPreset::Performance,current?PresetRevision::BeforePerformance:revision);
        result.renderer.renderScale=native?1.f:.88f;
        result.renderer.antiAliasing=native?A::FXAA:A::SMAA;
        result.renderer.viewDistance=native?485.f:414.f;
        result.renderer.bloom=native?Q::Low:Q::Off;
        result.materialDetail=native?2u:1u;
        result.geometry=native?2u:1u;
        result.renderer.sharpening=native?.19f:.24f;
    }
    if (revision!=PresetRevision::BeforeLens) {
        const unsigned level=unsigned(s.bloom);
        s.bloomThreshold=std::array{1.8f,1.68f,1.86f,2.02f,2.14f}[level];
        s.bloomStrength=std::array{.125f,.140f,.162f,.178f,.185f}[level];
        s.autoFocus=true;
        s.focusDistance=12.f;
        s.aperture=preset==LegacyGraphicsPreset::Cinematic?.72f:.55f;
        s.focusAdaptation=4.6f;
        s.maximumBlur=preset==LegacyGraphicsPreset::Cinematic?5.0f:s.depthOfField>=Q::Medium?3.6f:2.7f;
        s.motionBlurStrength=preset==LegacyGraphicsPreset::Cinematic?.24f:.185f;
    }
    if (grounded || revision==PresetRevision::BeforeGrounding ||
        revision==PresetRevision::BeforeRendering || revision==PresetRevision::BeforePerformance) {
        if (preset==LegacyGraphicsPreset::Balanced) s.antiAliasing=A::TAA;
        if (preset==LegacyGraphicsPreset::Native) s.antiAliasing=A::SMAA;
        s.temporalWeight=.86f;
        s.sharpening=s.antiAliasing==A::TAA?.12f:.14f;
    }
    if (preset==LegacyGraphicsPreset::Performance && (grounded ||
        revision==PresetRevision::BeforeGrounding || revision==PresetRevision::BeforeRendering)) {
        s.renderScale=.65f;
        s.viewDistance=315.f;
        s.bloom=Q::Off;
        result.clutter=0;
        result.decals=false;
    }
    if (grounded || revision==PresetRevision::BeforeGrounding) {
        s.worldRayReflections=preset==LegacyGraphicsPreset::Cinematic;
        if (preset==LegacyGraphicsPreset::Performance || preset==LegacyGraphicsPreset::Balanced) s.gpuTargetHz=60;
        s.bloomStrength*=.84f;
        s.motionBlurStrength*=.86f;
    }
    if (grounded && preset!=LegacyGraphicsPreset::Minimal) {
        const bool cinematic=preset==LegacyGraphicsPreset::Cinematic;
        const bool max=preset==LegacyGraphicsPreset::Max;
        s.ambientOcclusion=Q::Low;
        s.globalIllumination=cinematic?G::Hybrid:max?G::ProbeLite:G::AmbientProbe;
        s.reflections=cinematic?Q::Medium:max?Q::Low:Q::Off;
        result.streetReflections=max||cinematic?StreetReflections::Hybrid:StreetReflections::Basic;
        s.volumetricFog=cinematic?Q::Low:Q::Off;
        s.toneMapper=gfx::ToneMapper::ACES;
        s.exposureCompensation=.04f;
        s.contrast=1.025f;
        s.saturation=.98f;
        s.vignette=.028f;
        if (s.bloom!=Q::Off) s.bloom=Q::Low;
        s.bloomThreshold=1.90f;
        s.bloomStrength=.085f;
        s.gpuTargetHz=60;
    }
    if (modern || revision==PresetRevision::BeforeEngineIntegration)
        s.viewDistance=std::max(500.f,s.viewDistance);
    if (modern) {
        const bool cinematic=preset==LegacyGraphicsPreset::Cinematic;
        const bool maximum=preset==LegacyGraphicsPreset::Max;
        const bool high=preset==LegacyGraphicsPreset::High || maximum || cinematic;
        if (high && result.clouds==Q::Off) result.clouds=Q::Low;
        if (preset==LegacyGraphicsPreset::Performance || preset==LegacyGraphicsPreset::Balanced)
            s.upscaler=gfx::Upscaler::Spatial;
        s.orderIndependentTransparency=maximum || cinematic;
        s.screenSpaceRefraction=maximum || cinematic;
        if (high) s.subsurfaceScattering=cinematic?Q::Medium:Q::Low;
        s.gpuDrivenRendering=maximum || cinematic;
        s.meshletCulling=cinematic;
        s.bindlessTextures=cinematic;
        s.worldRayShadows=cinematic;
        s.multiBounceIllumination=cinematic;
        result.strandHair=maximum || cinematic;
        if (cinematic) {
            s.toneMapper=gfx::ToneMapper::Filmic;
            s.exposureCompensation=.14f;
            s.reflections=Q::High;
        }
    }
    if ((currentLighting || revision==PresetRevision::BeforeLightingUpdate) && preset==LegacyGraphicsPreset::High) {
        s.globalIllumination=G::ProbeLite;
        s.reflections=Q::Low;
        result.streetReflections=StreetReflections::Hybrid;
    }
    if (currentLighting && (preset==LegacyGraphicsPreset::High || preset==LegacyGraphicsPreset::Max ||
                                               preset==LegacyGraphicsPreset::Cinematic)) {
        const bool cinematic=preset==LegacyGraphicsPreset::Cinematic,maximum=preset==LegacyGraphicsPreset::Max;
        s.ambientOcclusion=maximum || cinematic?Q::High:Q::Medium;
        s.reflections=cinematic?Q::High:Q::Medium;
        s.bloom=maximum || cinematic?Q::Medium:Q::Low;
        s.bloomThreshold=1.48f;
        s.bloomStrength=cinematic?.17f:.13f;
        s.motionBlur=cinematic?Q::Medium:Q::Low;
        s.motionBlurStrength=cinematic?.235f:.18f;
        s.volumetricFog=cinematic?Q::Medium:Q::Low;
        if (!cinematic || revision==PresetRevision::BeforePassOrdering) {
            s.toneMapper=gfx::ToneMapper::ACES;
            s.exposureCompensation=.10f;
        }
    }
    return result;
}
PerformanceTier performanceTier(const gfx::Capabilities& caps,bool software) {
    if (software) return PerformanceTier::Software;
    if (caps.instanceStreaming && caps.gpuVirtualTexturing && caps.maxTextureSize>=4096)
        return PerformanceTier::Accelerated;
    return PerformanceTier::Compatible;
}

GraphicsOptions graphics(GraphicsPreset preset,PerformanceTier tier) {
    using A=gfx::AntiAliasing;
    using Q=gfx::Quality;
    using G=gfx::GlobalIllumination;
    GraphicsOptions options;
    auto& s=options.renderer;
    if (preset==GraphicsPreset::Minimal) {
        s=gfx::GraphicsSettings::minimal();
        s.renderScale=.75f;
        s.gpuTargetHz=30;
        s.upscaler=gfx::Upscaler::Spatial;
        s.anisotropy=4;
        s.viewDistance=cityMinimumViewDistance;
        s.sharpening=.18f;
        // Refine only nearby surfaces. Keep the compact streaming and car budgets.
        options.materialDetail=options.terrainDetail=1;
        options.clutter=options.particles=options.localLights=options.geometry=0;
        options.clutterRange=25;
        options.decals=options.haze=false;
        options.streetReflections=StreetReflections::Basic;
        return options;
    }
    if (preset==GraphicsPreset::Performance) {
        const bool fast=tier==PerformanceTier::Accelerated;
        const bool software=tier==PerformanceTier::Software;
        s=gfx::GraphicsSettings::legacy();
        s.antiAliasing=fast?A::SMAA:A::FXAA;
        // Trim the 3D framebuffer while leaving UI, anti-aliasing and near detail intact.
        s.renderScale=fast?.85f:software?.57f:.70f;
        s.upscaler=gfx::Upscaler::Spatial;
        s.viewDistance=fast?1120.f:cityMinimumViewDistance;
        s.textureQuality=fast?gfx::TextureQuality::Medium:gfx::TextureQuality::Low;
        s.anisotropy=fast?8:software?2:4;
        // Keep sky fill and vehicle contact patches. Avoid both the sun
        // depth pass and the screen-space occlusion pass on this preset.
        s.shadows=s.ambientOcclusion=Q::Off;
        s.globalIllumination=G::AmbientProbe;
        s.illuminationQuality=Q::Low;
        s.gpuTargetHz=60;
        options.materialDetail=fast?2u:1u;
        options.terrainDetail=1;
        options.clutter=0;
        options.clutterRange=60;
        options.particles=1;
        options.localLights=fast?2u:1u;
        options.geometry=fast?2u:1u;
        options.decals=fast;
        options.streetReflections=StreetReflections::Basic;
        return options;
    }
    if (preset==GraphicsPreset::Custom)
        throw std::invalid_argument("Custom graphics settings must be supplied by the profile");

    const bool max=preset==GraphicsPreset::Max;
    s=max?gfx::GraphicsSettings::max():gfx::GraphicsSettings::high();
    // Keep native Max as the preset ceiling. The driving budget can select
    // a lower first frame for high-resolution RTX displays at runtime.
    s.renderScale=max?1.f:.90f;
    s.viewDistance=max?gfx::maximumViewDistance:2100.f;
    s.tessellationBackend=gfx::TessellationBackend::Automatic;
    s.msaaSamples=max?8:4;
    s.upscaler=gfx::Upscaler::Temporal;
    s.reflections=max?Q::Ultra:Q::High;
    s.bloom=max?Q::Ultra:Q::High;
    s.motionBlur=max?Q::Ultra:Q::Medium;
    s.depthOfField=max?Q::Ultra:Q::Low;
    s.volumetricFog=max?Q::Ultra:Q::Medium;
    s.antiAliasing=A::TAA;
    s.temporalWeight=max?.89f:.88f;
    s.sharpening=max?.16f:.14f;
    if (!max) s.gpuTargetHz=60;
    s.motionBlurStrength=max?.20f:.18f;
    s.aperture=max?.57f:.55f;
    s.focusAdaptation=5.f;
    s.maximumBlur=max?4.5f:4.f;
    s.toneMapper=gfx::ToneMapper::ACES;
    s.exposureCompensation=max?-.035f:-.025f;
    s.minExposureEV=-1.60f;
    s.maxExposureEV=max?1.27f:1.05f;
    s.localExposure=max?.175f:0.f;
    if (max) {
        s.exposureAdaptation=2.65f;
        s.focusAdaptation=4.2f;
        s.saturation=1.035f;
    }
    s.contrast=max?1.044f:1.034f;
    s.vignette=.019f;
    // Optical spread starts on lamp shoulders. A lower gain keeps adjacent
    // lights legible after exposure adaptation and the ACES shoulder.
    s.bloomThreshold=max?1.39f:1.65f;
    s.bloomStrength=max?.125f:.098f;
    s.directLightSamples=max?32:12;
    s.subsurfaceScattering=max?Q::Ultra:Q::Medium;
    s.denoiser=max?gfx::Denoiser::ATrous:gfx::Denoiser::Basic;
    s.screenSpaceRefraction=true;
    s.frameInterpolation=s.orderIndependentTransparency=max;
    // The driving view never reads object IDs. Leave the optional picking
    // target available to tools and explicitly enabled Custom profiles.
    s.visibilityBuffer=false;
    s.gpuDrivenRendering=s.meshletCulling=s.bindlessTextures=max;
    s.reservoirLighting=s.pagedShadows=s.worldRayShadows=s.worldRayReflections=max;
    s.multiBounceIllumination=s.worldIllumination=max;
    options.materialDetail=options.terrainDetail=options.localLights=3;
    options.clutter=options.particles=options.geometry=max?3u:2u;
    options.clutterRange=max?100u:90u;
    options.atmosphere=true;
    options.clouds=max?Q::Ultra:Q::High;
    options.strandHair=max;
    options.streetReflections=StreetReflections::Hybrid;
    return options;
}

GraphicsPreset matchGraphicsPreset(const GraphicsOptions& current,PerformanceTier tier) {
    for (const auto preset:graphicsPresets)
        if (current==graphics(preset,tier)) return preset;
    return GraphicsPreset::Custom;
}

bool isPerformancePreset(const GraphicsOptions& options) {
    for (const auto tier:{PerformanceTier::Software,PerformanceTier::Compatible,PerformanceTier::Accelerated})
        if (options==graphics(GraphicsPreset::Performance,tier)) return true;
    return false;
}

std::string_view presetName(GraphicsPreset preset) {
    switch (preset) {
    case GraphicsPreset::Minimal: return "Minimal";
    case GraphicsPreset::Performance: return "Performance";
    case GraphicsPreset::High: return "High";
    case GraphicsPreset::Max: return "Max";
    case GraphicsPreset::Custom: return "Custom";
    }
    return "Custom";
}

GraphicsPreset nextPreset(GraphicsPreset preset,int direction) {
    const auto current=std::find(graphicsPresets.begin(),graphicsPresets.end(),preset);
    if (current==graphicsPresets.end()) return direction<0?graphicsPresets.back():graphicsPresets.front();
    const auto count=int(graphicsPresets.size());
    const auto index=int(current-graphicsPresets.begin());
    return graphicsPresets[unsigned((index+(direction<0?-1:1)+count)%count)];
}
StreetReflections streetReflections(const GraphicsOptions& options,const gfx::GraphicsSettings& effective) {
    const bool hasProbe=effective.globalIllumination==gfx::GlobalIllumination::Hybrid ||
        effective.globalIllumination==gfx::GlobalIllumination::ProbeLite;
    const auto requested=options.streetReflections;
    if (effective.reflections==gfx::Quality::Off && requested>=StreetReflections::ScreenSpace &&
        !(requested==StreetReflections::Hybrid && hasProbe)) return StreetReflections::Basic;
    return requested;
}
std::span<const GraphicsRow> graphicsRows() { return menuRows; }
std::string graphicsValue(F field,const GraphicsOptions& options,const gfx::SettingsReport& actual) {
    const auto& s=options.renderer;
    const auto& a=actual.effective;
    const auto toggle=[](bool x){return std::string(x?"ON":"OFF");};
    const auto number=[](float n,const char* unit){return std::to_string(int(std::lround(n)))+unit;};
    const auto effective=[](std::string_view x,std::string_view y){return x==y?std::string(x):std::string(x)+" / "+std::string(y);};
    const auto fixed=[](float value,const char* format) {
        char text[32];
        std::snprintf(text,sizeof(text),format,double(value));
        return std::string(text);
    };
    const auto level=[&](gfx::Quality x,gfx::Quality y){return effective(quality[unsigned(x)],quality[unsigned(y)]);};
    if (const auto option=toggleSetting(field)) return effective(toggle(s.*option),toggle(a.*option));
    const auto texture=[](gfx::TextureQuality value){return textureNames[std::find(textureTiers.begin(),textureTiers.end(),value)-textureTiers.begin()];};
    switch(field) {
    case F::RenderScale: return effective(number(s.renderScale*100,"%"),number(a.renderScale*100,"%"));
    case F::AntiAliasing: return effective(aa[unsigned(s.antiAliasing)],aa[unsigned(a.antiAliasing)]);
    case F::FieldOfView: return number(options.fieldOfView," DEG");
    case F::TextureResolution: return effective(texture(s.textureQuality),texture(a.textureQuality));
    case F::TextureFiltering: return effective(number(float(s.anisotropy),"X"),number(float(a.anisotropy),"X"));
    case F::MaterialDetail: return std::string(detail[options.materialDetail]);
    case F::SurfaceDetail: return toggle(options.decals);
    case F::ViewDistance: return number(s.viewDistance," M");
    case F::TerrainDetail: return std::string(detail[options.terrainDetail]);
    case F::GroundClutter: return std::string(detail[options.clutter]);
    case F::ClutterRange: return number(float(options.clutterRange),"%");
    case F::Atmosphere: return toggle(options.atmosphere);
    case F::Clouds: return level(options.clouds,options.atmosphere?options.clouds:gfx::Quality::Off);
    case F::Haze: return toggle(options.haze);
    case F::VolumetricFog: return level(s.volumetricFog,a.volumetricFog);
    case F::LocalLights: return options.localLights?std::string(detail[options.localLights]):"STREETS ONLY";
    case F::SunShadows: return level(s.shadows,a.shadows);
    case F::AmbientOcclusion: return level(s.ambientOcclusion,a.ambientOcclusion);
    case F::GlobalIllumination: return effective(indirect[unsigned(s.globalIllumination)],indirect[unsigned(a.globalIllumination)]);
    case F::IndirectQuality: return level(s.illuminationQuality,a.illuminationQuality);
    case F::Reflections: return level(s.reflections,a.reflections);
    case F::StreetReflection: return effective(streetQuality[unsigned(options.streetReflections)],streetQuality[unsigned(streetReflections(options,a))]);
    case F::WorldRays: return effective(toggle(s.worldRayReflections),toggle(a.worldRayReflections));
    case F::Particles: return std::string(detail[options.particles]);
    case F::BloomQuality: return level(s.bloom,a.bloom);
    case F::BloomIntensity: return number(s.bloomStrength*100,"%");
    case F::MotionBlur: return level(s.motionBlur,a.motionBlur);
    case F::DepthOfField: return level(s.depthOfField,a.depthOfField);
    case F::Exposure: return fixed(s.exposureCompensation,"%+.2f EV");
    case F::ToneMapping: return std::string(tone[unsigned(s.toneMapper)]);
    case F::Vignette: return number(s.vignette*100,"%");
    case F::Geometry: return std::string(detail[options.geometry]);
    case F::MsaaSamples: return effective(number(float(s.msaaSamples),"X"),
        a.antiAliasing==gfx::AntiAliasing::MSAA?number(float(a.msaaSamples),"X"):"OFF");
    case F::AutoExposure: return toggle(s.autoExposure);
    case F::Autofocus: return effective(toggle(s.autoFocus),toggle(a.autoFocus && a.depthOfField!=gfx::Quality::Off));
    case F::FocusDistance: return fixed(s.focusDistance,"%.1f M");
    case F::FocusResponse: return fixed(s.focusAdaptation,"%.1f PER S");
    case F::BlurStrength: return number(s.motionBlurStrength*100,"%");
    case F::DofRadius: return number(s.maximumBlur," PX");
    case F::GpuBudget: return effective(s.gpuTargetHz?number(float(s.gpuTargetHz)," FPS"):"OFF",
        a.gpuTargetHz?number(float(a.gpuTargetHz)," FPS"):"OFF");
    case F::Upscaling: {
        constexpr std::string_view names[]{"OFF","SPATIAL","TEMPORAL"};
        return effective(names[unsigned(s.upscaler)],names[a.renderScale<1.f?unsigned(a.upscaler):0]);
    }
    case F::Subsurface: return level(s.subsurfaceScattering,a.subsurfaceScattering);
    case F::Hair: return effective(toggle(options.strandHair),toggle(nonPlayerActorsEnabled && options.strandHair));
    case F::Denoiser: return effective(s.denoiser==gfx::Denoiser::ATrous?"ATROUS":"BASIC",a.denoiser==gfx::Denoiser::ATrous?"ATROUS":"BASIC");
    case F::Sharpening: return number(s.sharpening*100,"%");
    case F::TemporalWeight: return number(s.temporalWeight*100,"%");
    case F::EdgeFusion: return level(s.edgeFusion,a.edgeFusion);
    case F::TerrainTessellation: return level(s.terrainTessellation,a.terrainTessellation);
    case F::TessellationBackend: return effective(tessellation[unsigned(s.tessellationBackend)],tessellation[unsigned(a.tessellationBackend)]);
    case F::BloomThreshold: return fixed(s.bloomThreshold,"%.2f");
    case F::Aperture: return fixed(s.aperture,"%.2f");
    case F::ExposureResponse: return fixed(s.exposureAdaptation,"%.1f PER S");
    case F::MinimumExposure: return effective(fixed(s.minExposureEV,"%+.2f EV"),fixed(a.minExposureEV,"%+.2f EV"));
    case F::MaximumExposure: return effective(fixed(s.maxExposureEV,"%+.2f EV"),fixed(a.maxExposureEV,"%+.2f EV"));
    case F::LocalExposure: return number(s.localExposure*100,"%");
    case F::Contrast: return number(s.contrast*100,"%");
    case F::Saturation: return number(s.saturation*100,"%");
    case F::Temperature: return fixed(s.temperature,"%+.2f");
    case F::FogDensity: return fixed(s.fogDensity,"%.3f");
    case F::FogHeightFalloff: return fixed(s.fogHeightFalloff,"%.2f");
    case F::DirectSamples: return effective(std::to_string(s.directLightSamples),
        a.stochasticLighting?std::to_string(a.directLightSamples):"OFF");
    default: return {};
    }
}
bool changeGraphics(F field,GraphicsOptions& options,int direction) {
    if (!direction) return false;
    const auto before=options;
    auto& s=options.renderer;
    const int d=direction<0?-1:1;
    const auto slider=[d](float& value,double step,double minimum,double maximum) {
        constexpr double epsilon=.0001;
        const double position=double(value)/step;
        if (d>0)
            value=float(value>=maximum-step*epsilon?minimum:
                std::clamp((std::floor(position+epsilon)+1.)*step,minimum,maximum));
        else
            value=float(value<=minimum+step*epsilon?maximum:
                std::clamp((std::ceil(position-epsilon)-1.)*step,minimum,maximum));
    };
    const auto select=[d]<class T,std::size_t N>(T& value,const std::array<T,N>& order) {
        const auto current=std::find(order.begin(),order.end(),value);
        value=current==order.end()?(d>0?order.front():order.back()):order[(current-order.begin()+d+int(N))%int(N)];
    };
    const auto cycle=[d]<class T>(T& choice,int count){choice=T((int(choice)+d+count)%count);};
    if (const auto option=toggleSetting(field)) {
        s.*option=!(s.*option);
        return true;
    }
    switch(field) {
    case F::RenderScale: slider(s.renderScale,.05,.50,2.); break;
    case F::AntiAliasing: {
        using A=gfx::AntiAliasing;
        select(s.antiAliasing,std::array{A::Off,A::FXAA,A::SMAA,A::TAA,A::MSAA});
        break;
    }
    case F::FieldOfView: slider(options.fieldOfView,2,38,88); break;
    case F::TextureResolution: select(s.textureQuality,textureTiers); break;
    case F::TextureFiltering: select(s.anisotropy,std::array{1,2,4,8,16}); break;
    case F::MaterialDetail: cycle(options.materialDetail,4); break;
    case F::SurfaceDetail: options.decals=!options.decals; break;
    case F::ViewDistance: slider(s.viewDistance,25.,cityMinimumViewDistance,gfx::maximumViewDistance); break;
    case F::TerrainDetail: cycle(options.terrainDetail,4); break;
    case F::GroundClutter: cycle(options.clutter,4); break;
    case F::ClutterRange: {
        float range=float(options.clutterRange);
        slider(range,5.f,25.f,100.f);
        options.clutterRange=unsigned(range);
        break;
    }
    case F::Atmosphere: options.atmosphere=!options.atmosphere; break;
    case F::Clouds: cycle(options.clouds,5); break;
    case F::Haze: options.haze=!options.haze; break;
    case F::VolumetricFog: cycle(s.volumetricFog,5); break;
    case F::LocalLights: cycle(options.localLights,4); break;
    case F::SunShadows: cycle(s.shadows,5); break;
    case F::AmbientOcclusion: cycle(s.ambientOcclusion,5); break;
    case F::GlobalIllumination: cycle(s.globalIllumination,5); break;
    case F::IndirectQuality: cycle(s.illuminationQuality,5); break;
    case F::Reflections: cycle(s.reflections,5); break;
    case F::StreetReflection: cycle(options.streetReflections,4); break;
    case F::WorldRays: s.worldRayReflections=!s.worldRayReflections; break;
    case F::Particles: cycle(options.particles,4); break;
    case F::BloomQuality: cycle(s.bloom,5); break;
    case F::BloomIntensity: slider(s.bloomStrength,.01,0,3.); break;
    case F::MotionBlur: cycle(s.motionBlur,5); break;
    case F::DepthOfField: cycle(s.depthOfField,5); break;
    case F::Exposure: slider(s.exposureCompensation,.10,-10.,10.); break;
    case F::ToneMapping: {
        using T=gfx::ToneMapper;
        select(s.toneMapper,std::array{T::Neutral,T::Reinhard,T::ACES,T::Filmic});
        break;
    }
    case F::Vignette: slider(s.vignette,.01,0,1.); break;
    case F::Geometry: cycle(options.geometry,4); break;
    case F::MsaaSamples: select(s.msaaSamples,std::array{2,4,8}); break;
    case F::AutoExposure: s.autoExposure=!s.autoExposure; break;
    case F::Autofocus: s.autoFocus=!s.autoFocus; break;
    case F::FocusDistance: slider(s.focusDistance,2.,.20,800.); break;
    case F::FocusResponse: slider(s.focusAdaptation,.5,.1,30.); break;
    case F::BlurStrength: slider(s.motionBlurStrength,.01,0,2.); break;
    case F::DofRadius: slider(s.maximumBlur,1,0,24.); break;
    case F::GpuBudget: select(s.gpuTargetHz,std::array{0,20,30,45,60,75,90,120,144,165,240}); break;
    case F::Upscaling:
        select(s.upscaler,std::array{gfx::Upscaler::Off,gfx::Upscaler::Spatial,gfx::Upscaler::Temporal});
        break;
    case F::Subsurface: cycle(s.subsurfaceScattering,5); break;
    case F::Hair: options.strandHair=!options.strandHair; break;
    case F::Denoiser: s.denoiser=s.denoiser==gfx::Denoiser::Basic?gfx::Denoiser::ATrous:gfx::Denoiser::Basic; break;
    case F::Sharpening: slider(s.sharpening,.01,0,1.); break;
    case F::TemporalWeight: slider(s.temporalWeight,.01,0,.97); break;
    case F::EdgeFusion: cycle(s.edgeFusion,5); break;
    case F::TerrainTessellation: cycle(s.terrainTessellation,5); break;
    case F::TessellationBackend: cycle(s.tessellationBackend,3); break;
    case F::BloomThreshold: slider(s.bloomThreshold,.1,0,20.); break;
    case F::Aperture: slider(s.aperture,.05,.1,16.); break;
    case F::ExposureResponse: slider(s.exposureAdaptation,.5,.10,20.); break;
    case F::MinimumExposure: slider(s.minExposureEV,.25,-12.,12.); break;
    case F::MaximumExposure: slider(s.maxExposureEV,.25,-12.,12.); break;
    case F::LocalExposure: slider(s.localExposure,.05,0,1.); break;
    case F::Contrast: slider(s.contrast,.025,.1,3.); break;
    case F::Saturation: slider(s.saturation,.05,0,3.); break;
    case F::Temperature: slider(s.temperature,.05,-1.,1.); break;
    case F::FogDensity: slider(s.fogDensity,.001,0,.2); break;
    case F::FogHeightFalloff: slider(s.fogHeightFalloff,.01,0,2.); break;
    case F::DirectSamples: s.directLightSamples=1+(s.directLightSamples-1+d+32)%32; break;
    default: return false;
    }
    return before!=options;
}
}
