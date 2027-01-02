#pragma once

#include <frontier/platform.hpp>
#include <cstdlib>
#include <ostream>
#include <string_view>

namespace relay::app {

// Decide from the context the game actually opened. NVIDIA management
// tools can be absent or broken while another GPU is working normally.
inline bool desktopGraphicsReady(const rf::GraphicsDriver& driver,bool checkOnly,std::ostream& out) {
    if (!driver.isSoftware()) return true;
    const auto* allow=std::getenv("APEX_ALLOW_SOFTWARE");
    if (!checkOnly && allow && std::string_view(allow)=="1") {
        out<<"Apex Relay warning: CPU rendering explicitly allowed on "<<driver.renderer
           <<". Frame times measure software rendering.\n";
        return true;
    }
    out<<"Apex Relay: "<<driver.renderer<<" renders on the CPU. Hardware acceleration is unavailable.\n"
       <<"Check glxinfo -B and, for NVIDIA, nvidia-smi. If it reports a driver/library version mismatch, "
         "save your work, reboot Linux and check again.\n";
    if (!checkOnly)
        out<<"Stopped before loading the scene. Use --graphics-check for diagnosis. "
             "Set APEX_ALLOW_SOFTWARE=1 only for deliberate CPU testing.\n";
    return false;
}

} // namespace relay::app
