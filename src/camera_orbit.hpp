#pragma once

#include <frontier/math.hpp>

namespace relay {
struct OrbitInput {
    float horizontal{}, vertical{};
    bool dragging{};
    float panX{}, panY{}, zoom{};
    bool panning{};
    // Absolute chase offset for a guided pass. Independent of mouse deltas.
    float chaseYaw{};
};

class CameraOrbit {
public:
    static constexpr float movementSpeed=1.05f;

    void update(const OrbitInput& input,float speed,float dt) {
        if (!inspecting_ && !input.dragging && amount_==0.f) return;
        if (input.dragging) inspecting_=true;
        else if (speed>=movementSpeed) inspecting_=false;

        if (inspecting_) {
            // Keep the target unwrapped so crossing 180 degrees preserves the drag direction.
            heading_+=input.horizontal*.0065f;
            elevation_=rf::clamp(elevation_+input.vertical*.0054f,-.85f,.69f);
        } else {
            yaw_=std::remainder(yaw_,2.f*rf::pi);
            heading_=elevation_=0.f;
        }
        const float step=std::min(dt,.125f);
        const float angleBlend=1.f-std::exp(-step*(inspecting_?20.f:8.6f));
        yaw_=rf::mix(yaw_,heading_,angleBlend);
        pitch_=rf::mix(pitch_,elevation_,angleBlend);
        amount_=rf::mix(amount_,inspecting_?1.f:0.f,1.f-std::exp(-step*(inspecting_?10.f:5.3f)));
        if (amount_<.001f && !inspecting_) yaw_=pitch_=amount_=0.f;
    }
    float yaw() const { return yaw_; }
    float pitch() const { return pitch_; }
    float amount() const { return amount_; }

private:
    bool inspecting_{};
    float heading_{},elevation_{},yaw_{},pitch_{},amount_{};
};
}
