#pragma once

#include "geometry.hpp"
#include "race.hpp"

#include <deque>
#include <frontier/object_pool.hpp>

namespace relay {

namespace scene_detail { struct ViewBounds; }
class RainCover;
struct PavingGrid;
class VehicleFitment;

class RaceEffects {
public:
    RaceEffects();
    void update(const Race&,std::span<const RaceImpact>,float dt,std::span<const RoadsideImpact> roadside={});
    void sampleTires(const Race&,const PavingGrid* paving=nullptr);
    std::optional<unsigned> takeExhaustSample();
    void exhaust(const Vehicle&,const Mat4&,const VehicleFitment&,const WeatherFrame&,float distance);
    void draw(gfx::Renderer&,const scene_detail::ViewBounds&,std::vector<gfx::ParticleSprite>&,const RainCover&,
              bool localLights=false,V3 trackingVelocity={});
    void configure(unsigned density,bool markings,bool minimalMist=false);
    void resetPlayerTrail() { trails_.front()={}; sprays_.front()={}; grind_={}; contactLumens_=0.f; }
    void clear();
    void release(gfx::Renderer&);

private:
    struct Particle {
        gfx::ParticleSprite sprite;
        float lifetime, time, gravity, drag;
        V3 drift{};
        float emberFloor=-1.e6f;
    };
    struct MarkChunk {
        MeshBuilder mesh;
        gfx::MeshId handle{};
        V3 lo{},hi{};
        bool dirty{};
    };
    void emit(unsigned count, V3 p, V3 velocity, gfx::ParticleStyle, Color, float size, float life,
              float spread, float gravity,float drag,float stretch,float positionJitter=.22f,
              std::optional<float> floor={});
    enum class TireMark { Rubber, Loose, Grass };
    struct MarkPoint {
        V3 center{}, across{}, normal{};
        float opacity{}, width{}, uv{};
    };
    struct TireTrail {
        MarkPoint last{};
        bool active{}, drawn{};
        TireMark kind{};
    };
    void appendMark(const MarkPoint&,const MarkPoint&,TireMark);
    void sampleTires(const Vehicle&,std::span<TireTrail,4>,const WeatherFrame&,const PavingGrid*);
    void roadsideParticles(const RoadsideImpact&,std::optional<float> floor);
    void wallParticles(const Race&,const WallContact&,float dt,float strike);
    void ageParticles(float dt);
    bool emitInterval(float dt);
    void tireSmoke(const Wheel&,V3 forward,float outward,float tread,const WeatherFrame&,float emission);
    struct WheelSpray { float droplets{}, mist{}; };
    void spray(const Wheel&,WheelSpray&,V3 motion,V3 outward,float tread,const WeatherFrame&,
               const jsd::PhysicsWorld*,float emission=1.f);
    void sprayTraffic(const Race&,V3 eye);
    struct TrafficWake {
        unsigned id=~0u;
        std::array<WheelSpray,2> rear{};
    };
    std::array<TrafficWake,8> trafficWakes_{};
    struct Grind {
        V3 point{},normal{};
        float distance{},remaining{};
    } grind_;
    V3 contactLight_{};
    float contactLumens_{};
    void surfaceParticles(const Vehicle&,V3 forward,const WeatherFrame&,std::span<WheelSpray>,
        const jsd::PhysicsWorld*);
    void rainParticles(V3 position,V3 velocity,const WeatherFrame&,float dt);
    void clearMarks();
    rf::ObjectPool<Particle> particles_;
    unsigned density_=2;
    bool minimalMist_{};
    bool dustTrails_=true;
    std::deque<MarkChunk> marks_;
    std::deque<gfx::TireDecal> projectedTires_;
    std::vector<gfx::TireDecal> visibleTires_;
    std::vector<gfx::MeshId> retiredMarks_;
    gfx::TextureId treadMask_{};
    std::array<std::array<TireTrail,4>,fieldSize> trails_{};
    struct TrafficTrails { unsigned id=~0u; std::array<TireTrail,4> tires{}; };
    std::array<TrafficTrails,AmbientTraffic::maxCars> trafficTrails_{};
    std::array<std::array<WheelSpray,4>,fieldSize> sprays_{};
    float emitClock_{},rainClock_{};
    unsigned exhaustPhase_{};
    std::optional<unsigned> exhaustSample_;
    uint32_t sequence_=1349;
};

} // namespace relay
