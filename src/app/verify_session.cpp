#include "game.hpp"
#include "paint_finishes.hpp"
#include "loading_screen.hpp"
#include "music.hpp"
#include "performance_trace.hpp"
#include "scene/view_bounds.hpp"
#include "scene/draw_helpers.hpp"
#include <cmath>
#include <fstream>
#include <iostream>
#include <jsd/assets.hpp>
#include <jsd/project.hpp>
#include <sstream>
#include <set>
#include <vector>

extern "C" {
int SDL_JoystickAttachVirtual(int type,int axes,int buttons,int hats);
int SDL_JoystickDetachVirtual(int index);
SDL_Joystick* SDL_JoystickOpen(int index);
void SDL_JoystickClose(SDL_Joystick*);
int SDL_JoystickSetVirtualAxis(SDL_Joystick*,int,short);
int SDL_JoystickSetVirtualButton(SDL_Joystick*,int,U8);
}

namespace relay::app {

namespace {
void verifyController(Controls& controls) {
    using namespace vl::sdl::pad;
    if (SDL_NumJoysticks()>0) return; // Keep existing controllers selected on a physical test machine.
    constexpr int virtualGameController=1;
    SDL_SetHint("SDL_JOYSTICK_ALLOW_BACKGROUND_EVENTS","1");
    const auto require=[](bool condition,const char* message) {
        if (!condition) throw std::runtime_error(message);
    };
    struct VirtualPad {
        int index=SDL_JoystickAttachVirtual(virtualGameController,6,15,0);
        SDL_Joystick* joystick=index>=0?SDL_JoystickOpen(index):nullptr;
        ~VirtualPad() {
            if (index>=0) SDL_JoystickDetachVirtual(index);
            if (joystick) SDL_JoystickClose(joystick);
        }
    } pad;
    require(pad.joystick && SDL_IsGameController(pad.index),"Could not attach a mapped virtual gamepad");
    controls.poll(false,true,false);
    const auto setButton=[&](int button,bool down) {
        require(SDL_JoystickSetVirtualButton(pad.joystick,button,U8(down))==0,"Virtual pad button write failed");
    };
    const auto setAxis=[&](int axis,short value) {
        require(SDL_JoystickSetVirtualAxis(pad.joystick,axis,value)==0,"Virtual pad axis write failed");
    };
    setAxis(rightTrigger,27200);
    setAxis(leftX,-21000);
    auto input=controls.poll(false,true,false);
    require(input.gas>.84f && input.steer>.50f && !input.ui.accept && !input.ui.back,
        "Controller axes failed to drive or were interpreted as button presses");
    setAxis(rightTrigger,-32768);
    setAxis(leftX,0);
    setButton(start,true);
    require(controls.poll(false,true,false).ui.back,"Start did not pause");
    setButton(start,false);
    setButton(sdl::controllerBack,true);
    require(!controls.poll(false,true,false).recover,"View must wait for any radio chord");
    setButton(up,true);
    require(controls.poll(false,true,false).radioToggle,"View and D-pad Up did not control the radio");
    setButton(up,false);
    setButton(sdl::controllerBack,false);
    require(!controls.poll(false,true,false).recover,"A radio chord also reset the vehicle");
    setButton(sdl::controllerBack,true);
    controls.poll(false,true,false);
    setButton(sdl::controllerBack,false);
    require(controls.poll(false,true,false).recover,"A View tap did not reset the car");

    setButton(down,true);
    require(controls.poll(false,true,false).map,"D-pad Down did not open the map");
    setButton(down,false);
    setButton(y,true);
    setButton(rightShoulder,true);
    setAxis(rightX,19000);
    input=controls.poll(false,false,true);
    require(input.ui.tab==1 && input.ui.mapZoom==1 && input.ui.mapPanX<0.f &&
        !input.transmission && !input.shift,"Map input leaked into the driving controls");

    setAxis(leftTrigger,29000);
    require(controls.poll(false,true,false).brake>.89f,"Controller left trigger did not brake");
    require(SDL_JoystickDetachVirtual(pad.index)==0,"Could not disconnect the virtual gamepad");
    pad.index=-1;
    input=controls.poll(false,true,false);
    require(input.brake==0.f && input.gas==0.f && input.steer==0.f,"Unplugging a controller left driving input active");
    std::cout<<"SDL controller axes, driving buttons, radio chord, map and hot-unplug verified\n";
}

void verifyRadioShuffle(const std::filesystem::path& data) {
    const auto root=data/"radio-shuffle-fixture";
    std::filesystem::create_directory(root);
    constexpr unsigned trackCount=7u;
    std::ofstream(root/"stations.txt")<<"first.txt|STATION ONE\nsecond.txt|STATION TWO\n";
    for (const auto station:{"first","second"}) {
        std::ofstream playlist(root/(std::string(station)+".txt"));
        for (unsigned i=0;i<trackCount;++i) {
            const auto title=std::string(station)+std::to_string(i);
            playlist<<title<<".ogg|"<<title<<'\n';
            std::ofstream(root/(title+".ogg")).put(' ');
        }
    }
    MusicPlayer radio(root,48000u); // Playback stays off; the catalogue still uses the real station cursors.
    const auto first=radio.radioInfo();
    const auto second=radio.nextStation();
    if (first.station==second.station || second.track.empty() || radio.nextStation().track!=first.track)
        throw std::runtime_error("Switching stations did not preserve each shuffle position");
    auto current=first;
    for (unsigned round=0;round<3u;++round) {
        std::set<std::string> seen;
        for (unsigned i=0;i<trackCount;++i) {
            if (current.station!=first.station || !seen.insert(current.track).second)
                throw std::runtime_error("A station repeated a track before completing a shuffle");
            auto next=radio.nextTrack();
            if (next.track==current.track) throw std::runtime_error("A shuffle immediately replayed the last track");
            current=std::move(next);
        }
    }
    std::cout<<"Independent station shuffles and repeat-free cycle boundaries verified\n";
}
}

void Game::verifySession() {
    const auto require=[](bool condition,const char* message) {
        if (!condition) throw std::runtime_error(message);
    };
    require(!menu_.hasManualSave && !menu_.canContinue,"An empty profile already had a checkpoint");
    constexpr auto selected=productionCar;
    require(menu_.model==selected,"The initial car did not match the installed default");
    constexpr auto chargerIndex=unsigned(UpgradePart::Supercharger);
    Controls mouse(platform_);
    verifyController(mouse);
    verifyRadioShuffle(persistence_);
    const auto loadKey=[&](int scancode,bool repeat=false) {
        SDL_Event key{};
        key.key.type=vl::sdl::keyDown;
        key.key.repeat=repeat?1u:0u;
        key.key.keysym.scancode=scancode;
        require(SDL_PushEvent(&key)==1,"Could not submit a loading screen key");
    };
    {
        const auto folder=persistence_/"screenshots";
        const auto oldFormat=menu_.screenshotFormat;
        menu_.screenshotFormat=ScreenshotFormat::Png; // Pixel-exact comparison with the title screen.
        LoadingScreen loading(platform_,persistence_);
        loading.screenshots().setFormat(menu_.screenshotFormat);
        loadingScreen_=&loading;
        const auto inspect=[&](const char* label) {
            require(loading.screenshots().finish(),"F12 background write failed");
            std::filesystem::directory_iterator files(folder);
            require(files!=std::filesystem::directory_iterator{},"F12 did not write a PNG");
            const auto path=files->path();
            const auto image=jsd::loadImage(path);
            require(image.width==platform_.width && image.height==platform_.height,
                "F12 menu/loading capture has the wrong output dimensions");
            std::size_t changed=0;
            for (std::size_t i=0;i<image.rgba.size();i+=4u) {
                require(image.rgba[i+3u]==255,"F12 saved transparent pixels");
                if (image.rgba[i]!=image.rgba[0] || image.rgba[i+1]!=image.rgba[1]) ++changed;
            }
            require(changed>image.rgba.size()/500u,"F12 menu/loading capture was blank");
            require(++files==std::filesystem::directory_iterator{},"F12 saved multiple frames");
            std::filesystem::rename(path,persistence_/label);
            return image.rgba;
        };
        loadKey(vl::sdl::key::f12);
        const auto titleInput=mouse.poll(canOrbit(),false,false);
        require(titleInput.screenshot,"The title screen ignored F12");
        render(1.f/60.f,titleInput,false);
        const auto title=inspect("title.png");
        const auto visible=renderer_.captureRgba();
        require(visible.rgba.size()==title.size(),"F12 changed title output size");
        for (std::size_t i=0;i<title.size();i+=4)
            require(title[i]==visible.rgba[i] && title[i+1]==visible.rgba[i+1] && title[i+2]==visible.rgba[i+2],
                "F12 did not preserve the rendered menu");
        loading.begin("Loading interface");
        loading.update("Loading interface",.43f,true);
        loadKey(vl::sdl::key::f12);
        loading.update("Loading interface",.43f);
        require(!loading.skipRequested() && !mouse.poll(false,false,false).screenshot,
                "F12 skipped a loading screen or leaked into the next menu");
        const auto progress=inspect("loading.png");
        require(title!=progress,"F12 captured a stale menu while loading");
        loadKey(vl::sdl::key::f12,true);
        loading.update("Loading interface",.43f);
        require(!loading.screenshots().finish() && std::filesystem::is_empty(folder),
                "A held F12 key saved a second loading frame");
        loading.select(scene_,ui_,renderer_,LoadingCar::selected(menu_.model,menu_.tune,bodyPartsForCar().installed));
        loading.beginCancelable("Preparing Glassport");
        loadKey(vl::sdl::key::f12);
        loadKey(vl::sdl::key::esc);
        loading.update("Preparing Glassport",.75f);
        require(loading.skipRequested() && inspect("cancel.png")!=progress,
                "F12 and Escape failed to capture and cancel the current load");
        loading.begin("Subsequent load");
        require(!loading.screenshots().finish() && std::filesystem::is_empty(folder),
                "A cancelled F12 request leaked into a later load");
        loadingScreen_=nullptr;
        menu_.screenshotFormat=oldFormat;
        std::cout<<"F12 title, loading, repeat suppression and simultaneous cancellation verified\n";
    }
    loadKey(vl::sdl::key::r);
    const auto positionOnly=mouse.poll(false,true,false);
    loadKey(sdl::keyO);
    const auto withService=mouse.poll(false,true,false);
    loadKey(sdl::keyO,true);
    require(positionOnly.recover && !positionOnly.service && withService.service && !withService.recover &&
            !mouse.poll(false,true,false).service,"R and O must be distinct one-shot driving actions");
    loadKey(sdl::keyO);
    require(!mouse.poll(false,true,true).service,"Opening the map admitted a service input");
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
    require(menu_.carModelSelection() && focus_==0,"Garage did not open on the car selector");
    act({GarageEngineMap});
    require(std::lround(units::power(100.f,UnitSystem::Metric))==136 &&
            std::lround(units::power(100.f,UnitSystem::Imperial))==134,
            "Incorrect garage power conversion");
    const auto& orderedCars=carsByPerformance();
    const auto startingIndex=std::size_t(std::ranges::find(orderedCars,selected)-orderedCars.begin());
    for (std::size_t i=1;i<=orderedCars.size();++i) {
        if (i==1) {
            Input next;
            next.ui.adjust=1;
            render(1.f/60.f,next,false);
        } else act({GarageModel});
        require(menu_.model==orderedCars[(startingIndex+i)%orderedCars.size()],"The garage skipped a playable car");
        if (orderedCars.size()>1u)
            require(benchmarkCar(persistence_,{},CarClass::Count)==menu_.model,
                    "Benchmark did not remember the selected garage model");
    }
    require(menu_.tune.power==1u,"Selecting other models discarded their saved tuning");
    Input previousCar;
    previousCar.ui={.x=190.f,.y=211.f,.click=true};
    render(1.f/60.f,previousCar,false);
    require(menu_.model==orderedCars[(startingIndex+orderedCars.size()-1u)%orderedCars.size()],
        "Clicking the garage left arrow did not select the previous model");
    act({GarageModel});
    require(menu_.model==selected && menu_.tune.power==1u,"Garage did not restore the selected tune");
    act({GaragePaint});
    require(screen_==Screen::PaintShop,"The garage did not open the paint studio");
    act({PaintSelect});
    act({PaintCoating,-1});
    constexpr unsigned previewFinish=selectPaint(1,unsigned(Coating::Shift));
    require(paintSelection_==previewFinish,"Cycling the finish changed the color");
    act({PaintSelect,1});
    require(paintSelection_==selectPaint(2,unsigned(Coating::Shift)),"Cycling the color changed the finish");
    act({PaintSelect,-1});
    require(bodyPartsForCar().installed.paint==0u,"A paint preview was saved without applying it");
    act({PaintApply});
    require(bodyPartsForCar().installed.paint==previewFinish,"Finish did not apply");
    const auto afterPayment=menu_.shopSpend;
    act({PaintApply});
    require(menu_.shopSpend==afterPayment,"Paint charged twice");
    act({PaintCoating,1});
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
        // An on-screen benchmark can switch the radio without modifying
        // the driving profile, including when inspecting a paused frame.
        Input toggle;
        toggle.radioToggle=true;
        updateMusic(toggle,MusicMode::BenchmarkPaused);
        require(!menu_.radioOn && loadPreferences(persistence_).menu.radioOn,
            "Benchmark radio power change escaped into saved preferences");
        updateMusic(toggle,MusicMode::Benchmark);
        require(menu_.radioOn && !menu_.radioMuted && !audio_.radioNowPlaying().station.empty(),
            "Benchmark radio did not restore the selected station");
    }
    const auto garageProfile=loadPreferences(persistence_);
    require(menu_.model==selected && garageProfile.menu.model==selected &&
        garageProfile.tuning[unsigned(selected)].power==1u &&
        garageProfile.tuning[unsigned(selected)].parts[chargerIndex]==UpgradeTier::Performance &&
        garageProfile.workshop[unsigned(selected)].has(UpgradePart::Supercharger,UpgradeTier::Performance) &&
        garageProfile.body[unsigned(selected)].installed.paint==previewFinish,
        "The garage did not save the Daybreak 20 and its tune");
    goBack();
    act({TitleOpenWorld});
    require(screen_==Screen::Difficulty,"Open World did not show difficulty selection");
    {
        LoadingScreen loading(platform_);
        loadKey(vl::sdl::key::esc);
        loadKey(vl::sdl::key::enter);
        loading.begin("Starting Apex Relay");
        const auto queued=mouse.poll(canOrbit(),false,false);
        require(loading.skipRequested() && queued.ui.accept && !queued.ui.back,
            "Startup did not remember Escape without consuming the opening skip key");
        loadingScreen_=&loading;
        loadKey(vl::sdl::key::esc);
        Input start;
        start.ui.accept=true;
        require(frame(1./60.,start) && screen_==Screen::Title && !race_ &&
            !menu_.canContinue && menu_.status=="Loading cancelled",
            "Escape did not leave the loading screen and restore the main menu");
        require(!mouse.poll(canOrbit(),false,false).ui.back,"Loading Escape leaked into the menu");
        loadingScreen_=nullptr;
    }
    act({TitleOpenWorld});
    act({int(DriverSkill::Expert)});
    require(screen_==Screen::Race && race_->openWorld() && race_->racers.front().vehicle.model==selected,
        "Open World did not start with the Daybreak 20");
    require(renderer_.statistics().pendingVisibleTextures==0u,
        "Open World entered with visible textures queued");
    {
        Input capture;
        capture.screenshot=true;
        const bool fps=menu_.showFps;
        menu_.showFps=true;
        render(1.f/60.f,capture,false);
        menu_.showFps=fps;
        const auto files=std::filesystem::directory_iterator(persistence_/"screenshots");
        require(files!=std::filesystem::directory_iterator{},"Free-drive HUD screenshot was missing");
        const auto clean=jsd::loadImage(files->path());
        const auto withHud=renderer_.captureRgba();
        require(clean.width==withHud.width && clean.height==withHud.height,"Free-drive HUD capture changed size");
        const auto hasOverlay=[&](int left,int right,int top,int bottom) {
            const int x0=left*clean.width/1280,x1=right*clean.width/1280;
            const int y0=top*clean.height/720,y1=bottom*clean.height/720;
            unsigned affected=0;
            for (int y=y0;y<y1;++y) for (int x=x0;x<x1;++x) {
                const auto pixel=(std::size_t(y)*clean.width+x)*4u;
                for (unsigned channel=0;channel<3;++channel) {
                    if (std::abs(int(clean.rgba[pixel+channel])-int(withHud.rgba[pixel+channel]))<=12) continue;
                    ++affected;
                    break;
                }
            }
            return affected*50u>unsigned((x1-x0)*(y1-y0));
        };
        require(hasOverlay(0,18,0,8) && hasOverlay(1262,1280,0,8) && hasOverlay(980,1251,8,35),
            "Driving status should cover both screen corners and the cash panel");
        require(hasOverlay(1055,1244,56,78),"The top-right radio panel is missing or leaked into the clean screenshot");
        require(hasOverlay(30,190,696,714),"The FPS counter is missing below the minimap");
        screenshotToastTime_=0.f;
        std::cout<<"Free-drive radio stays out of the clean screenshot\n";
    }
    {
        const auto& home=cityLayout().facility(Facility::Safehouse);
        const auto& street=cityLayout().streets()[home.approach.street];
        auto& current=race_->racers.front().vehicle;
        const auto original=current.state.position;
        const auto originalHeading=rf::transformVector(current.pose(1.f),{0,0,1});
        const auto& places=layout_.waypoints();
        require(std::ranges::any_of(places,[&](const Waypoint& pin) {
            return pin.facility==Facility::Safehouse && rf::distance(pin.position,home.stall())<.05f;
        }),"The safehouse does not have a map destination");
        const auto savedMapView=mapView_;
        const auto routedHome=[&] {
            return navigation_.target() && navigation_.target()->facility==Facility::Safehouse &&
                rf::distance(navigation_.target()->position,home.stall())<.05f;
        };
        navigation_.clear();
        setMap(true);
        const auto distances=routeDistances(cityLayout(),current.state.position,places);
        const auto nearest=[&](bool outerRaces) {
            int best=-1;
            for (std::size_t n=0;n<places.size();++n) {
                const auto& place=places[n];
                if (place.ramp || !routeAvailable(place)) continue;
                if (outerRaces && (!place.event || cityLayout().insideBeltway(place.position))) continue;
                if (best<0 || distances[n]<distances[static_cast<std::size_t>(best)]) best=static_cast<int>(n);
            }
            return best;
        };
        mapView_.category=mapView_.area=0;
        Input mapEnter;
        mapEnter.ui.accept=true;
        render(1.f/60.f,mapEnter,false);
        const int chosen=nearest(false);
        require(chosen>=0 && mapFocus_==chosen && navigation_.target() &&
            rf::flatDistance(navigation_.target()->position,places[chosen].position)<.05f,
            "Opening the map did not put the closest reachable destination first");
        setMap(false);
        setMap(true);
        require(mapFocus_==chosen,"Reopening the map lost the selected destination");
        Input scroll;
        scroll.ui={.x=955.f,.y=286.f,.mapZoom=-8,.zoomAtCursor=true};
        render(1.f/60.f,scroll,false);
        require(mapView_.listOffset>0,"The distance-sorted destination list did not scroll");
        Input clickHome;
        clickHome.ui={.x=1170.f,.y=202.f,.click=true};
        render(1.f/60.f,clickHome,false);
        require(routedHome(),"The map shortcut did not select the safehouse");
        Input races;
        races.ui={.x=986.f,.y=175.f,.click=true};
        render(1.f/60.f,races,false);
        Input outskirts;
        outskirts.ui={.x=1028.f,.y=204.f,.click=true};
        render(1.f/60.f,outskirts,false);
        const int closestRace=nearest(true);
        require(mapView_.category==1u && mapView_.area==2u && closestRace>=0 && mapFocus_==closestRace,
            "The map filters did not select the closest eligible outskirts race");
        setMap(false);
        navigation_.clear();
        mapView_=savedMapView;
        const auto ray=[&](float x) {
            return race_->world().rayCast(home.at(x,home.apron)+V3{0,.82f,0},
                home.at(x,-10.f)+V3{0,.82f,0},{current.body,false});
        };
        require(!ray(0.f) && ray(home.entranceHalfWidth()+.55f),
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
        require((safehouseCars_.size()==1u || alternate!=selected) && menu_.model==selected,
            "Browsing the safehouse changed the active car or skipped an available model");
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
        if (orderedCars.size()>1u) {
            const auto& workshop=cityLayout().garage();
            const float fuel=restored.fuel;
            enterGarage(workshop);
            act({GarageModel,1});
            require(menu_.model==alternate && race_->racers.front().vehicle.model==selected,
                "Previewing another model replaced the car in the bay");
            act({GarageBack});
            require(screen_==Screen::Race && activeModel_==alternate && !menu_.driveInGarage &&
                race_->racers.front().vehicle.model==alternate && workshop.parked(race_->racers.front().vehicle.state.position),
                "The selected car did not spawn at the workshop exit");
            enterGarage(workshop);
            act({GarageModel,-1});
            goBack();
            const auto& returned=race_->racers.front().vehicle;
            require(returned.model==selected && std::abs(returned.damage.body-.17f)<1e-5f &&
                std::abs(returned.fuel-fuel)<.001f,"Workshop swaps lost vehicle condition");
        }
        auto& resumed=race_->racers.front().vehicle;
        resumed.damage.body=0.f;
        resumed.place(race_->world(),{original.x,cityLayout().elevation(original.x,original.z),original.z},originalHeading);
        race_->racers.front().progress.relocate(race_->track,resumed.state.position);
        std::cout<<"Private garage driving access, showroom and stored car swap verified\n";
    }
    {
        auto& car=race_->racers.front().vehicle;
        const float savedNitrous=car.nitrousKg;
        auto withoutKit=activeTune_;
        withoutKit.parts[unsigned(UpgradePart::Nitrous)]=UpgradeTier::Factory;
        const auto hoodFov=[&] {
            const auto view=scene_.race(*race_,effects_,CameraView::Hood,1.f,.10f,{});
            renderer_.end();
            return view.fovDegrees;
        };
        scene_.cameraCut();
        car.applyTune(withoutKit);
        const float ordinary=hoodFov();
        car.overdrive=car.nitrousFlow=1.f;
        require(std::abs(hoodFov()-ordinary)<.001f && !renderer_.statistics().speedEffectsApplied,
            "An unequipped car rendered nitrous zoom or effects");
        auto withKit=withoutKit;
        withKit.parts[unsigned(UpgradePart::Nitrous)]=UpgradeTier::Performance;
        car.applyTune(withKit);
        car.nitrousFlow=1.f;
        const bool cameraOnly=menu_.graphics==graphics(GraphicsPreset::Minimal);
        require(hoodFov()<ordinary-.4f && renderer_.statistics().speedEffectsApplied!=cameraOnly,
            "An equipped car missed the tighter nitrous lens or effects");
        car.applyTune(withoutKit);
        require(std::abs(hoodFov()-ordinary)<.001f && !renderer_.statistics().speedEffectsApplied,
            "Removing nitrous left old zoom or effects active");
        car.applyTune(activeTune_);
        car.nitrousKg=savedNitrous;
        scene_.cameraCut();
        std::cout<<"NOS camera fitment, active zoom and equipment removal verified\n";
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
        require(!art.plazaLights.empty() && std::ranges::all_of(art.plazaLights,[&](unsigned index) {
            const auto& spot=art.lights.at(index);
            return spot.type==gfx::LightType::Spot && spot.direction.y<-.65f && spot.intensity>0.f &&
                (index>=art.roadsideLightOwners.size() || art.roadsideLightOwners[index]==~0u) &&
                !std::binary_search(art.walkwayLights.begin(),art.walkwayLights.end(),index) &&
                !std::binary_search(art.fixtureLights.begin(),art.fixtureLights.end(),index);
        }),"Station and plaza lights share a pole or are submitted twice");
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
        for (const auto model:AmbientTraffic::parkingModels()) scene_.vehicleArt(model);
    }
    require(trafficArt.assets.reads==0,"First use of traffic vehicle art read from an asset package");
    auto& car=race_->racers.front().vehicle;
    require(car.bodyStyle.paint==previewFinish,"The paint selection did not make it into Open World");
    const auto previousView=view_;
    view_=CameraView::Cockpit;
    scene_.cameraCut();
    const auto driver=render(1.f/60.f,{},false);
    const auto seatedEye=rf::transformPoint(car.pose(1.f),scene_.vehicleArt(car.model).driverEye());
    require(rf::distance(driver.position,seatedEye)<.14f &&
        rf::dot(driver.direction,rf::transformVector(car.pose(1.f),{0,0,1}))>.94f,
        "The selected cockpit camera missed the driver's seat");
    for (const auto model:{CarClass::SolsticeR,CarClass::ArgentX10,CarClass::QuarryRs,CarClass::GritlineLorry}) {
        if (!playableCar(model) && !installedTraffic(model)) continue;
        const auto& cabin=scene_.vehicleArt(model).driverFit();
        require(bool(cabin.rim),"A cockpit is missing its steering rim");
        const auto crown=rf::normalized(rf::transformVector(cabin.rim->chassis,{0,1,0}));
        require(crown.z>.19f && crown.y>.83f,"A steering rim leans away from its column");
        const auto wheel=rf::transformPoint(cabin.rim->chassis,{});
        require(wheel.z-cabin.hips.z>.25f && wheel.z-cabin.hips.z<.60f,
            "The driver's seat is outside its usable distance from the wheel");
    }
    const auto range=std::max(cityMinimumViewDistance,renderer_.settings().effective.viewDistance);
    const float buildingDistance=scene_detail::buildingViewDistance(range,menu_.graphics.materialDetail>=3);
    require(driver.farPlane==std::max({buildingDistance,scene_detail::streetLampVisibility,scene_detail::ridgeViewDistance}),
        "The open-world camera range does not match the buildings, distant streetlights and ridge");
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
    race_->setWeather(weather_.sample());
    const auto weatherTime=weather_.sample().seconds;
    show(Screen::Pause);
    {
        Input changePanel;
        changePanel.ui.tab=1;
        render(1.f/60.f,changePanel,false);
        require(focus_==PauseWeatherFirst && !weather_.weatherOverride(),"Pause lost automatic weather");
        Input choose;
        choose.ui.navigate=-1;
        choose.ui.accept=true;
        render(1.f/60.f,choose,false);
        require(weather_.weatherOverride()==Weather::SeaFog && race_->weather().fog>.9f,
            "Weather keyboard navigation did not wrap to sea fog");
        Input point;
        point.ui.x=990.f;
        point.ui.y=445.f;
        point.ui.moved=true;
        render(1.f/60.f,point,false);
        require(weather_.weatherOverride()==Weather::SeaFog,"Hover applied a weather preset");
        point.ui.click=true;
        render(1.f/60.f,point,false);
        require(race_->weather().kind==Weather::HeavyRain && race_->weather().rain==1.f,
            "Clicking the heavy rain label did not change the sky");
        point.ui.x=930.f;
        point.ui.y=293.f;
        render(1.f/60.f,point,false);
        require(race_->weather().rain==0.f && race_->weather().wetness==1.f,
            "Clearing the sky instantly dried the road");
        render(1.f/60.f,choose,false);
        render(1.f/60.f,changePanel,false);
        require(screen_==Screen::Pause && !focus_ && !weather_.weatherOverride() &&
            race_->weather().secondsUntilChange>=0.f && race_->weather().seconds==weatherTime,
            "Automatic weather moved the clock or failed to return focus to pause actions");
    }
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
    require(menu_.npcTraffic && race_->trafficEnabled(),"New profile started without civilian traffic");
    focus_=PauseTraffic;
    Input toggleTraffic;
    toggleTraffic.ui.accept=true;
    render(1.f/60.f,toggleTraffic,false);
    require(screen_==Screen::Pause && focus_==PauseTraffic && !race_->trafficEnabled() &&
        race_->traffic().empty() && !loadPreferences(persistence_).menu.npcTraffic &&
        weather_.sample().seconds==weatherTime,"Pausing and disabling traffic failed");
    act({7});
    require(menu_.hasManualSave,"Save Game did not create its slot");
    act({9});
    require(screen_==Screen::Title && menu_.canContinue,"Pause did not save and return to the title");
    {
        LoadingScreen loading(platform_);
        loadingScreen_=&loading;
        loadKey(vl::sdl::key::esc);
        Input resume;
        resume.ui.accept=true;
        require(frame(1./60.,resume) && screen_==Screen::Title && !race_ && menu_.canContinue &&
            menu_.hasManualSave && menu_.status=="Loading cancelled",
            "Cancelling Continue changed the saved session");
        loadingScreen_=nullptr;
    }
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
    require(weather_.debugTime()==DebugTimeOfDay::Live && !weather_.weatherOverride() &&
        race_->weather().secondsUntilChange>=0.f,"Debug overrides leaked into the saved forecast");
#endif

    require(!race_->trafficEnabled() && race_->traffic().empty(),
        "Continue did not preserve the traffic switch");
    const int liveMinute=race_->weather().minuteOfDay();
    const int shiftedMinute=(liveMinute+720)%1440;
    show(Screen::Pause);
    focus_=PauseDayNight;
    Input toggleClock;
    toggleClock.ui.accept=true;
    render(1.f/60.f,toggleClock,false);
    require(screen_==Screen::Pause && focus_==PauseDayNight &&
        race_->weather().minuteOfDay()==shiftedMinute && race_->weather().seconds==weatherTime,
        "The pause menu did not shift the live clock by exactly twelve hours");
    goBack();
    Input enter;
    enter.ui.accept=true;
    const auto& restricted=layout_.event(Venue::MeridianCircuit);
    race_->racers.front().vehicle.place(race_->world(),restricted.position,restricted.forward);
    tick(1.f/60.f,enter);
    require(screen_==Screen::Race && race_->openWorld(),
        "An upgraded car entered an event outside its class");
    const auto& start=layout_.event(Venue::Westbank);
    race_->racers.front().vehicle.place(race_->world(),start.position,start.forward);
    tick(1.f/60.f,enter);
    require(!race_->openWorld() && race_->racers.size()==fieldSize && menu_.worldReturn,
        "An Open World race did not enter with seven opponents");
    require(race_->weather().minuteOfDay()==shiftedMinute,
        "Entering an event lost the open-world day/night preview");
    const auto gridCountdown=race_->countdown();
    show(Screen::Pause);
    require(!race_->trafficEnabled(),"Traffic preference was lost on event entry");
    act({PauseWeatherFirst+1+int(Weather::Overcast)});
    require(screen_==Screen::Pause && race_->weather().kind==Weather::Overcast &&
        race_->weather().minuteOfDay()==shiftedMinute && race_->countdown()==gridCountdown,
        "Weather selection on the grid changed the clock or countdown");
    act({PauseWeatherFirst});
    focus_=PauseTraffic;
    toggleTraffic.ui.accept=false;
    toggleTraffic.ui.adjust=1;
    render(1.f/60.f,toggleTraffic,false);
    require(screen_==Screen::Pause && race_->trafficEnabled() && race_->racers.size()==fieldSize &&
        loadPreferences(persistence_).menu.npcTraffic && race_->countdown()==gridCountdown,
        "Restoring traffic changed the race grid, countdown or saved preference");
    act({PauseDayNight});
    require(screen_==Screen::Pause && race_->weather().minuteOfDay()==liveMinute &&
        race_->weather().seconds==weatherTime && race_->countdown()==gridCountdown,
        "Toggling back from the race grid changed the countdown or the simulation clock");
    goBack();
    // Since the 50-driver roster, one grid spans only its own difficulty
    // band. Verify the full spread across the roster and every selected
    // driver against the Expert event's relative pace and reactions.
    require(relay::driver(rivalCount).pace>relay::driver(1).pace+.10f && relay::driver(rivalCount).reaction>relay::driver(1).reaction+1.f,
        "The opponent profiles lack a meaningful spread of pace and reactions");
    const auto& lead=gridDriver(start.venue,DriverSkill::Expert,1);
    for (unsigned i=1;i<fieldSize;++i) {
        const auto& expected=gridDriver(start.venue,DriverSkill::Expert,i);
        const auto& actual=race_->opponent(i);
        const auto& first=race_->opponent(1);
        require(actual.identity==expected.identity && actual.pace>0.f && actual.reaction>0.f &&
            std::abs(actual.pace/first.pace-expected.pace/lead.pace)<1.e-5f &&
            std::abs(actual.reaction/first.reaction-expected.reaction/lead.reaction)<1.e-5f,
            "The active event lost its selected driver or skill profile");
    }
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
    require(screen_==Screen::CareerRoster && !careerSaveReady_,"A new career skipped its character selection");
    render(1.f/60.f,{},false);
    renderer_.check();
    constexpr auto character=CareerCharacter::NadiaChen;
    act({int(character)});
    require(screen_==Screen::Difficulty && !careerSaveReady_,"Selecting a character created a career before confirmation");
    const auto normalGrade=renderer_.settings().requested;
    act({int(DriverSkill::Rookie)});
    require(screen_==Screen::Race && race_ && race_->openWorld() && activeModel_==careerStarterCar &&
        !menu_.driveInGarage && !activeWorkshop_ && careerSaveReady_ && career_.character()==character &&
        career_.active()==careerStarterCar && career_.level()==1u && career_.garage().size()==1u && career_.funds()==2000u,
        "A new career did not put the chosen driver straight into the starter car");
    const auto careerStart=race_->racers.front().vehicle.state.position;
    const auto& careerHome=cityLayout().facility(Facility::Safehouse);
    require(rf::flatDistance(careerStart,newCareerSpawn().first)<.1f && !careerHome.parked(careerStart),
        "The new career did not spawn on the safehouse driveway");
    const auto restoredGrade=renderer_.settings().requested;
    require(restoredGrade.toneMapper==normalGrade.toneMapper && restoredGrade.depthOfField==normalGrade.depthOfField &&
        restoredGrade.motionBlur==normalGrade.motionBlur && restoredGrade.exposureCompensation==normalGrade.exposureCompensation,
        "Starting a career changed the video settings");
    const auto morning=weather_.sample();
    require(std::abs(morning.hours-(6.f+34.f/60.f))<.001f && morning.seconds==0.,
        "The new career did not begin at 06:34");
    render(1.f/60.f,{},false);
    renderer_.validateFrame();
    {
        const auto initial=career_;
        const auto& sites=cityLayout().garages();
        const auto atBranch=[&](WorkshopBranch branch) -> const GarageSite& {
            const auto found=std::ranges::find_if(sites,[&](const GarageSite& garage) {
                return garage.workshopBranch()==branch;
            });
            require(found!=sites.end(),"Career workshop fixture missing");
            return *found;
        };
        enterGarage(atBranch(WorkshopBranch::Glasshouse));
        require(screen_==Screen::Race && !menu_.driveInGarage,"Level 1 entered a specialist site");
        enterGarage(atBranch(WorkshopBranch::VineFarm));
        require(screen_==Screen::Garage && menu_.driveInGarage,"A starter could not enter an independent garage");
        act({GarageModel});
        require(!menu_.carModelSelection() && menu_.model==career_.active(),"A workshop bypassed career ownership");
        act({GarageTuning});
        const auto brakes=unsigned(UpgradePart::Brakes);
        const unsigned cost=workshopPrice(careerStarterCar,UpgradePart::Brakes,UpgradeTier::Street);
        act({int(brakes),1,int(UpgradeTier::Racing)});
        require(career_.funds()==2000u && menu_.tune.parts[brakes]==UpgradeTier::Factory,
            "An independent shop fitted specialist hardware");
        act({int(brakes),1,int(UpgradeTier::Street)});
        require(career_.funds()==2000u-cost && menu_.tune.parts[brakes]==UpgradeTier::Street &&
            careerCarRating(careerStarterCar,menu_.tune).score>careerCarRating(careerStarterCar).score,
            "Fitting an affordable kit did not charge cash and raise the score");
        goBack();
        goBack();
        chooseCareerEvent(Venue::GlassportEndurance);
        require(screen_==Screen::Race && !routeAvailable(layout_.facilityWaypoint(atBranch(WorkshopBranch::Glasshouse))) &&
            routeAvailable(layout_.facilityWaypoint(atBranch(WorkshopBranch::VineFarm))),
            "The career exposed a locked race or a specialist garage at level 1");
        chooseCareerEvent();
        require(screen_==Screen::CareerEvent,"The starter has no unlocked events");
        for (unsigned index=0;index<venueCount;++index) {
            act({0,1});
            require(raceUnlocked(menu_.venue,careerCarRating(career_.active(),career_.car().tune).raceClass,career_.level()),
                "Career event browsing stopped on a locked race");
        }
        goBack();
        career_=initial;
        std::cout<<"Career workshop grade, cash, score and numbered race gates verified\n";
    }
    if (playableCars.size()>1u) {
        const auto& home=cityLayout().facility(Facility::Safehouse);
        const auto initialCareer=career_;
        const auto secondCar=playableCars.front()==careerStarterCar?playableCars[1]:playableCars.front();
        for (unsigned win=0;win<512 && career_.funds()<carPrice(secondCar);++win)
            career_.finish(Venue::Westbank,{PerformanceClass::Street,DriverSkill::Rookie},0);
        require(career_.purchase(secondCar),"Could not prepare a second career safehouse car");
        career_.car().tune.power=1u;
        career_.car().body.installed.paint=2u;
        career_.select(careerStarterCar);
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
            persisted && persisted->active()==secondCar && persisted->owned(careerStarterCar) &&
            persisted->character()==character && persisted->experience()==career_.experience() &&
            std::abs(persisted->owned(careerStarterCar)->wear.body-.26f)<1e-5f,
            "The safehouse did not persist the parked car or restore the cars' saved configurations");
        auto& pendingService=race_->racers.front().vehicle;
        pendingService.damage.engine=1.f;
        pendingService.damage.tires[1]=.7f;
        const auto balance=career_.funds();
        const auto count=race_->racers.front().recoveries;
        Input reset;
        reset.recover=true;
        tick(0.f,reset);
        require(screen_==Screen::Race && pendingService.disabled() && pendingService.damage.tires[1]==.7f &&
            race_->racers.front().recoveries==count+1,"R serviced a Career car or opened the tow menu");
        Input requestService;
        requestService.service=true;
        tick(0.f,requestService);
        require(screen_==Screen::Repair && !towPending_ && !activeRepair_ && pendingService.disabled() &&
            career_.funds()==balance && race_->racers.front().recoveries==count+2,
            "O did not reset before offering a paid roadside service");
        act({0});
        require(!pendingService.disabled() && pendingService.damage.tires[1]<.7f,
            "Confirmed roadside service did not repair the active Career car");
        act({2});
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
