#include "game.hpp"
#include "loading_screen.hpp"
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
    bodyCategory_=0;
    paintSelection_=bodyPartsForCar().installed.paint;
    menu_.status.clear();
    show(Screen::PaintShop);
}

void Game::goBack() {
    switch (screen_) {
    case Screen::Title: break;
    case Screen::MusicCredits: show(Screen::Credits); break;
    case Screen::Credits: show(Screen::Settings); focus_=SettingsCredits; break;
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
    case Screen::CareerRoster: pendingCareerCharacter_.reset(); show(Screen::Title); break;
    case Screen::CareerProgress: show(Screen::Career); break;
    case Screen::CareerEvent: show(eventReturn_); break;
    case Screen::Repair: show(repairReturn_); break;
    case Screen::Dealer: show(Screen::Race); break;
    case Screen::Tuning: show(Screen::Garage); break;
    case Screen::Results:
        if (menu_.careerMode) careerHub();
        else if (menu_.worldReturn) startOpenWorld(activeVenue_);
        else show(Screen::Title);
        break;
    case Screen::Difficulty:
        if (startMode_==StartMode::Career && pendingCareerCharacter_) chooseCareerCharacter();
        else show(Screen::Title);
        break;
    case Screen::Tournament: show(Screen::Title); break;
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
        if (row==TitleCareer) {
            if (careerSaveReady_) chooseDifficulty(StartMode::Career);
            else chooseCareerCharacter();
        }
        if (row==TitleExit) quit_=true;
        break;
    case Screen::Credits:
        if (row==0) show(Screen::MusicCredits);
        else goBack();
        break;
    case Screen::MusicCredits:
        goBack();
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
    case Screen::CareerRoster:
        if (unsigned(row)<careerCharacterCount) {
            pendingCareerCharacter_=CareerCharacter(row);
            chooseDifficulty(StartMode::Career);
        }
        break;
    case Screen::CareerProgress: show(Screen::Career); break;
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
                rememberCar(persistence_,career_.active());
                menu_.model=career_.active();
                menu_.tune=career_.car().tune;
                menu_.status.clear();
                saveCareer();
            }
        }
        if (row==5) show(Screen::CareerProgress);
        if (row==6) {
            careerHub(true);
            chooseCareerCharacter();
        }
        break;
    case Screen::CareerEvent:
        if (row==0) cycleCareerEvent(choice.direction);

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
            // The garage renderer invalidates its history on a model change.
            // Keep the player's orbit and zoom while comparing the cars.
            if (menu_.stepGarageModel(choice.direction,garageTuning_)) {
                previewDirection_=choice.direction;
                if (loadingScreen_) scene_.streamLoadingCar(menu_.model);
                rememberCar(persistence_,menu_.model);
                savePrefs();
            }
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
        } else if (row==GaragePaint && !menu_.careerMode) openPaintShop(Screen::Garage);
        else if (row==GarageBack) goBack();
        else savePrefs();
        break;
    case Screen::PaintShop: {
        auto& body=bodyPartsForCar();
        if (row==PaintCategory && menu_.careerMode) {
            bodyCategory_=cycle(bodyCategory_,choice.direction,1u+unsigned(bodyKitParts.size()));
            paintSelection_=bodyCategory_?body.installed[bodyKitParts[bodyCategory_-1u]]:body.installed.paint;
            menu_.status.clear();
            break;
        }
        const bool paint=bodyCategory_==0u || !menu_.careerMode;
        const auto part=paint?BodyPart::Count:bodyKitParts[bodyCategory_-1u];
        if (row==PaintSelect) {
            paintSelection_=paint?selectPaint(cycle(paintBase(paintSelection_),choice.direction,paintColorCount),
                                                paintMode(paintSelection_)):
                cycle(paintSelection_,choice.direction,bodyOptionCount);
            menu_.status.clear();
        } else if (paint && row==PaintCoating) {
            paintSelection_=selectPaint(paintBase(paintSelection_),
                cycle(paintMode(paintSelection_),choice.direction,unsigned(paintModes.size())));
            menu_.status.clear();
        } else if (row==PaintBack) goBack();
        else if (row==PaintApply) {
            auto& style=body.installed;
            if (paintSelection_==(paint?style.paint:style[part])) break;
            const auto level=menu_.careerMode?career_.level():20u;
            const auto kit=paint?paintQuote(paintSelection_):bodyKit(part,paintSelection_);
            const auto access=workshopAccess(activeWorkshop_,menu_.careerMode);
            const auto stage=paint?paintWorkshopStage(kit.level):UpgradeTier(paintSelection_);
            if (!access.permits(level) || !access.stocks(stage)) {
                menu_.status="Visit a higher-grade body workshop for this kit.";
                break;
            }
            if (paint?level<kit.level:!body.canApply(part,paintSelection_,level)) {
                menu_.status="Unlocks at level "+std::to_string(kit.level)+".";
                break;
            }
            const auto price=!paint && body.has(part,paintSelection_)?0u:kit.price;
            if (menu_.careerMode && !career_.spend(price)) {
                menu_.status="You need "+dollars(price)+" for this finish.";
                break;
            }
            if (paint) style.paint=static_cast<unsigned char>(paintSelection_);
            else body.apply(part,paintSelection_,level);
            if (menu_.driveInGarage && race_ && race_->racers.front().vehicle.model==menu_.model)
                race_->racers.front().vehicle.bodyStyle=style;
            if (price) menu_.status="Fitted for "+dollars(price);
            else if (paint && !paintSelection_) menu_.status="Default color restored";
            else if (paint && paintSelection_==blackPaintCode) menu_.status="Jet black applied";
            else if (paint || !paintSelection_) menu_.status="Factory finish restored";
            else menu_.status="Fitted from inventory";
            if (menu_.careerMode) saveCareer();
            else {
                menu_.shopSpend+=price;
                savePrefs();
            }
        }
        break;
    }
    case Screen::Tuning:
        if (row==int(upgradePartCount)) goBack();
        else if (row>=0 && row<int(upgradePartCount) && choice.tab>=0 && choice.tab<int(upgradeTiers.size())) {
            const auto part=static_cast<UpgradePart>(row);
            const auto tier=static_cast<UpgradeTier>(choice.tab);
            auto& progress=performanceParts();
            const auto level=menu_.careerMode?career_.level():20u;
            const auto access=workshopAccess(activeWorkshop_,menu_.careerMode);
            if (!access.permits(level) || !access.stocks(tier)) {
                menu_.status="Visit a higher-grade performance workshop for this kit.";
                break;
            }
            if (!progress.canApply(menu_.model,part,tier,level)) {
                const auto release=workshopUnlockLevel(part,tier);
                menu_.status=level<release?"Unlocks at level "+std::to_string(release)+".":
                    "This kit is unavailable for the current fitment.";
                break;
            }
            const unsigned price=progress.has(part,tier)?0u:workshopPrice(menu_.model,part,tier);
            if (menu_.careerMode && career_.funds()<price) {
                menu_.status="You need "+dollars(price)+" for this upgrade.";
                break;
            }
            if (progress.apply(menu_.model,menu_.tune,part,tier,level)) {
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
        if (row==SettingsHud) {
            menu_.compactDrivingHud=!menu_.compactDrivingHud;
            savePrefs();
        }
        if (row==SettingsFps) toggleFps();
        if (row==SettingsScreenshot) {
            menu_.screenshotFormat=menu_.screenshotFormat==ScreenshotFormat::Jpeg?
                ScreenshotFormat::Png:ScreenshotFormat::Jpeg;
            if (loadingScreen_) loadingScreen_->screenshots().setFormat(menu_.screenshotFormat);
            savePrefs();
        }
        if (row==SettingsCredits) show(Screen::Credits);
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
    case Screen::Race: case Screen::Graphics: break;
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
        if (row==PauseTraffic && race_) {
            menu_.npcTraffic=!race_->trafficEnabled();
            race_->setTrafficEnabled(menu_.npcTraffic);
            if (menu_.npcTraffic && race_->openWorld()) {
                // Starting with traffic off skips network and truck/bus preparation.
                // Reconcile on the pause screen before any active simulation tick.
                try {
                    prepareCity({},race_.get());
                    loadingDistrictVisible_=false;
                } catch (...) {
                    race_->setTrafficEnabled(false);
                    menu_.npcTraffic=false;
                    throw;
                }
            }
            renderer_.resetHistory();
            savePrefs();
        }
        if (row==PauseDayNight && race_) {
            weather_.toggleDayNight();
            race_->setWeather(weather_.sample());
            // Re-evaluate the sky, exposure and reflections in the same paused view.
            renderer_.resetHistory();
        }
        if (row>=PauseWeatherFirst && row<PauseWeatherFirst+PauseWeatherCount && race_) {
            const int index=row-PauseWeatherFirst;
            const auto next=index?std::optional(Weather(index-1)):std::nullopt;
            if (next!=weather_.weatherOverride()) {
                weather_.setWeatherOverride(next);
                race_->setWeather(weather_.sample());
                renderer_.resetHistory();
            }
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
            const auto preset=weather_.weatherOverride();
            const auto index=cycle(preset?unsigned(*preset)+1u:0u,choice.direction,1u+unsigned(Weather::Count));
            weather_.setWeatherOverride(index?std::optional(Weather(index-1u)):std::nullopt);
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
