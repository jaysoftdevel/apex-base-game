#pragma once

#include "career_head_art.hpp"

#include <memory>

namespace relay {

class CareerPortraits {
public:
    explicit CareerPortraits(gfx::Renderer& renderer):renderer_(renderer) {}
    ~CareerPortraits();
    CareerPortraits(const CareerPortraits&)=delete;
    CareerPortraits& operator=(const CareerPortraits&)=delete;

    void build(unsigned character,std::vector<gfx::Draw>&);

private:
    gfx::MeshId mesh(const Mesh&);
    gfx::Renderer& renderer_;
    std::vector<gfx::MeshId> meshes_;
    std::vector<std::unique_ptr<CareerHeadArt>> heads_;
};

} // namespace relay
