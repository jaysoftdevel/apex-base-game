#include "game.hpp"
#include "scene/career_intro.hpp"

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

void Game::beginCareerIntro() {
    careerIntro_=std::make_unique<career_intro::Film>(renderer_,scene_,
        unsigned(*pendingCareerCharacter_),careerStarterCar);
    careerIntroSeconds_=0.f;
    show(Screen::CareerIntro);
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

void Game::finishCareerIntro() {
    const auto character=*pendingCareerCharacter_;
    pendingCareerCharacter_.reset();
    audio_.stopCareerOpening();
    careerIntro_.reset();
    Career starter(character);
    const auto& home=cityLayout().facility(Facility::Safehouse);
    const auto launch=std::pair{home.stall(),home.outward};
    auto next=prepareOpenWorldRace(starter.active(),starter.car().tune,launch);
    next->keepPlayerCondition();
    starter.car().install(next->racers.front().vehicle);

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
    weather_=WorldWeather(std::random_device{}(),6.+34./60.);
    navigation_.clear();
    menu_.careerMode=true;
    menu_.tournamentRace=menu_.worldReturn=false;
    menu_.venue=Venue::Westbank;
    menu_.model=career_.active();
    menu_.tune=career_.car().tune;
    race_=std::move(next);
    beginDriving(layout_.district(launch.first),menu_.model,menu_.tune);
    enterSafehouse(home);
}

} // namespace relay::app
