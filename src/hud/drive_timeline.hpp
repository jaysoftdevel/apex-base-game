#pragma once

#include <algorithm>
#include <optional>

namespace relay {

// The HUD and Controls use the same 1280 by 720 logical coordinates.
struct DriveTimeline {
    static constexpr float x=240.f,y=649.f,width=487.f;
    static constexpr float left=x+12.f,span=width-24.f,center=y+35.f;
    static constexpr std::optional<float> hit(float px,float py) {
        // Leave the telemetry and the stop hint clear. Pad the end caps
        // so both 0% and 100% can be selected at low output resolutions.
        if (!(px>=left-4.f && px<=left+span+4.f && py>=center-7.f && py<=center+7.f)) return {};
        return std::clamp((px-left)/span,0.f,1.f);
    }
};
}
