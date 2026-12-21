#pragma once

#include "app/career_autosave.hpp"

#include <chrono>
#include <future>
#include <stdexcept>
#include <vector>

namespace relay::test {

inline void careerAutosave(void (*require)(bool,const char*)) {
    using namespace std::chrono_literals;
    std::promise<void> started,release;
    auto ready=started.get_future();
    auto disk=release.get_future();
    std::vector<unsigned> committed;
    Career current;
    {
        app::CareerAutosave saves([&](const Career& snap) {
            if (committed.empty()) {
                started.set_value();
                // Only a deadlock or an accidental wait in submit() needs
                // the timeout. The normal pass is event driven.
                if (disk.wait_for(5s)!=std::future_status::ready)
                    throw std::runtime_error("A stalled disk blocked the driving thread");
            }
            if (snap.car().kilometres==4) throw std::runtime_error("Disk full");
            committed.push_back(snap.car().kilometres);
        });
        current.car().kilometres=1;
        saves.submit(current);
        require(ready.wait_for(5s)==std::future_status::ready,"Autosave worker did not run");
        current.car().kilometres=2;
        saves.submit(current);
        current.car().kilometres=3;
        saves.submit(current);
        current.car().kilometres=4;
        require(!saves.takeError(),"Autosave waited for disk I/O");
        release.set_value();
        saves.flush();
        require(!saves.takeError() && committed==std::vector<unsigned>{1,3},
            "Autosave reused mutable game state or failed to coalesce pending writes");
        saves.submit(current);
        saves.flush();
        require(saves.takeError() && !saves.takeError(),"Autosave error must reach the game exactly once");
        current.car().kilometres=5;
        saves.submit(current);
    }
    require(committed==std::vector<unsigned>{1,3,5},"Shutdown lost the last autosave after an error");
}

} // namespace relay::test
