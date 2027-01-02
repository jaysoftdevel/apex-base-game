#include "game.hpp"
#include "display.hpp"
#include "body_catalog.hpp"
#include "body_pack.hpp"
#include "load_progress.hpp"
#include "performance_trace.hpp"

#include "loading_screen.hpp"
#include <frontier/jobs.hpp>
#include <iostream>
#include <jsd/filesystem.hpp>
#include <jsd/project.hpp>
#include <sstream>

namespace relay::app {

namespace {
float frameDelta(double seconds) {
    return float(std::clamp(seconds,.0001,.125));
}
}

void Game::saveScreenshot() {
    const auto capture=[this]{return renderer_.captureRgba();};
    if (loadingScreen_) {
        loadingScreen_->screenshots().setFormat(menu_.screenshotFormat);
        loadingScreen_->screenshots().submit(capture);
    } else {
        // Headless verification reads the saved image immediately after this call.
        ScreenshotWriter writer(persistence_,menu_.screenshotFormat);
        writer.submit(capture);
        if (writer.finish()) screenshotToastTime_=2.4f;
    }
}
gfx::Camera Game::render(float dt,const Input& input,bool present,FramePhases* timing,bool streamCity,
                         DrivingFrames* frames) {
    const bool captureUi=input.screenshot && !input.lostFocus && !drivingView();
    screenshotToastTime_=std::max(0.f,screenshotToastTime_-dt);
    if (loadingScreen_ && loadingScreen_->screenshots().saved()) screenshotToastTime_=2.4f;
    const auto confirmCapture=[&] {
        // Never burn the previous confirmation into a new menu screenshot.
        if (!captureUi && screenshotToastTime_>0.f)
            ui_.screenshotToast(rf::clamp(screenshotToastTime_/.38f),drivingView());
    };
    const auto presentFrame=[&] {
        const auto began=timing?Clock::now():Clock::time_point{};
        platform_.present();
        if (timing) timing->presentMs+=std::chrono::duration<double,std::milli>(Clock::now()-began).count();
    };
    if (screen_==Screen::MusicCredits || screen_==Screen::CareerRoster || screen_==Screen::CareerProgress) {
        if (screen_==Screen::CareerRoster) ui_.prepareCareerPortraits();
        renderer_.beginUi({.021f,.031f,.039f,1.f});
        const auto choice=screen_==Screen::MusicCredits?ui_.musicCredits(input.ui,focus_):
            screen_==Screen::CareerRoster?ui_.careerRoster(input.ui,focus_):
            ui_.careerProgress(career_,input.ui,focus_);
        confirmCapture();
        renderer_.end();
        if (captureUi) saveScreenshot();
        if (present) presentFrame();
        if (choice.row>=0) act(choice);
        return {};
    }
    if (race_ && screen_==Screen::Race) {
        airTrafficTime_+=double(std::max(0.f,dt));
        race_->setAirTrafficClock(airTrafficTime_,airTrafficSeed_);
    }
    radioToastTime_=std::max(0.f,radioToastTime_-dt);
    if (screen_==Screen::Race && mapOpen_) {
        renderer_.beginUi({.014f,.024f,.045f,1.f});
        impacts_.clear();
        auto* directions=race_->freeDrive()?&navigation_:nullptr;
        const auto& vehicle=race_->racers.front().vehicle;
        const auto position=vehicle.state.position;
        ui_.setUnits(menu_.units);
        const auto heading=rf::transformVector(vehicle.pose(1.f),{0,0,1});
        const auto airTraffic=race_->airTraffic();
        const auto target=ui_.worldMap(layout_,position,heading,race_->freeDrive()?std::nullopt:std::optional(race_->track.venue()),
            directions,input.ui,mapFocus_,mapView_,scene_.cityArt(),careerCarRating(vehicle.model,activeTune_).raceClass,
            menu_.careerMode?&career_:nullptr,airTraffic.planes(),race_->weather().seconds,&records_,activeRules_?activeRules_->skill:menu_.difficulty);
        if (directions) {
            if (target.clear) directions->clear();
            else if (target.waypoint && !target.fastTravel && routeAvailable(*target.waypoint))
                directions->select(cityLayout(),position,*target.waypoint);
        }
        if (menu_.showFps) ui_.fps(frameRate_.fps(),false);
        confirmCapture();
        renderer_.end();
        if (captureUi) saveScreenshot();
        if (present) presentFrame();
        if (target.fastTravel) fastTravelTo(*target.fastTravel);
        return {};
    }
    ui_.setUnits(menu_.units);
    scene_.setViewport(platform_.width,platform_.height);
    if (menu_.careerMode) menu_.careerFunds=career_.funds();
    const bool course=race_ && (screen_==Screen::Race || screen_==Screen::Pause || screen_==Screen::Results ||
#ifndef NDEBUG
          screen_==Screen::DebugWeather ||
#endif
          ((screen_==Screen::Settings || screen_==Screen::Credits || screen_==Screen::Graphics || screen_==Screen::Audio || screen_==Screen::Controls) && subReturn_==Screen::Pause));
    const bool paintWorkshop=screen_==Screen::PaintShop;
    const bool inventory=screen_==Screen::Career;
    const bool repair=screen_==Screen::Repair;
    const bool dealer=screen_==Screen::Dealer;
    const bool safehouse=screen_==Screen::Safehouse;
    const bool garage=screen_==Screen::Garage || screen_==Screen::Tuning || paintWorkshop ||
        inventory || repair || dealer || safehouse;
    std::optional<WorkshopRoom> workshopRoom;
    if (paintWorkshop) workshopRoom=bodyCategory_?WorkshopRoom::Body:WorkshopRoom::Paint;
    else if (repair) workshopRoom=WorkshopRoom::Repair;
    const auto& progress=performanceParts();
    const auto& fitment=bodyPartsForCar();
    const unsigned workshopLevel=menu_.careerMode?career_.level():20u;
    const auto access=workshopAccess(menu_.driveInGarage?activeWorkshop_:nullptr,menu_.careerMode);
    const bool tuningShop=screen_==Screen::Tuning;
    const auto tuning=tuningShop?ui_.tuningInput(menu_,progress,input.ui,tuning_,input.orbit.dragging || input.orbit.panning,
        workshopLevel,access):TuningDisplay{};
    auto style=fitment.installed;
    BodyFocus inspection;
    if (paintWorkshop) {
        if (bodyPack_!=bodyPackAvailable(menu_.model)) openPaintShop(paintReturn_);
        const auto offer=body_shop::quote(fitment,bodyCategory_,paintSelection_,bodyPack_,bodyMaterial_);
        if (offer.valid) {
            inspection=bodyInspection(bodyView_,offer.proposed.installed);
            if (!compareBody_) style=offer.proposed.installed;
        }
    }
    const auto model=dealer?showroomCar():safehouse?safehouseCars_[safehouseSelection_]:menu_.model;
    const auto* owned=(dealer || safehouse) && menu_.careerMode?career_.owned(model):nullptr;
    const auto tune=(dealer || safehouse)?
        (owned?owned->tune:menu_.careerMode?Tune{}:garageTuning_[unsigned(model)]):menu_.tune;
    if (dealer || safehouse)
        style=owned?owned->body.installed:menu_.careerMode?BodyStyle{}:body_[unsigned(model)].installed;
    const Damage* workshopWear=nullptr;
    if (garage && !dealer) {
        if (race_ && (menu_.driveInGarage || repair) && race_->racers.front().vehicle.model==model)
            workshopWear=&race_->racers.front().vehicle.damage;
        else if (menu_.careerMode) {
            if (const auto* current=career_.owned(model)) workshopWear=&current->wear;
        } else if (const auto& saved=openCondition_[unsigned(model)]) workshopWear=&saved->wear;
    }
    const auto showTune=setupFor(carSpec(model),tune);
    const bool frontView=drivingView() && input.frontView;
    const bool hub=screen_==Screen::Title || inventory;
    const auto sceneBegan=timing?Clock::now():Clock::time_point{};
    const bool livePreview=loadingScreen_ && !course;
    if (livePreview) {
        std::span<const CarClass> order;
        if (!race_ && (screen_==Screen::Title || (screen_==Screen::Garage && menu_.carModelSelection())))
            order=carsByPerformance();
        const bool available=scene_.streamGarage(model,order,previewDirection_);
        previewWait_=available?0.f:previewWait_+dt;
    }
    const auto camera=course?scene_.race(*race_,effects_,view_,step_.alpha(),dt,
            canOrbit()?input.orbit:OrbitInput{},nullptr,frontView,
            race_->freeDrive()?&navigation_:nullptr,menu_.careerMode?std::optional(career_.character()):std::nullopt,
            false,screen_==Screen::Race && !input.lostFocus):
        scene_.garage(time_,hub,garage && !inventory,garage || hub?input.orbit:OrbitInput{},dt,style,showTune.rideOffset,model,
            dealer?std::optional(showroom_):std::nullopt,workshopRoom,garage && lightsOn_,workshopWear,
            repair?activeRepair_:menu_.driveInGarage?activeWorkshop_:nullptr,livePreview,inspection);
    if (timing) timing->sceneMs=std::chrono::duration<double,std::milli>(Clock::now()-sceneBegan).count();
    if (screen_==Screen::Race) {
        const bool cabin=course && view_==CameraView::Cockpit && !frontView && !input.orbit.dragging;
        audio_.setListener(camera.position,rf::cross(camera.direction,{0,1,0}),
            race_->racers.front().vehicle.state.velocity,cabin,false,dt);
    }
    if (drivingView() && input.screenshot && !input.lostFocus) {
        renderer_.render();
        saveScreenshot();
    }
    impacts_.clear();
    const auto* eventBoard=activeEvent_?records_.find(*activeEvent_):nullptr;
    Choice action;
    if (screen_==Screen::Race) {
        const auto* directions=race_->freeDrive()?&navigation_:nullptr;
        const auto& player=race_->racers.front().vehicle;
        ui_.setCompactDrivingHud(menu_.compactDrivingHud);
        ui_.driving(*race_,layout_,scene_.vehicleArt(player.model).fitment(),view_,frontView,menu_.tournamentRace,championship_.round+1,
            careerCarRating(player.model,activeTune_,player.bodyStyle),
            fuelNoticeTime_>0.f?std::string_view(fuelNotice_):resetNotice_>0.f?
                (waterReset_?"RETURNED TO STREET":"CAR RESET"):
                std::string_view{},directions,scene_.cityArt().mapBuildings,menu_.careerMode?&career_:nullptr,dt,eventBoard,step_.alpha());
        if (directions && !input.orbit.dragging) ui_.minimapPointer(*race_,input.ui,dt);
    }
    else if (screen_==Screen::Graphics) {
        renderer_.render();
        action=ui_.graphicsMenu(menu_,input.ui,focus_);
    } else if (tuningShop) {
        ui_.tuning(menu_,progress,tuning,input.ui,workshopLevel,access,fitment.installed);
        action=tuning.action;
    } else if (paintWorkshop) {
        action=ui_.paintShop(menu_,fitment,bodyCategory_,paintSelection_,input.ui,focus_,workshopLevel,access,bodyPack_,bodyView_,compareBody_,bodyMaterial_);
    } else if (inventory) {
        action=ui_.career(career_,menu_.status,input.ui,focus_);
    } else if (dealer) {
        action=ui_.dealer(cityLayout().facility(showroom_),model,tune,menu_.careerMode?&career_:nullptr,
            showroomSelection_,unsigned(showroomCars_.size()),menu_.status,input.ui,focus_,style);
    } else if (safehouse) {
        action=ui_.safehouse(model,tune,menu_.careerMode,model==activeModel_,owned && owned->disabled(),
            safehouseSelection_,unsigned(safehouseCars_.size()),menu_.status,input.ui,focus_,style);
    } else if (repair) {
        OwnedCar condition;
        if (menu_.careerMode) condition=career_.car();
        else condition.record(race_->racers.front().vehicle);
        action=ui_.repairs(menu_.model,condition,menu_.careerMode?&career_:nullptr,towPending_,
            activeRepair_?activeRepair_->label():std::string_view{"Roadside service"},
            menu_.status,input.ui,focus_);
    } else if (screen_==Screen::CareerEvent) {
        action=ui_.careerEvent(career_,layout_.track(menu_.venue),careerRules_,menu_.status,input.ui,focus_);
#ifndef NDEBUG
    } else if (screen_==Screen::DebugWeather) {
        action=ui_.debugWeatherMenu(weather_,input.ui,focus_);
#endif
    } else {
        const bool results=screen_==Screen::Results;
        action=ui_.menu(screen_,menu_,championship_,race_.get(),input.ui,focus_,
            results?eventBoard:nullptr,results && recordedFinish_?&*recordedFinish_:nullptr,
            results?std::string_view(recordsNotice_):std::string_view{},style,menu_.driveInGarage?activeWorkshop_:nullptr);
    }
    if (livePreview && previewWait_>.08f && (screen_==Screen::Garage || paintWorkshop || screen_==Screen::Title))
        ui_.previewPending(time_,screen_==Screen::Title);
    const bool driving=drivingView();
    if (driving || workshopRadio()) {
        drawRadio(driving,driving?race_->weather():weather_.sample());
        if (radioToastTime_>0.f)
            ui_.radioToast(radioToast_.station,radioToast_.track,rf::clamp(radioToastTime_/.38f),driving);
    }
    if (menu_.showFps) ui_.fps(frameRate_.fps(),screen_==Screen::Race);
    confirmCapture();
    const auto submitFrame=[&] {
        if (present && screen_==Screen::Race && !input.lostFocus && platform_.window && menu_.vsync &&
            renderer_.settings().effective.frameInterpolation && dt<.050f) {
            SDL_DisplayMode mode{};
            const int display=SDL_GetWindowDisplayIndex(platform_.window);
            if (display>=0 && SDL_GetCurrentDisplayMode(display,&mode)==0 && mode.refresh_rate>=90) {
                renderer_.render();
                if (renderer_.presentInterpolated(.5f)) {
                    presentFrame();
                    renderer_.presentLatest();
                    return;
                }
            }
        }
        renderer_.end();
    };
    // At this point the renderer owns the camera, scene and HUD commands.
    // No code in submitFrame reads gameplay data. Join before streaming can
    // publish new city data or any menu action can replace the active race.
    if (frames && driving && present && !input.screenshot && !input.lostFocus && action.row<0) {
        const auto next=frames->submit(renderer_.preparationJobs(),[this](double seconds,const Input& commands) {
            weather_.advance(seconds);
            race_->setWeather(weather_.sample());
            return advanceDriving(frameDelta(seconds),commands);
        },submitFrame);
        if (timing) {
            timing->nextSimulationMs=next.simulationMs;
            timing->simulationOverlapMs=next.overlapMs;
            timing->simulationJoinMs=next.joinMs;
        }
    } else submitFrame();
    if (captureUi) saveScreenshot();
    // Queue city uploads behind the finished image, before Present closes the command list.
    // Published scenery is only used by the next frame.
    if (streamCity && drivingView()) {
        const auto began=timing?Clock::now():Clock::time_point{};
        scene_.streamCity(dt);
        if (timing) timing->cityMs=std::chrono::duration<double,std::milli>(Clock::now()-began).count();
    }
    if (present) presentFrame();
    act(action);
    return camera;
}
void Game::drawRadio(bool driving,const WeatherFrame& weather) {
    // The station stays in its own HUD slot even before a track decodes or
    // when the audio device or playlist is missing. Only power-off uses the date.
    RadioInfo playing;
    if (menu_.radioOn) {
        if (!menu_.audio.radio) playing={"Radio","Volume at zero"};
        else if (!menu_.audioAvailable) playing={"Radio","No audio device"};
        else {
            playing=audio_.radioNowPlaying();
            if (playing.station.empty()) playing=audio_.radioInfo();
            if (playing.station.empty()) playing={"Radio","No stations available"};
        }
    }
    const bool muted=menu_.radioMuted && menu_.radioAvailable && menu_.audio.radio>0u && menu_.radioOn;
    ui_.radioDisplay(playing.station,playing.track,muted,driving,weather);
}

void Game::updateMusic(const Input& input,MusicMode mode) {
    const bool benchmark=mode!=MusicMode::Game;
    const bool radioAvailable=menu_.audio.radio>0u;
    const bool radioCommand=radioAvailable && (benchmark || drivingView() || workshopRadio()) && !input.lostFocus &&
        (input.radioToggle || input.radioNext || input.radioStation || input.radioMute);
    if (radioCommand) {
        auto selected=input.radioStation?audio_.nextRadioStation():
            input.radioNext?audio_.nextRadioTrack():audio_.radioInfo();
        if (selected.station.empty()) {
            selected.station="Radio unavailable";
        } else {
            if (input.radioToggle) menu_.radioOn=!menu_.radioOn;
            if (input.radioMute) menu_.radioMuted=!menu_.radioMuted;
            if (!benchmark && (input.radioToggle || input.radioMute)) savePrefs();
            if (!menu_.radioOn) {
                if (input.radioToggle) selected={"Radio off",{}};
                else selected.station+=" (off)";
            }
        }
        if (!benchmark && (input.radioToggle || input.radioNext || input.radioStation)) {
            radioToast_=std::move(selected);
            radioToastTime_=2.8f;
        }
    }
    const auto frontEnd=screen_==Screen::Title || screen_==Screen::MusicCredits || screen_==Screen::CareerRoster ||
        screen_==Screen::Difficulty || screen_==Screen::Tournament ||
        (!race_ && (screen_==Screen::Settings || screen_==Screen::Credits || screen_==Screen::Graphics ||
                    screen_==Screen::Audio || screen_==Screen::Controls));
    // The benchmark runs its own loop while screen_ may still be Title.
    const bool listen=mode==MusicMode::Benchmark ||
        (!benchmark && (screen_==Screen::Race || workshopRadio()));
    const auto program=listen && menu_.radioOn && menu_.radioAvailable && radioAvailable?MusicProgram::Radio:
        !benchmark && frontEnd?MusicProgram::Menu:MusicProgram::Off;
    const float musicGain=audioGain(program==MusicProgram::Radio?menu_.audio.radio:menu_.audio.game);
    audio_.setMusic(program,musicGain,program==MusicProgram::Radio && menu_.radioMuted);
}
bool Game::frame(double seconds,const Input& input,DrivingFrames* frames) try {
    checkCareerAutosave();
    if (input.quit || quit_) {
        saveSession(false);
        if (menu_.careerMode) { recordCareerCar(); saveCareer(); }
        savePrefs();
        return false;
    }
    if (input.fps) toggleFps();
    using Milliseconds=std::chrono::duration<double,std::milli>;
    const bool drivingAtStart=drivingView();
    const bool measure=performanceTrace_ && drivingAtStart;
    FramePhases timing;
    const auto began=drivingAtStart?Clock::now():Clock::time_point{};
    std::optional<FrameMeasurement> measurement;
    if (measure) measurement.emplace(timing);
    const float dt=frameDelta(seconds);
    const bool focusPause=input.lostFocus && screen_==Screen::Race;
    const bool back=input.ui.back || focusPause;
    // Resolve against the icons the driver actually saw, before the next
    // physics tick moves the map. Opening the card never teleports on click.
    const auto clickedPin=!back && !input.map && drivingView() && race_ && input.ui.click?
        ui_.minimapPin(*race_,input.ui.x,input.ui.y):std::optional<Waypoint>{};
    const bool openPin=clickedPin && routeAvailable(*clickedPin);
    if (openPin) {
        navigation_.select(cityLayout(),race_->racers.front().vehicle.state.position,*clickedPin);
        mapView_.category=mapView_.area=0;
        mapView_.ready=true;
        mapView_.center=clickedPin->position;
        mapView_.zoom=std::max(mapView_.zoom,4.f);
    }
    const bool toggleMap=openPin || (!back && input.map && screen_==Screen::Race && race_);
    if (toggleMap) setMap(!mapOpen_);
    if (focusPause) {
        setMap(false);
        show(Screen::Pause);
    } else if (back) goBack();
    if (input.displayChanged) menu_.fullscreen=fullscreen(platform_);
    time_+=dt;
    const auto beforeTick=screen_;
    const bool resultsDrive=screen_==Screen::Results && race_ && race_->racers.front().progress.finish>0.f;
    if (!back && !toggleMap && !mapOpen_ && race_ && (screen_==Screen::Race || resultsDrive)) {
        const auto* prepared=frames?frames->prepared():nullptr;
        if (!prepared) {
            weather_.advance(seconds);
            race_->setWeather(weather_.sample());
        }
        if (resultsDrive) tickResults(dt);
        else tick(dt,input,prepared);
    }
    updateMusic(input);
    platform_.dimensions();
    if (platform_.width>0 && platform_.height>0) {
        const bool screenshot=input.screenshot && !input.lostFocus;
        if (menu_.showFps) frameRate_.sample(seconds);
        const bool canStream=drivingView();
        const float speed=measure && canStream?race_->racers.front().vehicle.speed:0.f;
        const bool watch=drivingAtStart && canStream && !screenshot && !input.lostFocus;
        const auto renderBegan=drivingAtStart?Clock::now():Clock::time_point{};
        auto* phases=(measure || watch)?&timing:nullptr;
        if (back || toggleMap || beforeTick!=screen_) {
            Input transition;
            transition.screenshot=screenshot;
            render(dt,transition,true,phases,canStream);
        } else render(dt,input,true,phases,canStream,frames);
        preloadMenuCity();
        if (canStream && drivingView()) {
            if (measure) {
                const auto end=Clock::now();
                measurement->finish();
                timing.frameMs=Milliseconds(end-began).count();
                timing.simulationMs=Milliseconds(renderBegan-began).count();
                timing.renderMs=std::max(0.,Milliseconds(end-renderBegan).count()-timing.cityMs);
                performanceTrace_->record(timing,renderer_.statistics(),speed,menu_.vsync);
            }
            const auto beforeScale=watch?Clock::now():Clock::time_point{};
            updateDrivingScale(seconds*1000.);
            // Time normal gameplay without turning on GPU query collection
            // or writing a continuous trace. Include the frame pipeline join.
            if (watch) {
                const auto end=Clock::now();
                const auto elapsed=Milliseconds(end-began).count();
                static thread_local Clock::time_point lastReport{};
                if (elapsed>=250. && (lastReport==Clock::time_point{} ||
                                      end-lastReport>=std::chrono::seconds(3))) {
                    lastReport=end;
                    const auto& stats=renderer_.statistics();
                    const auto renderMs=Milliseconds(beforeScale-renderBegan).count();
                    std::ostringstream line;
                    line<<"[Apex slow frame] "<<stats.renderWidth<<'x'<<stats.renderHeight
                        <<" total_ms="<<elapsed<<" update_ms="<<Milliseconds(renderBegan-began).count()
                        <<" scene_ms="<<timing.sceneMs<<" city_ms="<<timing.cityMs
                        <<" join_ms="<<timing.simulationJoinMs<<" present_ms="<<timing.presentMs
                        <<" other_render_ms="<<std::max(0.,renderMs-timing.sceneMs-timing.cityMs-
                            timing.simulationJoinMs-timing.presentMs)
                        <<" scale_ms="<<Milliseconds(end-beforeScale).count()
                        <<" pending_meshes="<<stats.pendingStreamedMeshes
                        <<" upload_KiB="<<((stats.meshUploadBytes+stats.mipUploadBytes)>>10)
                        <<" vram_MiB="<<(stats.gpuMemoryUsageBytes>>20)<<'/'<<(stats.gpuMemoryBudgetBytes>>20);
                    std::clog<<line.str()<<'\n';
                }
            }
        }
    } else {
        frameRate_.reset();
    }
    if (quit_) {
        if (menu_.careerMode) { recordCareerCar(); saveCareer(); }
        savePrefs();
    }
    return !quit_;
} catch (const LoadingAborted& loading) {
    cancelLoading(loading.message);
    return true;
}

} // namespace relay::app
