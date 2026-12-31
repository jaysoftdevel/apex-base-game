#include <string>
#include "vehicle.hpp"
#include "vehicle_audio.hpp"
#include <jsd/physics.hpp>

#include <chrono>
#include <cmath>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <thread>
#include <tuple>

namespace {
using namespace relay;
using jsd::audio::PcmBuffer;
constexpr unsigned rate=48000;

void require(bool value,const char* reason) {
    if (!value) throw std::runtime_error(reason);
}

PcmBuffer constant(unsigned frames,std::int16_t value) {
    return {rate,std::vector<std::int16_t>(frames,value)};
}

PcmBuffer tone(unsigned frames,unsigned cycles) {
    auto pcm=constant(frames,0);
    for (unsigned i=0;i<frames;++i)
        pcm.samples[i]=std::int16_t(19200.0*std::sin(6.28318530718*double(cycles)*double(i)/double(frames)));
    return pcm;
}

float rms(std::span<const float> stereo,unsigned channel=0) {
    double power=0.0;
    for (std::size_t i=channel;i<stereo.size();i+=2) power+=double(stereo[i])*stereo[i];
    return float(std::sqrt(power/double(stereo.size()/2)));
}
double amplitudeAt(std::span<const float> stereo,float hz) {
    double real=0.,imaginary=0.;
    const double radians=2.*3.141592653589793*double(hz)/rate;
    for (std::size_t i=0;i<stereo.size()/2u;++i) {
        const auto phase=double(i)*radians;
        real+=double(stereo[i*2u])*std::cos(phase);
        imaginary+=double(stereo[i*2u])*std::sin(phase);
    }
    return 4.*std::hypot(real,imaginary)/double(stereo.size());
}

std::vector<float> hear(VehicleAudio& mixer,unsigned frames=8192) {
    std::vector<float> result(frames*2);
    mixer.mix(result);
    return result;
}

void pcmPlayback() {
    // A stereo PCM16 RIFF with one mixed positive frame and one negative full-scale frame.
    constexpr std::array<unsigned char,52> wav{{
        'R','I','F','F',44,0,0,0,'W','A','V','E','f','m','t',' ',16,0,0,0,1,0,2,0,
        0x80,0xbb,0,0,0,0xee,2,0,4,0,16,0,'d','a','t','a',8,0,0,0,
        0x20,0x4e,0xf0,0xd8,0,0x80,0,0x80
    }};
    const auto path=std::filesystem::temp_directory_path()/("apex-pcm-test-"+
        std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())+".wav");
    {
        std::ofstream file(path,std::ios::binary);
        file.write(reinterpret_cast<const char*>(wav.data()),std::streamsize(wav.size()));
    }
    const auto pcm=jsd::audio::loadMonoPcm(path);
    std::filesystem::remove(path);
    require(pcm.sampleRate==rate && pcm.samples==std::vector<std::int16_t>{5000,-32768},"Stereo PCM16 did not downmix");

    jsd::audio::PcmVoice voice;
    const PcmBuffer signal{rate,{0,16384,-16384,8192}};
    require(voice.next(signal,.5,true)==0.f && voice.next(signal,.5,true)==.25f,"Resampling did not interpolate");
    voice.cursor=3.5;
    require(voice.next(signal,1.,true)==.125f && voice.cursor==.5,"Loop interpolation skipped the seam");
    voice.cursor=3.5;
    require(voice.next(signal,1.,false)==.25f && voice.finished(signal),"One-shot unexpectedly wrapped");
    require(voice.nextLoopFiltered(signal,2.5)==0.f && voice.finished(signal),
        "Filtered playback restarted a cursor that had already finished");
    voice.seekLoop(signal,-.5);
    require(voice.cursor==3.5 && voice.next(signal,1.,true)==.125f,"A loop seek lost its wrapped fraction");
    auto seam=constant(1024,12000);
    for (unsigned i=512;i<1024;++i) seam.samples[i]=-12000;
    jsd::audio::repairLoopSeam(seam);
    require(seam.samples.size()==1024 && seam.samples.front()==seam.samples.back() &&
        seam.samples[128]==12000 && seam.samples[896]==-12000,"Seam repair changed the recording duration or interior");
    const auto harmonics=tone(1024,170);
    jsd::audio::PcmVoice filtered,cubic;
    filtered.seekLoop(harmonics,150.5);
    cubic=filtered;
    constexpr double stride=2.5;
    double filteredPower=0.,unfilteredPower=0.;
    for (unsigned i=0;i<2000;++i) {
        const auto smoothSample=filtered.nextLoopFiltered(harmonics,stride);
        const auto rawSample=cubic.nextLoopCubic(harmonics,stride);
        filteredPower+=double(smoothSample)*smoothSample;
        unfilteredPower+=double(rawSample)*rawSample;
    }
    require(filtered.cursor==cubic.cursor && filteredPower<unfilteredPower*.80,
        "Loop resampling did not reduce alias energy while preserving phase");

    jsd::audio::OnePole filter;
    const auto quiet=filter.coefficient(800.f,rate),open=filter.coefficient(12000.f,rate);
    require(quiet>.09f && quiet<.11f && open>.78f && open<.80f &&
        filter.process(1.f,quiet)==quiet && filter.process(1.f,quiet)>quiet,"Incorrect low-pass cutoff");
}

void mailbox() {
    AtomicVehicleState exchange;
    constexpr unsigned last=30000;
    std::thread producer([&] {
        for (unsigned i=1;i<=last;++i) {
            VehicleAudioSnapshot frame;
            frame.generation=i;
            for (auto& car:frame.cars) {
                car.rpm=float(i);
                car.tires[3].skid.right=float(i*2);
            }
            exchange.publish(frame);
        }
    });
    bool coherent=true;
    unsigned seen=0;
    while(seen<last) {
        VehicleAudioSnapshot frame;
        if (!exchange.consume(frame)) {
            std::this_thread::yield();
            continue;
        }
        coherent&=frame.generation>seen && frame.generation<=last;
        seen=frame.generation;
        for (const auto& car:frame.cars)
            coherent&=car.rpm==float(seen) && car.tires[3].skid.right==float(seen*2);
    }
    producer.join();
    require(coherent,"The callback observed a torn or stale vehicle snapshot");
}

void nitrousPressure() {
    // Silent motor loop isolates the gas jet, even on a profile with no
    // intake layer. Keep the throttle pinned when stopping the flow.
    const auto sample=[](float dose,bool cabin) {
        VehicleAudioAssets assets;
        EngineAudioProfile profile;
        profile.layers.push_back({constant(rate/4,0),4200.f});
        assets.engines.push_back(std::move(profile));
        VehicleAudio mixer(std::move(assets),VehicleAudioMode::Preview);
        VehicleAudioPhysics car;
        car.rpm=4200.f;
        car.idleRpm=780.f;
        car.engineGain=car.throttle=car.load=1.f;
        car.gear=3;
        const auto flow=[&](float value) {
            car.injection=value;
            mixer.updateVehicleAudio(1.f/60.f,{.vehicles=std::span(&car,1),.generation=1,.cabin=cabin});
        };
        flow(0.f);
        hear(mixer,rate/5);
        flow(dose);
        const float attack=rms(hear(mixer,rate/16));
        hear(mixer,rate/3);
        const float sustain=rms(hear(mixer,rate/8));
        flow(0.f);
        hear(mixer,rate/50);
        const float vent=rms(hear(mixer,rate/16));
        hear(mixer,rate);
        require(rms(hear(mixer,rate/16))<.00001f,"Nitrous continued after the line emptied");
        return std::array{attack,sustain,vent};
    };
    const auto [attack,sustain,vent]=sample(1.f,false);
    require(sustain>.025f && attack>1.10f*sustain,"Nitrous needs an audible onset and a sustained rush");
    require(vent>.10f*sustain && vent<sustain,"Nitrous line failed to vent after cutoff");
    const float half=sample(.5f,false)[1];
    require(half>.42f*sustain && half<.58f*sustain,"Nitrous gain ignored metered flow");
    const float inside=sample(1.f,true)[1];
    require(inside>.30f*sustain && inside<.85f*sustain,"Cabin did not attenuate the nitrous jet");
}

void meteredInjection() {
    // Listen to the same loop at a fixed load. Do not change throttle, RPM or
    // the turbo value when switching the nitrous valve.
    const auto sample=[](float flow,bool electric,float throttle) {
        VehicleAudioAssets assets;
        EngineAudioProfile profile;
        profile.layers.push_back({tone(rate/4,18),4200.f});
        profile.voicing.firingOrder=electric?0u:8u;
        profile.voicing.displacementLitres=electric?0.f:5.7f;
        profile.voicing.intake=electric?0.f:.085f;
        assets.engines.push_back(std::move(profile));
        VehicleAudio mixer(std::move(assets));
        VehicleAudioPhysics car;
        car.rpm=4200.f;
        car.idleRpm=780.f;
        car.engineGain=1.f;
        car.throttle=throttle;
        car.load=throttle;
        car.electric=electric;
        car.gear=3;
        car.injection=flow;
        mixer.updateVehicleAudio(1.f/60.f,{.vehicles=std::span(&car,1),.generation=1});
        hear(mixer,rate/5);
        auto result=hear(mixer,rate/6);
        for (const float v:result)
            require(std::isfinite(v) && std::abs(v)<.9551f,"Nitrous air exceeded the mix headroom");
        return result;
    };
    const auto baseline=sample(0.f,false,1.f);
    auto active=sample(1.f,false,1.f);
    for (std::size_t i=0;i<active.size();++i) active[i]-=baseline[i];
    require(rms(active)>.0001f,"Open nitrous valve did not change the loaded intake");
    require(sample(0.f,true,1.f)==sample(1.f,true,1.f),"Nitrous intake played on an electric motor");
    require(sample(0.f,false,0.f)==sample(1.f,false,0.f),"Nitrous intake played at a closed throttle");
}

void engineAndDistance() {
    VehicleAudioAssets sound;
    sound.engines.resize(1);
    sound.engines[0].layers={
        {tone(1009,7),1000.f},
        {tone(1777,33),3000.f,EngineTone::Coast},
        {tone(1777,113),3000.f,EngineTone::Pull},
        {tone(2053,33),5000.f}
    };
    VehicleAudio mixer(std::move(sound));
    std::array<VehicleAudioPhysics,2> cars{};
    auto& player=cars[0];
    player.rpm=3000.f;
    player.idleRpm=1000.f;
    player.engineGain=1.f;
    const auto cycles=[](std::span<const float> samples) {
        unsigned count=0;
        for (std::size_t i=2;i<samples.size();i+=2)
            count+=samples[i-2]<0.f && samples[i]>=0.f;
        return count;
    };
    VehicleAudioFrame frame{.vehicles=std::span(cars).first(1),.generation=1};
    mixer.updateVehicleAudio(1.f/60.f,frame);
    hear(mixer);
    const auto coast=hear(mixer);
    player.throttle=1.f;
    player.load=1.f;
    mixer.updateVehicleAudio(1.f/60.f,frame);
    hear(mixer);
    const auto pull=hear(mixer);
    require(rms(pull)>rms(coast)*2.f && cycles(pull)>cycles(coast)*3u,
        "The same RPM did not select distinct coast and full-load recordings");
    frame.cabin=true;
    mixer.updateVehicleAudio(1.f/60.f,frame);
    hear(mixer);
    require(rms(hear(mixer))<rms(pull)*.86f,"Cockpit playback did not damp the exterior recording");
    frame.cabin=false;
    player.shift=1.f;
    mixer.updateVehicleAudio(1.f/60.f,frame);
    hear(mixer);
    require(rms(hear(mixer))<rms(pull)*.56f,"Shifting did not cut the load sound");
    player.shift=0.f;

    player.rpm=1000.f;
    mixer.updateVehicleAudio(1.f/60.f,frame);
    hear(mixer);
    const auto idle=hear(mixer,12000);
    require(std::abs(int(cycles(idle))-83)<2,"Engine did not play the idle loop at its reference RPM");
    player.rpm=1250.f;
    mixer.updateVehicleAudio(1.f/60.f,frame);
    hear(mixer);
    require(std::abs(int(cycles(hear(mixer,12000)))-104)<2,"Engine voice pitch did not follow the RPM ratio");

    VehicleAudioAssets levels;
    levels.engines.resize(1);
    levels.engines[0].layers={
        {constant(311,16000),1000.f},
        {constant(421,16000),3000.f},
        {constant(517,0),5000.f}
    };
    levels.engines[0].lift={constant(3079,26000),3000.f};
    VehicleAudio equalPower(std::move(levels));
    player.idleRpm=1000.f;
    player.rpm=1000.f;
    frame.generation=2;
    equalPower.updateVehicleAudio(1.f/60.f,frame);
    hear(equalPower);
    const float one=rms(hear(equalPower));
    player.rpm=std::sqrt(3000000.f);
    equalPower.updateVehicleAudio(1.f/60.f,frame);
    hear(equalPower,24000);
    require(std::abs(rms(hear(equalPower))/one-1.f)<.10f,"Correlated RPM recordings produced a gain swell");

    cars[1]=player;
    player.engineGain=0.f;
    cars[1].position={64.f,0,0};
    frame.vehicles=cars;
    cars[1].rpm=1000.f;
    equalPower.updateVehicleAudio(1.f/60.f,frame);
    hear(equalPower);
    const auto farIdle=hear(equalPower);
    const auto farRms=[&](float rpm) {
        cars[1].rpm=rpm;
        equalPower.updateVehicleAudio(1.f/60.f,frame);
        hear(equalPower,16000);
        return rms(hear(equalPower),1);
    };
    const float lower=farRms(3980.f),upper=farRms(4020.f);
    cars[1].rpm=5000.f;
    equalPower.updateVehicleAudio(1.f/60.f,frame);
    hear(equalPower);
    const auto farRedline=hear(equalPower);
    require(rms(farIdle,1)>.006f && rms(farRedline,1)<.0002f && rms(farIdle,0)<.0002f &&
        lower>.003f && upper>.003f && std::abs(upper/lower-1.f)<.08f,
        "A distant engine did not crossfade smoothly with spatial panning");
    cars[1].position={160.f,0,0};
    equalPower.updateVehicleAudio(1.f/60.f,frame);
    hear(equalPower);
    require(rms(hear(equalPower),1)<.0001f,"Out-of-range AI still played");

    frame.vehicles=std::span(cars).first(1);
    player.rpm=3000.f;
    player.engineGain=1.f;
    equalPower.updateVehicleAudio(1.f/60.f,frame);
    hear(equalPower);
    player.throttle=0.f;
    player.load=0.f;
    equalPower.updateVehicleAudio(1.f/60.f,frame);
    const auto release=hear(equalPower,6000);
    require(release[2*900]>release[2*3900]+.13f,
        "Lifting the throttle did not play the recorded exhaust transient");
    equalPower.updateVehicleAudio(1.f/60.f,frame);
    const auto held=hear(equalPower,6000);
    require(std::abs(held[2*900]-held.back())<.005f,"The lift transient repeated with the throttle held closed");
}

void shiftingAndPedalRelease() {
    VehicleAudioAssets assets;
    assets.engines.resize(1);
    assets.engines[0].layers.push_back({tone(rate/4u,25u),3000.f});
    VehicleAudio bare(assets);
    assets.engines[0].lift={constant(rate/10u,21000),3000.f};
    VehicleAudio recorded(std::move(assets));
    VehicleAudioPhysics car;
    car.rpm=3000.f;
    car.idleRpm=850.f;
    car.throttle=.98f;
    car.load=.93f;
    car.engineGain=1.f;
    car.gear=3;
    VehicleAudioFrame frame{.vehicles=std::span(&car,1),.generation=1};
    const auto difference=[&] {
        bare.updateVehicleAudio(1.f/60.f,frame);
        recorded.updateVehicleAudio(1.f/60.f,frame);
        auto onlyRelease=hear(recorded,rate/12u);
        const auto dry=hear(bare,rate/12u);
        for (std::size_t i=0;i<dry.size();++i) onlyRelease[i]-=dry[i];
        return rms(onlyRelease);
    };
    require(difference()<.0001f,"An accelerating engine played a pedal release");
    ++car.gear;
    car.shift=1.f;
    car.load=.12f;
    require(difference()<.0001f,"A gear change with the accelerator held triggered a pedal release");
    car.shift=0.f;
    car.throttle=0.f;
    car.load=-.12f;
    require(difference()>.05f,"A deliberate pedal lift lost its recorded exhaust transient");
}

void displacementBass() {
    auto recording=tone(rate/4,25); // 100 Hz exhaust and 1 kHz upper harmonics.
    const auto harmonics=tone(rate/4,250);
    for (std::size_t i=0;i<recording.samples.size();++i)
        recording.samples[i]=std::int16_t((int(recording.samples[i])+int(harmonics.samples[i]))/2);
    const auto render=[&](float litres,float rpm,float load,bool electric=false) {
        VehicleAudioAssets assets;
        EngineAudioProfile profile;
        profile.layers.push_back({recording,3000.f});
        profile.voicing.displacementLitres=litres;
        assets.engines.push_back(std::move(profile));
        VehicleAudio mixer(std::move(assets));
        VehicleAudioPhysics car;
        car.rpm=rpm;
        car.idleRpm=750.f;
        car.throttle=load;
        car.load=load;
        car.engineGain=1.f;
        car.electric=electric;
        mixer.updateVehicleAudio(1.f/60.f,{.vehicles=std::span(&car,1),.generation=1});
        hear(mixer,rate/4);
        const auto pcm=hear(mixer,rate/4);
        const auto bass=amplitudeAt(pcm,rpm/30.f);
        const auto treble=amplitudeAt(pcm,rpm/3.f);
        for (const float sample:pcm)
            require(std::isfinite(sample) && std::abs(sample)<.9551f,"Engine bass exceeded output headroom");
        return bass/treble;
    };
    const auto compact=render(1.6f,3000.f,1.f);
    const auto midsize=render(3.8f,3000.f,1.f);
    const auto v8=render(6.2f,3000.f,1.f);
    const auto w16=render(8.f,3000.f,1.f);
    require(compact<midsize && midsize<v8 && v8<w16 && w16>compact*1.35,
        "Matched engine recordings did not gain bass in proportion to displacement");
    const auto coastChange=render(8.f,3000.f,0.f)/render(0.f,3000.f,0.f);
    const auto loadChange=w16/render(0.f,3000.f,1.f);
    const auto highRevChange=render(8.f,6000.f,1.f)/render(0.f,6000.f,1.f);
    require(loadChange>coastChange && loadChange>highRevChange,
        "Displacement bass did not follow load and move with engine speed");
    require(render(8.f,3000.f,1.f,true)==render(0.f,3000.f,1.f,true),
        "Displacement bass affected the electric drivetrain");
}

void idleAndEngineBraking() {
    const auto recording=tone(rate/2u,24u); // Eight combustion pulses at 720 RPM.
    const auto render=[&](float rpm,float load,int gear,float pulse,bool electric=false) {
        VehicleAudioAssets assets;
        EngineAudioProfile profile;
        profile.layers.push_back({recording,720.f});
        profile.voicing.idlePulse=pulse;
        assets.engines.push_back(std::move(profile));
        VehicleAudio mixer(std::move(assets));
        VehicleAudioPhysics car;
        car.rpm=rpm;
        car.idleRpm=720.f;
        car.gear=gear;
        car.load=load;
        car.throttle=std::max(0.f,load);
        car.engineGain=1.f;
        car.electric=electric;
        mixer.updateVehicleAudio(1.f/60.f,{.vehicles=std::span(&car,1),.generation=1});
        hear(mixer,rate/2u);
        return hear(mixer,rate);
    };
    const auto idle=render(720.f,0.f,0,0.f);
    const auto lope=render(720.f,0.f,0,.43f);
    require(amplitudeAt(lope,54.f)>amplitudeAt(lope,48.f)*.12 &&
        amplitudeAt(idle,54.f)<amplitudeAt(idle,48.f)*.003,
        "The Boss-style idle pulse did not modulate the recorded engine at crank cadence");
    const auto coast=render(3000.f,-.08f,0,.43f);
    const auto engineBrake=render(3000.f,-.08f,3,.43f);
    const auto pull=render(3000.f,1.f,3,.43f);
    require(rms(idle)>rms(coast)*1.75f && rms(engineBrake)>rms(coast)*1.38f && rms(engineBrake)<rms(pull),
        "Idle and realistic engine braking lost presence beneath the loaded engine");
    require(engineBrake==render(3000.f,-.08f,3,0.f) &&
        render(720.f,0.f,0,.43f,true)==render(720.f,0.f,0,0.f,true),
        "The idle pulse affected driving speed or an electric motor");
    for (const auto& mix:{std::span(lope),std::span(engineBrake)})
        require(std::ranges::all_of(mix,[](float sample) {
            return std::isfinite(sample) && std::abs(sample)<.86f;
        }),"The off-throttle recording consumed the mix headroom");
}

void neutralExhaustVoicing() {
    auto recording=tone(rate/2u,24u);
    const auto mechanical=tone(rate/2u,1550u);
    for (std::size_t sample=0;sample<recording.samples.size();++sample)
        recording.samples[sample]=std::int16_t((int(recording.samples[sample])+int(mechanical.samples[sample]))/2);
    const auto render=[&](EngineVoicing voicing,int gear,float speed,float rpm) {
        VehicleAudioAssets assets;
        EngineAudioProfile profile;
        profile.layers.push_back({recording,720.f});
        profile.voicing=voicing;
        assets.engines.push_back(std::move(profile));
        VehicleAudio mixer(std::move(assets),VehicleAudioMode::Preview);
        VehicleAudioPhysics car;
        car.rpm=rpm;
        car.idleRpm=720.f;
        car.gear=gear;
        car.velocity={0,0,speed};
        car.engineGain=1.f;
        VehicleAudioFrame frame{.vehicles=std::span(&car,1),.generation=1};
        mixer.updateVehicleAudio(1.f/60.f,frame);
        hear(mixer,rate/2u);
        auto idle=hear(mixer,rate);
        car.gear=car.gear==0?1:0;
        mixer.updateVehicleAudio(1.f/60.f,frame);
        const auto transition=hear(mixer,rate/4u);
        float prior=idle[idle.size()-2u];
        for (std::size_t sample=0;sample<transition.size();sample+=2u) {
            const auto next=transition[sample];
            require(std::isfinite(next) && std::abs(next)<.86f && std::abs(next-prior)<.17f,
                "Neutral engagement introduced clipping or a sample discontinuity");
            prior=next;
        }
        return idle;
    };
    const EngineVoicing compact{.displacementLitres=1.6f,.firingOrder=4u};
    const EngineVoicing muscle{.displacementLitres=6.2f,.firingOrder=8u,.layout=ExhaustLayout::CrossPlane};
    const auto driving=render(muscle,1,0.f,720.f);
    const auto neutral=render(muscle,0,0.f,720.f);
    const auto rolling=render(muscle,0,4.f,720.f);
    const auto lightIdle=render(compact,0,0.f,720.f);
    require(amplitudeAt(neutral,3100.f)<amplitudeAt(driving,3100.f)*.60 &&
        amplitudeAt(neutral,48.f)>.95*amplitudeAt(driving,48.f),
        "Stationary neutral did not suppress mechanical fizz while retaining the firing pulse");
    require(rolling==driving && render(muscle,0,0.f,2500.f)==render(muscle,0,4.f,2500.f),
        "Stationary neutral voicing leaked into rolling or elevated RPM");
    require(amplitudeAt(neutral,48.f)>amplitudeAt(lightIdle,48.f)*1.12 &&
        amplitudeAt(neutral,3100.f)<amplitudeAt(lightIdle,3100.f)*.80,
        "Stationary neutral voicing ignored cylinder displacement and exhaust layout");
}

void singleRecordedNeutral() {
    const auto render=[](EngineVoicing voicing,bool electric,int gear,float speed,float throttle,bool recording=true) {
        VehicleAudioAssets assets;
        EngineAudioProfile profile;
        profile.layers.push_back({tone(rate,320u),720.f});
        if (recording) profile.neutral={tone(rate,120u),720.f};
        profile.voicing=voicing;
        assets.engines.push_back(std::move(profile));
        VehicleAudio mixer(std::move(assets),VehicleAudioMode::Preview);
        VehicleAudioPhysics car;
        car.rpm=car.idleRpm=720.f;
        car.gear=gear;
        car.velocity={0,0,speed};
        car.throttle=throttle;
        car.engineGain=1.f;
        car.electric=electric;
        VehicleAudioFrame frame{.vehicles=std::span(&car,1),.generation=1};
        mixer.updateVehicleAudio(1.f/60.f,frame);
        hear(mixer,rate/2u);
        auto stable=hear(mixer,rate*2u);
        if (!electric && gear==0 && speed==0.f && throttle==0.f) {
            car.throttle=.6f;
            mixer.updateVehicleAudio(1.f/60.f,frame);
            const auto running=hear(mixer,rate/2u);
            float previous=stable[stable.size()-2u];
            for (std::size_t sample=0;sample<running.size();sample+=2u) {
                const float next=running[sample];
                require(std::isfinite(next) && std::abs(next)<.86f && std::abs(next-previous)<.08f,
                    "Throttle handoff introduced an idle recording discontinuity");
                previous=next;
            }
            require(amplitudeAt(std::span(running).last(rate/2u),320.f)>.15 &&
                amplitudeAt(std::span(running).last(rate/2u),120.f)<.01,
                "The running take failed to replace the dedicated idle recording");
        }
        return stable;
    };
    const EngineVoicing muscle{.displacementLitres=6.2f,.body=1.8f,.firingOrder=8u,.idlePulse=.43f,
        .layout=ExhaustLayout::CrossPlane};
    const EngineVoicing compact{.displacementLitres=1.6f,.body=.53f,.firingOrder=4u};
    const auto idle=render(muscle,false,0,0.f,0.f);
    require(amplitudeAt(idle,120.f)>.15 && amplitudeAt(idle,320.f)<.002 && amplitudeAt(idle,48.f)<.002,
        "Stationary neutral mixed driven layers or synthesized firing into the recorded take");
    require(idle==render(compact,false,0,0.f,0.f),"Engine synthesis altered the stationary recorded idle");
    constexpr std::array relatives{
        std::tuple{false,1,0.f,0.f},std::tuple{false,0,3.f,0.f},
        std::tuple{false,0,0.f,.5f},std::tuple{true,0,0.f,0.f}
    };
    for (const auto& [electric,gear,speed,throttle]:relatives) {
        const auto audio=render(muscle,electric,gear,speed,throttle);
        require(audio==render(muscle,electric,gear,speed,throttle,false),
            "The dedicated idle recording played under power, in gear, in motion, or on an electric motor");
    }
}

void continuousCombustion() {
    const auto render=[&](unsigned cylinders,ExhaustLayout layout,bool recordings) {
        VehicleAudioAssets assets;
        EngineAudioProfile profile;
        profile.voicing.firingOrder=cylinders;
        profile.voicing.layout=layout;
        if (recordings) {
            auto take=tone(rate/2u,24u);
            // A quiet section long enough to outlast every interpolation and gain ramp.
            std::fill_n(take.samples.begin(),rate/4u,std::int16_t(0));
            profile.layers.push_back({std::move(take),720.f});
            profile.layers.push_back({tone(rate/2u,60u),1800.f,EngineTone::Pull});
            profile.layers.push_back({tone(rate/2u,60u),1800.f,EngineTone::Coast});
        }
        assets.engines.push_back(std::move(profile));
        VehicleAudio mixer(std::move(assets));
        VehicleAudioPhysics car;
        car.rpm=car.idleRpm=720.f;
        car.engineGain=1.f;
        VehicleAudioFrame frame{.vehicles=std::span(&car,1),.generation=1};
        mixer.updateVehicleAudio(1.f/60.f,frame);
        hear(mixer,rate/2u);
        auto idle=hear(mixer,rate);
        if (recordings) {
            // Exercise the passage through idle, pull and coast during repeated shifts.
            for (unsigned segment=0;segment<120u;++segment) {
                car.rpm=720.f+18.f*float(segment%60u);
                car.throttle=(segment%60u)<34u?.90f:0.f;
                car.load=car.throttle>.1f?.65f:-.10f;
                car.shift=(segment%60u)>=34u && (segment%60u)<43u?1.f:0.f;
                mixer.updateVehicleAudio(1.f/60.f,frame);
                auto next=hear(mixer,rate/60u);
                idle.insert(idle.end(),next.begin(),next.end());
            }
        }
        return idle;
    };

    const auto muscle=render(8u,ExhaustLayout::CrossPlane,false);
    const auto compact=render(4u,ExhaustLayout::Inline,false);
    require(rms(muscle)>.044f && rms(compact)>.044f &&
        amplitudeAt(muscle,48.f)>amplitudeAt(compact,48.f)*1.8 &&
        amplitudeAt(compact,24.f)>amplitudeAt(muscle,24.f)*1.8,
        "Missing recordings did not retain the car's low-speed firing character");

    const auto transition=render(8u,ExhaustLayout::CrossPlane,true);
    constexpr auto window=rate/20u*2u;
    for (std::size_t offset=0;offset+window<=transition.size();offset+=window/2u)
        require(rms(std::span(transition).subspan(offset,window))>.014f,
            "An active engine left an acoustic gap at idle or during a load handoff");
}

void modelEngineSynthesis() {
    // All models share a mixer, so this also tests voice changes between
    // adjacent slots that may share their geometry calibration family.
    VehicleAudioAssets assets;
    assets.engines.resize(carModelCount);
    for (const auto model:playableCars) {
        auto& profile=assets.engines[unsigned(model)];
        profile=loadCarEngineAudioProfile({},model);
        const auto& spec=carSpec(model);
        require(profile.synth.active && profile.layers.empty() && profile.lift.pcm.samples.empty() &&
            profile.neutral.pcm.samples.empty(),"A generated voice depends on an engine recording");
        require(profile.synth.electric==spec.electric,"Motor type did not reach the mixer");
        if (spec.stats) {
            require(profile.synth.rotary==(spec.stats->layout=="Wankel"),"Rotary firing model mismatch");
            require(std::abs(profile.voicing.displacementLitres*1000.f-float(spec.stats->displacementCc))<.01f,
                "The voice uses another model's displacement");
            require(profile.synth.turboBar==spec.stats->turboBoostBar,"Turbo pressure did not reach the mixer");
            if (!spec.electric && !spec.stats->exhaustLayout.empty()) {
                const auto& synth=profile.synth;
                require(synth.pipeLengthMm==spec.stats->pipeLengthMm &&
                        synth.pipeDiameterMm==spec.stats->pipeDiameterMm &&
                        synth.headerSpreadMm==spec.stats->headerSpreadMm &&
                        synth.muffling==spec.stats->muffling && synth.overrun==spec.stats->overrun,
                        "The mixer ignored a model exhaust property");
            }
        }
    }
    VehicleAudio mixer(std::move(assets),VehicleAudioMode::Preview);
    VehicleAudioPhysics car;
    car.engineGain=1.f;
    VehicleAudioFrame frame{.vehicles=std::span(&car,1),.generation=1};
    for (const auto model:playableCars) {
        const auto& spec=carSpec(model);
        car.profile=unsigned(model);
        car.idleRpm=spec.idle;
        car.electric=spec.electric;
        car.throttle=car.load=.84f;
        const int pulses=spec.electric?8:spec.stats && spec.stats->layout=="Wankel"?
            2*spec.stats->rotors:spec.cylinders;
        require(pulses>0,"An engine has no firing events or electrical orders");
        for (auto revs:{1800.f,3000.f}) {
            car.rpm=revs;
            mixer.updateVehicleAudio(1.f/60.f,frame);
            hear(mixer,rate/3u);
            const auto steady=hear(mixer,rate/5u);
            const float hz=revs*float(pulses)/120.f;
            require(amplitudeAt(steady,hz)>.033 && rms(steady)>.026f,
                "Generated engine frequency did not follow RPM and firing count");
            require(std::ranges::all_of(steady,[](float x){ return std::isfinite(x) && std::abs(x)<=1.f; }),
                "Generated engine output is non-finite or clipped");
        }
        car.throttle=car.load=0.f;
        car.rpm=spec.idle;
        mixer.updateVehicleAudio(1.f/60.f,frame);
        hear(mixer,rate/3u);
        const auto idle=hear(mixer,rate/8u);
        require(spec.electric?rms(idle)<.001f:rms(idle)>.01f,"Wrong stationary engine behavior");
    }
}

void exhaustProfile() {
    // Change only the exhaust while holding the crank and mixer inputs fixed.
    const auto render=[](PipeLayout pipes,float length,float damping) {
        VehicleAudioAssets assets;
        auto& profile=assets.engines.emplace_back();
        auto& synth=profile.synth;
        synth.active=true;
        synth.idle=780.f;
        synth.redline=7000.f;
        synth.pipeLengthMm=length;
        synth.pipes=pipes;
        synth.muffling=damping;
        profile.voicing.firingOrder=8;
        profile.voicing.layout=ExhaustLayout::CrossPlane;
        profile.voicing.displacementLitres=5.f;
        VehicleAudio mixer(std::move(assets),VehicleAudioMode::Preview);
        VehicleAudioPhysics car;
        car.rpm=2400.f;
        car.idleRpm=780.f;
        car.throttle=car.load=.8f;
        car.engineGain=1.f;
        mixer.updateVehicleAudio(1.f/60.f,{.vehicles=std::span(&car,1),.generation=1});
        hear(mixer,rate/3);
        return hear(mixer,rate/4);
    };
    const auto stock=render(PipeLayout::Single,2700.f,.65f);
    const auto change=[&](std::vector<float> other) {
        const float scale=rms(other)/rms(stock);
        for (std::size_t i=0;i<other.size();++i) other[i]-=stock[i]*scale;
        return rms(other);
    };
    require(change(render(PipeLayout::Single,1300.f,.65f))>.01f &&
            change(render(PipeLayout::Dual,2700.f,.65f))>.01f &&
            change(render(PipeLayout::Single,2700.f,.10f))>.01f,
            "Exhaust length, bank routing or silencing only changed volume");
    // Three 720-degree cycles at 2400 RPM. A table loop would be identical.
    double variation=0.;
    constexpr unsigned offset=2u*rate*3u/20u;
    for (unsigned i=offset;i<stock.size();i+=2)
        variation+=std::abs(stock[i]-stock[i-offset]);
    require(variation>20.,"Consecutive combustion cycles repeat exactly");
}

void engineDamage() {
    // Use fixed profiles so that replacing the playable fleet cannot remove
    // EV, rotary or combustion coverage from this regression check.
    for (unsigned kind=0;kind<3;++kind) {
        const bool electric=kind==2;
        VehicleAudioAssets assets;
        auto& engine=assets.engines.emplace_back();
        engine.synth.active=true;
        engine.synth.electric=electric;
        engine.synth.rotary=kind==1;
        engine.synth.redline=7500.f;
        engine.synth.idle=electric?0.f:800.f;
        engine.voicing.firingOrder=electric?0u:kind?4u:8u;
        engine.voicing.displacementLitres=electric?0.f:kind?1.3f:5.f;
        engine.voicing.layout=kind?ExhaustLayout::Inline:ExhaustLayout::CrossPlane;
        VehicleAudio reference(assets,VehicleAudioMode::Preview);
        VehicleAudio affected(std::move(assets),VehicleAudioMode::Preview);
        VehicleAudioPhysics car;
        car.electric=electric;
        car.rpm=3000.f;
        car.idleRpm=electric?0.f:800.f;
        car.throttle=car.load=.85f;
        car.engineGain=1.f;
        VehicleAudioFrame frame{.vehicles=std::span(&car,1),.generation=1};
        reference.updateVehicleAudio(1.f/60.f,frame);
        float prior=1.f;
        for (const float damage:{0.f,.45f,.85f,0.f}) {
            car.damage=damage;
            affected.updateVehicleAudio(1.f/60.f,frame);
            hear(reference,rate/2);
            hear(affected,rate/2);
            const auto normal=hear(reference,rate/3);
            auto actual=hear(affected,rate/3);
            require(std::ranges::all_of(actual,[](float x) {
                return std::isfinite(x) && std::abs(x)<.9551f;
            }),"Engine damage exceeded output headroom");
            const float ratio=rms(actual)/rms(normal);
            // Remove the loudness difference to test the change in timbre.
            for (std::size_t i=0;i<actual.size();++i) actual[i]-=normal[i]*ratio;
            if (damage>0.f) {
                require(ratio<prior-.04f && ratio>.12f,"Engine loss did not track damage");
                require(rms(actual)>.003f,"Damaged engine only changed volume");
            } else {
                require(std::abs(1.f-ratio)<.001f && rms(actual)<.0001f,
                    "An undamaged or repaired engine retained an audible fault");
            }
            prior=ratio;
        }
        car.damage=1.f;
        car.engineGain=0.f;
        affected.updateVehicleAudio(1.f/60.f,frame);
        hear(affected,rate/2);
        require(rms(hear(affected))<.0001f,"A disabled engine kept making mechanical noise");
    }
}

void virtualEngineAndRoad() {
    VehicleAudioAssets sound;
    sound.engines.resize(1);
    sound.engines[0].layers.push_back({tone(3888,89),3000.f});
    VehicleAudio audible(sound),virtualized(std::move(sound));
    VehicleAudioPhysics car;
    car.rpm=3000.f;
    car.engineGain=1.f;
    VehicleAudioFrame frame{.vehicles=std::span(&car,1),.generation=1};
    audible.updateVehicleAudio(1.f/60.f,frame);
    car.engineGain=0.f;
    virtualized.updateVehicleAudio(1.f/60.f,frame);
    hear(audible,22079);
    require(rms(hear(virtualized,22079))==0.f,"Muted engine played while out of range");
    car.engineGain=1.f;
    virtualized.updateVehicleAudio(1.f/60.f,frame);
    hear(audible,19000);
    hear(virtualized,19000);
    auto phaseError=hear(audible);
    const auto reentered=hear(virtualized);
    for (std::size_t i=0;i<phaseError.size();++i) phaseError[i]-=reentered[i];
    require(rms(reentered)>.04f && rms(phaseError)<.0001f,"A virtual engine restarted its recording when it became audible");

    car.electric=true;
    car.load=0.f;
    const auto steady=[&] {
        audible.updateVehicleAudio(1.f/60.f,frame);
        hear(audible,20000);
        return rms(hear(audible));
    };
    const float freewheel=steady();
    car.load=-.9f;
    require(steady()>freewheel*1.7f,"Electric regen did not change drivetrain sound");

    car.engineGain=0.f;
    for (auto& tire:car.tires) {
        tire.rollingSpeed=45.f;
        tire.roughness=.8f;
        tire.contactLoad=1.f;
    }
    const float dry=steady();
    for (auto& tire:car.tires) tire.waterDepth=.005f;
    const float wet=steady();
    for (auto& tire:car.tires) {
        tire.waterDepth=0.f;
        tire.loose=1.f;
    }
    const float loose=steady();
    frame.cabin=true;
    const float cabin=steady();
    for (auto& tire:car.tires) tire.contactLoad=0.f;
    const float airborne=steady();
    require(dry>.018f && wet>dry*1.14f && loose>dry*1.10f && cabin<loose*.64f && airborne<.0004f,
        "Rolling audio did not follow contact, wet pavement, gravel and cockpit attenuation");
}

void trafficRoadAudio() {
    VehicleAudioAssets assets;
    assets.effects[unsigned(VehicleEffect::Rolling)]=tone(rate,320u);
    assets.effects[unsigned(VehicleEffect::Gravel)]=tone(rate,950u);
    assets.effects[unsigned(VehicleEffect::Spray)]=tone(rate,2400u);
    VehicleAudio mixer(std::move(assets));
    std::array<VehicleAudioPhysics,2> cars{};
    auto& traffic=cars[1];
    traffic.ambientTraffic=true;
    traffic.identity=20u;
    VehicleAudioFrame frame{.vehicles=cars,.generation=1};
    const auto capture=[&](float speed,float water,float distance,float load=1.f,float loose=0.f,
                            bool cabin=false,float radialSpeed=0.f) {
        traffic.position={distance,0.f,0.f};
        traffic.velocity={radialSpeed,0.f,0.f};
        frame.cabin=cabin;
        for (auto& tire:traffic.tires) {
            tire.position=traffic.position;
            tire.rollingSpeed=speed;
            tire.contactLoad=load;
            tire.roughness=.22f;
            tire.loose=loose;
            tire.waterDepth=water;
        }
        mixer.updateVehicleAudio(1.f/60.f,frame);
        hear(mixer,rate/2u);
        return hear(mixer,rate/2u);
    };
    const auto dry=capture(14.f,0.f,6.f);
    const auto damp=capture(14.f,.00022f,6.f);
    const auto rain=capture(14.f,.00172f,6.f);
    // Measure the independent spray recording without background rain in the mix.
    const auto hiss=[](std::span<const float> samples) {
        double energy=0.;
        for (std::size_t i=3;i<samples.size();i+=2) {
            const double change=double(samples[i])-samples[i-2];
            energy+=change*change;
        }
        return std::sqrt(energy/double(samples.size()/2u));
    };
    require(rms(dry,1)>.020f && rms(dry,0)<.0001f && rms(rain,1)>rms(dry,1)*1.45f &&
        hiss(damp)>hiss(dry)*3. && hiss(rain)>hiss(damp)*1.5,
        "Traffic lost the speed-dependent contrast between dry, drying, and rain-covered streets");
    require(rms(capture(1.5f,.00172f,6.f),1)<.001f && rms(capture(14.f,.00172f,6.f,0.f),1)<.0001f &&
        rms(capture(14.f,.00172f,6.f,1.f,0.f,true),1)<rms(rain,1)*.65f &&
        hiss(capture(14.f,.00172f,6.f,1.f,1.f))<hiss(rain)*.75,
        "Traffic sprayed at rest or without contact, or ignored road material and cabin filtering");

    const float near=rms(capture(32.f,.00172f,8.f),1),far=rms(capture(32.f,.00172f,68.f),1);
    require(far>.001f && far<near*.085f && rms(capture(32.f,.00172f,trafficRoadAudioRange+2.f),1)<.0001f,
        "Traffic rolling noise lost its sustained low-level distance fade");
    const auto rising=capture(32.f,0.f,14.f,1.f,0.f,false,-32.f);
    const auto falling=capture(32.f,0.f,14.f,1.f,0.f,false,32.f);
    const auto crossings=[](std::span<const float> samples) {
        unsigned count=0;
        for (std::size_t i=3;i<samples.size();i+=2)
            count+=samples[i-2]<0.f && samples[i]>=0.f;
        return count;
    };
    require(float(crossings(rising))>float(crossings(falling))*1.16f,
        "Traffic rolling sound did not change pitch through a flyby");
}

void tiresScrapesAndHits() {
    VehicleAudioAssets sound;
    sound.effects[unsigned(VehicleEffect::Skid)]=tone(997,11);
    sound.effects[unsigned(VehicleEffect::Brake)]=constant(409,14200);
    sound.effects[unsigned(VehicleEffect::Scrape)]=constant(1277,15000);
    sound.effects[unsigned(VehicleEffect::Light)]=constant(3079,16000);
    sound.effects[unsigned(VehicleEffect::Medium)]=constant(4019,-16000);
    sound.effects[unsigned(VehicleEffect::Heavy)]=constant(4967,23000);
    VehicleAudio mixer(std::move(sound));
    VehicleAudioPhysics car;
    VehicleAudioFrame frame{.vehicles=std::span(&car,1),.generation=1};
    car.tires[0].slip=.15f;
    mixer.updateVehicleAudio(1.f/60.f,frame);
    require(rms(hear(mixer))==0.f,"Skid sound played below its slip threshold");
    car.tires[0].slip=.85f;
    mixer.updateVehicleAudio(1.f/60.f,frame);
    hear(mixer);
    require(rms(hear(mixer))>.045f,"Tire slip did not drive skid gain");
    car.tires[0].slip=0.f;
    car.tires[1].brakingForce=.8f;
    mixer.updateVehicleAudio(1.f/60.f,frame);
    hear(mixer);
    require(rms(hear(mixer))>.023f,"Brake force did not drive the rumble loop");
    car.tires[1].brakingForce=0.f;
    car.scrapeSpeed=18.f;
    mixer.updateVehicleAudio(1.f/60.f,frame);
    hear(mixer);
    const float scraping=rms(hear(mixer));
    car.scrapeSpeed=0.f;
    mixer.updateVehicleAudio(1.f/60.f,frame);
    const auto release=hear(mixer,3000);
    require(scraping>.10f && std::abs(release[0]-scraping)<.001f && std::abs(release[2400]-scraping*.5f)<.001f &&
        release[4800]==0.f,"Scrape did not fade continuously over 50 ms");

    for (const auto& [impulse,sign,frames]:std::array{
        std::tuple{220.f,1.f,3079u},std::tuple{2200.f,-1.f,4019u},std::tuple{7100.f,1.f,4967u}}) {
        const ImpactAudioPhysics hit{{8.f,0,0},impulse};
        frame.impacts=std::span(&hit,1);
        mixer.updateVehicleAudio(1.f/60.f,frame);
        frame.impacts={};
        mixer.updateVehicleAudio(1.f/60.f,frame);
        const auto shot=hear(mixer,6000);
        require(shot[2*720+1]*sign>.035f && rms(shot,0)<.0001f,"Incorrect impact tier or 3D pan");
        unsigned length=0;
        for (unsigned i=0;i<shot.size()/2;++i) if (std::abs(shot[i*2+1])>.0005f) length=i;
        require(length>unsigned(float(frames)/1.05f)-10 && length<unsigned(float(frames)/.95f)+3,
            "Impact did not play as a one-shot in its pitch band");
        require(rms(hear(mixer))==0.f,"Impact retriggered from a continuous snapshot");
    }
}

void wallContactAudio() {
    // Omit all PCM recordings. Only the contact-driven layer should sound.
    const auto render=[](float speed,float load,float metal,bool wet=false,bool cabin=false,unsigned hz=rate) {
        VehicleAudio mixer({},VehicleAudioMode::Preview);
        mixer.setSampleRate(hz);
        VehicleAudioFrame frame{};
        frame.cabin=cabin;
        frame.wall={{-4,0,0},speed,load,metal,wet?1.f:0.f};
        mixer.updateVehicleAudio(1.f/60.f,frame);
        return hear(mixer,hz/2u);
    };
    const auto roughness=[](std::span<const float> audio) {
        double energy=0.;
        for (std::size_t i=2;i<audio.size();i+=2) {
            const double delta=audio[i]-audio[i-2];
            energy+=delta*delta;
        }
        return std::sqrt(energy/double(audio.size()/2));
    };
    const auto hard=render(31.f,.8f,.2f);
    require(rms(hard)>.03f && rms(hard,1)==0.f,"Wall grind ignored the contact position");
    require(rms(render(.3f,1.f,.5f))==0.f && rms(render(44.f,0.f,.5f))==0.f,
        "A stopped vehicle or unloaded wall contact produced friction audio");
    require(rms(hard)>rms(render(5.f,.8f,.2f))*1.4f &&
        rms(hard)>rms(render(31.f,.09f,.2f))*1.4f,
        "Tangential speed and wall pressure did not drive scrape energy");
    require(roughness(hard)>roughness(render(31.f,.8f,.2f,true))*1.3 &&
        roughness(hard)>roughness(render(31.f,.8f,.2f,false,true))*1.5 &&
        roughness(render(31.f,.8f,.54f))>roughness(hard)*1.04,
        "Wetness, cabin filtering or the barrier material did not shape wall sound");
    for (auto hz:{8000u,44100u,96000u,192000u}) {
        const auto rendered=render(37.f,.95f,.54f,false,false,hz);
        const float gain=rms(rendered);
        require(std::isfinite(gain) && gain>.035f && gain<.24f,"Wall resonance is unstable at this device rate");
    }

    VehicleAudio mixer({},VehicleAudioMode::Preview);
    VehicleAudioFrame frame{};
    frame.wall={{-4,0,0},27.f,.67f,.54f};
    mixer.updateVehicleAudio(1.f/60.f,frame);
    hear(mixer,6000);
    const auto first=hear(mixer,rate);
    const auto second=hear(mixer,rate);
    double correlation=0.;
    for (unsigned i=0;i<rate;++i) correlation+=first[2*i]*second[2*i];
    require(std::abs(correlation)<.15*rms(first)*rms(second)*rate,"A sustained slide replayed the same noise");
    frame.wall={};
    mixer.updateVehicleAudio(1.f/60.f,frame);
    const auto release=hear(mixer,rate/4u);
    require(rms(std::span(release).first(1200))>.005f && rms(std::span(release).last(2400))==0.f,
        "A wall scrape cut off abruptly or leaked after separation");

    const ImpactAudioPhysics strike{{4,0,0},4900.f,.54f};
    frame.impacts=std::span(&strike,1);
    mixer.updateVehicleAudio(1.f/60.f,frame);
    frame.impacts={};
    mixer.updateVehicleAudio(1.f/60.f,frame);
    const auto crack=hear(mixer,rate/2u);
    require(rms(std::span(crack).first(3600),1)>.03f && rms(crack)==0.f &&
        rms(std::span(crack).last(4800),1)==0.f,"The wall strike lost its position or played continuously");
}

void physicsContacts() {
    jsd::WorldSettings settings;
    settings.gravityMps2={};
    settings.workers=1;
    settings.collectContactMotion=true;
    jsd::PhysicsWorld physics(settings);
    jsd::BodySettings wall;
    wall.position={2.f,0,0};
    wall.halfExtent={.25f,4.f,30.f};
    wall.motion=jsd::MotionType::Static;
    const auto obstacle=physics.box(wall);
    jsd::BodySettings car;
    car.halfExtent={.5f,.5f,.5f};
    car.mass=1200.f;
    car.restitution=0.f;
    car.friction=.05f;
    const auto body=physics.box(car);
    physics.velocity(body,{4.f,0,11.f});
    float impulse=0.f;
    unsigned slidingAfterImpact=0;
    for (unsigned i=0;i<110;++i) {
        if (i>32 && i<66) {
            physics.force(body,{4000.f,0,0});
            physics.angularVelocity(body,{});
        }
        if (i==66) physics.velocity(body,{-9.f,0,6.f});
        physics.step(1.f/120.f);
        physics.contacts();
        for (const auto& motion:physics.contactMotion()) {
            if (!((motion.a==body && motion.b==obstacle) || (motion.b==body && motion.a==obstacle))) continue;
            impulse=std::max(impulse,motion.normalImpulseNs);
            if (i>39 && i<66 && motion.slidingSpeedMps>1.f) ++slidingAfterImpact;
        }
    }
    require(impulse>500.f && slidingAfterImpact>12 && physics.contactMotion().empty(),
        "The physics adapter did not report an impulse, sustained wall slide and contact exit");
}
void w16AndSupercharger() {
    VehicleAudioAssets assets;
    assets.engines.resize(3);
    assets.engines[0].w16=true;
    assets.engines[2].w16=true;
    assets.engines[2].layers.push_back({tone(4800,19),3000.f});
    VehicleAudio mixer(std::move(assets));
    VehicleAudioPhysics car;
    car.rpm=3000.f;
    car.idleRpm=850.f;
    car.load=.85f;
    car.throttle=.92f;
    car.gear=3;
    car.engineGain=1.f;
    const auto update=[&](float dt=1.f/60.f) {
        mixer.updateVehicleAudio(dt,{{},{1,0,0},std::span(&car,1),{},0.f,0.f,1.f,1});
    };
    update();
    hear(mixer);
    const auto low=hear(mixer,12000);
    require(rms(low)>.04f && amplitudeAt(low,400.f)>amplitudeAt(low,320.f)*8.,
        "The W16 firing frequency did not follow crank speed");
    car.rpm=6000.f;
    update();
    hear(mixer,16000);
    const auto high=hear(mixer,12000);
    require(amplitudeAt(high,800.f)>amplitudeAt(high,400.f)*1.25,
        "The W16 exhaust did not move up in frequency under acceleration");

    car.profile=2;
    car.rpm=3000.f;
    update();
    hear(mixer,12000);
    const auto recorded=hear(mixer,12000);
    require(amplitudeAt(recorded,190.f)>.08 && amplitudeAt(recorded,400.f)<.004,
        "The synthetic W16 replaced an available Chiron recording");

    car.profile=1;
    car.rpm=4800.f;
    car.superchargerPressureBar=.42f; // A stale pressure must not enable an uninstalled kit.
    update();
    hear(mixer,12000);
    require(rms(hear(mixer))<.001f,"An unfitted supercharger remained audible");
    car.superchargerCapacityBar=.26f;
    car.superchargerPressureBar=.24f;
    update();
    hear(mixer,12000);
    const auto built=hear(mixer,12000);
    const double chargerLevel=amplitudeAt(built,1032.f);
    require(chargerLevel>.025 && chargerLevel<.073,
        "The supercharger lost its audible RPM-dependent tone or became too dominant");
    ++car.gear;
    car.rpm=3400.f;
    car.shift=1.f;
    car.superchargerPressureBar=.015f;
    update();
    hear(mixer,4096);
    const auto vent=hear(mixer,4096);
    require(rms(vent)>.005f && amplitudeAt(vent,731.f)<amplitudeAt(built,1032.f)*.3,
        "A gear shift did not turn charge tone into pressure release");
    car.shift=0.f;
    car.superchargerPressureBar=.21f;
    update(.26f);
    hear(mixer,12000);
    const auto lowerGearSpeed=hear(mixer,12000);
    require(amplitudeAt(lowerGearSpeed,731.f)>.012 &&
        amplitudeAt(lowerGearSpeed,731.f)>amplitudeAt(lowerGearSpeed,1032.f)*8.,
        "Compressor pitch did not follow the new gear");
    car.superchargerCapacityBar=0.f;
    update();
    require(rms(hear(mixer))<.001f,"Removing the kit left compressor and bypass audio playing");
}

void roadsideAcoustics() {
    const auto engine=[](float obstruction) {
        VehicleAudioAssets assets;
        assets.engines.resize(1u);
        assets.engines.front().layers.push_back({tone(4800u,440u),2800.f});
        VehicleAudio mixer(std::move(assets));
        VehicleAudioPhysics car;
        car.rpm=2800.f;
        car.idleRpm=800.f;
        car.load=car.throttle=car.engineGain=1.f;
        car.position={3,0,12};
        car.occlusion=obstruction;
        mixer.updateVehicleAudio(1.f/60.f,{.vehicles=std::span(&car,1),.generation=1});
        hear(mixer,rate/5u);
        return rms(hear(mixer));
    };
    const float open=engine(0.f),blocked=engine(1.f);
    require(open>.025f && blocked>open*.12f && blocked<open*.46f,
        "A static obstruction did not muffle the engine or instead gated it completely");
    const auto tail=[](float enclosure) {
        VehicleAudioAssets assets;
        assets.effects[unsigned(VehicleEffect::Light)]=constant(600u,16000);
        VehicleAudio mixer(std::move(assets));
        VehicleAudioFrame frame{.vehicles={},.generation=1,.enclosure=enclosure};
        mixer.updateVehicleAudio(1.f/60.f,frame);
        hear(mixer,rate/2u);
        const ImpactAudioPhysics pulse{{8,0,0},950.f};
        frame.impacts=std::span(&pulse,1);
        mixer.updateVehicleAudio(1.f/60.f,frame);
        const auto reflection=hear(mixer,rate/8u);
        // The dry impulse lasts at most 14 ms. Capture the late reflections.
        return rms(std::span(reflection).subspan(2u*rate/50u),1u);
    };
    require(tail(0.f)<.00001f && tail(.90f)>.001f,
        "The acoustic reflections did not follow the enclosing geometry");
}

void trafficHorns() {
    const auto play=[](HornAudioPhysics horn,bool cabin=false) {
        VehicleAudio mixer(VehicleAudioAssets{});
        mixer.updateVehicleAudio(1.f/60.f,{.vehicles={},.generation=1,.cabin=cabin,.horns=std::span(&horn,1)});
        return hear(mixer,rate/2);
    };
    const auto warning=play({{8,0,0},11,false});
    const auto urgent=play({{8,0,0},11,true});
    const auto inside=play({{8,0,0},11,true},true);
    const auto distant=play({{120,0,0},11,true});
    constexpr unsigned tail=rate*3u/5u;
    require(rms(std::span(warning).first(rate/4),1)>.05f && rms(warning,0)<.001f,
        "A nearby warning horn lost its level or stereo position");
    require(rms(inside,1)<rms(urgent,1)*.70f && rms(distant,1)<.001f,
        "Traffic horns lost cabin attenuation or distance culling");
    require(rms(std::span(urgent).subspan(tail),1)>.035f &&
        rms(std::span(warning).subspan(tail),1)<.001f,
        "An impact horn did not sustain longer than a cut-in warning");
}

void playerHorns() {
    VehicleAudio mixer(VehicleAudioAssets{});
    VehicleAudioPhysics car;
    VehicleAudioFrame frame{.vehicles=std::span(&car,1),.generation=1};
    const auto play=[&](CarClass model,float fundamental) {
        car.profile=unsigned(model);
        frame.playerHorn=rf::V3{0,0,2};
        mixer.updateVehicleAudio(1.f/60.f,frame);
        hear(mixer,rate/8u);
        const auto held=hear(mixer,rate);
        require(amplitudeAt(held,fundamental)>.08 && rms(std::span(held).subspan(rate))>.09f,
            "The selected car horn lost its tone or stopped while held");
        frame.playerHorn.reset();
        mixer.updateVehicleAudio(1.f/60.f,frame);
        hear(mixer,rate/4u);
        require(rms(hear(mixer))<.0001f,"The car horn remained audible after release");
        return held;
    };
    const auto muscle=play(CarClass::ChallengerHellcat,342.f);
    const auto compact=play(CarClass::ToyotaCorolla,492.f);
    require(amplitudeAt(muscle,342.f)>amplitudeAt(compact,342.f)*10. &&
        amplitudeAt(compact,492.f)>amplitudeAt(muscle,492.f)*10.,
        "Different cars share the same horn tone");
}
}

int main() {
    try {
        pcmPlayback();
        mailbox();
        meteredInjection();
        nitrousPressure();
        engineAndDistance();
        shiftingAndPedalRelease();
        displacementBass();
        idleAndEngineBraking();
        neutralExhaustVoicing();
        singleRecordedNeutral();
        continuousCombustion();
        modelEngineSynthesis();
        exhaustProfile();
        engineDamage();
        virtualEngineAndRoad();
        trafficRoadAudio();
        tiresScrapesAndHits();
        wallContactAudio();
        w16AndSupercharger();
        trafficHorns();
        playerHorns();
        roadsideAcoustics();
        physicsContacts();
        std::cout<<"PCM playback, atomic transfer, adaptive vehicle audio and Jolt contact motion passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr<<error.what()<<'\n';
        return 1;
    }
}
