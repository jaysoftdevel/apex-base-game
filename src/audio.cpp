#include "city/tunnels.hpp"
#include "audio.hpp"
#include "sdl_game.hpp"

#include <algorithm>
#include <cmath>
#include <frontier/platform.hpp>
#include <iostream>
#include <jsd/asset_package.hpp>
#include <stdexcept>
#include <utility>

namespace relay {
namespace {
VehicleAudioAssets loadVehicleAudio() {
    const auto folder=rf::executableDirectory()/"assets"/"audio";
    const auto load=[&](const char* name) {
        try {
            return jsd::audio::loadMonoPcm(folder/name);
        } catch (const std::runtime_error& error) {
            std::clog<<"Apex Relay audio "<<name<<" unavailable ("<<error.what()<<")\n";
            return jsd::audio::PcmBuffer{};
        }
    };

    constexpr std::array effects{
        "cornering.wav","brake-rumble.wav","chassis-scrape.wav","wind-loop.wav","rain-loop.wav",
        "impact-light.wav","impact-medium.wav","impact-heavy.wav","countdown.wav","race-start.wav"
    };
    static_assert(effects.size()==unsigned(VehicleEffect::Rolling));
    VehicleAudioAssets audio;
    audio.engines.resize(carCount);
    std::array<bool,carCount> loaded{};
    for (unsigned i=0;i<carModelCount;++i) {
        const auto model=CarClass(i);
        if (!playableCar(model) && !installedTraffic(model)) continue;
        const auto family=engineCalibration(model);
        if (loaded.at(unsigned(family))) continue;
        audio.engines[unsigned(family)]=loadCarEngineAudioProfile(folder/"engines",family);
        loaded[unsigned(family)]=true;
    }
    for (unsigned i=0;i<effects.size();++i) {
        auto pcm=load(effects[i]);
        if (i<=unsigned(VehicleEffect::Rain)) jsd::audio::repairLoopSeam(pcm,.008f);
        audio.effects[i]=std::move(pcm);
    }
    audio.roadside=makeRoadsideSounds();
    return audio;
}

TireAudioPhysics tireAudio(const Vehicle& car,const Wheel& tire) {
    if (!tire.grounded || tire.normalLoad<60.f) return {car.state.position,0.f,0.f};
    const float travel=std::hypot(tire.groundSpeed,tire.lateralSpeed);
    const float longitudinal=std::max(0.f,std::abs(tire.longitudinalSlipSpeed)-.45f);
    const float lateral=std::max(0.f,std::abs(tire.lateralSpeed)-.35f);
    const float nominal=car.spec().mass*9.80665f*.25f;
    const float load=rf::clamp(tire.normalLoad/nominal);
    const auto feedback=tireFeedback(tire,car.spec(),car.brake);
    const float slip=std::max({rf::clamp(std::hypot(longitudinal,lateral)*.21f)*load,
        feedback.handbrake,feedback.cornering,feedback.wheelspin});
    const float service=std::max(0.f,tire.brakeTorque-tire.parkingBrakeTorque);
    const float direction=std::copysign(1.f,tire.groundSpeed);
    const float actual=std::max(0.f,-tire.longitudinalForce*direction)/nominal;
    const float braking=service>5.f?rf::clamp(actual)*rf::clamp((travel-.8f)*.095f):0.f;
    const float rough=rf::clamp(tire.surface.roughness+tire.rutRumble*.60f);
    return {tire.contact,slip,braking,travel,load,tire.surface.loose,tire.surface.waterDepth,
        rough,tire.absRelease};
}

VehicleAudioPhysics vehicleSource(const Vehicle& car,V3 listener,bool player,std::uint64_t identity=0) {
    VehicleAudioPhysics target;
    const auto& spec=car.spec();
    const auto pose=car.pose(1.f);
    target.position=rf::transformPoint(pose,{0,-.16f,-spec.length*(spec.electric?.26f:.45f)-spec.massCenter()});
    const bool engineBehindDriver=car.model==CarClass::Chiron300Plus || car.model==CarClass::AcuraNsx ||
        car.model==CarClass::PorscheCarrera2 || car.model==CarClass::PorscheCaymanGt4 ||
        (importedCar(car.model) && spec.frontWeight<.49f);
    const float engineStation=spec.length*(engineBehindDriver?-.23f:.26f)-spec.massCenter();
    target.inductionOffset=rf::transformPoint(pose,{0,.17f,engineStation})-target.position;
    target.rpm=car.rpm;
    target.velocity=car.state.velocity;
    target.idleRpm=spec.idle;
    target.electric=spec.electric;
    target.throttle=car.throttle;
    target.load=car.engineLoad();
    target.shift=rf::clamp(car.shiftTimer/std::max(.05f,car.setup.shiftSeconds));
    target.engineGain=car.disabled()?0.f:(1.f-.48f*car.damage.engine)*(identity?.80f:1.f);
    target.profile=unsigned(engineCalibration(car.model));
    target.gear=car.gear;
    const float spool=rf::clamp((car.rpm-spec.idle)/std::max(350.f,spec.torqueRpm-spec.idle));
    const float exhaustEnergy=std::sqrt(rf::clamp(target.load))*rf::clamp(car.throttle);
    const float overdrive=car.hasNitrous()?car.overdrive:0.f;
    target.boost=spec.turbo?rf::clamp(exhaustEnergy*spool+.14f*overdrive):0.f;
    if (car.hasNitrous() && !car.disabled()) {
        target.injection=rf::clamp(car.nitrousFlow);
        target.boost=std::max(target.boost,.51f*target.injection);
    }
    target.damage=car.damage.engine;
    target.superchargerPressureBar=car.superchargerPressureBar;
    target.superchargerCapacityBar=car.setup.superchargerBoostBar;
    target.identity=identity;
    target.ambientTraffic=identity!=0;
    const auto relative=target.position-listener;
    const float tireRange=target.ambientTraffic?trafficRoadAudioRange:55.f;
    if (player || rf::dot(relative,relative)<tireRange*tireRange)
        for (unsigned wheel=0;wheel<car.wheels.size();++wheel)
            target.tires[wheel]=tireAudio(car,car.wheels[wheel]);
    return target;
}

void selectTrafficSources(std::span<const TrafficCar> traffic,V3 listener,TrafficVoiceBudget budget,
                          std::span<std::uint64_t> previous,
                          std::span<VehicleAudioPhysics> sources,std::span<jsd::Body> bodies) {
    if (sources.empty()) return;
    struct Candidate { const TrafficCar* car; float score; };
    std::array<Candidate,AmbientTraffic::maxCars> ranked{};
    std::size_t count=0;
    const auto identity=[](const TrafficCar& car) { return std::uint64_t(car.id)+1u; };
    for (const auto& car:traffic) {
        const auto relative=car.vehicle.state.position-listener;
        const float distanceSquared=rf::dot(relative,relative);
        if (distanceSquared>=budget.range*budget.range || count==ranked.size()) continue;
        const bool retained=std::ranges::find(previous,identity(car))!=previous.end();
        ranked[count++]={&car,distanceSquared*(retained?.73f:1.f)};
    }
    const auto selected=std::span(ranked).first(std::min(count,sources.size()));
    std::partial_sort(ranked.begin(),ranked.begin()+selected.size(),ranked.begin()+count,[](const Candidate& a,const Candidate& b) {
        return a.score==b.score?a.car->id<b.car->id:a.score<b.score;
    });
    const auto assign=[&](std::size_t slot,Candidate& entry) {
        const auto& car=*entry.car;
        previous[slot]=identity(car);
        sources[slot]=vehicleSource(car.vehicle,listener,false,previous[slot]);
        if (budget.range<TrafficVoiceBudget::fullRange)
            sources[slot].engineGain*=budget.engineGain(rf::length(car.vehicle.state.position-listener));
        bodies[slot]=car.vehicle.body;
        entry.car=nullptr;
    };
    for (std::size_t slot=0;slot<previous.size();++slot) {
        const auto retained=std::ranges::find_if(selected,[&](const Candidate& candidate) {
            return candidate.car && identity(*candidate.car)==previous[slot];
        });
        if (retained==selected.end()) previous[slot]=0;
        else assign(slot,*retained);
    }
    for (auto& entry:selected) if (entry.car) {
        const auto free=std::ranges::find(previous,std::uint64_t{});
        assign(std::size_t(free-previous.begin()),entry);
    }
}
}

RacingAudio::RacingAudio() {
    if (SDL_InitSubSystem(vl::sdl::audio)<0) return;
    SDL_AudioSpec desired{},actual{};
    desired.freq=48000;
    desired.format=sdl::audioFloat;
    desired.channels=2;
    desired.samples=512;
    desired.callback=callback;
    desired.userdata=this;
    device_=SDL_OpenAudioDevice(nullptr,0,&desired,&actual,sdl::allowFrequencyChange);
    if (!device_) return;
    if (actual.freq<8000 || actual.freq>192000 || actual.channels!=2 || actual.format!=sdl::audioFloat) {
        SDL_CloseAudioDevice(device_);
        device_=0;
        return;
    }
    sampleRate_=unsigned(actual.freq);
    outputLimiter_.configure(sampleRate_);
    masterStep_=1.f/(.026f*float(actual.freq));
    try {
        prepareGameplay();
    } catch (...) {
        SDL_CloseAudioDevice(device_);
        throw;
    }
    SDL_PauseAudioDevice(device_,0);
}

void RacingAudio::prepareGameplay() {
    if (!device_ || mixer_) return;
    auto mixer=std::make_unique<VehicleAudio>(loadVehicleAudio());
    mixer->setSampleRate(sampleRate_);
    std::unique_ptr<MusicPlayer> music;
    try {
        const auto root=rf::executableDirectory();
        const auto stagedMusic=root/"music";
        const auto sourceMusic=root/"assets"/"audio"/"music";
        if (jsd::assetFileExists(stagedMusic/"stations.txt"))
            music=std::make_unique<MusicPlayer>(stagedMusic,sampleRate_);
        if (!music || (music->radioInfo().station.empty() && jsd::assetFileExists(sourceMusic/"stations.txt")))
            music=std::make_unique<MusicPlayer>(sourceMusic,sampleRate_);
    } catch (const std::exception& error) {
        std::clog<<"Apex Relay music unavailable ("<<error.what()<<")\n";
    }
    SDL_LockAudioDevice(device_);
    mixer_=std::move(mixer);
    music_=std::move(music);
    SDL_UnlockAudioDevice(device_);
}

RacingAudio::~RacingAudio() {
    if (device_) SDL_CloseAudioDevice(device_);
}

void RacingAudio::beginRace(float volume) {
    ++generation_;
    resetListener();
    elapsed_=0.f;
    contactTime_=0.f;
    pendingCount_=0;
    pendingHornCount_=pendingRoadsideCount_=0;
    trafficSources_={};
    recentImpacts_={};
    silence(volume);
}

void RacingAudio::silence(float volume) {
    if (!mixer_ || silenced_) return;
    pendingCount_=0;
    pendingHornCount_=pendingRoadsideCount_=0;
    silenced_=true;
    mixer_->silence(generation_,volume);
}

void RacingAudio::resetListener() {
    listenerValid_=false;
    listenerVelocity_={};
    obstructions_={};
    roomProbeDelay_=enclosure_=0.f;
    nextAcousticSource_=0u;
}

void RacingAudio::setListener(V3 position,V3 right,V3 vehicleVelocity,bool cabin,bool trackCameraMotion,float dt) {
    if (trackCameraMotion) {
        const auto displacement=position-listener_;
        const float reach=1.8f+dt*rf::length(vehicleVelocity)*1.6f;
        if (listenerValid_ && detached_ && dt>.001f && rf::length(displacement)<reach)
            listenerVelocity_=rf::mix(listenerVelocity_,displacement/dt,rf::dampingWeight(9.f,dt));
        else listenerVelocity_={};
    } else listenerVelocity_=vehicleVelocity;
    listener_=position;
    right_=right;
    cabin_=cabin;
    detached_=trackCameraMotion;
    listenerValid_=true;
}

void RacingAudio::sampleAcoustics(const jsd::PhysicsWorld& world,V3 listener,std::span<const jsd::Body> bodies,
        std::span<VehicleAudioPhysics> sources,float dt) {
    // Sample one direct path per audio update. The mixer interpolates its
    // gain and cutoff so a pillar or bridge deck never gates the sound.
    const auto selected=std::size_t(nextAcousticSource_++%sources.size());
    for (std::size_t i=0;i<sources.size();++i) {
        auto& cached=obstructions_[i];
        if (cached.source!=bodies[i]) cached={bodies[i],0.f};
        auto& source=sources[i];
        if (i==selected && cached.source!=jsd::Body{}) {
            const auto displacement=source.position-listener;
            const auto distance=rf::dot(displacement,displacement);
            cached.amount=(i!=0 || !cabin_) && distance>4.f && distance<112.f*112.f &&
                world.occluded(listener,source.position+V3{0,.32f,0},{.ignore=cached.source,.staticOnly=true})?1.f:0.f;
        }
        source.occlusion=cached.amount;
    }

    roomProbeDelay_-=dt;
    if (roomProbeDelay_>0.f) return;
    roomProbeDelay_=.075f;
    const auto side=rf::normalized(V3{right_.x,0.f,right_.z});
    const auto reflection=[&](V3 direction) {
        const auto hit=world.rayCast(listener,listener+direction,{.staticOnly=true});
        return hit?1.f-.65f*rf::clamp(hit->fraction):0.f;
    };
    const float roof=reflection({0,11.f,0});
    const float left=reflection(side*(-10.f)),right=reflection(side*10.f);
    enclosure_=rf::clamp(.64f*roof+.15f*(left+right)+.20f*std::min(left,right));
}

void RacingAudio::updateVehicleAudio(float dt,Race& physics,float volume,bool honk,
        std::span<const RoadsideImpact> roadside) {
    static_assert(fieldSize<=vehicleAudioCars);
    const auto horns=physics.takeTrafficHorns();
    if (!mixer_ || physics.racers.empty()) return;
    const auto& player=physics.racers.front().vehicle;
    const V3 listener=listenerValid_?listener_:player.state.position;
    const auto traffic=physics.traffic();
    for (const auto& horn:horns) {
        const auto relative=horn.position-listener;
        if (rf::dot(relative,relative)<88.f*88.f && pendingHornCount_<pendingHorns_.size())
            pendingHorns_[pendingHornCount_++]={horn.position,horn.id,horn.impact};
    }
    for (const auto& event:roadside) {
        const auto relative=event.position-listener;
        if (event.energy>0.f && std::isfinite(event.energy) && rf::dot(relative,relative)<69.f*69.f &&
            pendingRoadsideCount_<pendingRoadside_.size())
            pendingRoadside_[pendingRoadsideCount_++]=event;
    }
    contactTime_+=dt;
    constexpr float interval=1.f/60.f;
    const auto motions=physics.world().contactMotion();
    const auto isVehicle=[&](jsd::Body body) {
        const auto match=[&](const auto& entry) { return entry.vehicle.body==body; };
        return std::ranges::any_of(physics.racers,match) || std::ranges::any_of(traffic,match);
    };
    for (auto hit:motions) {
        const auto relative=hit.position-listener;
        if (hit.normalImpulseNs<150.f || rf::dot(relative,relative)>55.f*55.f ||
            (!isVehicle(hit.a) && !isVehicle(hit.b))) continue;
        if (hit.a.value>hit.b.value) std::swap(hit.a,hit.b);
        const auto pending=std::span(pending_).first(pendingCount_);
        const auto duplicate=std::find_if(pending.begin(),pending.end(),[&](const jsd::ContactMotion& entry) {
            return entry.a==hit.a && entry.b==hit.b;
        });
        if (duplicate!=pending.end()) {
            if (hit.normalImpulseNs>duplicate->normalImpulseNs) *duplicate=hit;
        } else if (pendingCount_<pending_.size()) {
            pending_[pendingCount_++]=hit;
        }
    }
    elapsed_+=dt;
    if (elapsed_+.00001f<interval && !silenced_) return;
    elapsed_=std::max(0.f,elapsed_-interval);
    silenced_=false;
    std::array<VehicleAudioPhysics,vehicleAudioCars> sources{};
    std::array<jsd::Body,vehicleAudioCars> bodies{};
    for (unsigned i=0;i<physics.racers.size();++i) {
        const auto& car=physics.racers[i].vehicle;
        sources[i]=vehicleSource(car,listener,i==0);
        bodies[i]=car.body;
    }
    const auto racerCount=physics.racers.size();
    auto activeSources=std::span(sources).first(racerCount);
    if (!traffic.empty()) {
        // Reuse stable voice slots, reclaiming distant traffic before doing
        // tyre, engine, or occlusion work. Unpublished voices ramp to silence
        // on the mixer thread. Drop their ids so expanding cannot play one twice.
        const auto count=trafficBudget_.slots(racerCount);
        activeSources=std::span(sources).first(racerCount+count);
        std::ranges::fill(std::span(trafficSources_).subspan(activeSources.size()),0u);
        selectTrafficSources(traffic,listener,trafficBudget_,std::span(trafficSources_).subspan(racerCount,count),
            activeSources.subspan(racerCount),std::span(bodies).subspan(racerCount,count));
    }
    sampleAcoustics(physics.world(),listener,std::span(bodies).first(activeSources.size()),activeSources,interval);
    const auto indexFor=[&](jsd::Body body) {
        return std::size_t(std::ranges::find(bodies,body)-bodies.begin());
    };
    const auto playerWall=[&](const jsd::ContactMotion& hit) {
        if (hit.a==player.body) return physics.wallMetal(hit.b,hit.normal);
        if (hit.b==player.body) return physics.wallMetal(hit.a,hit.normal);
        return -1.f;
    };
    for (const auto& motion:motions) {
        if (motion.slidingSpeedMps<.55f) continue;
        // Wall friction has a continuous, load-driven voice. Leave the old
        // chassis loop for underbody and vehicle-to-vehicle scrapes only.
        if (playerWall(motion)>=0.f) continue;
        auto recipient=indexFor(motion.a);
        const auto other=indexFor(motion.b);
        // Use one positional scrape for a car-to-car contact.
        if (other<recipient) recipient=other;
        if (recipient>=activeSources.size() || sources[recipient].scrapeSpeed>=motion.slidingSpeedMps) continue;
        sources[recipient].scrapeSpeed=motion.slidingSpeedMps;
        sources[recipient].scrapePosition=motion.position;
    }

    std::array<ImpactAudioPhysics,24> impacts{};
    std::size_t impactCount=0;
    const auto roadsideEvents=std::span(pendingRoadside_).first(pendingRoadsideCount_);
    for (const auto& hit:std::span(pending_).first(pendingCount_)) {
        auto* recent=&recentImpacts_.front();
        bool matched=false;
        for (auto& entry:recentImpacts_) {
            if (entry.a==hit.a && entry.b==hit.b) {
                recent=&entry;
                matched=true;
                break;
            }
            if (entry.lastContact<recent->lastContact || recent->impulse==0.f) recent=&entry;
        }
        const bool onset=!matched || contactTime_-recent->lastContact>.115f;
        const bool propSound=std::ranges::any_of(roadsideEvents,[&](const RoadsideImpact& event) {
            return event.body!=jsd::Body{} && (event.body==hit.a || event.body==hit.b);
        });
        if (!propSound && (onset || hit.normalImpulseNs>std::max(recent->impulse*1.65f,recent->impulse+680.f)))
            impacts[impactCount++]={hit.position,hit.normalImpulseNs,playerWall(hit)};
        const float peak=onset?hit.normalImpulseNs:std::max(hit.normalImpulseNs,recent->impulse*.89f);
        *recent={hit.a,hit.b,peak,contactTime_};
    }
    std::array<RoadsideAudioPhysics,16> propSounds{};
    auto activePropSounds=std::span(propSounds).first(roadsideEvents.size());
    std::ranges::transform(roadsideEvents,activePropSounds.begin(),[](const RoadsideImpact& event) {
        return RoadsideAudioPhysics{event.position,event.velocity,event.energy,event.kind,event.broke};
    });
    const auto& weather=physics.weather();
    const float wind=rf::clamp(player.speed*.0143f+rf::length(weather.wind)*.023f);
    std::optional<V3> horn;
    if (honk) {
        const auto& spec=player.spec();
        horn=rf::transformPoint(player.pose(1.f),{0,.23f,spec.length*.44f-spec.massCenter()});
    }
    const auto& wall=physics.wallContact();
    // Follow the surveyed portal fade every vehicle update, independently of
    // the slower ray casts. A bridge deck alone must not trigger the long tail.
    const float tunnel=tunnels::enclosure(cityLayout(),listener);
    mixer_->updateVehicleAudio(interval,{listener,right_,activeSources,
        std::span(impacts).first(impactCount),weather.rain,wind,volume,generation_,listenerValid_ && cabin_,
        listenerValid_?listenerVelocity_:player.state.velocity,std::span(pendingHorns_).first(pendingHornCount_),
        horn,activePropSounds,std::max(enclosure_,tunnel),
        {wall.point,wall.speed,wall.load,wall.metal,weather.wetness},tunnel});
    pendingCount_=0;
    pendingHornCount_=pendingRoadsideCount_=0;
}

void RacingAudio::cue(bool start) {
    if (mixer_ && !silenced_) mixer_->cue(start,generation_);
}

void RacingAudio::setMaster(float gain) noexcept {
    master_.store(std::clamp(gain,0.f,1.f),std::memory_order_relaxed);
}

void RacingAudio::setMusic(MusicProgram program,float volume,bool muted) {
    if (music_) music_->select(program,volume,muted);
}

RadioInfo RacingAudio::radioInfo() const { return music_?music_->radioInfo():RadioInfo{}; }
RadioInfo RacingAudio::radioNowPlaying() const { return music_?music_->nowPlaying():RadioInfo{}; }
RadioInfo RacingAudio::nextRadioTrack() { return music_?music_->nextTrack():RadioInfo{}; }
RadioInfo RacingAudio::nextRadioStation() { return music_?music_->nextStation():RadioInfo{}; }

void RacingAudio::callback(void* context,unsigned char* bytes,int length) noexcept {
    auto& audio=*static_cast<RacingAudio*>(context);
    const std::span stereo(reinterpret_cast<float*>(bytes),std::size_t(length)/sizeof(float));
    if (audio.mixer_) audio.mixer_->mix(stereo);
    else std::ranges::fill(stereo,0.f);
    if (audio.music_) audio.music_->mix(stereo);
    const float master=audio.master_.load(std::memory_order_relaxed);
    for (std::size_t sample=0;sample+1u<stereo.size();sample+=2u) {
        audio.outputLimiter_.process(stereo[sample],stereo[sample+1u]);
        audio.heardMaster_+=std::clamp(master-audio.heardMaster_,-audio.masterStep_,audio.masterStep_);
        stereo[sample]*=audio.heardMaster_;
        stereo[sample+1u]*=audio.heardMaster_;
    }
}
}
