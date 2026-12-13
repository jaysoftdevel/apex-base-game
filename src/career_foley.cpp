#include "career_foley.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace relay {
namespace {

constexpr unsigned scoreRate=24000;
constexpr unsigned scoreFrames=33u*scoreRate;
constexpr float tau=6.28318530718f;

float ramp(float time,float a,float b) {
    const float t=std::clamp((time-a)/(b-a),0.f,1.f);
    return t*t*(3.f-2.f*t);
}
float envelope(float time,float length,float attack,float tail) {
    return ramp(time,0.f,attack)*(1.f-ramp(time,length-tail,length));
}
float tone(float frequency,float time) { return std::sin(tau*frequency*time); }

struct Noise {
    std::uint32_t seed;
    float low{},high{};

    float band(float slow,float fast) {
        seed^=seed<<13u;
        seed^=seed>>17u;
        seed^=seed<<5u;
        const float input=float(seed>>8u)*(1.f/8388608.f)-1.f;
        low+=(input-low)*slow;
        high+=(input-high)*fast;
        return high-low;
    }
};

class SoundEdit {
public:
    explicit SoundEdit(std::vector<float>& score):score_(score) {}

    template<class Voice>
    void cue(float start,float length,float gain,float pan,Voice voice,float room=0.f) {
        const unsigned offset=unsigned(start*scoreRate);
        const unsigned count=std::min(unsigned(length*scoreRate),scoreFrames-offset);
        const float left=gain*std::sqrt(.5f*(1.f-pan));
        const float right=gain*std::sqrt(.5f*(1.f+pan));
        Noise noise{0x2167c981u^(offset*2246822519u)};
        for (unsigned sample=0;sample<count;++sample) {
            const unsigned frame=offset+sample;
            const float value=voice(float(sample)/scoreRate,noise);
            score_[2u*frame]+=value*left;
            score_[2u*frame+1u]+=value*right;
            if (room>0.f && frame+619u<scoreFrames) {
                score_[2u*(frame+401u)]+=value*right*room;
                score_[2u*(frame+619u)+1u]+=value*left*room*.74f;
            }
        }
    }

    void cloth(float start,float seconds,float gain,float pan) {
        cue(start,seconds,gain,pan,[=](float t,Noise& noise) {
            const float ripple=.63f+.24f*tone(13.f,t)+.12f*tone(29.f,t);
            return envelope(t,seconds,.037f,.14f)*ripple*noise.band(.055f,.53f);
        },.07f);
    }

    void step(float start,float gain,float pan,float density,float room) {
        cue(start,.28f,gain,pan,[=](float t,Noise& noise) {
            const float heel=std::exp(-t*27.f)*(tone(54.f*density,t)*.44f+tone(83.f*density,t)*.25f);
            const float sole=noise.band(.031f,.39f)*(.45f*std::exp(-t*38.f)+
                .32f*envelope(t,.16f,.071f,.086f));
            const float toe=.15f*tone(114.f*density,t)*envelope(t,.14f,.061f,.067f);
            return ramp(t,0.f,.006f)*(heel+sole+toe);
        },room);
    }

    void crockery(float start,float gain,float pan,float size) {
        cue(start,.29f,gain,pan,[=](float t,Noise& noise) {
            const float edge=noise.band(.20f,.75f)*std::exp(-t*146.f)*.21f;
            const float ceramic=tone(864.f*size,t)*std::exp(-t*38.f)*.26f+
                tone(1523.f*size,t)*std::exp(-t*51.f)*.23f+tone(2197.f*size,t)*std::exp(-t*75.f)*.17f;
            return ramp(t,0.f,.003f)*(edge+ceramic);
        },.16f);
    }

private:
    std::vector<float>& score_;
};

void renderScore(std::vector<float>& score) {
    SoundEdit sound(score);

    // The room tone carries through the edits. Outdoor air and distant birds sit outside it.
    sound.cue(0.f,33.f,.019f,-.2f,[](float t,Noise& noise) {
        const float outdoors=1.f-ramp(t,1.35f,1.86f)+ramp(t,27.50f,28.10f);
        const float draft=.75f+.19f*tone(.29f,t)+.051f*tone(.53f,t);
        const float air=noise.band(.0018f,.045f)*draft*(.50f+outdoors*.48f);
        const float house=(.13f*tone(49.8f,t)+.046f*tone(99.6f,t))*(1.f-.7f*outdoors);
        return (air+house)*envelope(t,33.f,.18f,.63f);
    });
    sound.cue(0.f,33.f,.012f,.63f,[](float t,Noise& noise) {
        const float outdoors=1.f-ramp(t,1.36f,1.88f)+ramp(t,27.52f,28.12f);
        return noise.band(.0045f,.113f)*(.47f+.25f*outdoors)*envelope(t,33.f,.22f,.73f);
    });
    for (const float start:std::array{.19f,.43f,1.12f,28.20f,28.44f,31.29f}) {
        const float bend=.95f+.06f*std::cos(start*1.52f);
        sound.cue(start,.23f,start<2.f?.035f:.019f,start<2.f?-.42f:.55f,[=](float t,Noise& noise) {
            const float phase=tau*bend*(1680.f*t+3910.f*t*t-10450.f*t*t*t);
            const float chirrup=std::sin(phase)+.13f*std::sin(2.013f*phase)+.021f*noise.band(.3f,.7f);
            return .68f*envelope(t,.23f,.037f,.096f)*chirrup;
        });
    }

    // Pillow, duvet, mattress and standing weight shift.
    sound.cue(2.25f,.76f,.043f,-.12f,[](float t,Noise& noise) {
        return envelope(t,.76f,.21f,.31f)*noise.band(.018f,.17f);
    },.055f);
    sound.cloth(2.80f,.58f,.064f,-.28f);
    sound.cloth(3.54f,.79f,.081f,-.21f);
    sound.cloth(4.62f,.60f,.10f,.09f);
    sound.step(5.34f,.074f,.09f,.83f,.09f);
    sound.cloth(5.55f,.42f,.071f,.23f);
    sound.step(6.11f,.065f,-.16f,1.f,.08f);

    // Soft heel and toe impacts on wood. The reflection grows towards tiled walls.
    constexpr std::array firstWalk{6.60f,7.13f,7.61f,8.17f,8.72f,9.24f,9.76f,10.26f,10.78f};
    for (unsigned i=0;i<firstWalk.size();++i)
        sound.step(firstWalk[i],.105f+float(i%3u)*.011f,(i%2u?-.23f:.21f),.88f+float(i)*.055f,i>=5u?.19f:.095f);

    sound.crockery(11.44f,.039f,.27f,.71f);
    sound.cue(11.54f,3.10f,.174f,.27f,[](float t,Noise& noise) {
        const float tap=1.f+.083f*tone(12.1f,t)+.06f*tone(19.2f,t);
        return envelope(t,3.10f,.118f,.26f)*tap*noise.band(.030f,.69f);
    },.21f);
    sound.cue(12.07f,2.14f,.126f,.14f,[](float t,Noise& noise) {
        const float hands=.60f+.23f*tone(4.78f,t)+.15f*tone(9.2f,t);
        return hands*envelope(t,2.14f,.24f,.37f)*noise.band(.011f,.34f);
    },.19f);
    sound.crockery(14.55f,.043f,.29f,.78f);
    for (const float drip:std::array{14.69f,14.84f,15.10f})
        sound.cue(drip,.083f,.043f,.19f,[](float t,Noise& noise) {
            return ramp(t,0.f,.0026f)*std::exp(-t*73.f)*(.62f*tone(392.f,t)+.32f*noise.band(.1f,.76f));
        },.25f);

    constexpr std::array kitchenWalk{15.42f,15.94f,16.46f,17.02f,17.53f,18.05f,18.58f,19.12f};
    for (unsigned i=0;i<kitchenWalk.size();++i)
        sound.step(kitchenWalk[i],.105f+float(i%3u)*.009f,(i%2u?-.23f:.23f),1.31f-float(i)*.045f,.119f);
    sound.cue(19.68f,.65f,.14f,-.14f,[](float t,Noise& noise) {
        const float frame=envelope(t,.65f,.046f,.16f);
        return frame*(noise.band(.012f,.28f)*.60f+.27f*tone(139.f,t)*tone(41.f,t));
    },.11f);
    sound.cloth(20.20f,.51f,.080f,-.14f);
    sound.crockery(21.42f,.095f,.29f,.65f);
    sound.crockery(21.66f,.058f,.21f,.91f);
    sound.cue(22.18f,.37f,.093f,.37f,[](float t,Noise& noise) {
        const float plate=.33f+.28f*tone(41.f,t)+.26f*tone(73.f,t);
        return envelope(t,.37f,.034f,.17f)*plate*noise.band(.10f,.48f);
    },.11f);
    sound.crockery(23.01f,.088f,.32f,1.13f);
    sound.crockery(23.56f,.051f,.41f,1.18f);
    sound.crockery(24.40f,.103f,.21f,.71f);
    sound.cloth(25.24f,.49f,.062f,.15f);

    // Outside footfalls are stiffer than the indoor steps and widen with the cut to the garage.
    sound.cue(27.73f,5.27f,.028f,.35f,[](float t,Noise& noise) {
        const float garage=tone(54.f,t)*.30f+tone(107.7f,t)*.08f;
        return envelope(t,5.27f,.56f,.74f)*(garage+noise.band(.004f,.059f)*.45f);
    });
    constexpr std::array garageWalk{28.16f,28.68f,29.24f,29.82f,30.39f,30.97f,31.53f};
    for (unsigned i=0;i<garageWalk.size();++i)
        sound.step(garageWalk[i],.074f+float(i%3u)*.008f,(i%2u?-.28f:.16f),1.6f,.13f+float(i)*.012f);
    sound.cloth(32.10f,.42f,.048f,-.24f);
}

} // namespace

CareerFoley::CareerFoley():score_(std::size_t(scoreFrames)*2u) { renderScore(score_); }

void CareerFoley::sync(float seconds,float gain,unsigned deviceRate) noexcept {
    if (!deviceRate || !std::isfinite(seconds) || seconds<0.f || seconds>=33.f) {
        stop();
        return;
    }
    const auto position=double(seconds)*scoreRate;
    const auto difference=position-cursor_;
    if (!playing_ || std::abs(difference)>double(scoreRate)*.15) {
        cursor_=position;
        gain_=0.f;
    }
    const double correction=playing_?std::clamp((position-cursor_)/(double(scoreRate)*1.6),-.018,.018):0.;
    step_=double(scoreRate)/deviceRate*(1.+correction);
    targetGain_=std::clamp(gain,0.f,1.f);
    gainStep_=1.f/(.016f*float(deviceRate));
    // Allow several display frames between updates, then fade if the window temporarily stops drawing.
    framesUntilSync_=deviceRate/3u;
    playing_=true;
}

void CareerFoley::stop() noexcept {
    playing_=false;
    targetGain_=0.f;
    framesUntilSync_=0;
}

void CareerFoley::mix(std::span<float> stereo) noexcept {
    if (!playing_ && gain_==0.f) return;
    for (std::size_t i=0;i+1u<stereo.size();i+=2u) {
        if (framesUntilSync_) --framesUntilSync_;
        else stop();
        gain_+=std::clamp(targetGain_-gain_,-gainStep_,gainStep_);
        if (!playing_ && gain_==0.f) return;
        const auto frame=std::size_t(cursor_);
        if (frame+1u>=scoreFrames) {
            stop();
            gain_=0.f;
            return;
        }
        const float fraction=float(cursor_-double(frame));
        stereo[i]+=gain_*std::lerp(score_[2u*frame],score_[2u*(frame+1u)],fraction);
        stereo[i+1u]+=gain_*std::lerp(score_[2u*frame+1u],score_[2u*(frame+1u)+1u],fraction);
        cursor_+=step_;
    }
}

} // namespace relay
