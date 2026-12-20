#include "renderer_check.hpp"
#include "graphics.hpp"
#include "scene/city_environment.hpp"
#include "scene/view_bounds.hpp"
#include "scene/minimal_rain.hpp"
#include <frontier/detail/reflection_extent.hpp>

#include <algorithm>
#include <array>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <stdexcept>

namespace relay::app {

const char* graphicsApiName(const rf::GraphicsDriver& driver) {
    if (driver.path==rf::GraphicsPath::Direct3D11) return "Direct3D 11";
    return driver.path==rf::GraphicsPath::Direct3D12?"Direct3D 12":"OpenGL";
}

void reportGraphicsSelection(std::ostream& out,const rf::Platform& platform,const rf::GraphicsDriver& driver) {
    out<<"Driver path "<<rf::graphicsPathName(driver.path)<<'\n'
       <<"Vendor "<<driver.vendor<<'\n'
       <<"Rendering "<<(driver.isSoftware()?"software (CPU)":"hardware accelerated")<<'\n';
    if (!platform.graphicsAttempts().empty())
        out<<"Unavailable driver paths\n"<<platform.graphicsAttempts()<<'\n';
}

void reportGraphicsCapabilities(const rf::gfx::Capabilities& caps) {
    const auto yes=[](bool value) { return value?"yes":"no"; };
    std::cout<<"Instance stream "<<(caps.instanceStreaming?"enabled":"disabled")<<'\n'
        <<"Compute shaders "<<yes(caps.computeShaders)<<" | shader storage "<<yes(caps.shaderStorage)
        <<" | indirect draws "<<yes(caps.indirectDraw)<<'\n'
        <<"Bindless textures "<<yes(caps.bindlessTextures)<<" | hardware tessellation "<<yes(caps.hardwareTessellation)
        <<" | anisotropic filtering "<<yes(caps.anisotropicFiltering)<<" | maximum MSAA samples "<<caps.maxSamples<<'\n';
    if (caps.nativeDirect3D11)
        std::cout<<"Shader Model 5.0 | Direct3D 11 compatibility graphics\n";
    if (caps.nativeDirect3D12) {
        std::cout<<"Shader model "<<(caps.shaderModel>>4)<<'.'<<(caps.shaderModel&0x0fu)
            <<" | enhanced barriers "<<yes(caps.enhancedBarriers)
            <<" | variable-rate shading "<<yes(caps.variableRateShading)<<'\n';
        std::cout<<"NVIDIA adapter "<<yes(caps.nvidiaAdapter)
            <<" | unified memory "<<yes(caps.unifiedMemory)
            <<" | startup local memory budget ";
        if (caps.localVideoMemoryBudgetBytes) std::cout<<caps.localVideoMemoryBudgetBytes/(1024u*1024u)<<" MiB\n";
        else std::cout<<"unavailable\n";
        std::cout<<"Supported features | mesh shaders "<<yes(caps.meshShaders)
            <<" | wave operations "<<yes(caps.waveOps)<<" | native FP16 "<<yes(caps.nativeFloat16)
            <<" | shader execution reordering "<<(caps.shaderExecutionReordering?"yes":"unconfirmed")<<'\n'
            <<"DXR tier "<<caps.rayTracingTier/10u<<'.'<<caps.rayTracingTier%10u
            <<" | hardware ray tracing available "<<yes(caps.hardwareRayTracing)
            <<" | FSR 2 compiled "<<yes(caps.fsr2Available)
            <<" | HDR10 output "<<yes(caps.hdr10Output)<<" | VRR presentation supported "<<yes(caps.variableRefreshPresentation)
            <<" | DLSS runtime available "<<yes(caps.vendorUpscaling)<<'\n'
            <<"Low-latency presentation "<<yes(caps.lowLatencyPresentation);
        if (caps.maximumFrameLatency) std::cout<<" | maximum queued frames "<<caps.maximumFrameLatency;
        std::cout<<"\nSee frames.csv from a profile for actual DXR, DLSS and FSR 2 activity.\n";
    }
}

void reportGraphicsDriver(const rf::Platform& platform, const rf::gfx::Renderer& renderer) {
    const auto driver=platform.graphicsDriver();
    std::cout<<graphicsApiName(driver)<<'\n'
        <<driver.renderer<<'\n'<<driver.version<<'\n';
    reportGraphicsSelection(std::cout,platform,driver);
    reportGraphicsCapabilities(renderer.capabilities());
}

void reportGraphicsAdapters(const rf::Platform* platform) {
    for (const auto& adapter:rf::Platform::graphicsAdapters(platform)) {
        std::cout<<"DXGI "<<adapter.name<<(adapter.current?" (active adapter)":"")
            <<" | PCI "<<std::hex<<std::setfill('0')<<std::setw(4)<<adapter.vendorId<<':'
            <<std::setw(4)<<adapter.deviceId<<" | LUID 0x"<<adapter.nativeId<<std::dec<<std::setfill(' ')
            <<" | dedicated memory "<<adapter.dedicatedBytes/(1024u*1024u)<<" MiB"
            <<" | "<<(adapter.software?"software":"hardware");
        if (const auto level=adapter.d3d11FeatureLevel)
            std::cout<<" | D3D11 feature level "<<(level>>12)<<'_'<<((level>>8)&0x0fu);
        else
            std::cout<<" | native renderer requirements "<<(adapter.supportsD3D12?"met":"unmet");
        if (const auto level=adapter.d3d12FeatureLevel)
            std::cout<<" | D3D12 feature level "<<(level>>12)<<'_'<<((level>>8)&0x0fu);
        if (const auto model=adapter.d3d12ShaderModel) {
            std::cout<<" | D3D12 shader model "<<(model>>4)<<'.'<<(model&0x0fu)
                <<" | enhanced barriers "<<(adapter.d3d12EnhancedBarriers?"available":"unavailable");
        }
        if (const auto tier=adapter.d3d12ResourceBindingTier)
            std::cout<<" | resource binding tier "<<tier;
        if (adapter.d3d12FeatureLevel) {
            std::cout<<" | DXR tier "<<adapter.d3d12RayTracingTier/10u<<'.'<<adapter.d3d12RayTracingTier%10u
                <<" | mesh shader support "<<(adapter.d3d12MeshShaders?"yes":"no")
                <<" | wave operations "<<(adapter.d3d12WaveOps?"yes":"no")
                <<" | native FP16 "<<(adapter.d3d12NativeFloat16?"yes":"no");
            if (adapter.localVideoMemoryBudgetBytes)
                std::cout<<" | local budget "<<adapter.localVideoMemoryBudgetBytes/(1024u*1024u)<<" MiB";
        }
        std::cout<<'\n';
    }
}

void verifyRenderer(rf::Platform& platform) {
    const auto reflect4k=rf::gfx::detail::direct3DSceneExtent(3840u,2160u,2.f,16384u,true);
    const auto unobstructed4k=rf::gfx::detail::direct3DSceneExtent(3840u,2160u,2.f,16384u,false);
    const auto native1080=rf::gfx::detail::direct3DSceneExtent(1920u,1080u,2.f,16384u,true);
    if (std::size_t(reflect4k.first)*reflect4k.second>rf::gfx::detail::reflectionSurfacePixels ||
        reflect4k.first<=3840u || reflect4k.second<=2160u || reflect4k.first>=unobstructed4k.first ||
        native1080!=std::pair{3840u,2160u})
        throw std::runtime_error("The Direct3D 12 supersampling budget dropped reflections or reduced useful resolution");
    namespace gfx = rf::gfx;
#ifdef _WIN32
    const auto driver=platform.graphicsDriver();
    if ((driver.path!=rf::GraphicsPath::Direct3D12 && driver.path!=rf::GraphicsPath::Direct3D11) || driver.isSoftware())
        throw std::runtime_error("Expected a native, hardware-accelerated Direct3D device");
#endif
    platform.dimensions();
    if (platform.width!=320 || platform.height!=180)
        throw std::runtime_error("The diagnostic drawable did not preserve the requested 320 x 180 size");
    using relay::GraphicsPreset;
    const auto minimal=relay::graphics(GraphicsPreset::Minimal).renderer;
    gfx::ShaderBuildProgress build;
    gfx::RendererStartup startup;
    startup.progress=[&](const gfx::ShaderBuildProgress& progress) { build=progress; };
    gfx::Renderer renderer(platform,minimal,std::move(startup));
    const bool native=platform.graphicsDriver().path==rf::GraphicsPath::Direct3D12;
    if (native &&
        (!renderer.capabilities().nativeDirect3D12 || renderer.capabilities().shaderModel<0x66))
        throw std::runtime_error("The Direct3D 12 renderer did not expose a Shader Model 6.6 device");
    if (!build.planned || build.completed!=build.planned)
        throw std::runtime_error("Shader warm-up did not complete its planned variants");
    std::cout<<build.completed<<(native?" graphics pipelines":" shader variants")<<" ready at startup ("
        <<build.compiled<<" compiled, "<<build.cached<<" restored)\n";
    reportGraphicsDriver(platform,renderer);
    const auto tier=relay::performanceTier(renderer.capabilities(),platform.graphicsDriver().isSoftware());
    {
        using relay::GraphicsField;
        const auto base=relay::graphics(GraphicsPreset::Minimal);
        gfx::Capabilities fallback;
        fallback.maxSamples=1;
        std::array<bool,unsigned(GraphicsField::Count)> present{};
        for (const auto& row:relay::graphicsRows()) {
            auto& seen=present[unsigned(row.field)];
            if (seen) throw std::runtime_error("A graphics control appears more than once");
            seen=true;
        }
#ifdef _WIN32
        if (present[unsigned(GraphicsField::Resolution)] || present[unsigned(GraphicsField::ApplyResolution)])
            throw std::runtime_error("Windows exposes an exclusive resolution override");
#endif
        for (unsigned i=unsigned(GraphicsField::Fps)+1; i<unsigned(GraphicsField::Count); ++i) {
            const auto field=GraphicsField(i);
            auto custom=base;
            if (!relay::changeGraphics(field,custom,1) || custom==base ||
                relay::graphicsValue(field,custom,gfx::resolveSettings(custom.renderer,fallback)).empty() ||
                relay::matchGraphicsPreset(custom,tier)!=GraphicsPreset::Custom)
                throw std::runtime_error("Could not adjust graphics parameter "+std::to_string(i));
        }
        const auto controls=std::ranges::count(present,true)+1;
        auto first=GraphicsPreset::Custom;
        for (const auto expected:relay::graphicsPresets) {
            first=relay::nextPreset(first,1);
            if (first!=expected || relay::matchGraphicsPreset(relay::graphics(first,tier),tier)!=first)
                throw std::runtime_error("Graphics preset matching or cycling failed");
        }
        std::cout<<controls<<" graphics options and all four preset matches verified\n";
    }
    const auto high=relay::graphics(GraphicsPreset::High).renderer;
    auto scaledHigh=high;
    scaledHigh.renderScale=.75f;
    auto nativeHigh=high;
    nativeHigh.renderScale=1.f;
    nativeHigh.upscaler=gfx::Upscaler::Off;
    const auto maximum=relay::graphics(GraphicsPreset::Max).renderer;
    if (maximum.viewDistance!=6400.f || scene_detail::buildingViewDistance(maximum.viewDistance,true)!=7200.f)
        throw std::runtime_error("Max must render the city to 6400 metres and the skyline to 7200 metres");
    if (maximum.toneMapper!=gfx::ToneMapper::ACES || high.toneMapper!=gfx::ToneMapper::ACES ||
        maximum.textureQuality!=gfx::TextureQuality::Ultra ||
        maximum.reflections!=gfx::Quality::Ultra || high.reflections!=gfx::Quality::High ||
        high.antiAliasing!=gfx::AntiAliasing::TAA || maximum.antiAliasing!=gfx::AntiAliasing::TAA ||
        high.upscaler!=gfx::Upscaler::Temporal || maximum.localExposure>=.2f ||
        high.renderScale>=1.f || high.viewDistance<=800.f || maximum.viewDistance<=high.viewDistance)
        throw std::runtime_error("High and Max lost their quality settings");
    if (maximum.renderScale!=1.f || maximum.upscaler!=gfx::Upscaler::Temporal ||
        maximum.anisotropy!=16 || maximum.illuminationQuality!=gfx::Quality::Ultra ||
        maximum.ambientOcclusion!=gfx::Quality::Ultra || maximum.shadows!=gfx::Quality::Ultra ||
        maximum.bloom!=gfx::Quality::Ultra || !maximum.autoExposure ||
        maximum.volumetricFog!=gfx::Quality::Ultra || maximum.directLightSamples<32 ||
        !maximum.worldIllumination || !maximum.worldRayReflections || !maximum.reservoirLighting ||
        maximum.localExposure<=0.f || maximum.sharpening<=0.f ||
        graphics(GraphicsPreset::Max).streetReflections!=StreetReflections::Hybrid)
        throw std::runtime_error("Max lost native detail, wet reflection, exposure or lighting settings");
    const std::array presets{
        std::pair{"Minimal",minimal},
        std::pair{"Performance",relay::graphics(GraphicsPreset::Performance,tier).renderer},
        std::pair{"High",high},
        std::pair{"High at 100%",nativeHigh},
        std::pair{"High at 75%",scaledHigh},
        std::pair{"Max",maximum}
    };
    std::array<unsigned char,32*32*4> pavement{};
    for (unsigned y=0;y<32;++y) for (unsigned x=0;x<32;++x) {
        const auto index=(y*32u+x)*4u;
        const auto shade=static_cast<unsigned char>(((x/2u+y/2u)%2u)?109:68);
        pavement[index]=pavement[index+1]=pavement[index+2]=shade;
        pavement[index+3]=255;
    }
    const auto asphalt=renderer.createTexture(32,32,pavement,true);
    {
        // Make sure depth priority for thin paint cannot lift a distant part
        // in front of a separate piece of geometry.
        auto distanceTest=minimal;
        distanceTest.viewDistance=850.f;
        distanceTest.renderScale=1.f;
        distanceTest.exposureCompensation=0.f;
        renderer.setSettings(distanceTest);
        gfx::Environment dark;
        dark.sunIntensity=dark.ambientIntensity=dark.fogDensity=0.f;
        gfx::Material red,green;
        red.emissive={.68f,.002f,.002f,1.f};
        red.depthBias=4.f;
        green.emissive={.002f,.68f,.002f,1.f};
        for (const auto& [distance,gap]:{std::pair{400.f,2.f},std::pair{250.f,.09f}}) {
            renderer.begin({{}, {0,0,1},56.f,.08f},dark);
            renderer.primitive(gfx::Primitive::Box,{{0,0,distance+gap},{72.f,64.f,.08f},0.f},red);
            renderer.primitive(gfx::Primitive::Box,{{0,0,distance},{72.f,64.f,.08f},0.f},green);
            renderer.end();
            const auto image=renderer.captureRgba();
            const auto at=(std::size_t(image.height/2)*image.width+image.width/2)*4u;
            if (image.rgba[at+1u]<=image.rgba[at]+35)
                throw std::runtime_error("A depth-biased overlay rendered through a distant occluder");
        }
    }
    for (const auto& [label,settings]:presets) {
        const auto report=renderer.setSettings(settings);
        if (report.effective.viewDistance!=settings.viewDistance)
            throw std::runtime_error(std::string(label)+" view distance was clamped by the renderer");
        if (native) {
            const bool temporal=settings.antiAliasing==gfx::AntiAliasing::TAA ||
                (settings.upscaler==gfx::Upscaler::Temporal && settings.renderScale<1.f);
            const auto expectedAA=temporal?gfx::AntiAliasing::TAA:
                settings.antiAliasing==gfx::AntiAliasing::Off?gfx::AntiAliasing::Off:gfx::AntiAliasing::FXAA;
            if (report.effective.antiAliasing!=expectedAA || report.effective.bloom!=settings.bloom)
                throw std::runtime_error("A Direct3D 12 preset lost anti-aliasing or HDR bloom");
        }
        const auto sampleMesh=renderer.createMesh(gfx::makeBeveledBox(.14f,2));
        gfx::Draw warm,cool;
        warm.mesh=cool.mesh=sampleMesh;
        warm.material.albedo={.79f,.04f,.03f,1.f};
        cool.material.albedo={.04f,.71f,.06f,1.f};
        const std::array tiles{gfx::MeshPreview{std::span(&warm,1)},gfx::MeshPreview{std::span(&cool,1)}};
        const auto atlas=renderer.createMeshPreviews(96,96,{.8f,.55f,1.f},tiles);
        if (renderer.textureDimensions(atlas)!=std::pair{192,96})
            throw std::runtime_error("Could not render the mesh preview atlas");

        gfx::Environment studio;
        studio.ambientIntensity=1.f;
        const gfx::Camera camera{{0,.1f,-4.f},{0,0,1},48.f,.08f,std::nullopt};
        renderer.begin(camera,studio);
        renderer.primitive(gfx::Primitive::Box,{{0,0,0},{1.5f,1.5f,1.5f},.22f},{{.04f,.09f,.7f,1.f}});
        renderer.render();
        renderer.waitForGpu();
        const auto clean=renderer.captureRgba();
        if (clean.width!=platform.width || clean.height!=platform.height ||
            clean.rgba.size()!=std::size_t(clean.width)*clean.height*4u)
            throw std::runtime_error("The renderer did not expose the resolved scene before overlays");
        renderer.image(atlas,32,104,384,192);
        renderer.rect(44,115,55,31,{.06f,.12f,.92f,1.f});
        renderer.end();
        renderer.validateFrame();
        renderer.check();
        if (native && settings==maximum) {
            const auto& stats=renderer.statistics();
            if (stats.dlssActive || stats.fsr2Active || stats.renderWidth!=stats.outputWidth || stats.renderHeight!=stats.outputHeight)
                throw std::runtime_error("Native Max unexpectedly used a scaled render target");
            if ((stats.dxrShadows || stats.dxrReflections) && !renderer.capabilities().hardwareRayTracing)
                throw std::runtime_error("DXR activity was reported on an unsupported adapter");
            std::cout<<"Max verification frame | DXR reflections "<<(stats.dxrReflections?"active":"inactive")
                <<" | DXR shadows "<<(stats.dxrShadows?"active":"inactive")
                <<" | "<<stats.dxrInstances<<" instances | "<<stats.dxrBytes<<" bytes | DLSS off at native resolution\n";
        }
        if ((native || renderer.capabilities().nativeDirect3D11) && settings.renderScale<1.f) {
            const auto& stats=renderer.statistics();
            if (!stats.renderWidth || !stats.renderHeight ||
                stats.renderWidth>=static_cast<unsigned>(platform.width) ||
                stats.renderHeight>=static_cast<unsigned>(platform.height))
                throw std::runtime_error("The native Direct3D preset did not use its scaled internal resolution");
        }
        if (renderer.settings().effective.antiAliasing==gfx::AntiAliasing::TAA) {
            const auto& stats=renderer.statistics();
            const auto scaler=renderer.settings().effective.upscaler;
            const bool belowNative=stats.renderWidth<stats.outputWidth || stats.renderHeight<stats.outputHeight;
            if (!stats.temporalHistoryValid || stats.temporalUpscaling!=(scaler==gfx::Upscaler::Temporal && belowNative) ||
                stats.spatialUpscaling!=(scaler==gfx::Upscaler::Spatial && belowNative))
                throw std::runtime_error("A graphics preset lost a reconstruction pass");
        }
        std::ostringstream file;
        renderer.screenshot(file);
        const std::string pixels=file.str();
        const std::size_t bytes=3u*platform.width*platform.height;
        if (pixels.size()<bytes) throw std::runtime_error("Renderer produced an incomplete frame");
        const auto dominant=[&](int x,int y,unsigned channel) {
            const auto at=pixels.size()-bytes+3u*(std::size_t(y*platform.height/720)*platform.width+x*platform.width/1280);
            const int red=static_cast<unsigned char>(pixels[at+channel]);
            const int other=std::max(static_cast<unsigned char>(pixels[at+(channel+1)%3]),
                                     static_cast<unsigned char>(pixels[at+(channel+2)%3]));
            return red>other+16;
        };
        if (!dominant(128,200,0) || !dominant(320,200,1) || !dominant(640,360,2) || !dominant(72,130,2))
            throw std::runtime_error("The scene, mesh preview, or foreground overlay did not reach the display");
        if (renderer.statistics().speedEffectsApplied)
            throw std::runtime_error("Idle speed effects added a post-processing pass");
        studio.speedEffects={.8f,.8f,.6f,.2f};
        renderer.begin(camera,studio);
        renderer.primitive(gfx::Primitive::Box,{{0,0,0},{1.5f,1.5f,1.5f},.22f},{{.04f,.09f,.7f,1.f}});
        renderer.end();
        renderer.validateFrame();
        renderer.check();
        if (!renderer.statistics().speedEffectsApplied)
            throw std::runtime_error("Speed effects did not reach the display pipeline");

        studio.speedEffects={};
        studio.fogDensity=.18f;
        studio.aerial.extinctionPerMetre=.015f;
        studio.bloomScale=0.f;
        renderer.resetHistory(false);
        gfx::Material paving,paint;
        paving.albedoTexture=asphalt;
        paving.roughness=.63f;
        paving.projection=gfx::TextureProjection::Triplanar;
        paving.textureScale=.48f;
        paving.macroVariation=.36f;
        paving.detail={29.f,.15f,.19f,.22f};
        paving.wetness=.24f;
        paint.albedo={.23f,.017f,.012f,1.f};
        paint.emissive={.68f,.03f,.012f,1.f};
        paint.castShadow=false;
        paint.depthBias=2.f;
        const auto stationary=[&](bool reverse) {
            renderer.begin(camera,studio);
            const auto road=[&] {
                auto chunk=paving;
                // World-mapped material detail must stay fixed when the mesh batch changes.
                chunk.surfaceSeed=reverse?812u:119u;
                renderer.primitive(gfx::Primitive::Box,{{0,0,1},{4.2f,2.7f,.06f},0.f},chunk);
            };
            const auto stripe=[&] {
                renderer.primitive(gfx::Primitive::Box,{{0,0,1},{.45f,2.3f,.06f},0.f},paint);
            };
            if (reverse) stripe();
            road();
            if (!reverse) stripe();
            auto lamp=gfx::pointLightLumens({.55f,.5f,-1.2f},120.f,7.f,{1.f,.82f,.62f,1.f});
            renderer.light(lamp);
            renderer.end();
        };
        // Let scaled reconstruction finish accumulating after camera jitter settles.
        const unsigned warmup=report.effective.antiAliasing==gfx::AntiAliasing::TAA?64u:3u;
        for (unsigned frame=0;frame<warmup;++frame) stationary(frame%2u!=0u);
        const auto settled=renderer.captureRgba();
        stationary(true);
        const auto still=renderer.captureRgba();
        unsigned peak=0;
        std::size_t sum=0;
        for (std::size_t i=0;i<still.rgba.size();++i) if (i%4u!=3u) {
            const auto difference=unsigned(std::abs(int(still.rgba[i])-int(settled.rgba[i])));
            sum+=difference;
            peak=std::max(peak,difference);
        }
        const auto center=(std::size_t(still.height/2)*still.width+still.width/2)*4u;
        if (peak>5 || sum>still.rgba.size()/5u ||
            int(still.rgba[center])<=int(still.rgba[center+1])+30 || renderer.statistics().bloomPasses)
            throw std::runtime_error(std::string(label)+" unstable texture, coplanar marking, or lighting at rest (peak "+
                std::to_string(peak)+")");
        if (settings.viewDistance>800.f) {
            studio.fogDensity=0.f;
            studio.aerial.extinctionPerMetre=0.f;
            renderer.resetHistory(true);
            renderer.begin(camera,studio);
            const float distance=camera.position.z+settings.viewDistance-25.f;
            gfx::Material marker;
            marker.emissive={.01f,2.f,.01f,1.f};
            marker.castShadow=false;
            const float size=std::max(32.f,settings.viewDistance*.015f);
            renderer.primitive(gfx::Primitive::Box,{{0,0,distance},{size,size,8.f},0.f},marker);
            renderer.end();
            const auto distant=renderer.captureRgba();
            if (int(distant.rgba[center+1])<=int(distant.rgba[center])+40 ||
                int(distant.rgba[center+1])<=int(distant.rgba[center+2])+40)
                throw std::runtime_error(std::string(label)+" could not draw close to its selected distance limit");

            auto skylineCamera=camera;
            skylineCamera.farPlane=scene_detail::buildingViewDistance(settings.viewDistance,true);
            const float skylineDistance=rf::mix(settings.viewDistance,skylineCamera.farPlane,.5f);
            gfx::Draw tower{sampleMesh,{{0,0,camera.position.z+skylineDistance},{size*2.f,size*2.f,12.f},0.f},marker};
            const auto distantDraw=[&](float range) {
                renderer.resetHistory(true);
                renderer.begin(skylineCamera,studio);
                tower.viewDistanceOverride=range;
                renderer.submit(tower);
                renderer.end();
                return renderer.captureRgba();
            };
            const auto nearbyOnly=distantDraw(settings.viewDistance);
            const auto skyline=distantDraw(skylineCamera.farPlane);
            if (int(skyline.rgba[center+1])<=int(skyline.rgba[center])+40 ||
                int(skyline.rgba[center+1])<=int(nearbyOnly.rgba[center+1])+30)
                throw std::runtime_error(std::string(label)+" did not apply the extended draw distance per building");
            std::cout<<label<<" scenery at "<<settings.viewDistance-25.f<<" m and skyline at "<<skylineDistance
                <<" m verified\n";
        }
        renderer.destroyTexture(atlas);
        renderer.destroyMesh(sampleMesh);
        std::cout<<label<<" rendering, overlays and stationary textures and lighting passed\n";
    }
    {
        renderer.setSettings(minimal);
        const gfx::Camera eye{{0,1,0},{0,0,1},48.f,.08f};
        const scene_detail::ViewBounds view(eye,16.f/9.f);
        gfx::Environment studio;
        studio.sunIntensity=1.f;
        studio.fogDensity=0.f;
        studio.skyColor={.43f,.52f,.61f,1.f};
        const auto rainFrame=[&](float intensity,float distance) {
            renderer.resetHistory(false);
            renderer.begin(eye,studio);
            gfx::Material wall;
            wall.albedo={.015f,.015f,.015f,1.f};
            renderer.primitive(gfx::Primitive::Box,{{0,1,distance},{44.f,32.f,.10f},0.f},wall);
            WeatherFrame weather;
            weather.rain=intensity;
            weather.seconds=14.75;
            std::vector<gfx::ParticleSprite> drops;
            scene_detail::appendMinimalRain(drops,view,weather,{},1.f,0.f);
            if (!drops.empty()) renderer.particles(drops);
            renderer.end();
            renderer.check();
            return renderer.captureRgba();
        };
        const auto dry=rainFrame(0.f,14.f);
        const auto base=renderer.statistics();
        const auto wet=rainFrame(1.f,14.f);
        const auto stats=renderer.statistics();
        unsigned changed=0;
        for (std::size_t p=0;p<wet.rgba.size();p+=4)
            changed+=std::abs(int(wet.rgba[p+1])-int(dry.rgba[p+1]))>=3;
        if (changed<8 || !stats.particleSprites || stats.particleSprites>scene_detail::minimalRainLimit ||
            stats.particleDrawCalls!=1 || base.particleSprites || stats.postPasses!=base.postPasses ||
            stats.opaqueDepthPrepass || stats.opaqueDepthCopies || stats.ballisticParticleSprites)
            throw std::runtime_error("Minimal rain visibility or draw budget failed");
        const auto shelter=rainFrame(1.f,2.f);
        if (shelter.rgba!=rainFrame(0.f,2.f).rgba)
            throw std::runtime_error("Minimal rain passed through opaque foreground geometry");
        std::cout<<"Minimal rain verified with "<<stats.particleSprites<<" streaks in one draw, "
            <<changed<<" changed pixels and no extra post passes\n";
    }
    if (renderer.capabilities().nativeDirect3D11) return;
    {
        auto checkSettings=minimal;
        checkSettings.renderScale=1.f;
        checkSettings.antiAliasing=gfx::AntiAliasing::Off;
        renderer.setSettings(checkSettings);
        gfx::Environment studio;
        studio.sunIntensity=studio.fogDensity=0.f;
        studio.sunIlluminanceLux=0.f;
        studio.ambientIntensity=.32f;
        const auto frame=[&](bool cel,bool ink,bool occluded) {
            renderer.resetHistory(false);
            renderer.begin({{}, {0,0,1},50.f,.08f},studio);
            gfx::Material wall;
            wall.albedo={.48f,.19f,.065f,1};
            wall.celShaded=cel;
            renderer.primitive(gfx::Primitive::Box,{{0,0,occluded?2.f:8.f},{24.f,16.f,.10f},0.f},wall);
            if (ink) {
                std::array<gfx::ParticleSprite,3> sprites{};
                constexpr std::array styles{gfx::ParticleStyle::InkSmoke,gfx::ParticleStyle::InkFlame,
                    gfx::ParticleStyle::InkTrail};
                for (unsigned i=0;i<3u;++i) {
                    auto& sprite=sprites[i];
                    sprite.position={(float(i)-1.f)*2.1f,0,4.f};
                    sprite.style=styles[i];
                    sprite.size=1.1f;
                    sprite.color={.05f,1.3f,1.8f,1.f};
                    sprite.softness=0.f;
                }
                renderer.particles(sprites);
            }
            renderer.end();
            renderer.check();
            return renderer.captureRgba();
        };
        const auto plain=frame(false,false,false);
        const auto cel=frame(true,false,false);
        if (plain.rgba==cel.rgba) throw std::runtime_error("Cel material did not change surface shading");
        const auto ink=frame(true,true,false);
        const auto stats=renderer.statistics();
        std::array<unsigned,3> coverage{};
        for (int y=0;y<ink.height;++y) for (int x=0;x<ink.width;++x) {
            const auto at=4u*(std::size_t(y)*ink.width+x)+1u;
            if (int(ink.rgba[at])>int(cel.rgba[at])+10) ++coverage[unsigned(x*3/ink.width)];
        }
        if (*std::min_element(coverage.begin(),coverage.end())<6u || stats.particleSprites!=3 ||
            stats.particleDrawCalls!=1 || frame(true,true,true).rgba!=frame(true,false,true).rgba)
            throw std::runtime_error("Ink coverage, depth rejection or single batch regression");
        std::cout<<"Cel material and three depth-tested ink styles verified in one particle draw\n";
    }
    {
        auto skySettings=minimal;
        skySettings.antiAliasing=gfx::AntiAliasing::Off;
        skySettings.upscaler=gfx::Upscaler::Spatial;
        skySettings.renderScale=1.f;
        skySettings.bloom=gfx::Quality::Off;
        skySettings.autoExposure=false;
        skySettings.localExposure=0.f;
        renderer.setSettings(skySettings);
        const auto environmentAt=[&](float hour,float cloud=.09f) {
            relay::WeatherFrame weather;
            weather.hours=hour;
            weather.cloud=cloud;
            gfx::Environment sky;
            relay::scene_detail::applyCityEnvironment(sky,weather,skySettings,{},false,gfx::Quality::Off,false);
            return sky;
        };
        const auto skyImage=[&](const gfx::Environment& sky,rf::V3 direction) {
            renderer.resetHistory(true);
            renderer.begin({{0,2,0},direction,56.f,.08f},sky);
            renderer.end();
            return renderer.captureRgba();
        };
        const auto centroid=[&](gfx::Environment sky,rf::V3 direction,bool lunar) {
            sky.stars.enabled=false;
            const auto body=skyImage(sky,direction);
            if (lunar) sky.moon.intensity=0.f;
            else sky.sunIntensity=0.f;
            const auto background=skyImage(sky,direction);
            double weight=0.,x=0.;
            for (std::size_t pixel=0;pixel<body.rgba.size()/4u;++pixel) {
                const int brightness=int(body.rgba[pixel*4u])-int(background.rgba[pixel*4u])-48;
                if (brightness<=0) continue;
                weight+=brightness;
                x+=double(pixel%std::size_t(body.width))*brightness;
            }
            if (weight<25.) throw std::runtime_error(lunar?"The clear-night Moon was invisible":"The daytime Sun was invisible");
            return x/weight;
        };
        const auto earlySun=environmentAt(9.f),lateSun=environmentAt(11.f);
        const auto solarView=rf::normalized(earlySun.sunDirection+lateSun.sunDirection);
        const auto earlyMoon=environmentAt(23.f),lateMoon=environmentAt(1.f);
        const auto lunarView=rf::normalized(earlyMoon.moon.direction+lateMoon.moon.direction);
        const double solarMove=std::abs(centroid(earlySun,solarView,false)-centroid(lateSun,solarView,false));
        const double lunarMove=std::abs(centroid(earlyMoon,lunarView,true)-centroid(lateMoon,lunarView,true));
        if (solarMove<24. || lunarMove<24.) throw std::runtime_error("A celestial disc did not move with the game clock");
        auto clear=environmentAt(0.f);
        clear.moon.intensity=0.f;
        const rf::V3 highSky{0,.74f,.67f};
        const auto starlit=skyImage(clear,highSky);
        clear.stars.enabled=false;
        const auto withoutStars=skyImage(clear,highSky);
        unsigned stars=0;
        for (std::size_t i=0;i<starlit.rgba.size();i+=4u)
            stars+=int(starlit.rgba[i+2u])-int(withoutStars.rgba[i+2u])>=5;
        const auto cloud=environmentAt(0.f,.67f);
        if (stars<12u || cloud.stars.enabled || cloud.moon.intensity>0.f)
            throw std::runtime_error("Clear-night stars or overcast celestial occlusion failed");
        std::cout<<"Clear-night sky verified with Moon moving "<<int(lunarMove)<<" pixels, Sun moving "
            <<int(solarMove)<<" pixels, and "<<stars<<" visible star pixels in Minimal\n";
    }
    auto mappedShadows=minimal;
    mappedShadows.shadows=native?gfx::Quality::High:gfx::Quality::Medium;
    renderer.setSettings(mappedShadows);
    gfx::Environment shadowStudio;
    const auto shadowFrame=[&](bool contacts) {
        shadowStudio.contactShadows=contacts;
        renderer.begin({{0,2,-5},{0,-.32f,1},48.f,.08f},shadowStudio);
        renderer.primitive(gfx::Primitive::Box,{{0,-.5f,1},{5.f,1.f,5.f},0.f});
        renderer.primitive(gfx::Primitive::Box,{{0,.5f,1},{1.f,1.f,1.f},0.f});
        renderer.end();
        return renderer.statistics();
    };
    const auto layered=shadowFrame(true);
    const auto singleLayer=shadowFrame(false);
    if (!layered.opaqueDepthPrepass || singleLayer.opaqueDepthPrepass ||
        singleLayer.shadowCascades==0 || singleLayer.shadowCascades!=layered.shadowCascades)
        throw std::runtime_error("Disabling contact shadows changed the directional shadow or kept redundant camera depth");
    std::cout<<"Directional shadows preserved without a contact-shadow depth pass\n";

    renderer.setSettings(minimal);
    renderer.resetHistory(true);
    gfx::Environment glassStudio;
    glassStudio.sunIntensity=glassStudio.ambientIntensity=glassStudio.fogDensity=0.f;
    const auto glassFrame=[&](gfx::WindshieldRain rain) {
        gfx::Camera eye{{0,1,-4},{0,0,1},60.f,.08f};
        eye.windshield=rain;
        renderer.begin(eye,glassStudio);
        for (int y=0;y<8;++y) for (int x=0;x<13;++x) {
            gfx::Material testSurface;
            testSurface.emissive=(x+y)%2==0?rf::Color{.04f,.25f,.40f,1}:rf::Color{.67f,.38f,.085f,1};
            renderer.primitive(gfx::Primitive::Box,{{(x-6)*.64f,1.f+(y-3.5f)*.64f,1.f},
                {.64f,.64f,.1f},0.f},testSurface);
        }
        renderer.end();
        return renderer.captureRgba();
    };
    const auto dry=glassFrame({});
    gfx::WindshieldRain rain{.91f,2.1f,-.2f,.65f,.38f,{.15f,.17f,.83f,.18f},{.10f,.75f,.91f,.74f}};
    const auto wet=glassFrame(rain);
    rain.wiperPhase=.61f;
    const auto swept=glassFrame(rain);
    if (dry.rgba==wet.rgba || wet.rgba==swept.rgba || glassFrame({}).rgba!=dry.rgba)
        throw std::runtime_error("Windshield rain did not appear, sweep, and clear");
    for (const int y:{0,dry.height-1}) {
        const auto first=std::size_t(y)*dry.width*4u;
        const auto last=first+std::size_t(dry.width)*4u;
        if (!std::equal(dry.rgba.begin()+first,dry.rgba.begin()+last,wet.rgba.begin()+first))
            throw std::runtime_error("Windshield rain escaped the projected glazing");
    }
    std::cout<<"Windshield rain, wiper sweep and glazing mask passed\n";
    {
        // Bright lights behind a wall occupy the same screen tiles as the visible lamp.
        gfx::Environment studio;
        studio.sunIntensity=studio.ambientIntensity=studio.fogDensity=0.f;
        studio.aerial.extinctionPerMetre=0.f;
        studio.skyColor=studio.groundColor={0,0,0,1};
        const auto litWall=[&](unsigned behind) {
            renderer.resetHistory(true);
            renderer.begin({{0,0,-6},{0,0,1},58.f,.08f},studio);
            gfx::Material wall;
            wall.albedo={.55f,.55f,.55f,1};
            renderer.primitive(gfx::Primitive::Box,{{0,0,1},{5.5f,3.8f,.12f},0.f},wall);
            for (unsigned i=0;i<behind;++i) {
                auto distractor=gfx::spotLightLumens({float(i%8u)*.5f-1.75f,float(i/8u)*.34f-1.7f,8.f},
                    {0,0,1},32000.f,24.f,1.f,1.42f,{.04f,1.f,.04f,1});
                distractor.contactShadowReach=0.f;
                renderer.light(distractor);
            }
            auto lamp=gfx::spotLightLumens({0,0,-3.f},{0,0,1},250.f,25.f,.75f,1.05f,{1.f,.008f,.006f,1});
            lamp.stableDirectLighting=true;
            lamp.contactShadowReach=0.f;
            renderer.light(lamp);
            renderer.end();
            return renderer.captureRgba();
        };
        const auto reference=litWall(0),crowded=litWall(96);
        const auto center=(std::size_t(reference.height/2)*reference.width+reference.width/2)*4u;
        if (reference.rgba[center]<60 || renderer.statistics().lightTileOverflows!=0 ||
            std::abs(int(reference.rgba[center])-int(crowded.rgba[center]))>3)
            throw std::runtime_error("Dense light grid wall output differed (red "+
                std::to_string(reference.rgba[center])+" to "+std::to_string(crowded.rgba[center])+", green "+
                std::to_string(crowded.rgba[center+1u])+", maximum lights per cell "+
                std::to_string(renderer.statistics().maxLightsPerCluster)+")");
        for (int y=reference.height/2-12;y<=reference.height/2+12;++y) {
            for (int x=reference.width/2-48;x<=reference.width/2+48;++x) {
                const auto pixel=(std::size_t(y)*reference.width+x)*4u;
                for (unsigned channel=0;channel<3u;++channel)
                    if (std::abs(int(reference.rgba[pixel+channel])-int(crowded.rgba[pixel+channel]))>3)
                        throw std::runtime_error("Overlapping lights produced a discontinuity across a tile boundary");
            }
        }
        std::cout<<"Dense overlapping lights preserved the visible pool across screen tiles\n";

        std::vector<unsigned char> windows(64u*64u*4u,255u);
        for (unsigned y=0;y<64u;++y) for (unsigned x=0;x<64u;++x) {
            const auto pixel=(std::size_t(y)*64u+x)*4u;
            for (unsigned channel=0;channel<3u;++channel)
                windows[pixel+channel]=x%8u<4u?240u:12u;
        }
        const auto windowMap=renderer.createTexture(64,64,windows,false);
        gfx::Material facade;
        facade.emissive={1,1,1,1};
        facade.emissiveTexture=windowMap;
        // Test broad, resolved bays separately from panes approaching the
        // sampling limit. Keeping the same angular size at both distances
        // alone would reward blurring even a fully resolved building.
        const auto contrast=[&](float metres,bool filtered,bool narrow=false) {
            facade.filterDistantEmission=filtered;
            renderer.resetHistory(true);
            renderer.begin({{}, {0,0,1},58.f,.08f},studio);
            const float width=metres*(narrow?.22f:.62f);
            renderer.primitive(gfx::Primitive::Box,{{0,0,metres},{width,metres*.43f,.15f},0.f},facade);
            renderer.end();
            const auto image=renderer.captureRgba();
            unsigned total=0;
            const int half=narrow?13:32;
            for (int x=image.width/2-half;x<image.width/2+half;++x) {
                const auto pixel=(std::size_t(image.height/2)*image.width+x)*4u;
                total+=unsigned(std::abs(int(image.rgba[pixel])-int(image.rgba[pixel+4u])));
            }
            return total;
        };
        const auto nearSharp=contrast(40.f,false),nearFiltered=contrast(40.f,true);
        const auto broadSharp=contrast(980.f,false),broadFiltered=contrast(980.f,true);
        const auto farSharp=contrast(980.f,false,true),farFiltered=contrast(980.f,true,true);
        if (nearSharp!=nearFiltered || broadSharp<40u || broadFiltered*4u<broadSharp*3u ||
            farSharp<40u || farFiltered*4u>=farSharp*3u)
            throw std::runtime_error("Window contrast did not match the filtered range (near "+
                std::to_string(nearSharp)+" to "+std::to_string(nearFiltered)+", resolved "+
                std::to_string(broadSharp)+" to "+std::to_string(broadFiltered)+", subpixel "+
                std::to_string(farSharp)+" to "+std::to_string(farFiltered)+")");
        renderer.destroyTexture(windowMap);
        std::cout<<"Distant window contrast, resolved "<<broadSharp<<" to "<<broadFiltered
            <<", fine "<<farSharp<<" to "<<farFiltered<<". Near detail unchanged\n";
    }
    {
        // A shaded pavement patch should pick up the sky, including at a
        // reduced scene size and without a directional light or GI pass.
        auto reduced=minimal;
        reduced.renderScale=.325f;
        const auto report=renderer.setSettings(reduced);
        if (std::abs(report.effective.renderScale-reduced.renderScale)>.001f)
            throw std::runtime_error("Minimal resolution budget was clamped");
        gfx::Environment shade;
        shade.sunIntensity=shade.fogDensity=0.f;
        shade.sunIlluminanceLux=0.f;
        shade.groundColor={.21f,.20f,.19f,1.f};
        shade.skyColor={.43f,.55f,.72f,1.f};
        gfx::Material patch;
        patch.albedoTexture=asphalt;
        patch.roughness=1.f;
        patch.indirectSpecular=0.f;
        const auto sample=[&](float ambient) {
            shade.ambientIntensity=ambient;
            renderer.begin({{}, {0,0,1},56.f,.08f},shade);
            renderer.primitive(gfx::Primitive::Box,{{0,0,4},{7.f,5.f,.08f},0.f},patch);
            renderer.end();
            const auto image=renderer.captureRgba();
            const auto at=(std::size_t(image.height/2)*image.width+image.width/2)*4u;
            return int(image.rgba[at+1]);
        };
        const int dark=sample(0.f),lit=sample(.92f);
        if (lit<dark+14 || lit>160)
            throw std::runtime_error("Minimal shaded pavement lost sky illumination or clipped");
        std::cout<<"Minimal ambient lighting verified ("<<dark<<" to "<<lit<<" green channel)\n";
    }
    const auto& shaders=renderer.shaderCacheStatistics();
    if (build.planned && (shaders.compiled!=build.compiled || shaders.loaded!=build.cached))
        throw std::runtime_error("Changing graphics presets requested a shader after full warm-up");
    renderer.destroyTexture(asphalt);
}

} // namespace relay::app
