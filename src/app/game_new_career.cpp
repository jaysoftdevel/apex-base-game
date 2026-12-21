#include "game.hpp"

#include <iostream>

namespace relay::app {

void Game::chooseCareerCharacter() {
    if (careerSaveBlocked_) {
        menu_.status="Career save could not be read. Back up career.txt before continuing.";
        return;
    }
    pendingCareerCharacter_.reset();
    show(Screen::CareerRoster);
}

std::pair<V3,V3> Game::newCareerSpawn() {
    const auto& home=cityLayout().facility(Facility::Safehouse);
    return {home.at(0.f,home.apron*.5f),home.outward};
}

void Game::archiveCareer() const {
    if (!careerSaveReady_ || persistence_.empty()) return;
    const auto archives=persistence_/"career-archive";
    std::filesystem::create_directories(archives);
    for (unsigned index=1;index<=9999u;++index) {
        const auto slot=archives/("career-"+std::to_string(index));
        if (!std::filesystem::create_directory(slot)) continue;
        career_.save(slot/"career.txt");
        const auto continuation=persistence_/"continue.txt";
        if (std::filesystem::is_regular_file(continuation))
            std::filesystem::copy_file(continuation,slot/"continue.txt");
        return;
    }
    throw std::runtime_error("There are no unused career archive slots");
}

void Game::startNewCareer() {
    const auto character=*pendingCareerCharacter_;
    pendingCareerCharacter_.reset();
    Career starter(character);
    const auto launch=newCareerSpawn();
    auto next=prepareOpenWorldRace(starter.active(),starter.car().tune,launch);
    next->keepPlayerCondition();
    starter.car().install(next->racers.front().vehicle);
    WorldWeather firstMorning(std::random_device{}(),6.+34./60.);
    prepareDrivingView(*next,firstMorning.sample(),lightsOn_,character);

    checkCareerAutosave(true);
    try { archiveCareer(); }
    catch (const std::exception& error) {
        std::cerr<<"Apex Relay could not archive the previous career: "<<error.what()<<'\n';
        show(Screen::Title);
        menu_.status="Could not archive the previous career.";
        return;
    }
    sandboxSetup_={menu_.model,menu_.tune};
    career_=std::move(starter);
    careerPosition_=launch;
    careerTrip_=careerSaveTime_=0.f;
    careerSaveReady_=true;
    weather_=std::move(firstMorning);
    navigation_.clear();
    menu_.careerMode=true;
    menu_.driveInGarage=false;
    activeWorkshop_=nullptr;
    menu_.tournamentRace=menu_.worldReturn=false;
    menu_.venue=Venue::Westbank;
    menu_.model=career_.active();
    menu_.tune=career_.car().tune;
    race_=std::move(next);
    beginDriving(layout_.district(launch.first),menu_.model,menu_.tune);
    saveCareer();
    saveSession(false);
}

} // namespace relay::app
