#include "render_samples.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace relay {
namespace {
constexpr std::array presetFiles{"minimal","performance","high","max"};
constexpr std::array surfaceFiles{"dry","wet","raining"};
const char* presetFile(GraphicsPreset preset) {
    return presetFiles[std::ranges::find(graphicsPresets,preset)-graphicsPresets.begin()];
}

}
std::string ProfileScene::fileStem() const {
    return std::string(presetFile(preset))+'-'+(night?"night":"day")+'-'+surfaceFiles[unsigned(surface)];
}
WeatherFrame ProfileScene::weather(double seconds) const {
    const float hour=night?22.75f:15.15f;
    switch (surface) {
    case ProfileSurface::Dry: return {Weather::Clear,seconds,hour,.14f,0.f,.036f,0.f,{-1.8f,0,1.1f}};
    case ProfileSurface::Wet: return {Weather::Clear,seconds,hour,.14f,0.f,.041f,.83f,{-1.8f,0,1.1f}};
    case ProfileSurface::Rain: return {Weather::HeavyRain,seconds,hour,.95f,1.f,.42f,1.f,{5.2f,0,-2.1f}};
    }
    return {};
}

void RenderSamples::add(double seconds,const gfx::Statistics& stats) {
    const double milliseconds=1000.*seconds;
    frameTimes_.push_back(milliseconds);
    totalMs_+=milliseconds;
    preparationMs_+=stats.preparationMilliseconds;
    calls_+=stats.drawCalls;
    triangles_+=stats.triangles;
    instanceUploads_+=stats.instanceUploads;
    instanceAllocations_+=stats.instanceBufferAllocations;
    textureBytes_=std::max(textureBytes_,stats.textureBytes);
    width_=stats.renderWidth;
    height_=stats.renderHeight;
    probes_=std::max(probes_,stats.activeReflectionProbes);
    meshCount_=std::max(meshCount_,stats.streamedMeshes);
    pendingMeshes_=std::max(pendingMeshes_,stats.pendingStreamedMeshes);
    meshBytes_=std::max(meshBytes_,stats.streamedMeshBytes);
    compressedBytes_=std::max(compressedBytes_,stats.compressedTextureBytes);
    meshUpload_=std::max(meshUpload_,stats.meshUploadBytes);
    mipUpload_=std::max(mipUpload_,stats.mipUploadBytes);
    virtualBytes_=std::max(virtualBytes_,stats.virtualTextureBytes);
    virtualPages_=std::max(virtualPages_,stats.virtualPages);
    virtualUploads_=std::max(virtualUploads_,stats.virtualPageUploads);
    const std::array lighting{stats.reflectionMilliseconds,stats.indirectMilliseconds,stats.probeMilliseconds,
        stats.geometryMilliseconds,stats.shadowMilliseconds,stats.baseLightingMilliseconds,stats.postMilliseconds};
    for (unsigned i=0;i<lighting.size();++i) if (lighting[i]>0.) {
        lightingMs_[i]+=lighting[i];
        ++lightingSamples_[i];
    }
    if (stats.gpuMilliseconds>0.) {
        gpuMs_+=stats.gpuMilliseconds;
        ++gpuSamples_;
    }
    tileReferences_+=stats.lightTileReferences;
    maxBudgetLevel_=std::max(maxBudgetLevel_,stats.gpuBudgetLevel);
    rays_|=stats.worldReflectionTracing;
}

std::vector<std::string> RenderSamples::results() const {
    if (frameTimes_.empty()) return {};
    auto sorted=frameTimes_;
    std::sort(sorted.begin(),sorted.end());
    const auto count=sorted.size();
    const double median=(sorted[(count-1)/2]+sorted[count/2])*.5;
    const double p95=sorted[std::size_t(std::ceil(.95*double(count)))-1];
    const double p99=sorted[std::size_t(std::ceil(.99*double(count)))-1];
    char row[112];
    std::snprintf(row,sizeof(row),"%.1f FPS average (%zu frames)",1000.*double(count)/totalMs_,count);
    std::vector<std::string> lines{row};
    std::snprintf(row,sizeof(row),"%.1f ms median / %.1f ms p95 / %.1f ms p99",median,p95,p99);
    lines.emplace_back(row);
    if (gpuSamples_)
        std::snprintf(row,sizeof(row),"%.2f ms prep / %.2f ms GPU",preparationMs_/double(count),gpuMs_/gpuSamples_);
    else
        std::snprintf(row,sizeof(row),"%.2f ms prep / GPU unavailable",preparationMs_/double(count));
    lines.emplace_back(row);
    std::snprintf(row,sizeof(row),"%llu draws / %llu triangles",static_cast<unsigned long long>(calls_/count),
        static_cast<unsigned long long>(triangles_/count));
    lines.emplace_back(row);
    std::snprintf(row,sizeof(row),"%.1f MiB textures (peak)",double(textureBytes_)/(1024.*1024.));
    lines.emplace_back(row);
    std::snprintf(row,sizeof(row),"%u x %u internal resolution",width_,height_);
    lines.emplace_back(row);
    std::snprintf(row,sizeof(row),"%.1f instance uploads / %.1f storage allocations per frame",
        double(instanceUploads_)/count,double(instanceAllocations_)/count);
    lines.emplace_back(row);
    const auto pass=[&](unsigned i) {
        char value[24];
        if (!lightingSamples_[i]) return std::string("n/a");
        std::snprintf(value,sizeof(value),"%.2f",lightingMs_[i]/double(lightingSamples_[i]));
        return std::string(value);
    };
    lines.emplace_back("SSR "+pass(0)+" / SSGI "+pass(1)+" ms");
    lines.emplace_back("Probes "+pass(2)+" ms / "+std::to_string(probes_)+" active max");
    lines.emplace_back("Geometry "+pass(3)+" / shadows "+pass(4)+" / base lighting "+pass(5)+" / post "+pass(6)+" ms");
    lines.emplace_back(std::to_string(tileReferences_/count)+" light-tile entries / GPU budget level "+
        std::to_string(maxBudgetLevel_)+" max / world rays "+(rays_?"on":"off"));
    return lines;
}

void RenderSamples::profileCsvHeader(std::ostream& out) {
    out<<"scene,frame,wall_ms,gpu_ms_delayed,prepare_ms,geometry_ms,shadow_ms,base_lighting_ms,ssr_ms,ssgi_ms,"
          "probe_ms,post_ms,draws,triangles,tile_light_entries,mesh_upload_bytes,mip_upload_bytes,"
          "render_width,render_height,gpu_budget_level,world_reflection_rays,"
          "virtual_pages,virtual_page_requests,virtual_page_uploads,virtual_cache_bytes,"
          "instance_uploads,instance_buffer_allocations,instance_upload_bytes,"
          "sun_cascades,local_shadow_maps,local_shadow_updates,cluster_depth_slices,max_cluster_lights,"
          "camera_meshes,culled_meshes,culled_sprites\n";
}
void RenderSamples::profileCsvFrame(std::ostream& out,std::string_view scene,unsigned frame,double seconds,const gfx::Statistics& s) {
    out<<scene<<','<<frame<<','<<seconds*1000.<<','<<s.gpuMilliseconds<<','<<s.preparationMilliseconds<<','<<
        s.geometryMilliseconds<<','<<s.shadowMilliseconds<<','<<s.baseLightingMilliseconds<<','<<s.reflectionMilliseconds<<','<<
        s.indirectMilliseconds<<','<<s.probeMilliseconds<<','<<s.postMilliseconds<<','<<s.drawCalls<<','<<s.triangles<<','<<
        s.lightTileReferences<<','<<s.meshUploadBytes<<','<<s.mipUploadBytes<<','<<s.renderWidth<<','<<s.renderHeight<<','<<
        s.gpuBudgetLevel<<','<<s.worldReflectionTracing<<','<<s.virtualPages<<','<<s.virtualPageRequests<<','<<
        s.virtualPageUploads<<','<<s.virtualTextureBytes<<','<<s.instanceUploads<<','<<
        s.instanceBufferAllocations<<','<<s.instanceUploadBytes<<','<<s.shadowCascades<<','<<
        s.localShadowMaps<<','<<s.localShadowUpdates<<','<<s.lightClusterDepthSlices<<','<<s.maxLightsPerCluster<<','<<
        s.sceneDraws<<','<<s.culledDraws<<','<<s.culledSprites<<'\n';
}

std::string RenderSamples::residency() const {
    char row[384];
    const auto mib=[](std::size_t bytes) { return double(bytes)/(1024.*1024.); };
    std::snprintf(row,sizeof(row),
        "Streaming peaks  %u meshes / %u queued / %.1f MiB detailed geometry / %.2f MiB compressed textures / %.2f MiB mesh + %.2f MiB mip uploads per frame"
        " / %u virtual pages in %.1f MiB / %u page uploads per frame",
        meshCount_,pendingMeshes_,mib(meshBytes_),mib(compressedBytes_),mib(meshUpload_),mib(mipUpload_),
        virtualPages_,mib(virtualBytes_),virtualUploads_);
    return row;
}
}
