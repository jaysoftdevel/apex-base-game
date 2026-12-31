#pragma once

#include "city_detail.hpp"
#include "view_bounds.hpp"

namespace relay::scene_detail {

// Even the accelerated Performance tier switches all architecture detail
// by this distance. Other batches retain their own, potentially much larger
// reach. Comparing against the horizontal distance also protects tower trim.
inline constexpr float compactNearRange=192.f;
static_assert(architectureDetailRange(2u)<=compactNearRange);

inline bool beyondCompactNear(const StaticBatch& batch) {
    if (batch.detailRange>0.f && batch.detailRange<=compactNearRange) return false;
    switch (batch.layer) {
    case SceneryLayer::ArchitectureDetail:
    case SceneryLayer::CloseDetail:
    case SceneryLayer::Clutter:
    case SceneryLayer::VegetationDetail: return false;
    default: return true;
    }
}

inline bool hasFineHistory(const StaticBatch& batch) {
    return !batch.coarse.value && batch.roadsideSign==~0u &&
        (batch.layer==SceneryLayer::VegetationDetail || batch.layer==SceneryLayer::ArchitectureDetail ||
         batch.layer==SceneryLayer::CloseDetail || batch.layer==SceneryLayer::Clutter);
}

inline void indexCompactBatch(StaticNode& leaf,unsigned slot,const StaticBatch& batch) {
    const auto bit=std::uint8_t(1u<<slot);
    if (beyondCompactNear(batch)) leaf.continuationMask|=bit;
    // The tile scheduler already handles grouped facade uploads. A guard
    // shell outside the raster frustum only needs other streamable meshes.
    if (batch.streamed && !(batch.buildingLod!=~0u && batch.layer==SceneryLayer::Buildings))
        leaf.prefetchMask|=bit;
    if (opaquePass(batch.material)) {
        if (batch.material.castShadow) leaf.casterMask|=bit;
        if (reflectionLayer(batch.layer)) leaf.reflectionMask|=bit;
    }
    // A rejected camera draw can still update these two selection histories.
    if (batch.roadsideSign!=~0u) leaf.propMask|=bit;
    if (hasFineHistory(batch)) leaf.fineMask|=bit;
}

// A node ORs its children's masks. A zero is conclusive at any depth.
// Nonzero masks yield individual batch indices only at the leaves.
inline unsigned compactCameraMask(const StaticNode& node,bool guardOnly,float distanceSquared,
                                  const rf::VisibilityBounds& bounds,V3 eye) {
    const unsigned eligible=guardOnly?node.prefetchMask:0xffu;
    if (!eligible || node.continuationMask==0xffu || distanceSquared<compactNearRange*compactNearRange)
        return eligible;
    if (buildingStreetDistanceSquared(eye,bounds)<compactNearRange*compactNearRange) return eligible;
    return eligible & node.continuationMask;
}

// Full presets retain the complete camera and warm-up windows. A short-range
// branch may only be rejected beyond all of its original ranges, including
// the Max exit band. Use the horizontal distance to protect tall facades.
inline float fullDetailLimit(float clutterRange,bool maximum) {
    static_assert(architectureDetailRange(3u)<=compactNearRange);
    return std::max(compactNearRange,clutterRange)*(maximum?fineLayerExitScale:1.f)+.5f;
}

inline unsigned fullDetailMask(const StaticNode& node,bool guardOnly,float distanceSquared,
                               const rf::VisibilityBounds& bounds,V3 eye,float nearLimit,
                               bool maximum,bool shadow,bool reflection) {
    unsigned mask=guardOnly?node.prefetchMask:0xffu;
    if (node.continuationMask!=0xffu && distanceSquared>=nearLimit*nearLimit &&
        buildingStreetDistanceSquared(eye,bounds)>=nearLimit*nearLimit)
        mask&=node.continuationMask;
    if (mask==0xffu) return mask;
    if (shadow) mask|=node.casterMask;
    if (reflection) mask|=node.reflectionMask;
    if (maximum) mask|=node.fineMask;
    return mask|node.propMask;
}

struct CompactDistances {
    float proxyScale,trimScale;

    // Move the existing combined bench, bin and mast meshes forward when
    // projected detail is small. A long lens can still use the full range.
    static CompactDistances forView(bool minimal,float projection,float pressure) {
        const float scale=std::clamp(projection,.90f,1.22f);
        // Cap before applying load so a 4K view retains room to adapt.
        return {std::min(1.f,scale*(minimal?.87f:.95f))*(1.f-.15f*pressure),
                std::min(1.f,scale*(minimal?.95f:1.f))*(1.f-.17f*pressure)};
    }
};

} // namespace relay::scene_detail
