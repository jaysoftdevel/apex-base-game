#include "game.hpp"
#include "display.hpp"
#include "geometry.hpp"

#include <bit>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <iterator>
#include <jsd/assets.hpp>
#include <jsd/project.hpp>
#include <numeric>
#include <sstream>

namespace relay::app {

void Game::capture(const std::filesystem::path& out) {
    std::filesystem::create_directories(out);
#ifndef _WIN32
    {
        const std::array<SDL_DisplayMode,3> modes{{{0,960,540,60,nullptr},{0,1280,720,60,nullptr},{0,1920,1080,60,nullptr}}};
        const auto windowed=resolutionChoices(modes,defaultWindowSize);
        const auto fullscreen=resolutionChoices(modes,{1920,1080});
        if (windowed!=std::vector<DisplaySize>{{960,540},{1280,720},{},{1920,1080}} ||
            fullscreen!=std::vector<DisplaySize>{{960,540},{1280,720},{1920,1080},{}})
            throw std::runtime_error("Display modes are not ordered by resolution with the default mode included");
    }
#endif
    {
        const auto profile=out/("profile-check-"+std::to_string(Clock::now().time_since_epoch().count()));
        const auto fresh=loadPreferences(profile);
        if (fresh.menu.preset!=GraphicsPreset::Performance || fresh.menu.graphics!=graphics(GraphicsPreset::Performance))
            throw std::runtime_error("A fresh profile did not start in Performance mode");
        for (const auto preset:graphicsPresets) {
            if (graphics(preset).renderer.viewDistance<cityMinimumViewDistance)
                throw std::runtime_error("A stock graphics preset draws less than 1000 metres");
        }
        const auto path=profile/"preferences.txt";
        auto priorMax=fresh.menu;
        priorMax.preset=GraphicsPreset::Max;
        priorMax.graphics=graphics(GraphicsPreset::Max);
        writePreferences(path,priorMax,fresh.tuning,fresh.workshop,CameraView::Chase);
        std::ifstream savedMax(path,std::ios::binary);
        std::string priorProfile{std::istreambuf_iterator<char>(savedMax),{}};
        savedMax.close();
        constexpr std::string_view picking="\nvisibility_buffer=0\n";
        const auto pickingField=priorProfile.find(picking);
        if (pickingField==std::string::npos) throw std::runtime_error("Max requested the picking target");
        priorProfile.replace(pickingField,picking.size(),"\nvisibility_buffer=1\n");
        jsd::project::atomicWrite(path,priorProfile);
        const auto upgradedMax=loadPreferences(profile);
        if (upgradedMax.menu.preset!=GraphicsPreset::Max || upgradedMax.menu.graphics!=priorMax.graphics)
            throw std::runtime_error("A saved Max preset retained the old picking target");
        constexpr std::string_view maxRange="\nview_distance=6400\n";
        const auto rangeField=priorProfile.find(maxRange);
        if (rangeField==std::string::npos) throw std::runtime_error("The Max draw distance was not saved");
        priorProfile.replace(rangeField,maxRange.size(),"\nview_distance=3200\n");
        jsd::project::atomicWrite(path,priorProfile);
        const auto upgraded=loadPreferences(profile);
        if (upgraded.menu.preset!=GraphicsPreset::Max || upgraded.menu.graphics!=graphics(GraphicsPreset::Max))
            throw std::runtime_error("An existing Max profile did not follow the updated draw distance");
        auto custom=fresh.menu;
        custom.preset=GraphicsPreset::Custom;
        custom.graphics=graphics(GraphicsPreset::Max);
        custom.graphics.renderer.visibilityBuffer=true;
        custom.graphics.renderer.viewDistance=1600.f;
        custom.graphics.fieldOfView=67.125f;
        custom.graphics.renderer.motionBlurStrength=.41627f;
        custom.graphics.renderer.antiAliasing=gfx::AntiAliasing::SMAA;
        custom.graphics.clutterRange=74;
        custom.graphics.streetReflections=StreetReflections::Hybrid;
        custom.fullscreen=custom.vsync=custom.showFps=false;
        custom.automaticTransmission=false;
        custom.resolution={1600,900};
        auto tuning=fresh.tuning;
        auto ownership=fresh.workshop;
        const auto nitrous=UpgradePart::Nitrous;
        if (!ownership[unsigned(productionCar)].apply(productionCar,tuning[unsigned(productionCar)],nitrous,UpgradeTier::Performance))
            throw std::runtime_error("A compatible road car could not install the nitrous kit");
        writePreferences(path,fresh.menu,fresh.tuning,fresh.workshop,CameraView::Chase);
        writePreferences(path,custom,tuning,ownership,CameraView::Hood);
        const auto persisted=loadPreferences(profile);
        custom.units=UnitSystem::Imperial;
        writePreferences(path,custom,tuning,ownership,CameraView::Hood,fresh.body);
        const auto imperial=loadPreferences(profile);
        if (imperial.menu.units!=UnitSystem::Imperial || imperial.menu.graphics!=custom.graphics ||
            std::abs(units::speed(27.777778f,imperial.menu.units)-62.13712f)>.001f ||
            std::abs(units::fuel(units::litresPerGallon,imperial.menu.units)-1.f)>.0001f)
            throw std::runtime_error("Gameplay units were not saved or converted correctly");
        std::filesystem::remove(path);
        std::filesystem::remove(profile);
        if (persisted.menu.preset!=custom.preset || persisted.menu.graphics!=custom.graphics ||
            persisted.menu.resolution!=custom.resolution || persisted.menu.fullscreen || persisted.menu.vsync ||
            persisted.menu.showFps || persisted.menu.automaticTransmission || persisted.view!=CameraView::Hood ||
            persisted.tuning!=tuning || !persisted.workshop[unsigned(productionCar)].has(nitrous,UpgradeTier::Performance))
            throw std::runtime_error("Saved graphics, display or camera settings did not survive a profile reload");
        std::cout<<"Performance defaults, saved settings and installed NOS verified\n";
    }
    const auto captureFrame=[&](std::string_view name,const Input& input=Input{}) {
        render(1.f/60.f,input,false);
        renderer_.check();
        renderer_.screenshot(out/(std::string(name)+".ppm"));
        platform_.present();
        const auto& stats=renderer_.statistics();
        std::cout<<name<<" "<<stats.triangles<<" triangles, "<<stats.drawCalls<<" calls, "
                 <<stats.activeReflectionProbes<<" local probes, "<<stats.shadowCascades<<" sun cascades, "
                 <<stats.localShadowMaps<<" local shadow maps, "<<stats.lightSprites<<" light sprites to "
                 <<int(stats.farthestLightSpriteMetres)<<" m\n";
    };
    captureFrame("title");
    if (!canOrbit()) throw std::runtime_error("Title input disabled middle drag");
    const auto titleStart=render(1.f/60.f,{}).position;
    Input titleDrag;
    titleDrag.orbit={138.f,41.f,true};
    render(.10f,titleDrag);
    for (unsigned i=0;i<6;++i) render(.10f,{});
    const auto titleOrbit=render(.10f,{}).position;
    if (rf::flatDistance(titleStart,titleOrbit)<3.f || titleOrbit.y<titleStart.y+.55f ||
        rf::length(titleOrbit-render(.10f,{}).position)>.03f)
        throw std::runtime_error("Title middle drag did not orbit the camera and retain its view");
    captureFrame("title-orbit");
    Input enter;
    enter.ui.accept=true;
    focus_=1;
    frame(1.f/60.f,enter);
    if (screen_!=Screen::Difficulty) throw std::runtime_error("Title navigation failed");
    captureFrame("difficulty");
    goBack();
    act({TitleGarage});
    captureFrame("garage-daybreak");
    goBack();
    menu_.graphics=graphics(GraphicsPreset::Performance,menu_.graphicsTier);
    setGraphics();
    show(Screen::Title);
    act({TitleSettings});
    act({SettingsAudio});
    const auto originalVolume=menu_.audio.master;
    menu_.audio.master=1;
    Input lower;
    lower.ui={.x=250.f,.y=169.f,.moved=true,.click=true};
    frame(1.f/60.f,lower);
    if (menu_.audio.master!=0) throw std::runtime_error("The lower volume arrow did not mute master audio");
    Input higher;
    higher.ui={.x=479.f,.y=169.f,.moved=true,.click=true};
    frame(1.f/60.f,higher);
    if (menu_.audio.master!=1) throw std::runtime_error("The higher volume arrow did not raise master audio");
    menu_.audio.master=originalVolume;
    syncAudioSettings();
    captureFrame("settings-audio");
    goBack();
    act({SettingsFps});
    if (menu_.showFps) throw std::runtime_error("FPS counter did not switch off in settings");
    Input fps;
    fps.fps=true;
    frame(1.f/60.f,fps);
    for (int i=0;i<31;++i) frameRate_.sample(1./60.);
    if (!menu_.showFps || frameRate_.fps()<=0.) throw std::runtime_error("FPS counter did not receive frame timing");
    captureFrame("settings-fps");
    act({SettingsGraphics});
    const auto change=[&](GraphicsField field,int direction) {
        const auto rows=graphicsRows();
        const auto found=std::find_if(rows.begin(),rows.end(),[&](const auto& row){return row.field==field;});
        if (found==rows.end()) throw std::runtime_error("Essential graphics option missing");
        act({int(found-rows.begin())+1,direction});
    };
    using Field=GraphicsField;
    auto range=graphics(GraphicsPreset::Performance);
    range.renderer.renderScale=.50f;
    range.renderer.viewDistance=gfx::maximumViewDistance;
    if (!changeGraphics(Field::RenderScale,range,-1) || range.renderer.renderScale!=2.f ||
        !changeGraphics(Field::RenderScale,range,1) || range.renderer.renderScale!=.50f ||
        !changeGraphics(Field::ViewDistance,range,1) || range.renderer.viewDistance!=cityMinimumViewDistance ||
        !changeGraphics(Field::ViewDistance,range,-1) || range.renderer.viewDistance!=gfx::maximumViewDistance)
        throw std::runtime_error("Numeric graphics controls failed to wrap in both directions");
    const auto originalPreset=menu_.preset;
    for (unsigned i=0;i<graphicsPresets.size();++i) {
        const auto next=nextPreset(menu_.preset,1);
        act({0});
        if (menu_.preset!=next || menu_.graphics!=graphics(next,menu_.graphicsTier))
            throw std::runtime_error("Graphics preset selection did not match its rendering options");
    }
    if (menu_.preset!=originalPreset)
        throw std::runtime_error("Graphics preset selection did not cycle back through the four presets");
    captureFrame("graphics");
    menu_.graphics=graphics(GraphicsPreset::Minimal);
    setGraphics();
    change(Field::Reflections,1);
    change(Field::MotionBlur,1);
    const auto& requested=renderer_.settings().requested;
    if (menu_.preset!=GraphicsPreset::Custom || requested.reflections!=gfx::Quality::Low ||
        requested.motionBlur!=gfx::Quality::Low)
        throw std::runtime_error("Graphics controls did not reach the renderer");
    act({int(graphicsRows().size())+1});
    if (menu_.preset!=GraphicsPreset::Performance || menu_.graphics!=graphics(GraphicsPreset::Performance,menu_.graphicsTier))
        throw std::runtime_error("Resetting graphics did not restore Performance mode");
    show(Screen::Title);
    act({1});
    if (screen_!=Screen::Difficulty) throw std::runtime_error("Open World did not offer difficulty selection");
    act({int(menu_.difficulty)});
    if (screen_!=Screen::Race || !race_ || !race_->openWorld())
        throw std::runtime_error("Open World did not start after choosing difficulty");
    if (race_->weather().kind!=Weather::Clear || race_->weather().wetness!=0.f)
        throw std::runtime_error("The initial drive must use dry weather");
    tick(1.f/60.f,enter);
    if (!race_->openWorld()) throw std::runtime_error("A race could be started away from its event");
    captureFrame("open-world-city");
    {
        Controls keyboard(platform_);
        SDL_Event key{};
        key.key.type=vl::sdl::keyDown;
        key.key.state=1;
        key.key.keysym.scancode=vl::sdl::key::v;
        for (auto view:{CameraView::Close,CameraView::Hood,CameraView::Cockpit,
                CameraView::Bumper,CameraView::FarChase,CameraView::Chase}) {
            if (SDL_PushEvent(&key)!=1) throw std::runtime_error("Could not send the V camera key event");
            tick(0.f,keyboard.poll(false,true,false));
            if (view_!=view) throw std::runtime_error("V did not cycle every driving camera view");
        }
        std::cout<<"V camera input verified across all six views\n";
        const auto cameraKey=[&](int code,bool down,bool map=false) {
            SDL_Event event{};
            event.key.type=down?vl::sdl::keyDown:vl::sdl::keyUp;
            event.key.state=down?1:0;
            event.key.keysym.scancode=code;
            if (SDL_PushEvent(&event)!=1) throw std::runtime_error("Could not send the look-back key event");
            return keyboard.poll(false,!map,map);
        };
        const auto chaseCamera=render(1.f/60.f,{});
        const auto chassis=race_->racers.front().vehicle.pose(step_.alpha());
        const auto center=rf::transformPoint(chassis,{});
        const auto forward=rf::transformVector(chassis,{0,0,1});
        view_=CameraView::Bumper;
        scene_.cameraCut();
        const auto bumperCamera=render(1.f/60.f,{});
        const auto& spec=race_->racers.front().vehicle.spec();
        if (rf::dot(bumperCamera.position-center,forward)<spec.length*.30f ||
            rf::dot(bumperCamera.direction,forward)<.95f || bumperCamera.nearPlane>.055f)
            throw std::runtime_error("The bumper camera did not sit low and look forward from the nose");
        view_=CameraView::FarChase;
        scene_.cameraCut();
        const auto farCamera=render(1.f/60.f,{});
        if (rf::dot(chaseCamera.position-farCamera.position,forward)<2.f ||
            farCamera.position.y<chaseCamera.position.y+.60f)
            throw std::runtime_error("Far chase did not pull back from the regular chase camera");
        view_=CameraView::Chase;
        scene_.cameraCut();
        if (cameraKey(vl::sdl::key::controlLeft,true).frontView || cameraKey(vl::sdl::key::controlRight,true).frontView)
            throw std::runtime_error("Ctrl still activates look-back");
        auto front=cameraKey(vl::sdl::key::c,true);
        const auto frontCamera=render(1.f/60.f,front);
        if (!front.frontView || front.camera || rf::dot(frontCamera.position-center,forward)<1.f ||
            rf::dot(frontCamera.direction,forward)>-.87f || view_!=CameraView::Chase)
            throw std::runtime_error("C did not show the front of the player's car");
        captureFrame("front-view",front);
        front=cameraKey(vl::sdl::key::c,false);
        if (front.frontView || rf::distance(render(1.f/60.f,front).position,chaseCamera.position)>.31f)
            throw std::runtime_error("Releasing C did not restore the chase camera");
        if (cameraKey(vl::sdl::key::c,true,true).frontView || !keyboard.poll(false,true,false).frontView)
            throw std::runtime_error("Look-back did not respect the map and driving views");
        view_=CameraView::Cockpit;
        const auto frontFromCabin=render(1.f/60.f,keyboard.poll(false,true,false));
        if (rf::dot(frontFromCabin.position-center,forward)<1.f || view_!=CameraView::Cockpit)
            throw std::runtime_error("Look-back changed the selected cockpit camera");
        SDL_Event focus{};
        focus.window.type=vl::sdl::window;
        focus.window.event=vl::sdl::focusLost;
        if (SDL_PushEvent(&focus)!=1 || keyboard.poll(false,true,false).frontView ||
            keyboard.poll(false,true,false).frontView ||
            rf::distance(render(1.f/60.f,{}).position,center)>2.f)
            throw std::runtime_error("Focus loss did not clear C and restore the cockpit");
        focus.window.event=sdl::windowFocusGained;
        if (SDL_PushEvent(&focus)!=1) throw std::runtime_error("Could not restore focus after the look-back test");
        keyboard.poll(false,true,false);
        view_=CameraView::Chase;
        scene_.cameraCut();
        std::cout<<"C look-back, release, map and focus loss verified\n";
        if (!race_->carLights) throw std::runtime_error("Car lights must start on automatic");
        const auto original=race_->weather();
        auto dark=original;
        dark.hours=22.5f;
        race_->setWeather(dark);
        render(1.f/60.f,{});
        const auto lit=renderer_.statistics().localLights;
        key.key.keysym.scancode=sdl::keyL;
        if (SDL_PushEvent(&key)!=1) throw std::runtime_error("Could not send the L headlight key event");
        tick(0.f,keyboard.poll(false,true,false));
        captureFrame("headlights-off");
        const auto off=renderer_.statistics();
        if (race_->carLights || lit<off.localLights+2u || off.localLights==0u || off.lightSprites==0u)
            throw std::runtime_error("L did not switch off the car beams independently of the streetlights");
        const auto drivingGraphics=menu_.graphics;
        menu_.graphics=graphics(GraphicsPreset::Minimal);
        setGraphics();
        scene_.cameraCut();
        captureFrame("minimal-night-streetlights");
        const auto cheap=renderer_.statistics();
        if (cheap.localLights==0u || cheap.localLights>4u || cheap.localShadowMaps!=0 || cheap.lightSprites==0u)
            throw std::runtime_error("Minimal graphics lost its unshadowed street lamp budget");
        menu_.graphics=drivingGraphics;
        setGraphics();
        key.key.repeat=1;
        if (SDL_PushEvent(&key)!=1) throw std::runtime_error("Could not send repeated L event");
        tick(0.f,keyboard.poll(false,true,false));
        if (race_->carLights) throw std::runtime_error("Holding L retriggered the light switch");
        key.key.repeat=0;
        if (SDL_PushEvent(&key)!=1) throw std::runtime_error("Could not restore automatic headlights");
        tick(0.f,keyboard.poll(false,true,false));
        captureFrame("headlights-auto");
        if (!race_->carLights || renderer_.statistics().localLights!=lit)
            throw std::runtime_error("L did not restore the automatic car beams");
        race_->setWeather(original);
        std::cout<<"L toggle, auto lights and independent streetlights verified\n";
    }
    auto& inspectCar=race_->racers.front().vehicle;
    const auto position=inspectCar.state.position;
    const V3 parkForward=rf::transformVector(inspectCar.pose(1.f),{0,0,1});
    const auto chase=render(.125f,{});
    Input orbit;
    orbit.orbit={325.f,22.f,true};
    render(.125f,orbit);
    for (unsigned i=0;i<3;++i) render(.125f,{});
    const auto parked=render(.125f,{});
    if (rf::dot(rf::normalized(chase.position-position),rf::normalized(parked.position-position))>.52f)
        throw std::runtime_error("Parked camera did not orbit the car or retain the view");
    captureFrame("parked-orbit");
    race_->world().velocity(inspectCar.body,parkForward*5.2f);
    inspectCar.finishTick(race_->world());
    for (unsigned i=0;i<9;++i) render(.125f,{});
    const auto returned=render(.125f,{});
    if (rf::distance(returned.position,chase.position)>.32f) throw std::runtime_error("Orbit did not return to the chase camera on movement");
    race_->world().velocity(inspectCar.body,parkForward*20.f);
    inspectCar.finishTick(race_->world());
    const auto movingChase=render(.125f,{});
    render(.125f,orbit);
    orbit.orbit={0.f,0.f,true};
    for (unsigned i=0;i<6;++i) render(.125f,orbit);
    const auto movingOrbit=render(.125f,orbit);
    if (rf::dot(rf::normalized(movingChase.position-position),rf::normalized(movingOrbit.position-position))>.52f)
        throw std::runtime_error("Holding the orbit button at driving speed did not retain the rotated view");
    captureFrame("moving-orbit",orbit);
    for (unsigned i=0;i<10;++i) render(.125f,{});
    if (rf::distance(render(.125f,{}).position,movingChase.position)>.32f)
        throw std::runtime_error("Releasing orbit at driving speed did not restore the chase camera");
    const auto ground=[&](V3 p) { p.y=layout_.elevation(p.x,p.z); return p; };
    inspectCar.place(race_->world(),ground(position),rf::rotate(parkForward,.32f));
    inspectCar.settleWheelContacts(race_->terrain());
    for (const auto chaseView:{CameraView::Chase,CameraView::Close,CameraView::FarChase}) {
        view_=chaseView;
        scene_.cameraCut();
        const auto body=inspectCar.pose(step_.alpha());
        auto forward=rf::transformVector(body,{0,0,1});
        forward=rf::normalized({forward.x,0,forward.z});
        const auto right=rf::cross({0,1,0},forward);
        const auto velocity=forward*21.f+right*9.f;
        race_->world().velocity(inspectCar.body,velocity);
        inspectCar.finishTick(race_->world());
        inspectCar.speed=23.f;
        inspectCar.sideslip=.405f;
        const auto view=render(1.f/60.f,{});
        const V3 cameraOffset=view.position-rf::transformPoint(body,{});
        const auto travel=rf::normalized(velocity);
        const auto flat=[](V3 p){ return rf::normalized({p.x,0.f,p.z}); };
        if (rf::dot(cameraOffset,travel)>-1.f || rf::dot(flat(cameraOffset),travel)>-.995f ||
            rf::dot(flat(view.direction),travel)<.995f)
            throw std::runtime_error("The chase camera did not follow the car's direction of travel during a slide");
    }
    inspectCar.place(race_->world(),ground(position),parkForward);
    inspectCar.settleWheelContacts(race_->terrain());
    view_=CameraView::Cockpit;
    scene_.cameraCut();
    const auto cockpitView=render(.125f,{});
    Input pullBack;
    pullBack.orbit={0.f,0.f,true};
    for (unsigned i=0;i<7;++i) render(.125f,pullBack);
    const auto raised=render(.125f,pullBack);
    if (raised.position.y<cockpitView.position.y+1.5f ||
        rf::dot(raised.position-cockpitView.position,parkForward)>-3.5f)
        throw std::runtime_error("Middle mouse did not raise and pull back the camera");
    captureFrame("middle-mouse-pullback",pullBack);
    if (rf::distance(render(.125f,{}).position,cockpitView.position)>.25f)
        throw std::runtime_error("Releasing middle mouse did not return to the cockpit");
    view_=CameraView::Chase;
    inspectCar.place(race_->world(),ground(position),parkForward);
    inspectCar.settleWheelContacts(race_->terrain());
    scene_.cameraCut();
    Input worldMap;
    worldMap.map=true;
    frame(1.f/60.f,worldMap);
    if (!mapOpen_) throw std::runtime_error("Exploration map did not open");
    captureFrame("open-world-map");
    if (renderer_.statistics().postPasses || renderer_.statistics().triangles)
        throw std::runtime_error("The map ran the world renderer behind its opaque canvas");
    Input zoomMap;
    zoomMap.ui={.x=432.f,.y=385.f,.mapZoom=5,.zoomAtCursor=true,.centerMap=true};
    frame(1.f/60.f,zoomMap);
    const auto cameraBeforePan=mapView_.center;
    Input panMap;
    panMap.ui={.x=432.f,.y=385.f,.mapPanX=53.f,.mapPanY=-35.f};
    frame(1.f/60.f,panMap);
    if (mapView_.zoom<4.f || rf::flatDistance(cameraBeforePan,mapView_.center)<12.f || navigation_.target())
        throw std::runtime_error("The full map did not zoom and pan without placing a waypoint");
    captureFrame("open-world-map-detail");
    const auto pausedTime=weather_.sample().seconds;
    Input focusAway;
    focusAway.lostFocus=true;
    frame(1.f/60.f,focusAway);
    frame(1.f/60.f,{});
    if (screen_!=Screen::Pause || mapOpen_ || weather_.sample().seconds!=pausedTime)
        throw std::runtime_error("Losing window focus from the map did not pause the race clock");
    goBack();
    frame(1.f/60.f,worldMap);
    Input overview;
    overview.ui.mapZoom=-20;
    frame(1.f/60.f,overview);
    Input pin;
    pin.ui={.x=580.f,.y=473.f,.click=true};
    frame(1.f/60.f,pin);
    if (!navigation_.target() || navigation_.target()->garage || navigation_.path().size()<2)
        throw std::runtime_error("Clicking the city map did not route to a custom waypoint");
    captureFrame("custom-waypoint-map");
    Input clearPin;
    clearPin.ui.clearWaypoint=true;
    frame(1.f/60.f,clearPin);
    if (navigation_.target()) throw std::runtime_error("The map did not clear the waypoint");
    mapFocus_=0;
    frame(1.f/60.f,enter);
    if (!navigation_.target() || !navigation_.target()->garage || navigation_.path().size()<2)
        throw std::runtime_error("Confirming the garage map entry did not set its route");
    captureFrame("garage-waypoint-map");
    frame(1.f/60.f,worldMap);
    if (mapOpen_) throw std::runtime_error("Exploration map did not close");
    {
        const auto& city=cityLayout();
        const auto& garage=city.garage();
        const auto& road=city.streets()[garage.approach.street];
        const V3 from=ground(road.at(garage.approach.along-30.f,garage.streetSide*2.15f));
        inspectCar.place(race_->world(),from,road.direction);
        inspectCar.settleWheelContacts(race_->terrain());
        navigation_.update(city,inspectCar.state.position);
        scene_.cameraCut();
        captureFrame("waypoint-driving-hud");
        if (!scene_.navigationMarks())
            throw std::runtime_error("The map route did not draw lane arrows on the street");
        const auto marks=scene_.navigationMarks();
        for (unsigned i=0;i<144;++i) tick(1.f/120.f,{});
        render(1.f/60.f,{});
        if (rf::flatDistance({},inspectCar.state.velocity)>=.139f || scene_.navigationMarks()!=marks)
            throw std::runtime_error("Stationary guidance flickered or vanished");
        const auto ray=[&](float x) {
            return race_->world().rayCast(garage.at(x,garage.apron)+V3{0,.82f,0},
                garage.at(x,-10.f)+V3{0,.82f,0},{inspectCar.body,false});
        };
        if (ray(0.f) || !ray(GarageSite::doorHalfWidth+.80f))
            throw std::runtime_error("The garage doorway does not match its physical walls");
        inspectCar.place(race_->world(),ground(garage.at(0.f,garage.apron+3.6f)),garage.outward*-1.f);
        inspectCar.settleWheelContacts(race_->terrain());
        navigation_.update(city,inspectCar.state.position);
        scene_.cameraCut();
        for (int i=0;i<5;++i) render(1.f/60.f,{});
        captureFrame("foundry-garage-driveway");
        tick(1.f/60.f,enter);
        if (screen_!=Screen::Race) throw std::runtime_error("Garage entry triggered from outside");
        const auto travel=[&](V3 direction,bool leaving) {
            for (unsigned i=0;i<640;++i) {
                const float depth=rf::dot(inspectCar.state.position-garage.door,garage.outward);
                if (leaving && depth>garage.apron+1.f) return true;
                if (!leaving && garageAccess(inspectCar)==GarageAccess::Ready && depth<-5.5f) return true;
                const float speed=rf::dot(direction,inspectCar.state.velocity);
                const float target=!leaving && depth<-5.7f?0.f:3.75f;
                Input drive;
                drive.gas=rf::clamp((target-speed)*.30f,0.f,.50f);
                drive.brake=rf::clamp((speed-target)*.45f);
                tick(1.f/60.f,drive);
            }
            std::cerr<<"Garage drive test ended at depth "<<rf::dot(inspectCar.state.position-garage.door,garage.outward)
                <<" speed "<<inspectCar.speed<<" m/s\n";
            return false;
        };
        if (!travel(garage.outward*-1.f,false) || !navigation_.arrived())
            throw std::runtime_error("Could not drive into the garage service bay");
        race_->world().velocity(inspectCar.body,garage.outward*3.f);
        inspectCar.finishTick(race_->world());
        tick(0.f,enter);
        if (screen_!=Screen::Race || garageAccess(inspectCar)!=GarageAccess::Stop)
            throw std::runtime_error("Garage accepted a car that was still moving");
        race_->world().velocity(inspectCar.body,{});
        inspectCar.finishTick(race_->world());
        inspectCar.speed=0.f;
        captureFrame("enter-foundry-garage");
        const auto stock=activeTune_;
        const auto previousFuel=inspectCar.fuel;
        const auto damage=inspectCar.damage.body=.21f;
        frame(1.f/60.f,enter);
        if (screen_!=Screen::Garage || !menu_.driveInGarage || menu_.tune!=stock || menu_.model!=inspectCar.model)
            throw std::runtime_error("Entry did not open the garage with the player's current configuration");
        captureFrame("foundry-garage-car");
        Input tuning;
        tuning.ui={.x=197.f,.y=menu_.carModelSelection()?383.f:341.f,.click=true};
        frame(1.f/60.f,tuning);
        if (screen_!=Screen::Tuning) throw std::runtime_error("Tuning was not offered in the drive-in garage");
        Input street;
        street.ui.adjust=1;
        frame(1.f/60.f,street);
        if (menu_.tune!=stock) throw std::runtime_error("Previewing an engine kit installed it");
        frame(1.f/60.f,enter);
        if (menu_.tune.parts[unsigned(UpgradePart::Engine)]!=UpgradeTier::Street)
            throw std::runtime_error("Keyboard did not install the displayed engine part");
        Input brakes;
        brakes.ui={.x=151.f,.y=276.f,.click=true};
        frame(1.f/60.f,brakes);
        Input racing;
        racing.ui={.x=1120.f,.y=298.f,.click=true};
        frame(1.f/60.f,racing);
        Input apply;
        apply.ui={.x=1092.f,.y=609.f,.click=true};
        frame(1.f/60.f,apply);
        if (menu_.tune.parts[unsigned(UpgradePart::Brakes)]!=UpgradeTier::Factory)
            throw std::runtime_error("A locked brake kit installed before its prerequisites");
        constexpr std::pair<float,float> kitPositions[]={{1120.f,212.f},{914.f,298.f},{1120.f,298.f}};
        for (const auto& [x,y]:kitPositions) {
            Input kit;
            kit.ui={.x=x,.y=y,.click=true};
            frame(1.f/60.f,kit);
            frame(1.f/60.f,apply);
        }
        const auto configured=menu_.tune;
        if (configured.parts[unsigned(UpgradePart::Brakes)]!=UpgradeTier::Racing ||
            garageTuning_[unsigned(menu_.model)]!=configured || inspectCar.setup.torque!=setupFor(inspectCar.spec(),stock).torque)
            throw std::runtime_error("The tuning menu did not stage and store the installed parts");
        captureFrame("garage-tuning-menu");
        Input turntable;
        turntable.orbit={.horizontal=180.f,.vertical=77.f,.dragging=true};
        captureFrame("garage-tuning-rotated",turntable);
        Input clearPreview;
        clearPreview.ui={.x=640.f,.y=400.f,.click=true};
        captureFrame("garage-tuning-cleared",clearPreview);
        if (tuning_.tier!=UpgradeTier::Racing || menu_.tune!=configured)
            throw std::runtime_error("Clearing a preview changed the installed parts");
        Input nitrous;
        nitrous.ui={.x=148.f,.y=460.f,.click=true};
        frame(1.f/60.f,nitrous);
        Input raiseKit;
        raiseKit.ui={.x=1208.f,.y=151.f,.moved=true,.click=true};
        frame(1.f/60.f,raiseKit);
        if (tuning_.tier!=UpgradeTier::Street ||
            menu_.tune.parts[unsigned(UpgradePart::Nitrous)]!=UpgradeTier::Factory)
            throw std::runtime_error("The nitrous arrow did not preview the next available kit");
        captureFrame("garage-nitrous-kit");
        frame(1.f/60.f,apply);
        goBack();
        goBack();
        if (screen_!=Screen::Race || !garage.parked(inspectCar.state.position) ||
            rf::dot(rf::transformVector(inspectCar.pose(1.f),{0,0,1}),garage.outward)<.98f ||
            inspectCar.setup.brakeTier!=UpgradeTier::Racing ||
            inspectCar.setup.torque<=setupFor(inspectCar.spec(),stock).torque ||
            inspectCar.setup.nitrousCapacity<=0.f || inspectCar.nitrousKg!=inspectCar.setup.nitrousCapacity ||
            inspectCar.fuel!=previousFuel || inspectCar.damage.body!=damage)
            throw std::runtime_error("Garage exit did not resume the same car with the installed parts");
        if (!travel(garage.outward,true)) throw std::runtime_error("The tuned car could not drive back to Canal Avenue");
        std::cout<<"Waypoint and drive-in garage verified\n";
        navigation_.clear();
        activeTune_=menu_.tune=garageTuning_[unsigned(menu_.model)]=stock;
        inspectCar.applyTune(stock);
        inspectCar.damage={};
        inspectCar.place(race_->world(),ground(position),parkForward);
        inspectCar.settleWheelContacts(race_->terrain());
        scene_.cameraCut();
    }
    const auto unmodifiedWeather=race_->weather();
    const auto sunny=WeatherFrame{Weather::Clear,96.,12.f,.12f,0.f,.026f,.052f,{2.2f,0,1.1f}};
    race_->setWeather(sunny);
    captureFrame("glassport-day");
    const auto storm=WeatherFrame{Weather::HeavyRain,126.,16.5f,.94f,1.f,.57f,.96f,{6.3f,0,-2.8f}};
    race_->setWeather(storm);
    for (unsigned i=0;i<64;++i) effects_.update(*race_,{},1.f/60.f);
    captureFrame("glassport-heavy-rain");
    effects_.clear();
    auto wetNight=storm;
    wetNight.hours=22.f;
    wetNight.seconds=182.;
    wetNight.fog=.13f;
    race_->setWeather(wetNight);
    scene_.cameraCut();
    for (unsigned i=0;i<12;++i) render(1.f/60.f,{});
    captureFrame("glassport-wet-night");
    const auto fog=WeatherFrame{Weather::SeaFog,156.,6.1f,.52f,0.f,.89f,.68f,{1.1f,0,-.4f}};
    race_->setWeather(fog);
    captureFrame("glassport-dawn-fog");
    const auto& cityArt=scene_.cityArt();
    if (cityArt.signalHeads.size()<120 || cityArt.waterBatches<100)
        throw std::runtime_error("Glassport traffic or animated water geometry is missing");
    if (cityArt.mapBuildings.size()!=cityArt.buildings || cityArt.sidewalkWalks.size()<40)
        throw std::runtime_error("Glassport street life or authored building footprints are missing");
    if (cityArt.refinedFronts<cityArt.buildings*9u/10u)
        throw std::runtime_error("Street frontage geometry is missing from the districts");
    std::array<unsigned,unsigned(CitySignType::Count)> signs{};
    for (const auto& sign:cityArt.signs) {
        if (sign.width<=0.f || sign.height<=0.f || std::abs(rf::dot(sign.normal,sign.normal)-1.f)>.005f)
            throw std::runtime_error("An LED sign has an invalid mount");
        ++signs[unsigned(sign.type)];
    }
    const std::array minimumSigns{85u,36u,12u,9u,12u,8u,9u,12u};
    if (!std::equal(signs.begin(),signs.end(),minimumSigns.begin(),std::greater_equal<>{}))
        throw std::runtime_error("Glassport is missing storefront, streetside, or beltway signage");
    unsigned panelMaterials=0;
    for (const auto& batch:cityArt.batches) {
        if (!batch.ledDisplay ||
            (batch.layer!=SceneryLayer::Advertising && batch.layer!=SceneryLayer::Billboard)) continue;
        // Backlit lettering and cabinet trim are emissive geometry. The illustrated
        // displays also need a paired color and emission atlas.
        if (!batch.material.albedoTexture.value || batch.material.alphaMode==gfx::AlphaMode::Mask) continue;
        if (!batch.material.emissiveTexture.value || !batch.streamed)
            throw std::runtime_error("An illustrated LED display is missing its emission atlas or streaming bounds");
        ++panelMaterials;
    }
    if (panelMaterials<32u) throw std::runtime_error("LED panels are missing from the city draw batches");
    std::cout<<"Glassport parcels: "<<cityArt.buildings<<" buildings, "<<cityArt.outerBuildings
        <<" outside the old built-up area, "<<cityArt.towers<<" towers, "<<cityArt.highRises
        <<" at 120 m or higher, "<<std::lround(cityArt.tallestBuilding)<<" m tallest occupied roof\n";
    std::cout<<"Glassport streets: "<<cityArt.mapBuildings.size()<<" minimap footprints, "<<cityArt.sidewalkWalks.size()
        <<" sidewalk walking paths\n";
    std::cout<<"Refined street fronts: "<<cityArt.refinedFronts<<'\n';
    std::cout<<"Street furniture: "<<cityArt.transitStops<<" marked bus stops, "<<cityArt.wasteBins
        <<" waste bins and "<<cityArt.streetFixtures<<" municipal fixtures\n";
    if (cityArt.transitStops<12 || cityArt.wasteBins<22 || cityArt.streetFixtures<12)
        throw std::runtime_error("Glassport did not build the bus stops and sidewalk fixtures");
    std::cout<<"LED installations: "<<signs[0]<<" storefronts, "<<signs[1]<<" projecting signs, "
        <<signs[2]<<" rooftop boards, "<<signs[3]<<" shelter advertisements\n";
    std::cout<<"Outdoor advertising: "<<signs[4]<<" sidewalk posters, "<<signs[5]<<" district boards, "
        <<signs[6]<<" beltway billboards\n";
    std::cout<<"Downtown landscaping: "<<cityArt.downtownTrees<<" street trees, "
        <<cityArt.riverParkTrees<<" river park trees, "<<std::lround(cityArt.riverWalkMetres)<<" metres of river promenade\n";
    if (cityArt.downtownTrees<80 || cityArt.riverParkTrees<25 || cityArt.riverWalkMetres<245.f)
        throw std::runtime_error("Glassport lost its downtown planting or continuous riverwalk sections");
    if (cityArt.buildings<2800 || cityArt.outerBuildings<720 || cityArt.towers<32 ||
        cityArt.highRises<20 || cityArt.tallestBuilding<225.f)
        throw std::runtime_error("Glassport lost its outer neighbourhoods or downtown skyline");
    const auto placeForCapture=[&](V3 ground,V3 forward) {
        ground.y=layout_.elevation(ground.x,ground.z);
        race_->racers.front().vehicle.place(race_->world(),ground,rf::normalized(forward));
        race_->racers.front().vehicle.settleWheelContacts(race_->terrain());
        scene_.cameraCut();
    };
    const auto onCourse=[&](Venue venue,float position) {
        const auto& route=layout_.track(venue);
        placeForCapture(route.lane(position,0.f),route.at(position).tangent);
    };
    race_->setWeather(sunny);
    onCourse(Venue::Westbank,79.f);
    captureFrame("westbank-day");
    auto night=sunny;
    night.hours=22.f;
    night.seconds=182.;
    race_->setWeather(night);
    captureFrame("westbank-night");
    const float westbankLightRange=renderer_.statistics().farthestLightSpriteMetres;
    race_->setWeather(sunny);
    const auto streetShot=[&](unsigned start,unsigned end,float distance,std::string_view name) {
        const auto& road=cityLayout().streetBetween(start,end);
        placeForCapture(road.at(distance),road.tangent(distance));
        for (int i=0;i<6;++i) render(1.f/60.f,{});
        captureFrame(name);
    };
    streetShot(48,49,30.f,"north-neighbourhood");
    streetShot(241,242,26.f,"orchard-neighbourhood");
    streetShot(257,258,37.f,"east-fields-neighbourhood");
    streetShot(58,102,21.f,"meridian-skyline");
    streetShot(12,277,112.f,"downtown-exchange-avenue");
    streetShot(83,279,29.f,"downtown-station-avenue");
    streetShot(282,285,24.f,"downtown-harbor-boulevard");
    {
        const auto& city=cityLayout();
        const auto& bridge=city.streetBetween(5,65);
        const V3 center=bridge.at(bridge.length*.5f);
        const auto quayDistance=[&](const SidewalkWalk& path) {
            return std::abs(rf::flatDistance((path.start+path.end)*.5f,center)-59.f);
        };
        const SidewalkWalk* quay=nullptr;
        for (const auto& path:cityArt.sidewalkWalks)
            if (path.elevated && (!quay || quayDistance(path)<quayDistance(*quay))) quay=&path;
        if (!quay) throw std::runtime_error("The promenade has no pedestrian path on the deck");
        const bool outbound=rf::flatDistance(quay->start,center)<rf::flatDistance(quay->end,center);
        const V3 base=outbound?quay->start:quay->end;
        const V3 along=rf::normalized((outbound?quay->end:quay->start)-base);
        const V3 across=rf::normalized(rf::cross(along,{0,1,0}));
        const V3 target=base+along*22.f;
        const auto water=[&](V3 p){ return city.waterDistance(p.x,p.z); };
        const V3 left=target+across*8.f, right=target-across*8.f;
        const V3 riverSide=water(left)<water(right)?across:across*-1.f;
        {
            const auto sample=(quay->start+quay->end)*.5f;
            const auto deck=cityArt.promenade.top(sample.x,sample.z);
            if (!deck || deck->height<city.elevation(sample.x,sample.z)+.10f)
                throw std::runtime_error("The paved promenade does not provide a deck above the shoreline terrain");
            const V3 spawn{sample.x,deck->height,sample.z};
            Race proof(layout_,productionCar,{},spawn,along);
            proof.addObstacles(cityArt.obstacles);
            proof.addPromenade(cityArt.promenade);
            auto& vehicle=proof.racers.front().vehicle;
            for (int tick=0;tick<36;++tick) proof.tick(1.f/120.f,{0,.81f});
            if (proof.waterRecoveries()!=0 || vehicle.state.position.y<deck->height+.15f ||
                !std::all_of(vehicle.wheels.begin(),vehicle.wheels.end(),[](const Wheel& tire){return tire.grounded;}))
                throw std::runtime_error("The car sank into the built promenade deck");
            const auto guard=proof.world().sweep(vehicle.body,riverSide*8.f);
            if (!guard || guard->fraction>.62f)
                throw std::runtime_error("The built quay rail does not block a car moving toward the river");
            std::cout<<"Built promenade deck and waterfront rail collision verified\n";
        }
        const V3 eye=base+along*3.f+riverSide*11.f+V3{0,5.4f,0};
        const gfx::Camera shot{eye,rf::normalized(target-riverSide*3.6f-eye),55.f,.08f,std::nullopt};
        const auto film=[&](std::string_view name,const WeatherFrame& time,GraphicsPreset preset) {
            const auto graphicsOptions=graphics(preset);
            renderer_.setSettings(graphicsOptions.renderer);
            scene_.setGraphics(graphicsOptions);
            race_->setWeather(time);
            scene_.cameraCut();
            for (int i=0;i<3;++i) {
                scene_.race(*race_,effects_,CameraView::Chase,1.f,1.f/60.f,{},&shot);
                renderer_.end();
            }
            renderer_.check();
            const auto cascadeCount=renderer_.statistics().shadowCascades;
            const bool native=renderer_.capabilities().nativeDirect3D12;
            if (native ? time.hours==sunny.hours && !cascadeCount : cascadeCount!=4)
                throw std::runtime_error("Promenade shot lost its shadow coverage");
            renderer_.screenshot(out/(std::string(name)+".ppm"));
        };
        film("river-promenade-high",sunny,GraphicsPreset::High);
        film("river-promenade-max",sunny,GraphicsPreset::Max);
        film("river-promenade-night",night,GraphicsPreset::Max);
        setGraphics();
        race_->setWeather(sunny);
    }
    const auto walk=std::find_if(cityArt.sidewalkWalks.begin(),cityArt.sidewalkWalks.end(),[](const SidewalkWalk& path) {
        const auto& layout=cityLayout();
        const auto& road=layout.streets()[layout.nearestRoad(path.start).street];
        return road.kind==StreetKind::Avenue && road.lanesPerDirection()==3 && layout.urbanDensity(path.start)>.65f;
    });
    if (walk==cityArt.sidewalkWalks.end()) throw std::runtime_error("Downtown has no pedestrian paths");
    const auto& sidewalkRoad=cityLayout().streets()[cityLayout().nearestRoad(walk->start).street];
    const V3 forward=rf::normalized(walk->end-walk->start);
    const V3 outward=sidewalkRoad.side*std::copysign(1.f,rf::dot(walk->start-sidewalkRoad.start,sidewalkRoad.side));
    placeForCapture(walk->start-forward*7.f-outward*4.7f,forward+outward*.34f);
    for (unsigned i=0;i<7;++i) render(1.f/60.f,{});
    captureFrame("downtown-sidewalk");
    auto pedestrianTime=sunny;
    pedestrianTime.seconds+=2.0;
    race_->setWeather(pedestrianTime);
    captureFrame("downtown-sidewalk-later");
    race_->setWeather(night);
    streetShot(89,280,26.f,"downtown-museum-avenue-night");
    race_->setWeather(sunny);
    const auto& districtRoad=cityLayout().streetBetween(48,49);
    const auto houseShot=[&](std::string_view name) {
        placeForCapture(districtRoad.at(53.f,-3.9f),districtRoad.side*.79f+districtRoad.direction*.52f);
        for (int i=0;i<9;++i) render(1.f/60.f,{});
        captureFrame(name);
    };
    houseShot("residential-windows");
    race_->setWeather(night);
    houseShot("residential-windows-night");
    race_->setWeather(sunny);
    const auto& crossing=layout_.track(Venue::River);
    auto bridge=std::find_if(crossing.points().begin(),crossing.points().end(),[](const TrackPoint& point) {
        return cityLayout().waterDistance(point.position.x,point.position.z)<-11.f;
    });
    if (bridge==crossing.points().end()) throw std::runtime_error("River Crossing has no bridge deck");
    onCourse(Venue::River,bridge->s-18.f);
    captureFrame("glassport-bridge");
    race_->setWeather(wetNight);
    onCourse(Venue::River,bridge->s-18.f);
    for (unsigned i=0;i<12;++i) render(1.f/60.f,{});
    captureFrame("glassport-bridge-wet-night");
    race_->setWeather(sunny);
    scene_.cameraCut();
    auto later=sunny;
    later.seconds+=.77;
    race_->setWeather(later);
    captureFrame("glassport-bridge-waves");
    race_->setWeather(sunny);
    const auto& lakeside=layout_.track(Venue::Lakeside);
    const auto lakeShore=std::find_if(lakeside.points().begin(),lakeside.points().end(),[](const TrackPoint& point) {
        return point.position.x>345.f && point.position.x<785.f && point.position.z>26.f && point.position.z<308.f &&
            cityLayout().waterDistance(point.position.x,point.position.z)<38.f;
    });
    if (lakeShore==lakeside.points().end()) throw std::runtime_error("Lakeside has no street along the lake");
    onCourse(Venue::Lakeside,lakeShore->s);
    captureFrame("glassport-eastbank-lake");
    race_->setWeather(unmodifiedWeather);
    placeForCapture(position,parkForward);
    for (const auto& event:layout_.events()) {
        race_->racers.front().vehicle.place(race_->world(),event.position,event.forward);
        race_->racers.front().vehicle.settleWheelContacts(race_->terrain());
        tick(1.f/60.f,{});
        captureFrame("world-start-"+std::to_string(unsigned(event.venue)));
        const bool unlocked=raceUnlocked(event.venue,careerCarRating(activeModel_,activeTune_).raceClass,
            menu_.careerMode?career_.level():careerMaximumLevel);
        tick(1.f/60.f,enter);
        if (!unlocked) {
            if (!race_->openWorld() || screen_!=Screen::Race)
                throw std::runtime_error("A locked race accepted the car from its ring");
            continue;
        }
        if (race_->openWorld() || race_->track.venue()!=event.venue || race_->countdown()<=0.f || !menu_.worldReturn ||
            race_->racers.size()!=fieldSize)
            throw std::runtime_error("Race entry did not start the correct event");
        if (event.venue==Venue::Westbank) {
            const float countdown=race_->countdown();
            const double weatherTime=race_->weather().seconds;
            frame(1.f/60.f,worldMap);
            frame(1.f/60.f,{});
            if (!mapOpen_ || countdown!=race_->countdown() || weatherTime!=race_->weather().seconds)
                throw std::runtime_error("Full map did not pause the race and weather clock");
            captureFrame("race-full-map");
            Input closeMap;
            closeMap.ui.back=true;
            frame(1.f/60.f,closeMap);
            if (mapOpen_ || screen_!=Screen::Race) throw std::runtime_error("Escape did not close the full map during a race");
        }
        show(Screen::Pause);
        act({5});
        if (!race_->openWorld() || race_->venue()!=event.venue)
            throw std::runtime_error("Leaving an event did not return the player to its district");
    }
    for (const auto& street:cityLayout().streets())
        for (float offset:{-street.halfWidth*.62f,0.f,street.halfWidth*.62f}) {
            const auto sample=[&](float s) {
                V3 p=street.at(s,offset);
                p.y=layout_.elevation(p.x,p.z)+.74f;
                return p;
            };
            for (float s=.05f;s<street.length-.01f;s+=4.85f) {
                if (const auto hit=race_->world().rayCast(sample(s),sample(std::min(street.length,s+4.85f)),
                        {race_->racers.front().vehicle.body,false}))
                    throw std::runtime_error("An open world prop blocks a Glassport street: "+std::string(street.name)+
                        " at "+std::to_string(hit->position.x)+", "+std::to_string(hit->position.z)+
                        " (street "+std::to_string(street.junctions[0])+"-"+std::to_string(street.junctions[1])+")");
            }
        }
    startOpenWorld(Venue::Westbank);
    if (screen_!=Screen::Race || !race_ || !race_->openWorld() || race_->racers.size()!=1 || race_->countdown()!=0.f)
        throw std::runtime_error("Open World did not start solo");
    captureFrame("free-drive-city");
    {
        auto& car=race_->racers.front().vehicle;
        auto equipped=activeTune_;
        equipped.parts[unsigned(UpgradePart::Nitrous)]=UpgradeTier::Performance;
        car.applyTune(equipped);
        constexpr float station=-24.f, speed=24.f;
        const auto direction=race_->track.at(station).tangent;
        car.place(race_->world(),race_->track,station,0.f);
        car.settleWheelContacts(race_->terrain());
        race_->world().velocity(car.body,direction*speed);
        car.finishTick(race_->world());
        for (unsigned k=0;k<car.wheels.size();++k) car.wheels[k].omega=speed/car.spec().radius(k<2);
        car.gear=3;
        Input boost;
        boost.overdrive=boost.gas=1.f;
        for (unsigned frame=0;frame<28;++frame) tick(1.f/60.f,boost);
        if (car.overdrive<.82f || car.speed<=speed || car.nitrousFlow<=.10f || car.nitrousKg>=car.setup.nitrousCapacity)
            throw std::runtime_error("Overdrive input did not reach the driving simulation");
        scene_.cameraCut();
        captureFrame("driving-overdrive");
        for (unsigned frame=0;frame<14;++frame) tick(1.f/60.f,{});
        if (car.overdrive>.001f || car.nitrousFlow>0.f) throw std::runtime_error("Boost stayed engaged after release");

        Input brake;
        brake.brake=1.f;
        tick(1.f/60.f,brake);
        race_->world().velocity(car.body,{});
        car.finishTick(race_->world());
        for (unsigned frame=0;frame<36;++frame) tick(1.f/60.f,brake);
        if (car.gear<0) throw std::runtime_error("Braking to a stop engaged reverse without a new press");
        tick(1.f/60.f,{});
        for (unsigned frame=0;frame<33;++frame) tick(1.f/60.f,brake);
        if (car.gear>=0 || car.longitudinalSpeed()>-.1f)
            throw std::runtime_error("Brake input from a standstill could not engage reverse");
    }
    race_->racers.front().vehicle.damage.body=.52f;
    captureFrame("free-drive-condition");
    race_->racers.front().vehicle.damage.engine=.99f;
    captureFrame("free-drive-wrecked");
    Input service;
    service.service=true;
    tick(1.f/60.f,service);
    if (race_->racers.front().vehicle.condition()!=1.f || resetNotice_<=0.f)
        throw std::runtime_error("Free Drive car service did not clear damage");
    captureFrame("free-drive-serviced");
    {
        menu_.model=productionCar;
        menu_.tune=garageTuning_[unsigned(productionCar)];
        startOpenWorld(Venue::Westbank);
        race_->setWeather(sunny);
        onCourse(Venue::Westbank,79.f);
        auto& car=race_->racers.front().vehicle;
        const auto pose=car.pose(1.f);
        race_->world().velocity(car.body,rf::transformVector(pose,{0,0,20.f}));
        car.finishTick(race_->world());
        car.rpm=car.spec().redline*.62f;
        car.gear=3;
        view_=CameraView::Hood;
        Input cameraSwitch;
        cameraSwitch.camera=true;
        tick(0.f,cameraSwitch);
        if (view_!=CameraView::Cockpit) throw std::runtime_error("Cockpit camera did not follow the hood camera");
        const auto camera=render(1.f/60.f,{});
        if (rf::dot(camera.direction,rf::transformVector(pose,{0,0,1}))<.95f ||
            rf::distance(camera.position,car.state.position)>2.f)
            throw std::runtime_error("Cockpit camera did not follow the driver's seat");
        captureFrame("cockpit-daybreak");
    }
    menu_.model=productionCar;
    menu_.tune=garageTuning_[unsigned(menu_.model)];
    view_=CameraView::Chase;
    show(Screen::Settings);
    act({SettingsUnits,1});
    if (menu_.units!=UnitSystem::Imperial) throw std::runtime_error("Settings could not select imperial units");
    captureFrame("settings-units");
    const bool transmission=menu_.automaticTransmission;
    act({SettingsTransmission,1});
    if (menu_.automaticTransmission==transmission ||
        (race_ && !race_->racers.front().vehicle.spec().electric &&
         race_->racers.front().vehicle.automatic!=menu_.automaticTransmission))
        throw std::runtime_error("Settings could not select the transmission mode");
    act({SettingsTransmission,-1});
    act({SettingsUnits,-1});
    goBack();
    show(Screen::Tournament);
    captureFrame("tournament");
    for (auto v:seriesVenues) {
        Tune tune;
        for (unsigned index=0;index<performanceClassCount;++index) {
            tune=divisionTune(PerformanceClass(index));
            if (raceAllows(v,careerCarRating(productionCar,tune).raceClass)) break;
        }
        startRace(v,productionCar,tune,false);
        if (!race_ || race_->track.venue()!=v)
            throw std::runtime_error("Capture car is ineligible for "+std::string(trackInfo(v).name));
        for (int i=0;i<704;++i) {
            race_->tick(1.f/120.f,{},true);
            if (i%2==0) effects_.update(*race_,race_->takeImpacts(),1.f/60.f);
        }
        if (v==Venue::Westbank) {
            show(Screen::Pause);
            captureFrame("pause");
            show(Screen::Race);
        }
        scene_.cameraCut();
        captureFrame("race-"+std::to_string(unsigned(v)));
        if (v==Venue::Westbank) {
            view_=CameraView::Hood; scene_.cameraCut(); captureFrame("hood");
            view_=CameraView::Chase;
            const auto previousResets=race_->racers.front().recoveries;
            Input reset;
            reset.recover=true;
            tick(1.f/60.f,reset);
            if (race_->racers.front().recoveries!=previousResets+1 || resetNotice_<=0.f)
                throw std::runtime_error("Driving input did not reset the car");
            captureFrame("race-reset");
        }
        if (v==Venue::River) {
            auto basic=graphics(GraphicsPreset::Performance,menu_.graphicsTier);
            basic.renderer.reflections=gfx::Quality::Low;
            basic.streetReflections=StreetReflections::ScreenSpace;
            renderer_.setSettings(basic.renderer);
            scene_.setGraphics(basic);
            scene_.cameraCut();
            const bool tracing=renderer_.settings().effective.reflections!=gfx::Quality::Off;
            if (!renderer_.capabilities().nativeDirect3D12 && !tracing)
                throw std::runtime_error("The city screen-space showcase used no tracing");
            captureFrame(tracing?"race-city-screen-space":"race-city-environment-lit");
            basic.renderer.reflections=gfx::Quality::Off;
            basic.streetReflections=StreetReflections::Basic;
            renderer_.setSettings(basic.renderer);
            scene_.setGraphics(basic);
            scene_.cameraCut();
            captureFrame("race-city-basic");
            if (renderer_.settings().effective.reflections!=gfx::Quality::Off)
                throw std::runtime_error("Basic streets still used a reflection tracing pass");
            renderer_.setSettings(graphics(GraphicsPreset::High).renderer);
            scene_.setGraphics(graphics(GraphicsPreset::High));
            race_->setWeather(night);
            scene_.cameraCut();
            for (int i=0;i<17;++i) render(1.f/60.f,{});
            captureFrame("race-city-high");
            if (renderer_.settings().effective.depthOfField!=gfx::Quality::Off) {
                const auto camera=render(1.f/60.f,{});
                const auto& optics=camera.optics;
                const auto pose=race_->racers.front().vehicle.pose(step_.alpha());
                const auto cabin=rf::transformPoint(pose,{0,.27f,-.52f});
                const float subject=rf::dot(cabin-camera.position,camera.direction);
                const float focus=optics?optics->focusDistanceMetres.value_or(0.f):0.f;
                const float background=optics?float(optics->blurRadiusPixels(56.f,focus,576)):0.f;
                if (focus<=0.f || std::abs(focus-subject)>.12f ||
                    optics->blurRadiusPixels(subject,focus,576)>.12 || background<.08f || background>.54f)
                    throw std::runtime_error("Driving focus did not keep the car and streetscape sharp");
            }
            const auto savedBrake=race_->racers.front().vehicle.brake;
            race_->racers.front().vehicle.brake=.94f;
            captureFrame("night-brake-lights");
            race_->racers.front().vehicle.brake=savedBrake;
            const auto stats=renderer_.statistics();
            if (stats.activeReflectionProbes>2 || stats.localShadowMaps>2 || stats.localLights==0)
                throw std::runtime_error("High lighting exceeded its local shadow budget");
            if (std::max(westbankLightRange,stats.farthestLightSpriteMetres)<500.f)
                throw std::runtime_error("Glassport did not draw lamp appearances out to 500 metres");
            for (int i=0;i<20;++i) {
                race_->tick(1.f/120.f,{},true);
                if (i%2==0) effects_.update(*race_,race_->takeImpacts(),1.f/60.f);
            }
            captureFrame("race-city-moving");
            if (renderer_.statistics().localShadowMaps>2 || renderer_.statistics().localShadowUpdates>2)
                throw std::runtime_error("Driving exceeded its local shadow update budget");
            const auto post=renderer_.statistics();
            auto without=graphics(GraphicsPreset::High).renderer;
            without.bloom=without.motionBlur=without.depthOfField=without.ambientOcclusion=gfx::Quality::Off;
            without.globalIllumination=gfx::GlobalIllumination::Off;
            renderer_.setSettings(without);
            render(1.f/60.f,{});
            const auto& off=renderer_.statistics();
            if (renderer_.capabilities().nativeDirect3D12 ? post.bloomPasses<=off.bloomPasses :
                post.postPasses<=off.postPasses)
                throw std::runtime_error("The post-processing passes did not respond to their settings");
            setGraphics();
        }
    }
    {
        // Match the Exchange Avenue dusk lighting and an elevated, close camera.
        const auto& street=cityLayout().streetBetween(12,277);
        const float station=street.length*.55f;
        const V3 ground=street.at(station,street.laneCenter(true,0));
        const V3 forward=street.heading(station,true), side=rf::cross(forward,{0,1,0});
        Race stopped(layout_,productionCar,{},ground,forward);
        stopped.setWeather({Weather::Clear,0.,17.49f,.16f,0.f,.047f,.16f,{1.0f,0,0}});
        stopped.racers.front().vehicle.brake=.55f;
        const V3 eye=ground+side*3.9f+forward*4.3f+V3{0,4.71f,0};
        const gfx::Camera camera{eye,rf::normalized(ground+V3{0,.56f,0}-eye),46.f,.065f,std::nullopt};
        auto options=graphics(GraphicsPreset::High);
        options.renderer.antiAliasing=gfx::AntiAliasing::SMAA;
        options.renderer.depthOfField=options.renderer.motionBlur=gfx::Quality::Off;
        scene_.setGraphics(options);
        renderer_.setSettings(options.renderer);
        scene_.cameraCut();
        for (int frame=0;frame<12;++frame) {
            scene_.race(stopped,effects_,CameraView::Chase,1.f,1.f/60.f,{},&camera);
            renderer_.end();
        }
        renderer_.check();
        renderer_.screenshot(out/"exchange-dusk-shadow.ppm");
        setGraphics();
    }
    championship_.start(productionCar,{});
    startRace(Venue::Westbank,productionCar,{},true);
    for (int step=0;step<91000 && !race_->finished();++step) {
        race_->tick(1.f/120.f,{},true);
        if (step%12==0) race_->takeImpacts();
    }
    complete();
    if (screen_!=Screen::Results || championship_.round!=1) throw std::runtime_error("Tournament round transition failed");
    captureFrame("results");
    frame(1.f/60.f,enter);
    if (screen_!=Screen::Tournament) throw std::runtime_error("Results navigation failed");
    std::cout<<"UI flow verified\n";
}

} // namespace relay::app
