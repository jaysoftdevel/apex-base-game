#include "music.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdint>
#include <iostream>
#include <jsd/asset_package.hpp>
#include <jsd/pcm_audio.hpp>
#include <mutex>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <thread>
#include <utility>
#include <vector>

// The bundled decoder receives asset bytes on the worker thread.
#define STB_VORBIS_NO_STDIO
#define STB_VORBIS_NO_PUSHDATA_API
#define STB_VORBIS_NO_INTEGER_CONVERSION
#define STB_VORBIS_HEADER_ONLY
#include "third_party/stb_vorbis.c"

namespace relay {
namespace {
struct StereoFrame {
    float left{},right{};
};

class VorbisTrack {
public:
    explicit VorbisTrack(const std::filesystem::path& file,unsigned outputRate)
        : bytes_(jsd::readAssetFile(file,24u*1024u*1024u)) {
        if (bytes_.empty()) throw std::runtime_error("Empty soundtrack file");
        decoder_.reset(stb_vorbis_open_memory(bytes_.data(),int(bytes_.size()),nullptr,nullptr));
        if (!decoder_) throw std::runtime_error("Invalid Ogg Vorbis stream");
        const auto info=stb_vorbis_get_info(decoder_.get());
        if (info.channels!=2 || info.sample_rate<8000u || info.sample_rate>192000u)
            throw std::runtime_error("Expected stereo music audio");
        frames_=stb_vorbis_stream_length_in_samples(decoder_.get());
        if (!frames_) throw std::runtime_error("Missing Vorbis sample count");
        step_=double(info.sample_rate)/double(outputRate);
        edgeFrames_=std::max(1u,info.sample_rate/80u);
        if (!pull(current_) || !pull(next_)) throw std::runtime_error("Empty Vorbis audio stream");
    }

    bool next(StereoFrame& out) {
        while (phase_>=1.) {
            phase_-=1.;
            current_=next_;
            if (!pull(next_)) return false;
        }
        const float fraction=float(phase_);
        out={std::lerp(current_.left,next_.left,fraction),std::lerp(current_.right,next_.right,fraction)};
        phase_+=step_;
        return true;
    }

private:
    bool pull(StereoFrame& out) {
        if (decoded_>=frames_) return false;
        if (read_==count_) {
            count_=unsigned(stb_vorbis_get_samples_float_interleaved(decoder_.get(),2,samples_.data(),int(samples_.size())));
            read_=0;
            if (!count_) return false;
        }
        // Keep the inter-track boundaries quiet even when a track has no baked-in fades.
        const float gain=float(std::min({decoded_,frames_-decoded_-1u,edgeFrames_}))/float(edgeFrames_);
        out={samples_[read_*2u]*gain,samples_[read_*2u+1u]*gain};
        ++read_;
        ++decoded_;
        return true;
    }

    std::vector<unsigned char> bytes_;
    struct CloseDecoder {
        void operator()(stb_vorbis* decoder) const { stb_vorbis_close(decoder); }
    };
    std::unique_ptr<stb_vorbis,CloseDecoder> decoder_;
    std::array<float,1024> samples_{};
    unsigned read_{},count_{},frames_{},decoded_{},edgeFrames_{};
    StereoFrame current_,next_;
    double phase_{},step_{};
};

// Each queue has one producer on the music worker and one consumer on the
// SDL callback. Publication of an index makes only that range accessible.
class MusicQueue {
public:
    bool empty() const noexcept {
        return read_.load(std::memory_order_acquire)==write_.load(std::memory_order_acquire);
    }

    void fill(VorbisTrack& track,unsigned generation,bool& ended) {
        const auto read=read_.load(std::memory_order_acquire);
        auto write=write_.load(std::memory_order_relaxed);
        const auto end=std::min(read+entries_.size(),write+2048u);
        while (write<end) {
            StereoFrame frame;
            if (!track.next(frame)) {
                ended=true;
                break;
            }
            entries_[write%entries_.size()]={frame,generation};
            ++write;
        }
        write_.store(write,std::memory_order_release);
    }

    bool mix(std::span<float> stereo,float level,unsigned generation,float fade) noexcept {
        if (level==0.f && gain_==0.f) return false;
        auto read=read_.load(std::memory_order_relaxed);
        const auto write=write_.load(std::memory_order_acquire);
        bool audible=false;
        for (std::size_t sample=0;sample+1u<stereo.size();sample+=2u) {
            if (gain_==0.f) {
                if (level==0.f) break;
                while (read<write && entries_[read%entries_.size()].generation!=generation) ++read;
            }
            const auto* entry=read<write?&entries_[read%entries_.size()]:nullptr;
            const float target=entry && entry->generation==generation?level:0.f;
            gain_+=std::clamp(target-gain_,-fade,fade);
            if (gain_==0.f) continue;
            if (entry) {
                last_=entry->frame;
                ++read;
            }
            stereo[sample]+=last_.left*gain_;
            stereo[sample+1u]+=last_.right*gain_;
            audible=true;
        }
        read_.store(read,std::memory_order_release);
        return audible;
    }

private:
    struct Entry {
        StereoFrame frame;
        unsigned generation;
    };
    std::array<Entry,8192> entries_{};
    std::atomic<std::size_t> read_{},write_{};
    StereoFrame last_;
    float gain_{};
};

using ListedFiles=std::vector<std::pair<std::filesystem::path,std::string>>;

ListedFiles readList(const std::filesystem::path& file,std::string_view suffix) {
    const auto bytes=jsd::readAssetFile(file,24u*1024u);
    std::istringstream input(std::string(bytes.begin(),bytes.end()));
    ListedFiles entries;
    for (std::string line;std::getline(input,line);) {
        if (!line.empty() && line.back()=='\r') line.pop_back();
        if (line.empty() || line.front()=='#') continue;
        const auto divider=line.find('|');
        const auto name=line.substr(0,divider);
        if (divider==std::string::npos || divider+1u==line.size() || name.size()<=suffix.size() || !name.ends_with(suffix) ||
            !std::ranges::all_of(name,[](unsigned char value) {
                return (value>='a' && value<='z') || (value>='A' && value<='Z') || (value>='0' && value<='9') ||
                    value=='_' || value=='-' || value=='.';
            })) throw std::runtime_error("Invalid music playlist entry");
        entries.emplace_back(file.parent_path()/name,line.substr(divider+1u));
    }
    return entries;
}

struct Station {
    std::string name;
    ListedFiles tracks;
};

std::vector<Station> readStations(const std::filesystem::path& folder) {
    std::vector<Station> stations;
    try {
        for (auto& [file,name]:readList(folder/"stations.txt",".txt")) {
            try {
                auto tracks=readList(file,".ogg");
                std::erase_if(tracks,[](const auto& track) { return !jsd::assetFileExists(track.first); });
                if (!tracks.empty()) stations.push_back({std::move(name),std::move(tracks)});
            } catch (const std::exception& error) {
                std::clog<<"Apex Relay station "<<name<<" unavailable ("<<error.what()<<")\n";
            }
        }
    } catch (const std::exception& error) {
        std::clog<<"Apex Relay radio unavailable ("<<error.what()<<")\n";
    }
    return stations;
}
}

struct MusicPlayer::Stream {
    struct Selection {
        std::size_t station,track;
        unsigned trackRevision,queueRevision;
    };
    struct Cursor {
        std::size_t track{};
        unsigned revision{};
    };
    struct Decoder {
        std::optional<VorbisTrack> song;
        unsigned revision=~0u;
        bool failed{};
    };

    Stream(std::filesystem::path root,unsigned rate)
        : folder(std::move(root)),stations(readStations(folder)),cursors(stations.size()),decoders(stations.size()),
          sampleRate(rate),fade(1.f/(.083f*float(rate))) {
        limiter.configure(rate);
        worker=std::thread([this] { streamAudio(); });
    }

    ~Stream() {
        {
            const std::lock_guard lock(mutex);
            stopping=true;
        }
        ready.notify_one();
        worker.join();
    }

    void signal() {
        {
            const std::lock_guard lock(mutex);
            ++signalCount;
        }
        ready.notify_one();
    }

    Selection selectedTrack() const {
        const auto& cursor=cursors[station];
        return {station,cursor.track,cursor.revision,radioRevision.load(std::memory_order_relaxed)};
    }

    RadioInfo info() {
        const std::lock_guard lock(mutex);
        return labels();
    }

    RadioInfo change(bool changeStation) {
        {
            const std::lock_guard lock(mutex);
            if (stations.empty()) return {};
            if (changeStation) station=(station+1u)%stations.size();
            else advance(station);
            radioRevision.fetch_add(1u,std::memory_order_release);
            ++signalCount;
        }
        ready.notify_one();
        return info();
    }

    RadioInfo labels() const {
        if (stations.empty()) return {};
        const auto& current=stations[station];
        return {current.name,current.tracks[cursors[station].track].second};
    }

    void advance(std::size_t id) {
        auto& current=cursors[id];
        current.track=(current.track+1u)%stations[id].tracks.size();
        ++current.revision;
    }

    bool advanceAutomatically(const Selection& played) {
        const std::lock_guard lock(mutex);
        if (cursors[played.station].revision!=played.trackRevision) return false;
        advance(played.station);
        return station==played.station;
    }

    void streamAudio() {
        std::unique_lock lock(mutex);
        while (!stopping) {
            const auto sequence=signalCount;
            const auto selected=program.load(std::memory_order_acquire);
            const auto track=stations.empty()?Selection{}:selectedTrack();
            lock.unlock();
            if (selected==MusicProgram::Menu) feedMenu();
            if (selected==MusicProgram::Radio && !stations.empty()) feedRadio(track);
            lock.lock();

            const auto changed=[&] { return stopping || sequence!=signalCount; };
            if (selected==MusicProgram::Off) ready.wait(lock,changed);
            else ready.wait_for(lock,std::chrono::milliseconds(6),changed);
        }
    }

    void feedMenu() {
        if (menuFailed) return;
        try {
            if (!theme) theme.emplace(folder/"menu.ogg",sampleRate);
            bool ended=false;
            menu.fill(*theme,0u,ended);
            if (ended) theme.reset();
        } catch (const std::exception& error) {
            std::clog<<"Apex Relay menu music unavailable ("<<error.what()<<")\n";
            menuFailed=true;
        }
    }

    void feedRadio(Selection track) {
        auto& decoder=decoders[track.station];
        const auto& tracks=stations[track.station].tracks;
        if (decoder.revision!=track.trackRevision) {
            decoder.song.reset();
            decoder.revision=track.trackRevision;
            decoder.failed=false;
        }
        if (decoder.failed) return;
        for (std::size_t attempt=0;attempt<tracks.size();++attempt) {
            try {
                if (!decoder.song) decoder.song.emplace(tracks[track.track].first,sampleRate);
                bool ended=false;
                radio.fill(*decoder.song,track.queueRevision,ended);
                if (ended) advanceAutomatically(track);
                return;
            } catch (const std::exception& error) {
                std::clog<<"Apex Relay radio track "<<tracks[track.track].second
                    <<" unavailable ("<<error.what()<<")\n";
                decoder.song.reset();
                if (!advanceAutomatically(track)) return;
                track.track=(track.track+1u)%tracks.size();
                decoder.revision=++track.trackRevision;
            }
        }
        decoder.failed=true;
    }

    const std::filesystem::path folder;
    const std::vector<Station> stations;
    std::vector<Cursor> cursors;
    std::vector<Decoder> decoders;
    const unsigned sampleRate;
    const float fade;
    MusicQueue menu,radio;
    jsd::audio::StereoPeakLimiter limiter;
    std::atomic<MusicProgram> program{MusicProgram::Off};
    std::atomic<float> master{};
    std::atomic_uint radioRevision{};
    std::mutex mutex;
    std::condition_variable ready;
    std::size_t station{};
    unsigned signalCount{};
    bool stopping{};
    std::optional<VorbisTrack> theme;
    bool menuFailed{};
    std::thread worker;

};

MusicPlayer::MusicPlayer(std::filesystem::path root,unsigned rate)
    : stream_(std::make_unique<Stream>(std::move(root),rate)) {}

MusicPlayer::~MusicPlayer()=default;

void MusicPlayer::select(MusicProgram program,float volume) {
    stream_->master.store(std::clamp(volume,0.f,1.f),std::memory_order_relaxed);
    if (volume<=0.f) program=MusicProgram::Off;
    if (stream_->program.exchange(program,std::memory_order_release)!=program) stream_->signal();
}

RadioInfo MusicPlayer::radioInfo() const { return stream_->info(); }
RadioInfo MusicPlayer::nextTrack() { return stream_->change(false); }
RadioInfo MusicPlayer::nextStation() { return stream_->change(true); }

void MusicPlayer::mix(std::span<float> stereo) noexcept {
    const auto program=stream_->program.load(std::memory_order_acquire);
    const auto volume=stream_->master.load(std::memory_order_relaxed);
    const bool menu=stream_->menu.mix(stereo,program==MusicProgram::Menu?volume*.36f:0.f,0u,stream_->fade);
    const bool radio=stream_->radio.mix(stereo,program==MusicProgram::Radio?volume*.54f:0.f,
        stream_->radioRevision.load(std::memory_order_acquire),stream_->fade);
    if (menu || radio)
        for (std::size_t i=0;i+1u<stereo.size();i+=2u)
            stream_->limiter.process(stereo[i],stereo[i+1u]);
}
}
