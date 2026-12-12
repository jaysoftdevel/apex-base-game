#include "game.hpp"
#include "paint_finishes.hpp"
#include <algorithm>
#include <iostream>

namespace relay::app {

unsigned cycle(unsigned value,int direction,unsigned count) {
    return unsigned((int(value)+direction+int(count))%int(count));
}

void Game::show(Screen next) {
    if (next!=screen_) scene_.cameraCut();
    if (next!=Screen::Race && !(next==Screen::Results && race_ && race_->racers.front().progress.finish>0.f))
        audio_.silence(audioGain(menu_.audio.game));
    screen_=next;
    if (next==Screen::Title || next==Screen::Pause) refreshSaveActions();
    focus_=0;
    if (platform_.window) SDL_ShowCursor(drivingView()?0:1);
}

void Game::openPaintShop(Screen returnTo) {
    paintReturn_=returnTo;
    paintSelection_=bodyPartsForCar().installed.paint;
    menu_.status.clear();
    show(Screen::PaintShop);
}

void Game::goBack() {
    switch (screen_) {
    case Screen::Title: break;
    case Screen::Race:
        if (mapOpen_) setMap(false);
        else show(Screen::Pause);
        break;
    case Screen::Pause: show(Screen::Race); break;
#ifndef NDEBUG
    case Screen::DebugWeather: show(Screen::Pause); break;
#endif
    case Screen::Controls: case Screen::Settings: show(subReturn_); break;
    case Screen::Graphics: case Screen::Audio: show(Screen::Settings); break;
    case Screen::GraphicsTest:
        if (benchmarkSuite_) finishBenchmarkSuite("Cancelled",false);
        else endBenchmark(true);
        break;
    case Screen::Garage:
        savePrefs();
        if (menu_.driveInGarage) leaveGarage();
        else show(garageReturn_);
        break;
    case Screen::PaintShop:
        if (paintReturn_==Screen::Race) leaveGarage();
        else show(paintReturn_);
        break;
    case Screen::Safehouse: departSafehouse(false); break;
    case Screen::Career: careerHub(true); break;
    case Screen::CareerEvent: show(eventReturn_); break;
    case Screen::Repair: show(repairReturn_); break;
    case Screen::Dealer: show(Screen::Race); break;
    case Screen::Tuning: show(Screen::Garage); break;
    case Screen::Results:
        if (menu_.careerMode) careerHub();
        else if (menu_.worldReturn) startOpenWorld(activeVenue_);
        else show(Screen::Title);
        break;
    case Screen::Difficulty: case Screen::Tournament: show(Screen::Title); break;
    }
}
void Game::act(Choice choice) {
    if (screen_==Screen::Graphics) {
        actGraphics(choice);
        return;
    }
    const int row=choice.row;
    if (row<0) return;
    switch (screen_) {
    case Screen::Title:
        menu_.status.clear();
        if (row==TitleContinue) loadSession(false);
        if (row==TitleOpenWorld) chooseDifficulty(StartMode::City);
        if (row==TitleGarage) { garageReturn_=Screen::Title; show(Screen::Garage); }
        if (row==TitleSettings) { subReturn_=Screen::Title; show(Screen::Settings); }
        if (row==TitleControls) { subReturn_=Screen::Title; show(Screen::Controls); }
        if (row==TitleLoad) loadSession(true);
        if (row==TitleCareer) chooseDifficulty(StartMode::Career);
        if (row==TitleBenchmark) startBenchmarkSuite();
        if (row==TitleExit) quit_=true;
        break;
    case Screen::Difficulty:
        if (row>=int(driverSkillCount)) { goBack(); break; }
        menu_.difficulty=DriverSkill(row);
        switch (startMode_) {
        case StartMode::Career: enterCareer(); break;
        case StartMode::City: startOpenWorld(); break;
        case StartMode::Championship:
            newChampionshipChosen_=true;
            show(Screen::Tournament);
            break;
        }
        break;
    case Screen::Career:
        if (row==0) startCareerWorld();
        if (row==1) chooseCareerEvent();
        if (row==2) {
            if (career_.car().disabled()) openRepair(true);
            else startCareerWorld(std::nullopt,Facility::Repair);
        }
        if (row==3) goBack();
        if (row==4) {
            const auto owned=career_.garage();
            if (owned.size()>1u) {
                const auto current=std::ranges::find(owned,career_.active());
                const auto next=cycle(unsigned(current-owned.begin()),choice.direction,unsigned(owned.size()));
                career_.select(owned[next]);
                menu_.model=career_.active();
                menu_.tune=career_.car().tune;
                saveCareer();
            }
        }
        break;
    case Screen::CareerEvent:
        if (row==0) menu_.venue=Venue(cycle(unsigned(menu_.venue),choice.direction,venueCount));

        if (row==3) startCareerRace();
        if (row==4) goBack();
        break;
    case Screen::Repair:
        if (towPending_) {
            if (row==0) confirmTow();
            if (row==1) goBack();
        } else {
            if (row==0) repairCar(Service::Roadworthy);
            if (row==1) repairCar(Service::Restore);
            if (row==2) goBack();
        }
        break;
    case Screen::Dealer:
        if (row==0) {
            showroomSelection_=cycle(showroomSelection_,choice.direction,unsigned(showroomCars_.size()));
            menu_.status.clear();
        }
        if (row==1) selectDealerCar();
        if (row==2) goBack();
        break;
    case Screen::Safehouse:
        if (row==SafehouseBrowse) {
            safehouseSelection_=cycle(safehouseSelection_,choice.direction,unsigned(safehouseCars_.size()));
            menu_.status.clear();
        }
        if (row==SafehouseDrive) departSafehouse(true);
        if (row==SafehouseBack) goBack();
        break;
    case Screen::Garage:
        if (row==GarageModel) {
            if (!menu_.carModelSelection()) break;
            const auto current=std::ranges::find(playableCars,menu_.model);
            const auto index=current==playableCars.end()?0u:unsigned(current-playableCars.begin());
            menu_.model=playableCars[cycle(index,choice.direction,unsigned(playableCars.size()))];
            menu_.tune=garageTuning_[unsigned(menu_.model)];
            savePrefs();
            break;
        }
        if (row==GarageEngineMap) menu_.tune.power=cycle(menu_.tune.power,choice.direction,3);
        if (row==GarageAero) menu_.tune.aero=cycle(menu_.tune.aero,choice.direction,3);
        if (row==GarageEconomy) menu_.tune.efficiency=cycle(menu_.tune.efficiency,choice.direction,3);
        if (menu_.careerMode) {
            career_.car().tune=menu_.tune;
            saveCareer();
        } else garageTuning_[unsigned(menu_.model)]=menu_.tune;
        if (row==GarageTuning) {
            tuning_={0,menu_.tune.parts.front()};
            menu_.status.clear();
            show(Screen::Tuning);
        } else if (row==GaragePaint) openPaintShop(Screen::Garage);
        else if (row==GarageBack) goBack();
        else savePrefs();
        break;
    case Screen::PaintShop:
        if (row==PaintSelect) paintSelection_=cycle(paintSelection_,choice.direction,unsigned(paintFinishes.size()));
        else if (row==PaintBack) goBack();
        else if (row==PaintApply) {
            auto& style=bodyPartsForCar().installed;
            if (paintSelection_==style.paint) break;
            const auto price=paintFinishes[paintSelection_].price;
            if (menu_.careerMode && !career_.spend(price)) {
                menu_.status="You need "+dollars(price)+" for this finish.";
                break;
            }
            style.paint=static_cast<unsigned char>(paintSelection_);
            if (menu_.driveInGarage && race_) race_->racers.front().vehicle.bodyStyle=style;
            menu_.status=price?"Paint applied for "+dollars(price):"Factory finish restored";
            if (menu_.careerMode) saveCareer();
            else {
                menu_.shopSpend+=price;
                savePrefs();
            }
        }
        break;
    case Screen::Tuning:
        if (row==int(upgradePartCount)) goBack();
        else if (row<int(upgradePartCount) && choice.tab>=0 && choice.tab<int(upgradeTiers.size())) {
            const auto part=static_cast<UpgradePart>(row);
            const auto tier=static_cast<UpgradeTier>(choice.tab);
            auto& progress=performanceParts();
            const unsigned price=progress.has(part,tier)?0u:workshopPrice(menu_.model,part,tier);
            if (menu_.careerMode && career_.funds()<price) {
                menu_.status="You need "+dollars(price)+" for this upgrade.";
                break;
            }
            if (progress.apply(menu_.model,menu_.tune,part,tier)) {
                menu_.status=price?"Purchased for "+dollars(price):"Fitted from inventory";
                if (menu_.careerMode) {
                    career_.spend(price);
                    career_.car().tune=menu_.tune;
                    saveCareer();
                } else {
                    menu_.shopSpend+=price;
                    garageTuning_[unsigned(menu_.model)]=menu_.tune;
                    savePrefs();
                }
            }
        }
        break;
    case Screen::Tournament:
        if (row==0) {
            if (!championship_.active || championship_.round>=roundCount) {
                if (!newChampionshipChosen_) {
                    chooseDifficulty(StartMode::Championship);
                    break;
                }
                championship_.start(menu_.model,menu_.tune,menu_.difficulty);
                newChampionshipChosen_=false;
                saveSeries();
            }
            menu_.difficulty=championship_.difficulty;
            const auto& courses=championshipCourses(championship_.model,championship_.tune);
            startRace(courses[championship_.round],championship_.model,championship_.tune,true);
        }
        if (row==1) { garageReturn_=Screen::Tournament; show(Screen::Garage); }
        if (row==2) goBack();
        break;
    case Screen::Settings:
        menu_.status.clear();
        if (row==SettingsGraphics) { menu_.selectedResolution=menu_.resolution; show(Screen::Graphics); }
        if (row==SettingsAudio) show(Screen::Audio);
        if (row==SettingsUnits) {
            menu_.units=UnitSystem(cycle(unsigned(menu_.units),choice.direction,2));
            savePrefs();
        }
        if (row==SettingsTransmission) toggleTransmission();
        if (row==SettingsFps) toggleFps();
        if (row==SettingsBack) goBack();
        break;
    case Screen::Audio: {
        const std::array levels{&menu_.audio.master,&menu_.audio.game,&menu_.audio.radio};
        if (row>=0 && row<int(levels.size())) {
            auto& level=*levels[unsigned(row)];
            level=unsigned(std::clamp(int(level)+choice.direction,0,10));
            syncAudioSettings();
            savePrefs();
        } else if (row==int(levels.size())) goBack();
        break;
    }
    case Screen::Controls: goBack(); break;
    case Screen::Race: case Screen::Graphics: case Screen::GraphicsTest: break;
    case Screen::Pause:
        menu_.status.clear();
        if (row==0) show(Screen::Race);
        if (row==1) {
            if (resetCar()) show(Screen::Race);
            else menu_.status="No safe space to reset the car.";
        }
        if (row==2) {
            if (menu_.careerMode) {
                recordCareerCar();
                saveCareer();
                if (race_->openWorld()) { resetCar(); show(Screen::Race); }
                else if (!career_.car().disabled()) startRace(activeVenue_,activeModel_,activeTune_,false,false,true,activeRules_);
            } else if (race_->openWorld()) { saveOpenPosition(); startOpenWorld(); }
            else startRace(activeVenue_,activeModel_,activeTune_,menu_.tournamentRace,race_->freeDrive(),menu_.worldReturn,activeRules_);
        }
        if (row==3) { subReturn_=Screen::Pause; show(Screen::Settings); }
        if (row==4) { subReturn_=Screen::Pause; show(Screen::Controls); }
        if (row==5) {
            if (menu_.careerMode) careerHub();
            else if (menu_.worldReturn) startOpenWorld(activeVenue_);
            else { saveSession(false); saveOpenPosition(); race_.reset(); show(Screen::Title); }
        }
        if (row==6) openRepair(true);
        if (row==7) saveSession(true);
        if (row==8) loadSession(true);
        if (row==9 && (persistence_.empty() || saveSession(false))) {
            saveCareer();
            if (menu_.careerMode) std::tie(menu_.model,menu_.tune)=sandboxSetup_;
            menu_.careerMode=menu_.driveInGarage=menu_.tournamentRace=menu_.worldReturn=false;
            race_.reset();
            navigation_.clear();
            setMap(false);
            show(Screen::Title);
        }
#ifndef NDEBUG
        if (row==PauseWorldConditions && race_) show(Screen::DebugWeather);
#endif
        break;
#ifndef NDEBUG
    case Screen::DebugWeather:
        if (row==DebugWeatherBack) { goBack(); break; }
        if (row==DebugTime) {
            const auto time=cycle(unsigned(weather_.debugTime()),choice.direction,unsigned(DebugTimeOfDay::Count));
            weather_.setDebugTime(DebugTimeOfDay(time));
        } else if (row==DebugWeatherCondition) {
            const auto preset=weather_.debugWeather();
            const auto index=cycle(preset?unsigned(*preset)+1u:0u,choice.direction,1u+unsigned(Weather::Count));
            weather_.setDebugWeather(index?std::optional(Weather(index-1u)):std::nullopt);
        } else break;
        race_->setWeather(weather_.sample());
        scene_.cameraCut();
        break;
#endif
    case Screen::Results:
        if (row==0) {
            if (menu_.careerMode) {
                if (career_.car().disabled()) openRepair(true);
                else {
                    const auto& course=layout_.track(activeVenue_);
                    const auto exit=course.at(course.closed()?15.f:course.length()+18.f);
                    startCareerWorld(layout_.recoveryPoint(exit.position,exit.tangent));
                }
            } else if (menu_.worldReturn) startOpenWorld(activeVenue_);
            else if (menu_.tournamentRace) show(Screen::Tournament);
            else startRace(activeVenue_,activeModel_,activeTune_,false,false,false,activeRules_);
        }
        if (row==1) {
            if (menu_.careerMode) careerHub();
            else { race_.reset(); show(Screen::Title); }
        }
        break;
    }
}

} // namespace relay::app
