#include "game.hpp"
#include "performance_trace.hpp"
#include "scene/view_bounds.hpp"
#include <cmath>
#include <fstream>
#include <iostream>
#include <jsd/project.hpp>
#include <sstream>
#include <vector>

namespace relay::app {

void Game::verifySession() {
    const auto require=[](bool condition,const char* message) {
        if (!condition) throw std::runtime_error(message);
    };
    require(!menu_.hasManualSave && !menu_.canContinue,"An empty profile already had a checkpoint");
    constexpr auto selected=productionCar;
    require(menu_.model==selected,"The default model was not the Daybreak 20");
    constexpr auto chargerIndex=unsigned(UpgradePart::Supercharger);
    Controls mouse(platform_);
    SDL_Event wheel{};
    wheel.wheel.type=vl::sdl::mouseWheel;
    wheel.wheel.y=2;
    require(SDL_PushEvent(&wheel)==1,"Could not submit the preview scroll");
    const auto scroll=mouse.poll(canOrbit(),false,false);
    require(scroll.orbit.zoom==2.f && !scroll.ui.mapZoom,"Scrolling the title did not zoom its camera");
    const auto titleStart=render(1.f/60.f,{},false);
    const auto titleZoom=render(1.f/60.f,scroll,false);
    require(rf::distance(titleStart.position,titleZoom.position)>1.f,"The title camera did not move on scroll");
    act({TitleGarage});
    const auto garageStart=render(1.f/60.f,{},false);
    const auto garageZoom=render(1.f/60.f,scroll,false);
    require(rf::distance(garageStart.position,garageZoom.position)>1.f,"The garage camera did not zoom");
    SDL_Event button{};
    button.button.type=vl::sdl::mouseDown;
    button.button.button=sdl::rightMouse;
    require(SDL_PushEvent(&button)==1,"Could not start the right-button camera pan");
    require(mouse.poll(canOrbit(),false,false).orbit.panning,"Right drag did not start panning");
    SDL_Event motion{};
    motion.motion.type=vl::sdl::mouseMotion;
    motion.motion.xrel=48;
    require(SDL_PushEvent(&motion)==1,"Could not submit right-button motion");
    const auto drag=mouse.poll(canOrbit(),false,false);
    require(drag.orbit.panning && drag.orbit.panX>0.f && !drag.orbit.dragging && !drag.ui.clearWaypoint,
        "Panning the garage camera leaked to map or orbit input");
    const auto garagePan=render(1.f/60.f,drag,false);
    require(rf::distance(garagePan.position,garageZoom.position)>.18f &&
        rf::dot(garagePan.direction,garageZoom.direction)>.999f,"Right drag did not translate the garage camera");
    button.button.type=vl::sdl::mouseUp;
    require(SDL_PushEvent(&button)==1,"Could not release the right button");
    require(!mouse.poll(canOrbit(),false,false).orbit.panning,"The preview kept panning after release");
    act({GarageEngineMap});
    act({GarageModel});
    require(menu_.model==selected,"The normal garage changed model through the developer control");
    menu_.developmentGarage=true;
    for (std::size_t i=1;i<=playableCars.size();++i) {
        act({GarageModel});
        require(menu_.model==playableCars[i%playableCars.size()],"The developer garage did not cycle its whole fleet");
    }
    require(menu_.tune.power==1u,"Selecting other models discarded their saved tuning");
    act({GarageModel,-1});
    require(menu_.model==playableCars.back(),"The developer garage did not wrap backwards");
    act({GarageModel});
    menu_.driveInGarage=true;
    act({GarageModel});
    require(menu_.model==selected,"A drive-in workshop changed the vehicle model");
    menu_.driveInGarage=false;
    menu_.developmentGarage=false;
    act({GaragePaint});
    require(screen_==Screen::PaintShop,"The garage did not open the paint studio");
    act({PaintSelect});
    require(bodyPartsForCar().installed.paint==0u,"A paint preview was saved without applying it");
    act({PaintApply});
    goBack();
    act({GarageTuning});
    act({int(chargerIndex),1,int(UpgradeTier::Performance)});
    require(screen_==Screen::Tuning && menu_.tune.parts[chargerIndex]==UpgradeTier::Performance,
        "The supercharger was not purchasable through the performance workshop");
    goBack();
    if (audio_.available()) {
        const auto track=audio_.radioInfo();
        require(menu_.radioOn && menu_.radioAvailable && !track.track.empty(),
            "The workshop did not have an active radio catalogue");
        const auto nextKey=[&](bool mapOpen) {
            SDL_Event input{};
            input.key.type=vl::sdl::keyDown;
            input.key.keysym={sdl::keypadPlus,'+',0,0};
            require(SDL_PushEvent(&input)==1,"Could not submit the workshop song shortcut");
            return mouse.poll(canOrbit(),false,mapOpen);
        };
        const auto music=nextKey(false);
        require(music.radioNext,"Keypad Plus did not request the next workshop track");
        updateMusic(music);
        const auto next=audio_.radioInfo();
        require(next.station==track.station && next.track!=track.track &&
            radioToast_.track==next.track,"The workshop did not play and identify the next song");
        const auto mapZoom=nextKey(true);
        require(mapZoom.ui.mapZoom==1 && !mapZoom.radioNext,"The music shortcut consumed map zoom");
        SDL_Event dash{};
        dash.key.type=vl::sdl::keyDown;
        dash.key.keysym={56,'-',0,0}; // German ISO dash, regardless of the US scancode name.
        SDL_Event dashText{};
        dashText.text.type=vl::sdl::textInput;
        dashText.text.text[0]='-';
        const auto muteKey=[&](bool mapOpen) {
            require(SDL_PushEvent(&dash)==1 && SDL_PushEvent(&dashText)==1,"Could not submit German dash");
            return mouse.poll(canOrbit(),false,mapOpen);
        };
        updateMusic(muteKey(false));
        require(menu_.radioMuted && menu_.radioOn && loadPreferences(persistence_).menu.radioMuted &&
            audio_.radioInfo().track==next.track,"Radio mute did not preserve the playing track and power");
        updateMusic(muteKey(false));
        require(!menu_.radioMuted && !loadPreferences(persistence_).menu.radioMuted,"Radio unmute was not saved");
        const auto mapDash=muteKey(true);
        require(mapDash.ui.mapZoom==-1 && !mapDash.radioMute,"Dash toggled radio mute on the map");
        const auto volume=menu_.audio.radio;
        menu_.audio.radio=0u;
        syncAudioSettings();
        updateMusic(nextKey(false));
        require(audio_.radioInfo().track==next.track && radioToastTime_==0.f,
            "A muted workshop radio accepted the skip shortcut");
        menu_.audio.radio=volume;
        syncAudioSettings();
    }
    const auto garageProfile=loadPreferences(persistence_);
    require(menu_.model==selected && garageProfile.menu.model==selected &&
        garageProfile.tuning[unsigned(selected)].power==1u &&
        garageProfile.tuning[unsigned(selected)].parts[chargerIndex]==UpgradeTier::Performance &&
        garageProfile.workshop[unsigned(selected)].has(UpgradePart::Supercharger,UpgradeTier::Performance) &&
        garageProfile.body[unsigned(selected)].installed.paint==1u,
        "The garage did not save the Daybreak 20 and its tune");
    goBack();
    act({TitleOpenWorld});
    require(screen_==Screen::Difficulty,"Open World did not show difficulty selection");
    act({int(DriverSkill::Expert)});
    require(screen_==Screen::Race && race_->openWorld() && race_->racers.front().vehicle.model==selected,
        "Open World did not start with the Daybreak 20");
    {
        const auto& home=cityLayout().facility(Facility::Safehouse);
        const auto& street=cityLayout().streets()[home.approach.street];
        auto& current=race_->racers.front().vehicle;
        const auto original=current.state.position;
        const auto originalHeading=rf::transformVector(current.pose(1.f),{0,0,1});
        require(std::ranges::any_of(layout_.waypoints(),[&](const Waypoint& pin) {
            return pin.facility==Facility::Safehouse && rf::distance(pin.position,home.stall())<.05f;
        }),"The safehouse does not have a map destination");
        const auto ray=[&](float x) {
            return race_->world().rayCast(home.at(x,home.apron)+V3{0,.82f,0},
                home.at(x,-10.f)+V3{0,.82f,0},{current.body,false});
        };
        require(!ray(0.f) && ray(GarageSite::doorHalfWidth+.8f),
            "The safehouse entrance does not match its collision geometry");
        const auto parkingApproach=home.at(0.f,home.apron+1.9f);
        current.place(race_->world(),{parkingApproach.x,cityLayout().streetElevation(street,home.approach.along,
            home.streetSide*(street.halfWidth-1.9f)),parkingApproach.z},home.outward*-1.f);
        Input enter;
        enter.ui.accept=true;
        tick(0.f,enter);
        require(screen_==Screen::Race,"The safehouse opened from outside its bay");
        for (unsigned frame=0;frame<520 && garageAccess(current,home)!=GarageAccess::Ready;++frame) {
            const float depth=rf::dot(current.state.position-home.door,home.outward);
            const float speed=rf::dot(current.state.velocity,home.outward*-1.f);
            const float target=depth<-5.65f?0.f:3.6f;
            Input drive;
            drive.gas=rf::clamp((target-speed)*.32f,0.f,.49f);
            drive.brake=rf::clamp((speed-target)*.39f);
            tick(1.f/60.f,drive);
        }
        require(garageAccess(current,home)==GarageAccess::Ready,"The safehouse bay is not reachable by driving");
        current.damage.body=.17f;
        tick(0.f,enter);
        require(screen_==Screen::Safehouse && safehouseCars_[safehouseSelection_]==selected,
            "The safehouse showroom did not open on the current car");
        render(1.f/60.f,{},false);
        act({SafehouseBrowse,1});
        const auto alternate=safehouseCars_[safehouseSelection_];
        require(alternate!=selected && menu_.model==selected,"Browsing the safehouse changed the active car");
        act({SafehouseDrive});
        require(screen_==Screen::Race && activeModel_==alternate && home.parked(race_->racers.front().vehicle.state.position),
            "Driving the selected car did not resume at the safehouse");
        tick(0.f,enter);
        act({SafehouseBrowse,-1});
        act({SafehouseDrive});
        auto& restored=race_->racers.front().vehicle;
        require(screen_==Screen::Race && restored.model==selected && std::abs(restored.damage.body-.17f)<1e-5f &&
            rf::dot(rf::transformVector(restored.pose(1.f),{0,0,1}),home.outward)>.98f,
            "The stored car failed to retain its condition or the exit facing");
        restored.damage.body=0.f;
        restored.place(race_->world(),{original.x,cityLayout().elevation(original.x,original.z),original.z},originalHeading);
        race_->racers.front().progress.relocate(race_->track,restored.state.position);
        std::cout<<"Private garage driving access, showroom and stored car swap verified\n";
    }
    {
        const auto& art=scene_.cityArt();
        const auto& city=cityLayout();
        require(art.industrialDistrict && art.palisadeCenter &&
            rf::flatDistance(*art.industrialDistrict,*art.palisadeCenter)>200.f,
            "The two new districts are missing or overlap");
        std::vector<unsigned> industrialStreets,neighborhoodStreets;
        unsigned factories=0,rowBuildings=0,localShops=0;
        for (const auto& building:art.mapBuildings) {
            if (!building.industrial && !building.palisadeRow) continue;
            require(building.industrial!=building.palisadeRow && building.sourceStreet &&
                *building.sourceStreet<city.streets().size() && building.streetAccess &&
                !city.highway().reserves(building.center,std::hypot(building.halfWidth,building.halfDepth)),
                "A district building has conflicting placement or no safe street access");
            auto& streets=building.industrial?industrialStreets:neighborhoodStreets;
            if (std::ranges::find(streets,*building.sourceStreet)==streets.end()) streets.push_back(*building.sourceStreet);
            factories+=building.industrial;
            rowBuildings+=building.palisadeRow;
            localShops+=building.palisadeRow && building.commercial;
        }
        require(factories>=8 && industrialStreets.size()>=3 && art.industrialChimneys.size()>=4,
            "Foundry Works is missing its connected factory sites or chimneys");
        require(rowBuildings>=12 && neighborhoodStreets.size()>=3 && localShops>=2,
            "Palisade Row is missing its street-facing buildings or storefronts");
        setMap(true);
        render(1.f/60.f,{},false);
        setMap(false);
        std::cout<<factories<<" industrial buildings, "<<art.industrialChimneys.size()<<" chimneys, and "
            <<rowBuildings<<" Palisade Row buildings with "<<localShops<<" storefronts verified\n";
    }
    {
        const auto& art=scene_.cityArt();
        const auto& city=cityLayout();
        require(art.walkwayLights.size()>=30 && std::ranges::all_of(art.walkwayLights,[&](unsigned index) {
            const auto& lamp=art.lights.at(index);
            return lamp.type==gfx::LightType::Spot && lamp.direction.y<-.65f &&
                city.roadClearance(lamp.position)>1.f && city.sidewalkClearance(lamp.position)<0.f &&
                art.roadsideLightOwners.at(index)<art.roadsideSigns.size();
        }),"Sidewalk spotlights are missing, obstruct traffic, or have no supporting pole");
        const auto keySpots=std::ranges::count_if(art.monumentSpots,[](const MonumentSpot& fixture) {
            return !fixture.accent;
        });
        require(keySpots>=16 && art.monumentSpots.size()>=std::size_t(keySpots)+16u &&
            std::ranges::all_of(art.monumentSpots,[](const MonumentSpot& fixture) {
            const auto& spot=fixture.light;
            return spot.type==gfx::LightType::Spot && std::abs(spot.direction.y)>.05f && spot.intensity>0.f;
        }),"Historic monument spotlights do not illuminate their structures");
        const auto savedGraphics=menu_.graphics;
        const auto savedWeather=race_->weather();
        const bool savedCarLights=race_->carLights;
        menu_.graphics=graphics(GraphicsPreset::Minimal);
        setGraphics();
        race_->carLights=false;
        const auto& spot=art.monumentSpots.front().light;
        const auto approach=rf::normalized(V3{spot.direction.x,0.f,spot.direction.z});
        const auto eye=spot.position-approach*9.f+V3{0,2.4f,0};
        const gfx::Camera camera{eye,rf::normalized(spot.position+spot.direction*7.f-eye),61.f};
        const auto lightFrame=[&](float hour) {
            WeatherFrame clear;
            clear.hours=hour;
            scene_.cameraCut();
            race_->setWeather(clear);
            scene_.race(*race_,effects_,CameraView::Chase,1.f,1.f/60.f,{},&camera);
            renderer_.end();
            return renderer_.statistics();
        };
        const auto day=lightFrame(12.f);
        const auto night=lightFrame(23.f);
        require(night.localLights>day.localLights && night.localShadowMaps==0,
            "Night illumination did not reach the monuments within the Minimal shadow budget");
        menu_.graphics=savedGraphics;
        setGraphics();
        race_->setWeather(savedWeather);
        race_->carLights=savedCarLights;
        scene_.cameraCut();
        std::cout<<art.walkwayLights.size()<<" sidewalk lights, "<<keySpots<<" monument key lights and "<<
            art.monumentSpots.size()-std::size_t(keySpots)<<" accent lights verified, with "<<day.localLights<<" local lights at noon and "<<
            night.localLights<<" at night from the monument camera\n";
    }
    FramePhases trafficArt;
    {
        const FrameMeasurement measure(trafficArt);
        for (const auto model:AmbientTraffic::spawnModels) scene_.vehicleArt(model);
    }
    require(trafficArt.assets.reads==0,"First use of traffic vehicle art read from an asset package");
    auto& car=race_->racers.front().vehicle;
    require(car.bodyStyle.paint==1u,"The paint selection did not make it into Open World");
    const auto previousView=view_;
    view_=CameraView::Cockpit;
    scene_.cameraCut();
    const auto driver=render(1.f/60.f,{},false);
    const auto seatedEye=rf::transformPoint(car.pose(1.f),scene_.vehicleArt(car.model).driverEye());
    require(rf::distance(driver.position,seatedEye)<.14f &&
        rf::dot(driver.direction,rf::transformVector(car.pose(1.f),{0,0,1}))>.94f,
        "The Daybreak 20 cockpit camera missed the driver's seat");
    const float buildingDistance=scene_detail::buildingViewDistance(renderer_.settings().effective.viewDistance,
        menu_.graphics.materialDetail>=3);
    require(driver.farPlane==buildingDistance,"The open-world camera does not reach the skyline distance");
    view_=previousView;
    scene_.cameraCut();
    car.fuel=car.spec().tank*.31f;
    car.damage.body=.23f;
    const auto body=car.bodyStyle;
    const auto cityPosition=car.state.position;
    const auto fuel=car.fuel;
    const auto destination=layout_.facilityWaypoint(Facility::BodyWorks);
    navigation_.select(cityLayout(),cityPosition,destination);
    weather_.advance(211.);
    const auto weatherTime=weather_.sample().seconds;
    show(Screen::Pause);
#ifndef NDEBUG
    Input openWorldConditions;
    openWorldConditions.ui.navigate=-1;
    openWorldConditions.ui.accept=true;
    render(1.f/60.f,openWorldConditions,false);
    require(screen_==Screen::DebugWeather,"Debug pause did not open world conditions");
    Input midnight;
    midnight.ui.adjust=-1;
    render(1.f/60.f,midnight,false);
    require(race_->weather().minuteOfDay()==0 && race_->weather().seconds==weatherTime,
        "Debug time did not select midnight without moving the simulation clock");
    Input manualWeather;
    manualWeather.ui.navigate=1;
    manualWeather.ui.adjust=-1;
    render(1.f/60.f,manualWeather,false);
    act({DebugWeatherCondition,-1});
    require(race_->weather().kind==Weather::HeavyRain && race_->weather().rain==1.f &&
        race_->weather().wetness==1.f && race_->weather().secondsUntilChange<0.f,
        "Debug weather did not replace the weather and road grip while paused");
    goBack();
    require(screen_==Screen::Pause,"Returning from debug world conditions did not stay paused");
#endif
    act({7});
    require(menu_.hasManualSave,"Save Game did not create its slot");
    act({9});
    require(screen_==Screen::Title && menu_.canContinue,"Pause did not save and return to the title");
    act({0});
    require(screen_==Screen::Race && race_->openWorld() && menu_.difficulty==DriverSkill::Expert &&
        race_->racers.front().vehicle.model==selected &&
        race_->racers.front().vehicle.setup.superchargerBoostBar>0.f &&
        rf::length(race_->racers.front().vehicle.state.position-cityPosition)<.002f &&
        race_->racers.front().vehicle.fuel==fuel && race_->racers.front().vehicle.bodyStyle==body &&
        std::abs(race_->racers.front().vehicle.damage.body-.23f)<1e-5f &&
        weather_.sample().seconds==weatherTime && navigation_.target() &&
        navigation_.target()->name==destination.name,"Continue did not restore the full open-world session");
#ifndef NDEBUG
    require(weather_.debugTime()==DebugTimeOfDay::Live && !weather_.debugWeather() &&
        race_->weather().secondsUntilChange>=0.f,"Debug overrides leaked into the saved forecast");
#endif

    Input enter;
    enter.ui.accept=true;
    const auto& restricted=layout_.event(Venue::ExchangeCircuit);
    race_->racers.front().vehicle.place(race_->world(),restricted.position,restricted.forward);
    tick(1.f/60.f,enter);
    require(race_->openWorld() && menu_.status.starts_with("Eligible classes "),
        "An upgraded car entered an event outside its class");
    const auto& start=layout_.event(Venue::MeridianCircuit);
    race_->racers.front().vehicle.place(race_->world(),start.position,start.forward);
    tick(1.f/60.f,enter);
    require(!race_->openWorld() && race_->racers.size()==fieldSize && menu_.worldReturn,
        "An Open World race did not enter with seven opponents");
    for (unsigned i=2;i<fieldSize;++i)
        require(race_->opponent(i).pace>race_->opponent(i-1).pace &&
            race_->opponent(i).reaction>race_->opponent(i-1).reaction,"The opponents do not form a skill ladder");
    const auto expertPace=race_->opponent(1).pace;
    for (unsigned i=0;i<690;++i) race_->tick(1.f/120.f,{.throttle=.6f});
    const auto rival=race_->racers[3].vehicle.state;
    const auto clock=race_->elapsed();
    const auto distance=race_->racers[3].progress.distance;
    require(saveSession(false),"The race checkpoint could not be written");
    race_.reset();
    show(Screen::Title);
    act({0});
    require(screen_==Screen::Race && race_ && race_->racers.size()==fieldSize && race_->elapsed()==clock &&
        rf::length(race_->racers[3].vehicle.state.position-rival.position)<.002f &&
        rf::length(race_->racers[3].vehicle.state.velocity-rival.velocity)<.002f &&
        race_->racers[3].progress.distance==distance,"Continue did not restore the active race grid");

    jsd::project::atomicWrite(persistence_/"continue.txt","APEX_RELAY_SESSION 2\n");
    const auto* previousRace=race_.get();
    loadSession(false);
    require(race_.get()==previousRace && menu_.status=="Could not load this save.",
        "A damaged checkpoint changed the active game");
    show(Screen::Pause);
    act({8});
    require(screen_==Screen::Race && race_->openWorld() && race_->racers.front().vehicle.fuel==fuel,
        "Load Game did not restore the independent manual slot");
    show(Screen::Title);
    act({TitleGarage});
    act({GarageTuning});
    act({int(chargerIndex),1,int(UpgradeTier::Factory)});
    require(menu_.tune.parts[chargerIndex]==UpgradeTier::Factory &&
        performanceParts().has(UpgradePart::Supercharger,UpgradeTier::Performance),
        "Refitting the factory intake lost the purchased supercharger");
    goBack();
    goBack();
    act({TitleCareer});
    require(screen_==Screen::Difficulty,"Career did not require a difficulty");
    act({int(DriverSkill::Rookie)});
    {
        const auto& home=cityLayout().facility(Facility::Safehouse);
        const auto initialCareer=career_;
        const auto secondCar=playableCars[1];
        for (unsigned win=0;win<512 && career_.funds()<carPrice(secondCar);++win)
            career_.finish(Venue::MeridianCircuit,{PerformanceClass::Street,DriverSkill::Rookie},0);
        require(career_.purchase(secondCar),"Could not prepare a second career safehouse car");
        career_.car().tune.power=1u;
        career_.car().body.installed.paint=2u;
        career_.select(selected);
        startCareerWorld(std::pair{home.stall(),home.outward});
        race_->racers.front().vehicle.damage.body=.26f;
        tick(0.f,enter);
        require(screen_==Screen::Safehouse && safehouseCars_==career_.garage() && safehouseCars_.size()==2u,
            "The career safehouse did not limit its showroom to owned cars");
        act({SafehouseBrowse,1});
        act({SafehouseDrive});
        const auto persisted=Career::load(persistence_/"career.txt");
        require(screen_==Screen::Race && activeModel_==secondCar && activeTune_.power==1u &&
            race_->racers.front().vehicle.bodyStyle.paint==2u && home.parked(race_->racers.front().vehicle.state.position) &&
            persisted && persisted->active()==secondCar && persisted->owned(selected) &&
            std::abs(persisted->owned(selected)->wear.body-.26f)<1e-5f,
            "The safehouse did not persist the parked car or restore the cars' saved configurations");
        career_=initialCareer;
        careerHub();
        std::cout<<"Private garage career ownership and saved car condition verified\n";
    }
    act({1});
    act({3});
    require(screen_==Screen::Race && menu_.careerMode && race_->racers.size()==fieldSize &&
        race_->opponent(1).pace<expertPace && activeRules_->skill==DriverSkill::Rookie,
        "Career did not use the selected difficulty for its seven opponents");
    careerHub(true);
    show(Screen::Tournament);
    act({0});
    require(screen_==Screen::Difficulty,"A championship started from the legacy hub did not require a difficulty");
    act({int(DriverSkill::Skilled)});
    act({0});
    require(screen_==Screen::Race && championship_.difficulty==DriverSkill::Skilled &&
        race_->racers.size()==fieldSize && saveSession(false),"Championship grid or autosave failed");
    race_.reset();
    show(Screen::Title);
    act({0});
    require(screen_==Screen::Race && menu_.tournamentRace && menu_.difficulty==DriverSkill::Skilled &&
        race_->racers.size()==fieldSize,"Championship checkpoint did not restore the grid and difficulty");

    struct ReverseLamps final : gfx::SceneObserver {
        unsigned lights{};
        void lightSubmitted(const gfx::Light& lamp) override {
            if (lamp.radius==9.f && std::abs(lamp.color.g-.98f*lamp.color.r)<1e-5f &&
                std::abs(lamp.color.b-.90f*lamp.color.r)<1e-5f) ++lights;
        }
    } reverse;
    const auto checkReverse=[&](int gear,unsigned count) {
        race_->carLights=false;
        race_->racers.front().vehicle.gear=gear;
        reverse.lights=0;
        renderer_.observe(&reverse);
        render(1.f/60.f,{});
        renderer_.observe(nullptr);
        require(reverse.lights==count,"Reverse light did not match the gear and lamp condition");
    };
    checkReverse(1,0);
    checkReverse(-1,2);
    race_->racers.front().vehicle.damage.detached|=crashPart(CrashPart::RightTaillight);
    checkReverse(-1,1);
    std::cout<<"Daybreak 20, paint, performance tunes, manual save, Continue, active race state, seven opponents, all start modes and reverse lamps verified\n";
}

} // namespace relay::app
