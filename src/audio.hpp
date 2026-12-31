#pragma once

#include "graphics.hpp"
#include "race.hpp"
#include "music.hpp"
#include "vehicle_audio.hpp"
#include <algorithm>
#include <atomic>
#include <vector>

namespace relay {

struct TrafficVoiceBudget {
    static constexpr float fullRange=150.f;
    std::size_t voices=vehicleAudioCars;
    float range=fullRange;

    static constexpr TrafficVoiceBudget forPreset(GraphicsPreset preset) noexcept {
        if (preset==GraphicsPreset::Minimal) return {2,96.f};
        if (preset==GraphicsPreset::Performance) return {4,124.f};
        return {};
    }
    constexpr std::size_t slots(std::size_t racers) const noexcept {
        return racers<vehicleAudioCars?std::min(voices,vehicleAudioCars-racers):0;
    }
    // The full mixer already rolls out voices at 150 m. Smaller pools
    // fade the engine earlier, outside the detailed engine band.
    constexpr float engineGain(float metres) const noexcept {
        if (range==fullRange) return 1.f;
        const float t=std::clamp((range-metres)/32.f,0.f,1.f);
        return t*t*(3.f-2.f*t);
    }
};

class RacingAudio {
public:
    RacingAudio();
    ~RacingAudio();
    RacingAudio(const RacingAudio&)=delete;
    RacingAudio& operator=(const RacingAudio&)=delete;
    bool available() const { return device_!=0; }
    void setTrafficBudget(GraphicsPreset preset) noexcept {
        trafficBudget_=TrafficVoiceBudget::forPreset(preset);
    }
    void beginRace(float volume);
    void setListener(V3 position,V3 right,V3 vehicleVelocity,bool cabin,bool trackCameraMotion,float dt);
    void resetListener();
    void updateVehicleAudio(float dt,Race& physics,float volume,bool honk=false,
        std::span<const RoadsideImpact> roadside={});
    void silence(float volume);
    void cue(bool start);
    void setMaster(float gain) noexcept;
    void prepareGameplay();
    void setMusic(MusicProgram program,float volume,bool muted=false);
    RadioInfo radioInfo() const;
    RadioInfo radioNowPlaying() const;
    RadioInfo nextRadioTrack();
    RadioInfo nextRadioStation();
private:
    static void callback(void*,unsigned char*,int) noexcept;
    void sampleAcoustics(const jsd::PhysicsWorld&,V3 listener,std::span<const jsd::Body>,
        std::span<VehicleAudioPhysics>,float dt);
    std::unique_ptr<VehicleAudio> mixer_;
    std::unique_ptr<MusicPlayer> music_;
    jsd::audio::StereoPeakLimiter outputLimiter_;
    std::atomic<float> master_{1.f};
    float heardMaster_{},masterStep_{};
    unsigned sampleRate_=48000u;
    unsigned device_{};
    V3 listener_,right_{1,0,0},listenerVelocity_;
    std::uint32_t generation_{};
    float elapsed_{};
    bool listenerValid_{},cabin_{},detached_{},silenced_=true;
    std::array<jsd::ContactMotion,24> pending_{};
    std::size_t pendingCount_{};
    TrafficVoiceBudget trafficBudget_;
    std::array<std::uint64_t,vehicleAudioCars> trafficSources_{};
    struct Obstruction { jsd::Body source; float amount{}; };
    std::array<Obstruction,vehicleAudioCars> obstructions_{};
    unsigned nextAcousticSource_{};
    float enclosure_{},roomProbeDelay_{};
    std::array<HornAudioPhysics,8> pendingHorns_{};
    std::size_t pendingHornCount_{};
    std::array<RoadsideImpact,16> pendingRoadside_{};
    std::size_t pendingRoadsideCount_{};
    struct RecentImpact {
        jsd::Body a,b;
        float impulse{},lastContact{};
    };
    std::array<RecentImpact,24> recentImpacts_{};
    float contactTime_{};
};
}
