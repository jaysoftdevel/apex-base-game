#pragma once

#include <frontier/settings.hpp>
#include <array>
#include <span>
#include <string>

namespace relay {
namespace gfx = rf::gfx;

// The four IDs are shared with older preferences. The gaps belonged to retired presets.
enum class GraphicsPreset { Minimal=0, Performance=1, High=3, Max=4, Custom=8 };
inline constexpr float cityMinimumViewDistance=1000.f;
inline constexpr std::array graphicsPresets{
    GraphicsPreset::Minimal,GraphicsPreset::Performance,GraphicsPreset::High,GraphicsPreset::Max
};
enum class PerformanceTier { Software, Compatible, Accelerated };
enum class StreetReflections { Off, Basic, ScreenSpace, Hybrid };
enum class GraphicsField {
    DisplayMode, Resolution, ApplyResolution, VSync, Fps, RenderScale, AntiAliasing, FieldOfView,
    TextureResolution, TextureFiltering, MaterialDetail, SurfaceDetail,
    ViewDistance, TerrainDetail, GroundClutter, ClutterRange, Atmosphere, Clouds, Haze, VolumetricFog,
    LocalLights, SunShadows, AmbientOcclusion, GlobalIllumination, IndirectQuality, Reflections, StreetReflection, WorldRays,
    Particles, BloomQuality, BloomIntensity, MotionBlur, DepthOfField, Exposure, ToneMapping, Vignette,
    Geometry, MsaaSamples, AutoExposure, Autofocus, FocusDistance, FocusResponse, BlurStrength, DofRadius, GpuBudget,
    Upscaling, Interpolation, Transparency, Refraction, Subsurface, Hair, GpuCulling, Meshlets, Bindless, Visibility,
    PagedShadows, RayShadows, MultiBounce, WorldVolume, StochasticLights, Reservoirs, Denoiser,
    Sharpening, TemporalWeight, EdgeFusion, TerrainTessellation, TessellationBackend,
    BloomThreshold, Aperture, ExposureResponse, MinimumExposure, MaximumExposure, LocalExposure,
    Contrast, Saturation, Temperature, FogDensity, FogHeightFalloff, DirectSamples, Wireframe, GpuProfiling,
    Count
};
struct GraphicsRow { GraphicsField field; const char* name; };
struct DisplaySize {
    int width{},height{};
    bool operator==(const DisplaySize&) const = default;
};
struct GraphicsOptions {
    gfx::GraphicsSettings renderer;
    unsigned materialDetail=2, terrainDetail=2, clutter=2, clutterRange=100, particles=2, localLights=2, geometry=2;
    bool decals=true, atmosphere=false, haze=true, strandHair=false;
    gfx::Quality clouds=gfx::Quality::Off;
    float fieldOfView=46.f;
    StreetReflections streetReflections=StreetReflections::ScreenSpace;
    bool operator==(const GraphicsOptions&) const = default;
};
enum class LegacyGraphicsPreset { Minimal, Performance, Balanced, High, Max, Competitive, Native, Cinematic };
enum class PresetRevision { LastRelease, BeforePassOrdering, BeforeLightingUpdate, BeforeSurfaceUpdate,
    BeforeEngineIntegration, BeforeViewDistance, BeforeGrounding, BeforeRendering, BeforePerformance,
    Previous, BeforeLens, Legacy };
GraphicsOptions legacyGraphics(LegacyGraphicsPreset,PresetRevision revision=PresetRevision::LastRelease);
GraphicsOptions graphics(GraphicsPreset,PerformanceTier tier=PerformanceTier::Compatible);
PerformanceTier performanceTier(const gfx::Capabilities&,bool software);
GraphicsPreset matchGraphicsPreset(const GraphicsOptions&,PerformanceTier);
bool isPerformancePreset(const GraphicsOptions&);
GraphicsPreset nextPreset(GraphicsPreset preset,int direction);
StreetReflections streetReflections(const GraphicsOptions&,const gfx::GraphicsSettings& effective);
std::string_view presetName(GraphicsPreset preset);
std::span<const GraphicsRow> graphicsRows();
std::string graphicsValue(GraphicsField,const GraphicsOptions&,const gfx::SettingsReport&);
bool changeGraphics(GraphicsField,GraphicsOptions&,int direction);
}
