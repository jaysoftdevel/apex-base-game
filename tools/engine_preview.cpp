// Link against relay-vehicles to audition the installed player calibrations.
// Invoke with optional model stems to render only those models in that order.
#include "vehicle.hpp"
#include "vehicle_audio.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace {
using namespace relay;
constexpr unsigned rate=48000, fps=120, frames=rate/fps, seconds=5;
constexpr float dt=1.f/fps;

float ease(float x) {
    x=std::clamp(x,0.f,1.f);
    return x*x*(3.f-2.f*x);
}

void render(VehicleAudio& mixer,CarClass model,unsigned id,float damage,bool nitrous,std::vector<float>& audio) {
    const auto& spec=carSpec(model);
    VehicleAudioPhysics car;
    car.profile=unsigned(model);
    car.identity=id;
    car.idleRpm=spec.idle;
    car.electric=spec.electric;
    car.engineGain=1.f;
    car.damage=damage;
    car.inductionOffset={.25f,0.f,2.4f};
    car.position={-.11f,0.f,1.3f};
    car.superchargerCapacityBar=spec.upgrades.superchargerBoostBar;
    VehicleAudioFrame snapshot{.vehicles=std::span(&car,1),.generation=id};
    const float top=spec.redline*.96f;
    const float shift=std::clamp(spec.shiftSeconds,.06f,.24f);
    const float second=top*spec.gears[1]/spec.gears[0];
    const float third=top*spec.gears[2]/std::max(.01f,spec.gears[1]);
    for (unsigned tick=0;tick<seconds*fps;++tick) {
        const float t=float(tick)/fps;
        const float lift=ease((t-3.85f)*16.f);
        car.throttle=ease((t-.43f)*5.5f)*(1.f-lift);
        car.gear=t<.43f?0:t<1.90f?1:t<3.12f?2:3;
        car.shift=0.f;
        if (spec.gearCount<3) {
            car.rpm=rf::mix(spec.idle,top,std::clamp((t-.43f)/3.45f,0.f,1.f));
            car.gear=1;
        } else if (t<1.90f) {
            const float launch=std::clamp((t-.43f)/1.47f,0.f,1.f);
            car.rpm=rf::mix(spec.idle,top,.24f*ease(launch*5.f)+.76f*launch);
        } else {
            const bool high=t>=3.12f;
            const float elapsed=t-(high?3.12f:1.90f);
            const float from=high?third:second;
            car.shift=std::max(0.f,1.f-elapsed/shift);
            if (elapsed<shift) car.rpm=rf::mix(top,from,ease(elapsed/shift));
            else car.rpm=rf::mix(from,high?top*.85f:top,std::clamp((elapsed-shift)/((high?.81f:1.22f)-shift),0.f,1.f));
        }
        car.rpm*=1.f-.26f*ease((t-3.85f)/.78f);
        car.load=car.throttle*(1.f-ease(car.shift*5.f))-.12f*lift;
        // Same engine trace on both passes. Meter two bursts across the
        // first upshift to isolate the jet, line release and exhaust response.
        car.injection=nitrous && !spec.electric && ((t>=.95f && t<1.78f) ||
                      (t>=2.20f && t<3.02f))?1.f:0.f;
        const float spool=std::clamp((car.rpm-spec.idle)/std::max(350.f,spec.torqueRpm-spec.idle),0.f,1.f);
        car.boost=spec.turbo?std::sqrt(std::max(0.f,car.load))*car.throttle*spool:0.f;
        const float target=car.shift>0.f?0.f:car.superchargerCapacityBar*(.54f+.46f*spool)*car.throttle;
        const float response=target<car.superchargerPressureBar?30.f:13.f;
        car.superchargerPressureBar=rf::mix(car.superchargerPressureBar,target,1.f-std::exp(-dt*response));
        mixer.updateVehicleAudio(dt,snapshot);
        std::array<float,frames*2> block{};
        mixer.mix(block);
        for (unsigned i=0;i<frames;++i) {
            const float time=t+float(i)/rate;
            const float envelope=ease(time/.036f)*ease((4.5f-time)/.26f);
            audio.push_back(block[2*i]*envelope);
            audio.push_back(block[2*i+1]*envelope);
        }
    }
}

void writeWav(const std::vector<float>& audio,const char* path) {
    std::ofstream out(path,std::ios::binary);
    out.exceptions(std::ios::failbit|std::ios::badbit);
    const auto little=[&](std::uint32_t x,unsigned bytes=4) {
        for (unsigned i=0;i<bytes;++i) out.put(char((x>>(8*i))&255u));
    };
    const auto bytes=std::uint32_t(audio.size()*2);
    out.write("RIFF",4); little(36u+bytes);
    out.write("WAVEfmt ",8); little(16); little(1,2); little(2,2);
    little(rate); little(rate*4); little(4,2); little(16,2);
    out.write("data",4); little(bytes);
    for (float x:audio) {
        if (!std::isfinite(x) || std::abs(x)>1.f) throw std::runtime_error("Invalid engine waveform");
        little(static_cast<std::uint16_t>(std::lround(32767.f*x)),2);
    }
}
}
int main(int argc,char** argv) try {
    using namespace relay;
    std::vector<CarClass> order;
    const bool compare=argc>1 && std::string_view(argv[1])=="--damage-comparison";
    const bool nos=argc>1 && std::string_view(argv[1])=="--nos-comparison";
    for (int i=(compare || nos)?2:1;i<argc;++i) {
        const auto it=std::ranges::find_if(playableCars,[&](CarClass model) {
            return vehicleAssetStem(model)==argv[i];
        });
        if (it==playableCars.end()) throw std::runtime_error("Unknown vehicle stem");
        order.push_back(*it);
    }
    if (order.empty()) order.assign(playableCars.begin(),playableCars.end());
    VehicleAudioAssets assets;
    assets.engines.resize(carModelCount);
    for (auto model:order) assets.engines[unsigned(model)]=loadCarEngineAudioProfile({},model);
    std::vector<float> audio;
    unsigned id=0;
    // Identical scripted RPM and throttle make only the mixer changes audible.
    constexpr std::array levels{0,45,85};
    for (auto model:order) {
        const unsigned passes=compare?3u:nos?2u:1u;
        for (unsigned pass=0;pass<passes;++pass) {
            // Reset the limiter and outgoing voice tail between takes.
            VehicleAudio mixer(assets,VehicleAudioMode::Preview);
            mixer.setSampleRate(rate);
            const int percent=compare?levels[pass]:0;
            const bool inject=nos && pass==1;
            std::cout<<id*seconds<<"s  "<<vehicleAssetStem(model)<<"  "<<carSpec(model).drivetrain;
            if (nos) std::cout<<(carSpec(model).electric?"  EV (no injection)":inject?"  NOS on":"  NOS off");
            if (compare) std::cout<<"  engine distress "<<percent<<"%";
            std::cout<<'\n';
            render(mixer,model,++id,float(percent)*.01f,inject,audio);
        }
    }
    writeWav(audio,compare?"damage-preview.wav":nos?"nos-preview.wav":"engine-preview.wav");
} catch (const std::exception& e) {
    std::cerr<<e.what()<<'\n';
    return 1;
}
