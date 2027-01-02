#include "game.hpp"
#include "legacy_vehicle_limits.hpp"

#include <cmath>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <jsd/project.hpp>
#include <limits>
#include <locale>
#include <sstream>

namespace relay::app {

namespace {
void recoverFormerSafehouse(Race& race,const OpenWorld& world) {
    auto& player=race.racers.front();
    auto& car=player.vehicle;
    constexpr V3 formerDoor{-681.042f,.7243f,444.061f};
    constexpr V3 outward{.936329f,0.f,.351124f}, right{.351124f,0.f,-.936329f};
    const auto offset=car.state.position-formerDoor;
    const float across=rf::dot(offset,right),along=rf::dot(offset,outward);
    if (std::abs(across)>8.8f || along>=0.f || along<=-18.f || std::abs(offset.y)>2.5f) return;
    const bool parked=std::abs(across)<3.15f && along<=-4.6f && along>=-10.2f;
    const auto& home=cityLayout().facility(Facility::Safehouse);
    const auto arrival=parked?std::pair{home.stall(),home.outward}:
        world.recoveryPoint(car.state.position,rf::transformVector(car.pose(1.f),{0,0,1}));
    car.place(race.world(),arrival.first,arrival.second);
    car.settleWheelContacts(race.terrain());
    player.progress.relocate(race.track,car.state.position);
}
}

void Game::refreshSaveActions() {
    menu_.hasCareer=careerSaveReady_;
    if (persistence_.empty()) return;
    std::error_code error;
    menu_.hasManualSave=std::filesystem::is_regular_file(persistence_/"savegame.txt",error);
    menu_.canContinue=menu_.hasManualSave || std::filesystem::is_regular_file(persistence_/"continue.txt",error)
        || careerSaveReady_ || championship_.active;
}
bool Game::saveSession(bool manual) {
    if (persistence_.empty()) return false;
    const bool live=race_ && !race_->finished() && screen_!=Screen::Title && screen_!=Screen::Tournament;
    const bool series=!live && championship_.active && (screen_==Screen::Tournament || menu_.tournamentRace);
    const bool cityReturn=!live && race_ && menu_.worldReturn && !menu_.careerMode && !series;
    if (!live && !menu_.careerMode && !series && !cityReturn) return false;
    const auto kind=live?(race_->freeDrive()?SessionKind::City:SessionKind::Race):
        series?SessionKind::Championship:cityReturn?SessionKind::CityReturn:SessionKind::Career;
    try {
        recordCareerCar();
        const auto model=live || cityReturn?activeModel_:series?championship_.model:career_.active();
        // The performance workshop commits purchases before leaving the bay.
        // On quit, save the installed setup instead of the incoming road tune.
        const bool atBay=live && menu_.driveInGarage && model==menu_.model;
        const auto tune=atBay?(menu_.careerMode?career_.car().tune:garageTuning_[unsigned(model)]):
            live || cityReturn?activeTune_:series?championship_.tune:career_.car().tune;
        const auto venue=live || cityReturn?race_->venue():menu_.venue;
        const unsigned laps=live?race_->laps():1u;
        std::ostringstream out;
        out.imbue(std::locale::classic());
        out.precision(std::numeric_limits<double>::max_digits10);
        out<<"APEX_RELAY_SESSION "<<unsigned(currentRaceCheckpoint)<<'\n'<<unsigned(kind)<<' '<<menu_.careerMode<<' '<<menu_.tournamentRace<<' '
           <<menu_.worldReturn<<' '<<lightsOn_<<' '<<unsigned(menu_.difficulty)<<' '<<unsigned(model)<<' '<<unsigned(venue)<<' '
           <<laps<<' '<<(live && race_->openWorld())<<' ';
        writeTune(out,tune)<<'\n';
        out<<bool(live && activeRules_)<<' ';
        if (live && activeRules_) out<<unsigned(activeRules_->performance)<<' '<<unsigned(activeRules_->skill);
        out<<'\n';
        championship_.write(out);
        if (menu_.careerMode) career_.write(out);
        weather_.write(out);
        int target=-1;
        if (live && race_->openWorld() && navigation_.target() && !navigation_.arrived()) {
            const auto& waypoints=layout_.waypoints();
            const auto waypoint=std::find_if(waypoints.begin(),waypoints.end(),[&](const Waypoint& value) {
                return value.name==navigation_.target()->name &&
                    rf::flatDistance(value.position,navigation_.target()->position)<.05f;
            });
            if (waypoint!=waypoints.end()) target=int(waypoint-waypoints.begin());
        }
        out<<target<<'\n';
        if (live) race_->writeCheckpoint(out);
        if (cityReturn && openCondition_[unsigned(model)]) openCondition_[unsigned(model)]->write(out);
        out<<"END_SESSION\n";
        jsd::project::atomicWrite(persistence_/(manual?"savegame.txt":"continue.txt"),out.str());
        refreshSaveActions();
        if (manual) menu_.status="Game saved";
        return true;
    } catch (const std::exception& error) {
        menu_.status="Save failed. The previous checkpoint is still available.";
        std::cerr<<"Apex Relay could not save session: "<<error.what()<<'\n';
        return false;
    }
}
void Game::loadSession(bool manual) {
    if (persistence_.empty()) return;
    checkCareerAutosave(true);
    const auto file=persistence_/(manual?"savegame.txt":"continue.txt");
    std::error_code error;
    if (!std::filesystem::is_regular_file(file,error)) {
        if (!manual && menu_.hasManualSave) { loadSession(true); return; }
        if (!manual && careerSaveReady_) { enterCareer(); return; }
        if (!manual && championship_.active) {
            menu_.difficulty=championship_.difficulty;
            show(Screen::Tournament);
            return;
        }
        menu_.status="No saved game is available.";
        return;
    }
    try {
        std::ifstream in(file);
        in.imbue(std::locale::classic());
        std::string magic;
        unsigned version{},mode{},difficulty{},model{},venue{},laps{};
        bool careerMode{},seriesRace{},worldReturn{},lights{},openWorld{},hasRules{};
        Tune tune;
        if (!(in>>magic>>version>>mode>>careerMode>>seriesRace>>worldReturn>>lights>>difficulty>>model>>venue>>laps>>openWorld)
            || magic!="APEX_RELAY_SESSION" || version<unsigned(RaceCheckpoint::LegacyRoster) ||
            version>unsigned(maxReadableRaceCheckpoint) || mode>unsigned(SessionKind::CityReturn) ||
            difficulty>=driverSkillCount || model>=checkpointCarSlots(RaceCheckpoint(version)) ||
            venue>=venueCount || laps<1 || laps>20 ||
            !readTune(in,tune,version>=superchargerCheckpointVersion?TuneFormat::Supercharger:TuneFormat::Nitrous))
            throw std::runtime_error("Invalid session header");
        const auto kind=SessionKind(mode);
        const auto savedCar=version>=unsigned(RaceCheckpoint::Mustang)?CarClass(model):CarClass::Boss302;
        if (version<unsigned(RaceCheckpoint::Mustang)) tune={};
        const auto savedTune=tune;
        auto car=playableCar(savedCar)?savedCar:productionCar;
        const auto course=Venue(venue);
        const auto skill=DriverSkill(difficulty);
        if ((openWorld && kind!=SessionKind::City) || (kind==SessionKind::Career && !careerMode) ||
            (kind==SessionKind::Championship && careerMode) || !(in>>hasRules))
            throw std::runtime_error("Invalid session mode");
        std::optional<RaceRules> rules;
        if (hasRules) {
            unsigned group{},level{};
            if (!(in>>group>>level) || group>=performanceClassCount || level>=driverSkillCount || kind!=SessionKind::Race)
                throw std::runtime_error("Invalid race class or difficulty");
            rules=RaceRules{PerformanceClass(group),DriverSkill(level)};
        }
        Championship series;
        if (!series.read(in) || (kind==SessionKind::Race && seriesRace && (!series.active || series.round>=roundCount)))
            throw std::runtime_error("Invalid championship standings");
        std::optional<Career> profile;
        if (careerMode) {
            profile=Career::read(in);
            if (!playableCar(savedCar)) car=profile->active();
        }
        if (savedCar!=car) {
            tune=profile?profile->car().tune:garageTuning_[unsigned(car)];
            if (rules) rules->performance=performanceClass(car,tune);
        }
        if (!playableCar(series.model)) {
            series.model=productionCar;
            series.tune=garageTuning_[unsigned(productionCar)];
        }
        WorldWeather forecast(0);
        if (!forecast.read(in)) throw std::runtime_error("Invalid weather state");
        int target{};
        if (!(in>>target) || target<-1 || target>=int(layout_.waypoints().size()) || (target>=0 && !openWorld))
            throw std::runtime_error("Invalid navigation target");
        std::unique_ptr<Race> next;
        std::optional<RaceEventKey> event;
        if (kind==SessionKind::City || kind==SessionKind::Race) {
            const auto grid=seriesRace?series.standings():initialGrid();
            if (openWorld) {
                const auto& start=layout_.event(course);
                next=std::make_unique<Race>(layout_,car,tune,start.position,start.forward);
            } else {
                const auto ai=rules.value_or(RaceRules{performanceClass(car,tune),skill});
                next=std::make_unique<Race>(course,car,tune,laps,grid,kind==SessionKind::City,seriesRace?RaceGrid::Championship:RaceGrid::Full,ai);
            }
            next->readCheckpoint(in,static_cast<RaceCheckpoint>(version),true);
            if (openWorld) recoverFormerSafehouse(*next,layout_);
            if (profile && profile->active()==car)
                next->racers.front().vehicle.bodyStyle=profile->car().body.installed;
            next->setTrafficEnabled(menu_.npcTraffic);
            prepareCity(next->racers.front().vehicle.state.position,next.get());
            if (careerMode) next->keepPlayerCondition();
            if (kind==SessionKind::Race) {
                const auto format=seriesRace?RaceFormat::Championship:careerMode && rules?RaceFormat::Career:
                    worldReturn?RaceFormat::CityEvent:rules?RaceFormat::QuickRace:RaceFormat::TimeTrial;
                event=raceEventKey(course,format,rules);
            }
        }
        std::optional<DrivingCondition> returnCondition;
        if (in>>magic && magic=="PLAYER_CONDITION" && kind==SessionKind::CityReturn) {
            const auto source=checkpointVehicleSpec(savedCar);
            returnCondition=DrivingCondition::read(in,source,savedTune);
            if (savedCar!=car) {
                returnCondition->fuel*=carSpec(car).tank/source.tank;
                returnCondition->nitrous=std::min(returnCondition->nitrous,setupFor(carSpec(car),tune).nitrousCapacity);
                auto& wear=returnCondition->wear;
                wear.detached=0;
                wear.hoodLost=wear.wingLost=false;
                wear.scarCount=0;
            }
            in>>magic;
        }
        if (magic!="END_SESSION" || in>>magic)
            throw std::runtime_error("Incomplete session file");
        auto driveVenue=course;
        if (kind==SessionKind::CityReturn) {
            const auto spawn=openWorldSpawn(course);
            driveVenue=layout_.district(spawn.first);
            next=prepareOpenWorldRace(car,tune,spawn,profile && profile->active()==car?&profile->car():nullptr,
                                      returnCondition?&*returnCondition:nullptr);
        }
        if (next) prepareDrivingView(*next,forecast.sample(),lights,
            profile?std::optional(profile->character()):std::nullopt);
        if (careerMode && !menu_.careerMode) sandboxSetup_={menu_.model,menu_.tune};
        if (profile) {
            career_=std::move(*profile);
            careerSaveReady_=true;
            careerSaveBlocked_=false;
        }
        championship_=series;
        newChampionshipChosen_=false;
        weather_=forecast;
        menu_.careerMode=careerMode;
        menu_.tournamentRace=seriesRace;
        menu_.worldReturn=worldReturn;
        menu_.difficulty=skill;
        menu_.venue=course;
        menu_.model=car;
        menu_.tune=tune;
        menu_.driveInGarage=false;
        lightsOn_=lights;
        navigation_.clear();
        race_=std::move(next);
        if (kind==SessionKind::CityReturn) {
            openCondition_[unsigned(car)]=returnCondition;
            menu_.tournamentRace=menu_.worldReturn=false;
            beginDriving(driveVenue,car,tune);
        } else if (race_) {
            activeRules_=rules;
            activeEvent_=event;
            if (careerMode && rules) careerRules_=*rules;
            const auto style=careerMode && career_.active()==car?career_.car().body.installed:
                race_->racers.front().vehicle.bodyStyle;
            beginDriving(course,car,tune);
            race_->racers.front().vehicle.bodyStyle=style;
            if (target>=0) {
                const auto& destination=layout_.waypoints()[unsigned(target)];
                if (routeAvailable(destination))
                    navigation_.select(cityLayout(),race_->racers.front().vehicle.state.position,destination);
            }
        } else if (kind==SessionKind::Career) {
            careerHub();
        } else {
            show(Screen::Tournament);
        }
        saveSession(false);
    } catch (const std::exception& error) {
        menu_.status="Could not load this save.";
        std::cerr<<"Apex Relay could not load session: "<<error.what()<<'\n';
    }
}

bool Game::savePrefs() const {
    if (persistence_.empty()) return true;
    try {
        auto saved=menu_;
        if (menu_.careerMode) std::tie(saved.model,saved.tune)=sandboxSetup_;
        writePreferences(persistence_/"preferences.txt",saved,garageTuning_,workshop_,view_,body_);
        return true;
    } catch (const std::exception& error) {
        std::cerr<<"Apex Relay could not save preferences: "<<error.what()<<'\n';
        return false;
    }
}

void Game::saveSeries() {
    if (!persistence_.empty() && !championship_.save(persistence_/"championship.txt"))
        menu_.status="Championship progress could not be saved.";
}

} // namespace relay::app
