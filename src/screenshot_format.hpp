#pragma once

namespace relay {

enum class ScreenshotFormat { Jpeg, Png };

constexpr const char* screenshotExtension(ScreenshotFormat format) {
    return format==ScreenshotFormat::Png?".png":".jpg";
}
constexpr const char* screenshotLabel(ScreenshotFormat format) {
    return format==ScreenshotFormat::Png?"PNG":"JPEG";
}

} // namespace relay
