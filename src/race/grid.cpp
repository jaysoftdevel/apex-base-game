#include "grid.hpp"

namespace relay::race_detail {

std::array<GridEntry,fieldSize> classGrid(Venue venue,CarClass player,const Tune& tune) {
    const auto target=careerCarRating(player,tune);
    std::vector<GridEntry> opponents;
    const auto consider=[&](CarClass model) {
        if (model==player) return;
        if (const auto setup=tuneForRaceClass(model,target)) opponents.push_back({model,*setup});
    };
    for (const auto model:playableCars) consider(model);
    for (unsigned model=unsigned(CarClass::GritlineCompact);model<unsigned(CarClass::Portliner);++model)
        if (installedTraffic(CarClass(model))) consider(CarClass(model));

    // Include a same-model entry when a class has fewer alternatives than grid slots.
    if (opponents.size()<fieldSize-1u) {
        Tune setup;
        setup.parts=tune.parts;
        opponents.push_back({player,setup});
    }
    const auto first=unsigned(venue)%opponents.size();
    std::array<GridEntry,fieldSize> grid{};
    grid.front()={player,tune};
    for (unsigned index=1;index<fieldSize;++index)
        grid[index]=opponents[(first+index-1u)%opponents.size()];
    return grid;
}

} // namespace relay::race_detail
