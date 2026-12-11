#pragma once

#include <filesystem>
#include <memory>
#include <span>
#include <string>

namespace relay {
enum class MusicProgram { Off, Menu, Radio };

struct RadioInfo {
    std::string station,track;
};

class MusicPlayer {
public:
    MusicPlayer(std::filesystem::path root,unsigned sampleRate);
    ~MusicPlayer();
    MusicPlayer(const MusicPlayer&)=delete;
    MusicPlayer& operator=(const MusicPlayer&)=delete;

    void select(MusicProgram program,float volume,bool muted=false);
    RadioInfo radioInfo() const;
    RadioInfo nowPlaying() const;
    RadioInfo nextTrack();
    RadioInfo nextStation();
    void mix(std::span<float> stereo) noexcept;

private:
    struct Stream;
    std::unique_ptr<Stream> stream_;
};
}
