#pragma once

#include "geometry.hpp"

namespace relay::opening {

inline constexpr float lengthSeconds=30.f, releaseSeconds=9.6f, roadHeight=1.25f;

struct RacePosition {
    V3 position, forward, right;
    float yaw{}, steering{}, station{}, travel{}, speed{};
};

RacePosition racePosition(float seconds,unsigned lane);

class Stage {
public:
    explicit Stage(gfx::Renderer& renderer):renderer_(renderer) {}
    ~Stage();
    void prepare(const std::filesystem::path& assets);
    gfx::Environment environment(float seconds,float dt,bool reflections) const;
    void draw(const gfx::Camera&,float seconds) const;

private:
    struct Section {
        float start;
        std::array<gfx::MeshId,5> meshes;
    };
    gfx::Renderer& renderer_;
    std::vector<Section> sections_;
    std::vector<gfx::Light> lamps_;
    gfx::EnvironmentId sky_{};
};

} // namespace relay::opening
