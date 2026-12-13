#pragma once

#include "vehicle.hpp"
#include <frontier/renderer.hpp>
#include <memory>
#include <string_view>

namespace relay {
class Scene;

namespace career_intro {

inline constexpr float durationSeconds=33.f;
std::string_view chapter(float seconds);

class Film {
public:
    Film(rf::gfx::Renderer&,Scene&,unsigned characterIndex,CarClass starterCar);
    ~Film();
    Film(const Film&)=delete;
    Film& operator=(const Film&)=delete;

    // Opens a renderer frame and submits the scene. The caller adds any interface and ends the frame.
    void draw(float seconds,float dt,float aspect);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace career_intro
} // namespace relay
