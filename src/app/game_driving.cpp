#include "race/ring.hpp"
#include "game.hpp"
#include "career_access.hpp"
#include "load_progress.hpp"
#include "geometry.hpp"

#include <cstdio>
#include <iostream>

namespace relay::app {

bool Game::routeAvailable(const Waypoint& destination) const {
    return waypointUnlocked(destination,careerCarRating(activeModel_,activeTune_).raceClass,
        menu_.careerMode?career_.level():careerMaximumLevel);
}

void Game::setMap(bool open) {
    if (mapOpen_ && !open) scene_.cameraCut();
    mapOpen_=open;
    if (open) {
        mapView_.previewDestination=false;
        mapFocus_=-1;
        const auto& places=layout_.waypoints();
        const auto focus=std::find_if(places.begin(),places.end(),[&](const Waypoint& place) {
            if (race_ && !race_->freeDrive()) return place.event==race_->track.venue();
            const auto& target=navigation_.target();
            return target && place.garage==target->garage && place.fuel==target->fuel &&
                rf::flatDistance(place.position,target->position)<.5f;
        });
        if (focus!=places.end()) mapFocus_=int(focus-places.begin());
        else mapView_.listOffset=0;
        audio_.silence(audioGain(menu_.audio.game));
    }
    if (platform_.window) SDL_ShowCursor(drivingView()?0:1);
}
void Game::fastTravelTo(const Waypoint& pin) {
    if (!mapOpen_ || screen_!=Screen::Race || !race_ || !race_->freeDrive() ||
        !routeAvailable(pin)) return;
    const auto arrival=layout_.travelArrival(pin);
    if (!arrival) return;
    auto& vehicle=race_->racers.front().vehicle;
    const auto& [position,heading]=*arrival;
    prepareCity(position);
    const auto departure=vehicle.state;
    vehicle.place(race_->world(),position,heading);
    try {
        prepareDrivingView(*race_,weather_.sample(),lightsOn_,
            menu_.careerMode?std::optional(career_.character()):std::nullopt);
    } catch (const LoadingAborted&) {
        vehicle.restoreMotion(race_->world(),departure);
        vehicle.settleWheelContacts(race_->terrain());
        throw;
    }
    race_->setArrivalHeading(heading);
    audio_.resetListener();
    step_=jsd::FixedStep(drivingStep,maxDrivingSteps);
    reverseHold_=resetNotice_=fuelNoticeTime_=0.f;
    reverseRequiresRelease_=waterReset_=false;
    impacts_.clear();
    effects_.clear();
    navigation_.clear();
    setMap(false);
    saveOpenPosition();
    if (menu_.careerMode) {
        recordCareerCar();
        saveCareer();
    }
    saveSession(false);
}

void Game::startRace(Venue venue,CarClass car,Tune tune,bool tournament,bool freeDrive,bool worldEvent,
        std::optional<RaceRules> rules) {
    const auto division=performanceClass(car,tune);
    if (!freeDrive && !raceUnlocked(venue,careerCarRating(car,tune).raceClass,
            menu_.careerMode?career_.level():careerMaximumLevel)) {
        menu_.status="Entry requires "+raceEntryRequirement(venue)+".";
        fuelNotice_=menu_.status;
        fuelNoticeTime_=3.8f;
        return;
    }
    if (rules) rules->performance=division;
    const auto grid=tournament?championship_.standings():initialGrid();
    const auto format=tournament?RaceFormat::Championship:menu_.careerMode && rules?RaceFormat::Career:
        worldEvent?RaceFormat::CityEvent:rules?RaceFormat::QuickRace:RaceFormat::TimeTrial;
    const auto event=raceEventKey(venue,format,rules);
    const RaceRules aiRules=rules.value_or(RaceRules{division,menu_.difficulty});
    auto next=std::make_unique<Race>(venue,car,tune,raceEventLaps(event),
        grid,freeDrive,tournament?RaceGrid::Championship:RaceGrid::Full,aiRules);
    next->racers.front().vehicle.bodyStyle=body_[unsigned(car)].installed;
    if (menu_.careerMode) {
        next->keepPlayerCondition();
        career_.car().install(next->racers.front().vehicle);
    } else if (worldEvent) {
        next->keepPlayerCondition();
        if (const auto& condition=openCondition_[unsigned(car)])
            condition->apply(next->racers.front().vehicle);
    }
    prepareCity(layout_.track(venue).at(freeDrive?-14.f:trackInfo(venue).type==EventType::Drag?-4.5f:-20.f).position,
        next.get());
    next->addCityScenery(scene_.cityArt());
    if (!freeDrive) next->racingLine();
    prepareDrivingView(*next,weather_.sample(),lightsOn_,
        menu_.careerMode?std::optional(career_.character()):std::nullopt);
    race_=std::move(next);
    activeEvent_=event;
    menu_.tournamentRace=tournament;
    menu_.worldReturn=worldEvent;
    activeRules_=rules;
    beginDriving(venue,car,tune);
}
std::pair<V3,V3> Game::openWorldSpawn(std::optional<Venue> after) const {
    if (after && (airportRace(*after) || northstarRace(*after))) {
        const auto& event=layout_.event(*after);
        return {event.position,event.forward};
    }
    const auto& course=layout_.track(after.value_or(Venue::River));
    const auto approach=course.at(!after?-74.f:course.closed()?9.f:course.length()+18.f);
    const auto lane=layout_.recoveryPoint(approach.position,approach.tangent);
    return !after && lastOpenPosition_?*lastOpenPosition_:lane;
}
std::unique_ptr<Race> Game::prepareOpenWorldRace(CarClass model,Tune tune,const std::pair<V3,V3>& spawn,
                                                  const OwnedCar* owner,const DrivingCondition* condition) {
    auto next=std::make_unique<Race>(layout_,model,tune,spawn.first,spawn.second);
    auto& player=next->racers.front().vehicle;
    player.bodyStyle=body_[unsigned(model)].installed;
    if (owner) {
        next->keepPlayerCondition();
        owner->install(player);
    }
    if (condition) condition->apply(player);
    prepareCity(spawn.first,next.get());
    next->addCityScenery(scene_.cityArt());
    return next;
}
void Game::startOpenWorld(std::optional<Venue> after) {
    const auto start=openWorldSpawn(after);
    const auto& saved=openCondition_[unsigned(menu_.model)];
    auto next=prepareOpenWorldRace(menu_.model,menu_.tune,start,nullptr,saved?&*saved:nullptr);
    prepareDrivingView(*next,weather_.sample(),lightsOn_);
    race_=std::move(next);
    menu_.tournamentRace=menu_.worldReturn=false;
    beginDriving(layout_.district(start.first),menu_.model,menu_.tune);
}
void Game::saveOpenPosition() {
    if (!race_ || !race_->openWorld()) return;
    const auto& car=race_->racers.front().vehicle;
    openCondition_[unsigned(car.model)].emplace(car);
    lastOpenPosition_=layout_.recoveryPoint(car.state.position,rf::transformVector(car.pose(1.f),{0,0,1}));
}
void Game::beginDriving(Venue venue,CarClass car,Tune tune) {
    pollLoadEvents(platform_);
    recordedFinish_.reset();
    finishCondition_.reset();
    if (race_->freeDrive()) {
        activeEvent_.reset();
        activeRules_.reset();
    }
    race_->racers[0].vehicle.setAutomatic(menu_.automaticTransmission);
    race_->racers[0].vehicle.bodyStyle=menu_.careerMode?career_.car().body.installed:body_[unsigned(car)].installed;
    step_=jsd::FixedStep(drivingStep,maxDrivingSteps);
    reverseHold_=0;
    reverseRequiresRelease_=false;
    resetNotice_=fuelNoticeTime_=0.f;
    menu_.status.clear();
    menu_.payout={};
    setMap(false);
    previousCountdown_=int(std::ceil(race_->countdown()));
    activeModel_=car; activeVenue_=venue; activeTune_=tune;
    rememberCar(persistence_,car);
    if (race_->freeDrive()) {
        const auto& target=navigation_.target();
        if (target && !routeAvailable(*target)) navigation_.clear();
        navigation_.update(cityLayout(),race_->racers.front().vehicle.state.position);
    }
    impacts_.clear(); effects_.clear();
    audio_.beginRace(audioGain(menu_.audio.game));
    show(Screen::Race); scene_.cameraCut();
}

void Game::recordPlayerFinish() {
    if (!race_ || !activeEvent_ || recordedFinish_) return;
    const auto& player=race_->racers.front();
    const auto total=timeMilliseconds(player.progress.finish);
    const auto lap=timeMilliseconds(player.progress.best);
    if (!total || !lap) return;
    finishCondition_.emplace(player.vehicle);
    const auto order=race_->order();
    const auto place=unsigned(std::find(order.begin(),order.end(),0u)-order.begin())+1u;
    recordedFinish_=records_.record(*activeEvent_,{total,lap,player.vehicle.model,place,unsigned(race_->racers.size())});
    if (persistence_.empty() || recordsSaveBlocked_ || (!recordedFinish_->rank && !recordedFinish_->bestLap)) return;
    try {
        records_.save(persistence_/"race-records.txt");
        recordsNotice_.clear();
    } catch (const std::exception& error) {
        recordsNotice_="Race records could not be saved. New times are available for this session.";
        std::cerr<<"Apex Relay could not save race-records.txt: "<<error.what()<<'\n';
    }
}
void Game::complete() {
    if (!race_ || screen_!=Screen::Race || !race_->finished()) return;
    recordPlayerFinish();
    if (menu_.worldReturn && !menu_.careerMode)
        openCondition_[unsigned(activeModel_)]=finishCondition_.value_or(DrivingCondition(race_->racers.front().vehicle));
    if (menu_.tournamentRace) {
        const auto order=race_->order();
        championship_.score(std::span{order.data(),race_->racers.size()},race_->classified());
        saveSeries();
    }
    if (menu_.careerMode) {
        recordCareerCar();
        const auto order=race_->order();
        if (race_->racers.front().progress.finish>0.f)
            menu_.payout=career_.finish(activeVenue_,careerRules_,unsigned(std::find(order.begin(),order.end(),0u)-order.begin()));
        saveCareer();
    }
    resultShot_=0;
    resultShotTime_=0.f;
    show(Screen::Results);
    saveSession(false);
}
void Game::tickResults(float dt) {
    std::vector<RoadsideImpact> roadside;
    step_.advance(dt,[&](float h) {
        race_->tick(h,{});
        const auto hits=race_->takeRoadsideImpacts();
        effects_.sampleTires(*race_,race_->openWorld()?&scene_.cityArt().pavingGrid:nullptr);
        audio_.updateVehicleAudio(h,*race_,audioGain(menu_.audio.game)*.73f,false,hits);
        roadside.insert(roadside.end(),hits.begin(),hits.end());
    });
    impacts_=race_->takeImpacts();
    effects_.update(*race_,impacts_,dt,roadside);
    resultShotTime_+=dt;
    if (resultShotTime_>=resultShotLength_[resultShot_]) {
        resultShotTime_-=resultShotLength_[resultShot_];
        resultShot_=(resultShot_+1u)%unsigned(resultShotLength_.size());
        if (resultShot_==1) {
            const auto& player=race_->racers.front();
            roadsideStation_=player.progress.projection.s+std::clamp(player.vehicle.speed*1.72f,12.f,45.f);
        }
        scene_.cameraCut();
    }
}

bool Game::resetCar(bool service) {
    if (!race_) return false;
    auto& car=race_->racers.front().vehicle;
    const bool empty=car.fuel<=.001f;
    const bool world=bool(race_->openWorld());
    if (world) navigation_.update(cityLayout(),car.state.position);
    const auto route=world && navigation_.target() && !navigation_.arrived() && !navigation_.unavailable()
        ?navigation_.path():std::span<const V3>{};
    const bool repair=service && race_->freeDrive() && !menu_.careerMode;
    if (!race_->resetPlayer(repair?ResetMode::Service:ResetMode::Position,route)) {
        if (race_->freeDrive() || (race_->countdown()<=0.f && !race_->finished() && !race_->racers.front().progress.done())) {
            fuelNotice_="NO CLEAR RESET POINT";
            fuelNoticeTime_=2.5f;
        }
        return false;
    }
    audio_.resetListener();
    fuelNoticeTime_=0.f;
    if (world) navigation_.update(cityLayout(),car.state.position);
    if (repair) {
        fuelNotice_=empty && world?"CAR SERVICED   /   TRAVEL RESERVE ADDED":"CAR SERVICED";
        fuelNoticeTime_=3.f;
    }
    reverseHold_=0.f;
    reverseRequiresRelease_=false;
    resetNotice_=2.f;
    waterReset_=false;
    effects_.resetPlayerTrail();
    scene_.cameraCut();
    return true;
}

void Game::tick(float dt,const Input& input,const DrivingAdvance* prepared) {
    if (!race_ || screen_!=Screen::Race || mapOpen_) return;
    auto& player=race_->racers[0].vehicle;
    fuelNoticeTime_=std::max(0.f,fuelNoticeTime_-dt);
    if (race_->freeDrive() && input.ui.accept) {
        const auto* site=cityLayout().nearbyFuel(player.state.position);
        if (site && fuelBayReady(player,*site)) {
            refuel(*site);
            return;
        }
        for (const auto& facility:cityLayout().garages()) {
            if (menu_.careerMode && (facility.kind==Facility::Tuning || facility.kind==Facility::BodyWorks) &&
                !workshopAccess(&facility,true).permits(career_.level())) continue;
            if (garageAccess(player,facility)!=GarageAccess::Ready) continue;
            if (facility.dealer()) enterDealer(facility.kind);
            else if (facility.kind==Facility::Repair) openRepair(false,&facility);
            else if (facility.kind==Facility::Safehouse) enterSafehouse(facility);
            else enterGarage(facility);
            return;
        }
    }
    if (race_->openWorld() && input.ui.accept) {
        const auto ring=raceRing(*race_->openWorld(),player.state.position,player.state.velocity,
            careerCarRating(activeModel_,activeTune_).raceClass,menu_.careerMode?career_.level():careerMaximumLevel);
        if (ring && ring->action==RingAction::Ready) {
            if (menu_.careerMode) chooseCareerEvent(ring->venue);
            else {
                saveOpenPosition();
                startRace(ring->venue,activeModel_,activeTune_,false,false,true);
            }
            return;
        }
    }
    resetNotice_=std::max(0.f,resetNotice_-dt);
    if (input.recover || input.service) {
        // Position-only wins if both keys arrive in the same frame.
        const bool service=input.service && !input.recover;
        if (resetCar(service) && service && menu_.careerMode && race_->freeDrive()) {
            // Offer the existing paid services at the safe reset position. A tow
            // would take the car to a different road, losing the chosen heading.
            openRepair(false);
            return;
        }
    }
    if (input.lights) race_->carLights=lightsOn_=!lightsOn_;
    if (input.camera) {
        view_=static_cast<CameraView>(cycle(unsigned(view_),1,unsigned(CameraView::Count)));
        scene_.cameraCut();
    }
    if (input.transmission && !player.spec().electric) toggleTransmission();
    DrivingAdvance local;
    if (!prepared) {
        local=advanceDriving(dt,input);
        prepared=&local;
    }
    if (prepared->skipped) {
        complete();
        return;
    }
    if (race_->waterRecoveries()!=prepared->waterRecoveries) {
        audio_.resetListener();
        reverseHold_=0.f;
        reverseRequiresRelease_=false;
        resetNotice_=2.8f;
        waterReset_=true;
        effects_.resetPlayerTrail();
        scene_.cameraCut();
    }
    const int countdown=int(std::ceil(race_->countdown()));
    if (countdown<previousCountdown_) {
        audio_.cue(countdown==0);
        previousCountdown_=countdown;
    }
    impacts_=race_->takeImpacts();
    effects_.update(*race_,impacts_,dt,prepared->roadside);
    if (race_->freeDrive()) navigation_.update(cityLayout(),player.state.position);
    if (menu_.careerMode) {
        careerTrip_+=player.speed*dt;
        if (careerTrip_>=1000.f) {
            const auto km=unsigned(careerTrip_*.001f);
            career_.car().kilometres=std::min(9999999u,career_.car().kilometres+km);
            careerTrip_-=1000.f*float(km);
        }
        careerSaveTime_+=dt;
        if (careerSaveTime_>=22.f) {
            careerSaveTime_=0.f;
            // career.txt has no respawn field. Leave the all-street recovery
            // search to transitions that actually need a return position.
            recordCareerCar(false);
            saveCareer(true);
        }
    }
    recordPlayerFinish();
    complete();
}

// Shared by the synchronous transition path and the worker. Do not touch
// platform, presentation, persistence or renderer resources from this step.
DrivingAdvance Game::advanceDriving(float dt,const Input& input) {
    DrivingAdvance result;
    auto& player=race_->racers[0].vehicle;
    if (input.shift) player.shift(input.shift);
    const bool brake=input.brake>.28f && input.gas<.10f;
    const bool nearStop=rf::flatDistance({},player.state.velocity)<1.25f;
    if (!brake) reverseRequiresRelease_=false;
    else if (!nearStop && player.gear>=0) reverseRequiresRelease_=true;
    reverseHold_=(brake && nearStop && !reverseRequiresRelease_)?reverseHold_+dt:0.f;
    const bool reversing=brake && (reverseHold_>.27f || player.gear<0);
    Control control{reversing?input.brake*.72f:input.gas,reversing?0.f:input.brake,input.steer,input.hand,reversing,
        player.hasNitrous()?input.overdrive:0.f,input.digitalSteering,true};
    if (input.ui.accept && race_->skipFinishSequence()) {
        result.skipped=true;
        return result;
    }
    result.waterRecoveries=race_->waterRecoveries();
    // Navigation is stable until the driving job joins. Pass a borrowed view
    // only for this step, including automatic boundary and water recovery.
    const auto route=race_->openWorld()?navigation_.path():std::span<const V3>{};
    step_.advance(dt,[&](float h) {
        race_->tick(h,control,false,route);
        const auto hits=race_->takeRoadsideImpacts();
        audio_.updateVehicleAudio(h,*race_,audioGain(menu_.audio.game),input.horn,hits);
        result.roadside.insert(result.roadside.end(),hits.begin(),hits.end());
        effects_.sampleTires(*race_,race_->openWorld()?&scene_.cityArt().pavingGrid:nullptr);
    });
    return result;
}

} // namespace relay::app
