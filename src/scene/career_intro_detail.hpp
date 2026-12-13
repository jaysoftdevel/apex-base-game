#pragma once

#include "career_intro.hpp"
#include "draw_helpers.hpp"

namespace relay::career_intro {

enum class Room : unsigned { Bedroom, Bath, Kitchen, Garage, Count };

inline constexpr float leaveBed=6.2f, arriveBath=10.8f, leaveBath=15.f, arriveTable=19.5f;
inline constexpr float sitAtTable=20.7f, notebookCut=25.f, garageCut=27.75f;
inline constexpr V3 bedHips{-2.95f,.71f,-2.62f}, sinkStand{1.30f,.93f,-3.32f};
inline constexpr V3 tableSeat{1.05f,.53f,3.31f}, notebook{1.58f,.791f,2.64f}, garageMarker{-2.18f,.93f,6.6f};

V3 actorPosition(float seconds);

class Assets {
public:
    explicit Assets(gfx::Renderer& renderer):renderer_(renderer) {}
    ~Assets();
    gfx::MeshId mesh(const Mesh&);
    gfx::MeshId dynamicMesh(const Mesh& data) {
        meshes_.push_back(renderer_.createMesh(data));
        return meshes_.back();
    }
    gfx::TextureId texture(int width,int height,std::span<const unsigned char> rgba,bool srgb=true);
    gfx::EnvironmentId daylight();

private:
    gfx::Renderer& renderer_;
    std::vector<gfx::MeshId> meshes_;
    std::vector<gfx::TextureId> textures_;
    gfx::EnvironmentId daylight_{};
};

struct Shapes {
    gfx::MeshId block,sphere,torso,portraitTorso,trousers;
};

struct SetPart {
    gfx::MeshId mesh;
    gfx::Material material;
};

class Set {
public:
    explicit Set(Assets&);
    void draw(gfx::Renderer&,Room,float seconds) const;

private:
    std::array<std::vector<SetPart>,unsigned(Room::Count)> parts_;
    std::array<std::vector<gfx::Light>,unsigned(Room::Count)> lights_;
    gfx::MeshId blanket_{};
    gfx::MeshId tapDrop_{};
};

class Actor {
public:
    Actor(Assets&,unsigned characterIndex);
    void draw(gfx::Renderer&,float seconds) const;
    void portrait(std::vector<gfx::Draw>&) const;

private:
    unsigned character_;
    Shapes shapes_;
    std::vector<SetPart> head_;
    std::array<gfx::MeshId,2> sleeves_{};
};

} // namespace relay::career_intro
