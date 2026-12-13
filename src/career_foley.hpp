#pragma once

#include <span>
#include <vector>

namespace relay {

// Render once on the main thread. The SDL callback reads the score and interpolates its cursor.
class CareerFoley {
public:
    CareerFoley();
    void sync(float seconds,float gain,unsigned deviceRate) noexcept;
    void stop() noexcept;
    void mix(std::span<float> stereo) noexcept;

private:
    std::vector<float> score_;
    double cursor_{},step_{1.};
    float gain_{},targetGain_{},gainStep_{.002f};
    unsigned framesUntilSync_{};
    bool playing_{};
};

} // namespace relay
