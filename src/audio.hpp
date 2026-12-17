#pragma once

#include "race.hpp"
#include "music.hpp"
#include "vehicle_audio.hpp"
#include <atomic>
#include <vector>

namespace relay {

class RacingAudio {
public:
    RacingAudio();
    ~RacingAudio();
    RacingAudio(const RacingAudio&)=delete;
    RacingAudio& operator=(const RacingAudio&)=delete;
    bool available() const { return device_!=0; }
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
