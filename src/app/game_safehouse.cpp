#include "game.hpp"

namespace relay::app {

void Game::enterSafehouse(const GarageSite& site) {
    if (!race_->openWorld()) return;
    activeWorkshop_=&site;
    menu_.model=activeModel_;
    menu_.tune=activeTune_;
    menu_.driveInGarage=true;
    menu_.status.clear();
    if (menu_.careerMode) {
        recordCareerCar();
        safehouseCars_=career_.garage();
        saveCareer();
    } else {
        saveOpenPosition();
        safehouseCars_.assign(playableCars.begin(),playableCars.end());
    }
    const auto current=std::ranges::find(safehouseCars_,activeModel_);
    safehouseSelection_=current==safehouseCars_.end()?0u:unsigned(current-safehouseCars_.begin());
    show(Screen::Safehouse);
    saveSession(false);
}

void Game::departSafehouse(bool useSelectedCar) {
    const auto model=useSelectedCar?safehouseCars_.at(safehouseSelection_):activeModel_;
    if (useSelectedCar && menu_.careerMode) {
        const auto* stored=career_.owned(model);
        if (!stored || stored->disabled()) {
            menu_.status="This car needs repairs.";
            return;
        }
    }
    if (model==activeModel_) {
        leaveGarage();
        audio_.resetListener();
    } else {
        const auto launch=std::pair{activeWorkshop_->stall(),activeWorkshop_->outward};
        menu_.driveInGarage=false;
        activeWorkshop_=nullptr;
        if (menu_.careerMode) {
            career_.select(model);
            careerPosition_=launch;
            startCareerWorld(launch);
            saveCareer();
        } else {
            menu_.model=model;
            menu_.tune=garageTuning_[unsigned(model)];
            lastOpenPosition_=launch;
            startOpenWorld();
            savePrefs();
        }
    }
    saveSession(false);
}

} // namespace relay::app
