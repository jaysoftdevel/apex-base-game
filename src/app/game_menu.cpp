#include "game.hpp"
#include "loading_screen.hpp"
#include "body_catalog.hpp"
#include "body_pack.hpp"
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
    bodyCategory_=bodyView_=0u;
    bodyMaterial_=BodyMaterial::BodyColor;
    compareBody_=false;
    bodyPack_=bodyPackAvailable(menu_.model);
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
        } else if (row==GaragePaint && (!menu_.careerMode || !activeWorkshop_)) openPaintShop(Screen::Garage);
        else if (row==GarageBack) goBack();
        else savePrefs();
        break;
    case Screen::PaintShop: {
        auto& body=bodyPartsForCar();
        if (row==PaintBack) { goBack(); break; }
        if (bodyPack_!=bodyPackAvailable(menu_.model)) {
            openPaintShop(paintReturn_);
            break;
        }
        if (row==PaintCategory) {
            bodyCategory_=cycle(bodyCategory_,choice.direction,body_shop::categoryCount(bodyPack_));
            bodyMaterial_=body_shop::currentMaterial(body.installed,bodyCategory_,bodyPack_);
            const auto part=body_shop::partAt(bodyCategory_,bodyPack_);
            const auto installed=body_shop::current(body.installed,bodyCategory_,bodyPack_);
            const bool kit=body_shop::complete(bodyCategory_,bodyPack_);
            // Do not turn a mixed setup into a recipe until the driver confirms.
            paintSelection_=(kit && installed==customBodyKit)?1u:installed;
            if (!bodyPack_ && bodyCategory_ && paintSelection_>=bodyOptionCount) paintSelection_=0;
            bodyView_=bodyCategory_?unsigned(bodyPartShot(part)):0u;
            compareBody_=false;
            menu_.status.clear();
            break;
        }
        const bool paint=bodyCategory_==body_shop::paint;
        const auto part=body_shop::partAt(bodyCategory_,bodyPack_);
        const bool hood=bodyPack_ && part==BodyPart::Hood;
        if (row==PaintSelect) {
            if (paint) paintSelection_=selectPaint(cycle(paintBase(paintSelection_),choice.direction,paintColorCount),
                                                paintMode(paintSelection_));
            else {
                const auto tier=cycle(bodyTierFor(part,paintSelection_),choice.direction,bodyOptionCount);
                paintSelection_=tier+(hood && paintSelection_>3u && tier?3u:0u);
            }
            compareBody_=false;
            menu_.status.clear();
        } else if (row==PaintCoating && (paint || (hood && paintSelection_))) {
            if (paint) paintSelection_=selectPaint(paintBase(paintSelection_),
                cycle(paintMode(paintSelection_),choice.direction,unsigned(paintModes.size())));
            else paintSelection_=paintSelection_>3u?paintSelection_-3u:paintSelection_+3u;
            compareBody_=false;
            menu_.status.clear();
        } else if (row==PaintMaterial && paintSelection_ && body_shop::materialAvailable(bodyCategory_,bodyPack_)) {
            const bool mixed=body_shop::currentMaterial(body.installed,bodyCategory_,bodyPack_)==BodyMaterial::Mixed;
            bodyMaterial_=BodyMaterial(cycle(unsigned(bodyMaterial_),choice.direction,mixed?3u:2u));
            compareBody_=false;
            menu_.status.clear();
        } else if (row==PaintInspect) {
            bodyView_=cycle(bodyView_,choice.direction,unsigned(BodyShot::Count));
        } else if (row==PaintCompare) {
            compareBody_=!compareBody_;
        } else if (row==PaintApply && !compareBody_) {
            const auto offer=body_shop::quote(body,bodyCategory_,paintSelection_,bodyPack_,bodyMaterial_);
            if (!offer.valid || !offer.changed) break;
            const auto level=menu_.careerMode?career_.level():20u;
            const auto access=workshopAccess(menu_.driveInGarage?activeWorkshop_:nullptr,menu_.careerMode);
            if (!offer.released(access,level)) {
                menu_.status=access.stocks(offer.stage)?"Unlocks at level "+
                    std::to_string(std::max(offer.item.level,access.enterLevel))+".":"Visit a higher-grade body shop.";
                break;
            }
            const auto price=offer.item.price;
            if (menu_.careerMode && career_.funds()<price) {
                menu_.status="You need "+dollars(price)+" for this part.";
                break;
            }
            const auto previous=body;
            const auto spend=menu_.shopSpend;
            auto backup=menu_.careerMode?std::make_unique<Career>(career_):nullptr;
            if (menu_.careerMode && !career_.spend(price)) break;
            body=offer.proposed;
            if (!menu_.careerMode) menu_.shopSpend+=price;
            if (!(menu_.careerMode?saveCareer():savePrefs())) {
                if (backup) career_=std::move(*backup);
                else { body=previous; menu_.shopSpend=spend; }
                menu_.status="Save failed. Nothing was fitted.";
                break;
            }
            if (menu_.driveInGarage && race_ && race_->racers.front().vehicle.model==menu_.model)
                race_->racers.front().vehicle.bodyStyle=body.installed;
            bodyMaterial_=body_shop::currentMaterial(body.installed,bodyCategory_,bodyPack_);
            if (price) menu_.status="Fitted for "+dollars(price);
            else if (paint && !paintSelection_) menu_.status="Default color restored";
            else if (paint && paintSelection_==blackPaintCode) menu_.status="Jet black applied";
            else if (paint || !paintSelection_) menu_.status="Factory finish restored";
            else if (body_shop::materialAvailable(bodyCategory_,bodyPack_))
                menu_.status=std::string(body_shop::materialName(bodyMaterial_))+" fitted";
            else menu_.status="Fitted from inventory";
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
            const auto previous=progress;
            const auto before=menu_.tune;
            const auto spend=menu_.shopSpend;
            auto backup=menu_.careerMode?std::make_unique<Career>(career_):nullptr;
            if (progress.apply(menu_.model,menu_.tune,part,tier,level)) {
                menu_.status=price?"Purchased for "+dollars(price):"Fitted from inventory";
                if (menu_.careerMode) {
                    career_.spend(price);
                    career_.car().tune=menu_.tune;
                    auto& bottle=career_.car().nitrous;
                    bottle=std::min(bottle,setupFor(carSpec(menu_.model),menu_.tune).nitrousCapacity);
                } else {
                    menu_.shopSpend+=price;
                    garageTuning_[unsigned(menu_.model)]=menu_.tune;
                }
                if (!(menu_.careerMode?saveCareer():savePrefs())) {
                    menu_.tune=before;
                    if (backup) career_=std::move(*backup);
                    else {
                        menu_.shopSpend=spend;
                        garageTuning_[unsigned(menu_.model)]=before;
                        progress=previous;
                    }
                    menu_.status="Save failed. Nothing was fitted.";
                } else if (menu_.driveInGarage && race_ && race_->racers.front().vehicle.model==menu_.model) {
                    activeTune_=menu_.tune;
                    auto& player=race_->racers.front().vehicle;
                    player.applyTune(activeTune_);
                    player.nitrousKg=std::min(player.nitrousKg,player.setup.nitrousCapacity);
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
