#pragma once
#include "screenshot_format.hpp"
#include <chrono>
#include <frontier/renderer.hpp>
#include <future>
#include <filesystem>
#include <stdexcept>
#include <utility>
#include <iomanip>
#include <iostream>
#include <jsd/filesystem.hpp>
#include <jsd/project.hpp>
#include <sstream>

namespace relay::app {

inline void writeScreenshot(rf::gfx::FramePixels frame,const std::filesystem::path& file,ScreenshotFormat format) {
    if (frame.width<=0 || frame.height<=0 ||
        frame.rgba.size()!=std::size_t(frame.width)*std::size_t(frame.height)*4u)
        throw std::runtime_error("No complete output frame available");
    jsd::Image pixels{frame.width,frame.height,4,std::move(frame.rgba)};
    if (format==ScreenshotFormat::Jpeg) jsd::project::writeJpeg(pixels,file);
    else {
        for (std::size_t i=3;i<pixels.rgba.size();i+=4) pixels.rgba[i]=255;
        jsd::project::writePng(pixels,file);
    }
}

// One writer serves the splash, loading overlays, menus and driving. Capture
// runs on the render thread. Only owned bytes and a path cross to the worker.
class ScreenshotWriter {
    std::filesystem::path profile_;
    std::future<bool> pending_;
    ScreenshotFormat format_=ScreenshotFormat::Jpeg;

    static bool write(std::filesystem::path profile,rf::gfx::FramePixels frame,
                      std::chrono::system_clock::time_point taken,ScreenshotFormat format) noexcept {
        try {
            if (profile.empty())
                throw std::runtime_error("The game profile directory is unavailable");
            using namespace std::chrono;
            const auto now=floor<milliseconds>(taken);
            const auto day=floor<days>(now);
            const year_month_day date{day};
            const hh_mm_ss time{now-day};
            std::ostringstream name;
            name.imbue(std::locale::classic());
            name<<"ApexRelay-"<<std::setfill('0')<<std::setw(4)<<int(date.year())
                <<std::setw(2)<<unsigned(date.month())<<std::setw(2)<<unsigned(date.day())<<'-'
                <<std::setw(2)<<time.hours().count()<<std::setw(2)<<time.minutes().count()<<std::setw(2)
                <<time.seconds().count()<<'-'<<std::setw(3)<<time.subseconds().count()<<'Z';
            const auto stem=name.str();
            const auto directory=profile/"screenshots";
            const auto extension=screenshotExtension(format);
            auto file=directory/(stem+extension);
            for (unsigned suffix=1;std::filesystem::exists(file);++suffix)
                file=directory/(stem+"-"+std::to_string(suffix)+extension);
            writeScreenshot(std::move(frame),file,format);
            std::clog<<"Apex Relay screenshot saved to "<<jsd::path_utf8(file)<<'\n';
            return true;
        } catch (const std::exception& error) {
            std::cerr<<"Apex Relay screenshot failed: "<<error.what()<<'\n';
            return false;
        }
    }
public:
    explicit ScreenshotWriter(std::filesystem::path profile,ScreenshotFormat format=ScreenshotFormat::Jpeg)
        :profile_(std::move(profile)),format_(format) {}
    void setFormat(ScreenshotFormat format) { format_=format; }
    ~ScreenshotWriter() { if (pending_.valid()) pending_.wait(); }

    bool finish() { return pending_.valid() && pending_.get(); }

    bool saved() {
        return pending_.valid() &&
            pending_.wait_for(std::chrono::seconds(0))!=std::future_status::timeout && finish();
    }

    template<class Capture>
    void submit(Capture capture) {
        try {
            // Backpressure on another F12 press bounds RAM and serializes
            // collision checks, even on a slow disk. No per-frame queue.
            finish();
            const auto taken=std::chrono::system_clock::now();
            auto frame=capture();
            pending_=std::async(std::launch::async,
                                write,profile_,std::move(frame),taken,format_);
        } catch (const std::exception& error) {
            std::cerr<<"Apex Relay screenshot failed: "<<error.what()<<'\n';
        }
    }
};

} // namespace relay::app
