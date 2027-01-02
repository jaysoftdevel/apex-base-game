#include "game.hpp"
#include "career_autosave.hpp"
#include "career_workshops.hpp"
#include <cstdio>
#include <iostream>

namespace relay::app {

void Game::enterGarage(const GarageSite& site) {
    const auto access=workshopAccess(&site,menu_.careerMode);
    if (menu_.careerMode && !access.permits(career_.level())) {
        fuelNotice_=std::string(access.name)+" opens at level "+std::to_string(access.enterLevel);
        fuelNoticeTime_=3.8f;
        return;
    }
    activeWorkshop_=&site;
    const bool bodyShop=site.kind==Facility::BodyWorks;
    menu_.model=activeModel_;
    menu_.tune=activeTune_;
    performanceParts().includeInstalled(menu_.model,menu_.tune);
    menu_.status.clear();
    menu_.driveInGarage=true;
    garageReturn_=Screen::Race;
    if (bodyShop) openPaintShop(Screen::Race);
    else show(Screen::Garage);
}
void Game::enterDealer(Facility facility) {
    showroomCars_=dealerStock(cityLayout().facility(facility).tier());
    if (showroomCars_.empty()) {
        fuelNotice_="No cars are available at this showroom.";
        fuelNoticeTime_=3.8f;
        return;
    }
    recordCareerCar();
    saveOpenPosition();
    showroom_=facility;
    const auto current=std::ranges::find(showroomCars_,menu_.model);
    showroomSelection_=current==showroomCars_.end()?0u:unsigned(current-showroomCars_.begin());
    menu_.status.clear();
    show(Screen::Dealer);
}
void Game::selectDealerCar() {
    const auto model=showroomCar();
    const auto& site=cityLayout().facility(showroom_);
    const auto launch=std::pair{site.stall(),site.outward};
    if (menu_.careerMode) {
        auto purchase=career_;
        if (!purchase.purchase(model)) {
            menu_.status="Insufficient funds for this car.";
            return;
        }
        startCareerWorld(launch,std::nullopt,std::move(purchase));
        careerPosition_=launch;
        saveCareer();
    } else {
        menu_.model=model;
        menu_.tune=garageTuning_[unsigned(model)];
        lastOpenPosition_=launch;
        startOpenWorld();
        savePrefs();
    }
    saveSession(false);
}
void Game::leaveGarage() {
    const auto& garage=*activeWorkshop_;
    if (!menu_.careerMode && menu_.model!=activeModel_) {
        // Keep the parked car intact. Build the selected chassis at the bay
        // using the same spawn and condition path as a safehouse swap.
        saveOpenPosition();
        lastOpenPosition_=std::pair{garage.stall(),garage.outward};
        startOpenWorld();
        menu_.driveInGarage=false;
        activeWorkshop_=nullptr;
        saveSession(false);
        return;
    }
    auto& player=race_->racers.front().vehicle;
    activeTune_=menu_.tune;
    player.applyTune(activeTune_);
    if (navigation_.target() && !routeAvailable(*navigation_.target())) navigation_.clear();
    player.bodyStyle=bodyPartsForCar().installed;
    player.place(race_->world(),garage.stall(),garage.outward);
    player.settleWheelContacts(race_->terrain());
    race_->racers.front().progress.relocate(race_->track,player.state.position);
    prepareDrivingView(*race_,weather_.sample(),lightsOn_,
        menu_.careerMode?std::optional(career_.character()):std::nullopt);
    reverseHold_=0.f;
    reverseRequiresRelease_=false;
    resetNotice_=fuelNoticeTime_=0.f;
    effects_.resetPlayerTrail();
    menu_.driveInGarage=false;
    activeWorkshop_=nullptr;
    if (menu_.careerMode) {
        career_.car().tune=activeTune_;
        recordCareerCar();
        saveCareer();
    }
    show(Screen::Race);
    saveSession(false);
}
WorkshopProgress& Game::performanceParts() {
    return menu_.careerMode?career_.car().workshop:workshop_[unsigned(menu_.model)];
}
BodyProgress& Game::bodyPartsForCar() {
    return menu_.careerMode?career_.car().body:body_[unsigned(menu_.model)];
}
void Game::recordCareerCar(bool updatePosition) {
    if (menu_.careerMode && screen_!=Screen::Results && race_ && race_->racers.front().vehicle.model==career_.active()) {
        career_.car().record(race_->racers.front().vehicle);
        if (finishCondition_ && !race_->freeDrive()) {
            auto& owned=career_.car();
            owned.wear=finishCondition_->wear;
            owned.fuel=finishCondition_->fuel;
            owned.nitrous=finishCondition_->nitrous;
        }
        if (updatePosition && race_->openWorld()) {
            const auto& player=race_->racers.front().vehicle;
            if (const auto* site=cityLayout().parkedGarage(player.state.position))
                careerPosition_={{site->stall(),site->outward}};
            else careerPosition_=layout_.recoveryPoint(player.state.position,
                rf::transformVector(player.pose(1.f),{0,0,1}));
        }
    }
}
void Game::refuel(const FuelSite& site) {
    auto& player=race_->racers.front().vehicle;
    const bool electric=player.spec().electric;
    const float room=player.spec().tank-player.fuel;
    fuelNoticeTime_=3.8f;
    if (room<=.025f) {
        fuelNotice_=electric?"BATTERY FULL":"TANK FULL";
        return;
    }
    const auto purchase=quoteFuel(room,electric?chargingCentsPerKwh:site.centsPerLitre,
        menu_.careerMode?career_.funds():std::numeric_limits<uint64_t>::max());
    if (purchase.litres<=0.f || (menu_.careerMode && !career_.spend(purchase.cost))) {
        fuelNotice_=electric?"NOT ENOUGH CASH TO CHARGE":"NOT ENOUGH CASH FOR FUEL";
        return;
    }
    player.fuel=std::min(player.spec().tank,player.fuel+purchase.litres);
    const float quantity=electric?purchase.litres:units::fuel(purchase.litres,menu_.units);
    char display[24];
    std::snprintf(display,sizeof(display),"%.1f",double(quantity));
    fuelNotice_=std::string("ADDED ")+display+(electric?" kWh":units::fuelSuffix(menu_.units))+"  /  $"+std::to_string(purchase.cost);
    if (menu_.careerMode) {
        recordCareerCar();
        saveCareer();
    } else {
        menu_.shopSpend=std::min<uint64_t>(100'000'000u,menu_.shopSpend+purchase.cost);
        savePrefs();
    }
}
void Game::checkCareerAutosave(bool flush) {
    if (!careerAutosave_) return;
    if (flush) careerAutosave_->flush();
    if (auto failure=careerAutosave_->takeError()) {
        try {
            std::rethrow_exception(failure);
        } catch (const std::exception& error) {
            std::cerr<<"Apex Relay could not autosave career.txt: "<<error.what()<<'\n';
        } catch (...) {
            std::cerr<<"Apex Relay could not autosave career.txt\n";
        }
        menu_.status="Career could not be saved. The previous save is still available.";
    }
}
bool Game::saveCareer(bool periodic) {
    if (persistence_.empty()) return true;
    if (!careerSaveReady_ || careerSaveBlocked_) return false;
    try {
        if (periodic && careerAutosave_) {
            careerAutosave_->submit(career_);
            return true;
        }
        // The last write before a transition or quit must win.
        checkCareerAutosave(true);
        career_.save(persistence_/"career.txt");
        return true;
    } catch (const std::exception& error) {
        std::cerr<<"Apex Relay could not save career.txt: "<<error.what()<<'\n';
        menu_.status="Career could not be saved. The previous save is still available.";
        return false;
    }
}
void Game::chooseDifficulty(StartMode mode) {
    if (mode==StartMode::Championship && championship_.active && championship_.round<roundCount) {
        menu_.difficulty=championship_.difficulty;
        show(Screen::Tournament);
        return;
    }
    startMode_=mode;
    show(Screen::Difficulty);
    focus_=int(menu_.difficulty);
}
void Game::enterCareer() {
    if (careerSaveBlocked_) {
        menu_.status="Career save could not be read. Back up career.txt before continuing.";
        return;
    }
    if (pendingCareerCharacter_ || !careerSaveReady_) {
        if (pendingCareerCharacter_) startNewCareer();
        else chooseCareerCharacter();
        return;
    }
    sandboxSetup_={menu_.model,menu_.tune};
    menu_.careerMode=true;
    careerSaveReady_=true;
    careerHub();
    saveCareer();
}
void Game::careerHub(bool leave) {
    recordCareerCar();
    saveCareer();
    race_.reset();
    navigation_.clear();
    setMap(false);
    menu_.driveInGarage=false;
    if (leave) {
        saveSession(false);
        menu_.careerMode=false;
        std::tie(menu_.model,menu_.tune)=sandboxSetup_;
        show(Screen::Title);
        return;
    }
    menu_.model=career_.active();
    menu_.tune=career_.car().tune;
    show(Screen::Career);
    saveSession(false);
}
void Game::startCareerWorld(std::optional<std::pair<V3,V3>> spawn,std::optional<Facility> destination,
        std::optional<Career> pending) {
    const auto& home=cityLayout().facility(Facility::Safehouse);
    const auto launch=spawn.value_or(careerPosition_.value_or(std::pair{home.stall(),home.outward}));
    const auto& profile=pending?*pending:career_;
    auto next=prepareOpenWorldRace(profile.active(),profile.car().tune,launch,&profile.car());
    prepareDrivingView(*next,weather_.sample(),lightsOn_,profile.character());
    if (pending) career_=std::move(*pending);
    menu_.model=career_.active();
    menu_.tune=career_.car().tune;
    race_=std::move(next);
    menu_.tournamentRace=menu_.worldReturn=false;
    beginDriving(layout_.district(launch.first),menu_.model,menu_.tune);
    if (destination) {
        const auto waypoint=layout_.facilityWaypoint(*destination);
        if (routeAvailable(waypoint)) navigation_.select(cityLayout(),launch.first,waypoint);
    }
}
void Game::chooseCareerEvent(std::optional<Venue> venue) {
    const auto carClass=careerCarRating(career_.active(),career_.car().tune).raceClass;
    if (venue && !raceUnlocked(*venue,carClass,career_.level())) return;
    recordCareerCar();
    saveCareer();
    eventReturn_=venue?Screen::Race:Screen::Career;
    menu_.venue=venue.value_or(menu_.venue);
    menu_.model=career_.active();
    menu_.tune=career_.car().tune;
    careerRules_={performanceClass(menu_.model,menu_.tune),menu_.difficulty};
    if (!venue && !raceUnlocked(menu_.venue,carClass,career_.level())) cycleCareerEvent(1);
    if (!raceUnlocked(menu_.venue,carClass,career_.level())) {
        menu_.status="No unlocked races for class "+std::to_string(carClass)+" at level "+
            std::to_string(career_.level())+".";
        return;
    }
    menu_.status.clear();
    show(Screen::CareerEvent);
}
void Game::cycleCareerEvent(int direction) {
    const auto carClass=careerCarRating(career_.active(),career_.car().tune).raceClass;
    auto next=unsigned(menu_.venue);
    for (unsigned checked=0;checked<venueCount;++checked) {
        next=cycle(next,direction<0?-1:1,venueCount);
        if (raceUnlocked(Venue(next),carClass,career_.level())) {
            menu_.venue=Venue(next);
            return;
        }
    }
}
void Game::startCareerRace() {
    if (career_.car().disabled()) return;
    startRace(menu_.venue,career_.active(),career_.car().tune,false,false,true,careerRules_);
}
void Game::openRepair(bool towing,const GarageSite* site) {
    recordCareerCar();
    if (site || !towing) activeRepair_=site; // No site means roadside service.
    else if (race_) activeRepair_=&cityLayout().nearestRepair(race_->racers.front().vehicle.state.position);
    else if (careerPosition_) activeRepair_=&cityLayout().nearestRepair(careerPosition_->first);
    else activeRepair_=&cityLayout().repairShop();
    saveCareer();
    repairReturn_=screen_;
    towPending_=towing;
    menu_.status.clear();
    show(Screen::Repair);
}
void Game::confirmTow() {
    const auto& site=*activeRepair_;
    const auto start=std::pair{site.stall(),site.outward};
    if (menu_.careerMode) {
        auto tow=career_;
        if (!tow.tow()) {
            menu_.status="You need "+dollars(towCharge)+" to tow a running car.";
            return;
        }
        startCareerWorld(start,std::nullopt,std::move(tow));
        careerPosition_=start;
    } else {
        const auto& player=race_->racers.front().vehicle;
        const auto wear=player.damage;
        const float fuel=player.fuel, nitrous=player.nitrousKg;
        const float dirt=player.bodyDirt, wetness=player.bodyWetness;
        menu_.model=activeModel_;
        menu_.tune=activeTune_;
        lastOpenPosition_=start;
        startOpenWorld();
        auto& delivered=race_->racers.front().vehicle;
        delivered.damage=wear;
        delivered.fuel=fuel;
        delivered.nitrousKg=nitrous;
        delivered.bodyDirt=dirt;
        delivered.bodyWetness=wetness;
    }
    towPending_=false;
    repairReturn_=Screen::Race;
    menu_.status="Delivered to "+std::string(site.label());
    if (menu_.careerMode) saveCareer();
    show(Screen::Repair);
}
void Game::repairCar(Service service) {
    if (menu_.careerMode) {
        if (!career_.repair(service)) return;
        career_.car().install(race_->racers.front().vehicle);
    } else {
        auto& player=race_->racers.front().vehicle;
        OwnedCar condition;
        condition.tune=activeTune_;
        condition.body.installed=player.bodyStyle;
        condition.record(player);
        condition.service(player.model,service);
        condition.install(player);
        if (service==Service::Restore) player.bodyWetness=0.f;
    }
    menu_.status=service==Service::Restore?"Repairs complete":"Car ready to drive";
    if (menu_.careerMode) saveCareer();
}

} // namespace relay::app
