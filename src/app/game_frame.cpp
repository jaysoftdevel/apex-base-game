#include "game.hpp"
#include "display.hpp"
#include "load_progress.hpp"
#include "performance_trace.hpp"
#include "scene/career_intro.hpp"

#include <iomanip>
#include <iostream>
#include <jsd/filesystem.hpp>
#include <jsd/project.hpp>
#include <sstream>

namespace relay::app {

void Game::saveScreenshot() {
    try {
        if (persistence_.empty())
            throw std::runtime_error("The game profile directory is unavailable");
        using namespace std::chrono;
        const auto now=floor<milliseconds>(system_clock::now());
        const auto day=floor<days>(now);
        const year_month_day date{day};
        const hh_mm_ss time{now-day};
        std::ostringstream name;
        name.imbue(std::locale::classic());
        name<<"ApexRelay-"<<std::setfill('0')<<std::setw(4)<<int(date.year())
            <<std::setw(2)<<unsigned(date.month())<<std::setw(2)<<unsigned(date.day())<<'-'
            <<std::setw(2)<<time.hours().count()<<std::setw(2)<<time.minutes().count()<<std::setw(2)
            <<time.seconds().count()<<'-'<<std::setw(3)<<time.subseconds().count()<<'Z';
        const auto stem=name.str();
        const auto directory=persistence_/"screenshots";
        auto file=directory/(stem+".png");
        for (unsigned suffix=1;std::filesystem::exists(file);++suffix)
            file=directory/(stem+"-"+std::to_string(suffix)+".png");
        auto frame=renderer_.captureRgba();
        for (std::size_t i=3;i<frame.rgba.size();i+=4)
            frame.rgba[i]=255;
        jsd::project::writePng({frame.width,frame.height,4,std::move(frame.rgba)},file);
        screenshotToastTime_=2.4f;
        std::clog<<"Apex Relay screenshot saved to "<<jsd::path_utf8(file)<<'\n';
    } catch (const std::exception& error) {
        std::cerr<<"Apex Relay screenshot failed: "<<error.what()<<'\n';
    }
}
gfx::Camera Game::render(float dt,const Input& input,bool present,FramePhases* timing,bool streamCity) {
    const auto presentFrame=[&] {
        const auto began=timing?Clock::now():Clock::time_point{};
        platform_.present();
        if (timing) timing->presentMs+=std::chrono::duration<double,std::milli>(Clock::now()-began).count();
    };
    const bool showCareerStatus=menu_.careerMode && careerSaveReady_ && !benchmark_ && !benchmarkSuite_ &&
        screen_!=Screen::Title && screen_!=Screen::Difficulty && screen_!=Screen::CareerRoster && screen_!=Screen::CareerIntro;
    ui_.setCareerStatusVisible(showCareerStatus);
    const auto drawCareerStatus=[&] {
        if (!showCareerStatus) return;
        const auto model=career_.active();
        const auto& owned=career_.car();
        const auto* live=race_ && race_->racers.front().vehicle.model==model?&race_->racers.front().vehicle:nullptr;
        const bool onTrack=live && (screen_==Screen::Race || screen_==Screen::Pause || screen_==Screen::Results);
        const auto rating=careerCarRating(model,onTrack?activeTune_:owned.tune,
            onTrack?live->bodyStyle:owned.body.installed);
        const auto& damage=live && screen_!=Screen::Results?live->damage:owned.wear;
        ui_.careerStatus(career_,rating,1.f-damage.body);
    };
    if (screen_==Screen::CareerIntro) {
        const float aspect=float(platform_.width)/float(std::max(1,platform_.height));
        careerIntro_->draw(careerIntroSeconds_,dt,aspect);
        ui_.careerIntroCaption(*pendingCareerCharacter_,careerIntroSeconds_);
        renderer_.end();
        if (present) presentFrame();
        return {};
    }
    if (screen_==Screen::CareerRoster || screen_==Screen::CareerProgress) {
        if (screen_==Screen::CareerRoster) ui_.prepareCareerPortraits();
        renderer_.beginUi({.021f,.031f,.039f,1.f});
        const auto choice=screen_==Screen::CareerRoster?ui_.careerRoster(input.ui,focus_):
            ui_.careerProgress(career_,input.ui,focus_);
        drawCareerStatus();
        renderer_.end();
        if (present) presentFrame();
        if (choice.row>=0) act(choice);
        return {};
    }
    screenshotToastTime_=std::max(0.f,screenshotToastTime_-dt);
    radioToastTime_=std::max(0.f,radioToastTime_-dt);
    if (screen_==Screen::Race && mapOpen_) {
        renderer_.beginUi({.014f,.024f,.045f,1.f});
        impacts_.clear();
        auto* directions=race_->freeDrive()?&navigation_:nullptr;
        const auto& vehicle=race_->racers.front().vehicle;
        const auto position=vehicle.state.position;
        ui_.setUnits(menu_.units);
        const auto heading=rf::transformVector(vehicle.pose(1.f),{0,0,1});
        const auto target=ui_.worldMap(layout_,position,heading,race_->freeDrive()?std::nullopt:std::optional(race_->track.venue()),
            directions,input.ui,mapFocus_,mapView_,scene_.cityArt(),careerCarRating(vehicle.model,activeTune_).raceClass,
            menu_.careerMode?&career_:nullptr);
        if (directions) {
            if (target.clear) directions->clear();
            else if (target.waypoint && !target.fastTravel && routeAvailable(*target.waypoint))
                directions->select(cityLayout(),position,*target.waypoint);
        }
        if (menu_.showFps) ui_.fps(frameRate_.fps(),true);
        drawCareerStatus();
        renderer_.end();
        if (present) presentFrame();
        if (target.fastTravel) fastTravelToEvent(*target.fastTravel);
        return {};
    }
    ui_.setUnits(menu_.units);
    scene_.setAspect(float(platform_.width)/float(std::max(1,platform_.height)));
    if (menu_.careerMode) menu_.careerFunds=career_.funds();
    const bool course=race_ && (screen_==Screen::Race || screen_==Screen::Pause || screen_==Screen::Results ||
#ifndef NDEBUG
          screen_==Screen::DebugWeather ||
#endif
          ((screen_==Screen::Settings || screen_==Screen::Graphics || screen_==Screen::Audio || screen_==Screen::Controls) && subReturn_==Screen::Pause));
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
    if (paintWorkshop) {
        if (bodyCategory_) style.options[unsigned(bodyKitParts[bodyCategory_-1u])]=static_cast<unsigned char>(paintSelection_);
        else style.paint=static_cast<unsigned char>(paintSelection_);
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
    const bool title=screen_==Screen::Title;
    const auto sceneBegan=timing?Clock::now():Clock::time_point{};
    const auto camera=course?scene_.race(*race_,effects_,view_,step_.alpha(),dt,
            canOrbit()?input.orbit:OrbitInput{},nullptr,frontView,
            race_->freeDrive()?&navigation_:nullptr,menu_.careerMode?std::optional(career_.character()):std::nullopt):
        scene_.garage(time_,title,garage,garage || title?input.orbit:OrbitInput{},dt,style,showTune.rideOffset,model,
            dealer?std::optional(showroom_):std::nullopt,workshopRoom,garage && lightsOn_,workshopWear,
            repair?activeRepair_:menu_.driveInGarage?activeWorkshop_:nullptr);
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
        ui_.driving(*race_,layout_,view_,frontView,menu_.tournamentRace,championship_.round+1,careerCarRating(player.model,activeTune_).raceClass,
            fuelNoticeTime_>0.f?std::string_view(fuelNotice_):resetNotice_>0.f?
                (waterReset_?"RETURNED TO STREET":race_->freeDrive()&&!menu_.careerMode?"CAR SERVICED":"CAR RESET"):
                std::string_view{},directions,scene_.cityArt().mapBuildings,menu_.careerMode?&career_:nullptr,dt,eventBoard,step_.alpha());
        if (screenshotToastTime_>0.f && drivingView())
            ui_.screenshotToast(rf::clamp(screenshotToastTime_/.38f));
    }
    else if (screen_==Screen::Graphics) {
        renderer_.render();
        action=ui_.graphicsMenu(menu_,input.ui,focus_);
    } else if (tuningShop) {
        ui_.tuning(menu_,progress,tuning,input.ui,workshopLevel,access,fitment.installed);
        action=tuning.action;
    } else if (paintWorkshop) {
        action=ui_.paintShop(menu_,fitment,bodyCategory_,paintSelection_,input.ui,focus_,workshopLevel,access);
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
        action=ui_.repairs(menu_.model,condition,menu_.careerMode?&career_:nullptr,towPending_,activeRepair_->label(),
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
    const bool driving=drivingView();
    if (driving || workshopRadio()) {
        const auto playing=menu_.radioAvailable && menu_.radioOn && menu_.audio.radio>0?
            audio_.radioNowPlaying():RadioInfo{};
        const auto weather=driving?race_->weather():weather_.sample();
        ui_.radioDisplay(playing.station,playing.track,menu_.radioMuted,driving,weather);
        if (radioToastTime_>0.f)
            ui_.radioToast(radioToast_.station,radioToast_.track,rf::clamp(radioToastTime_/.38f));
    }
    if (menu_.showFps) ui_.fps(frameRate_.fps(),screen_==Screen::Race);
    drawCareerStatus();
    bool interpolated=false;
    if (present && screen_==Screen::Race && !input.lostFocus && platform_.window && menu_.vsync &&
        renderer_.settings().effective.frameInterpolation && dt<.050f) {
        SDL_DisplayMode mode{};
        const int display=SDL_GetWindowDisplayIndex(platform_.window);
        if (display>=0 && SDL_GetCurrentDisplayMode(display,&mode)==0 && mode.refresh_rate>=90) {
            renderer_.render();
            interpolated=renderer_.presentInterpolated(.5f);
            if (interpolated) {
                presentFrame();
                renderer_.presentLatest();
            }
        }
    }
    if (!interpolated) renderer_.end();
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
void Game::updateMusic(const Input& input) {
    const bool radioAvailable=menu_.audio.radio>0u;
    const bool radioCommand=radioAvailable && (drivingView() || workshopRadio()) && !input.lostFocus &&
        (input.radioToggle || input.radioNext || input.radioStation || input.radioMute);
    if (radioCommand) {
        auto selected=input.radioStation?audio_.nextRadioStation():
            input.radioNext?audio_.nextRadioTrack():audio_.radioInfo();
        if (selected.station.empty()) {
            selected.station="Radio unavailable";
        } else {
            if (input.radioToggle) menu_.radioOn=!menu_.radioOn;
            if (input.radioMute) menu_.radioMuted=!menu_.radioMuted;
            if (input.radioToggle || input.radioMute) savePrefs();
            if (!menu_.radioOn) {
                if (input.radioToggle) selected={"Radio off",{}};
                else selected.station+=" (off)";
            }
        }
        if (input.radioToggle || input.radioNext || input.radioStation) {
            radioToast_=std::move(selected);
            radioToastTime_=2.8f;
        }
    }
    const auto frontEnd=screen_==Screen::Title || screen_==Screen::CareerRoster || screen_==Screen::CareerIntro ||
        screen_==Screen::Difficulty || screen_==Screen::Tournament ||
        (!race_ && (screen_==Screen::Settings || screen_==Screen::Graphics ||
                    screen_==Screen::Audio || screen_==Screen::Controls));
    const auto program=benchmarkSuite_ || benchmark_?MusicProgram::Off:
        (screen_==Screen::Race || workshopRadio()) && menu_.radioOn && menu_.radioAvailable && radioAvailable?
            MusicProgram::Radio:
        frontEnd?MusicProgram::Menu:MusicProgram::Off;
    const float musicGain=audioGain(program==MusicProgram::Radio?menu_.audio.radio:menu_.audio.game);
    audio_.setMusic(program,screen_==Screen::CareerIntro?musicGain*.17f:musicGain,
        program==MusicProgram::Radio && menu_.radioMuted);
}
bool Game::frame(double seconds,const Input& input) try {
    if (input.quit || quit_) {
        if (screen_==Screen::CareerIntro) audio_.stopCareerOpening();
        if (benchmarkSuite_) finishBenchmarkSuite("Cancelled",false);
        saveSession(false);
        if (menu_.careerMode) { recordCareerCar(); saveCareer(); }
        savePrefs();
        return false;
    }
    if (input.fps) toggleFps();
    using Milliseconds=std::chrono::duration<double,std::milli>;
    const bool measure=performanceTrace_ && drivingView();
    FramePhases timing;
    const auto began=measure?Clock::now():Clock::time_point{};
    std::optional<FrameMeasurement> measurement;
    if (measure) measurement.emplace(timing);
    const float dt=float(std::clamp(seconds,.0001,.125));
    if (screen_==Screen::CareerIntro) {
        if (input.ui.accept || input.ui.back || careerIntroSeconds_>=career_intro::durationSeconds) {
            finishCareerIntro();
            return true;
        }
        updateMusic({});
        platform_.dimensions();
        constexpr unsigned keyboardFocus=0x200u; // SDL_WINDOW_INPUT_FOCUS
        const bool focused=!input.lostFocus && (!platform_.window || (SDL_GetWindowFlags(platform_.window)&keyboardFocus)!=0);
        if (focused && platform_.width>0 && platform_.height>0) {
            audio_.careerOpening(careerIntroSeconds_,audioGain(menu_.audio.game));
            render(dt,{});
            careerIntroSeconds_+=float(std::clamp(seconds,0.,.20));
            preloadMenuCity();
        } else audio_.stopCareerOpening();
        return true;
    }
    const bool focusPause=input.lostFocus && screen_==Screen::Race;
    const bool back=input.ui.back || focusPause || (input.lostFocus && screen_==Screen::GraphicsTest);
    const bool toggleMap=!back && input.map && screen_==Screen::Race && race_;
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
        weather_.advance(seconds);
        race_->setWeather(weather_.sample());
        if (resultsDrive) tickResults(dt);
        else tick(dt,input);
    }
    updateMusic(input);
    platform_.dimensions();
    if (platform_.width>0 && platform_.height>0) {
        if (benchmarkSuite_) renderBenchmarkPass();
        else if (screen_==Screen::GraphicsTest) renderBenchmark();
        else {
            if (menu_.showFps) frameRate_.sample(seconds);
            const bool canStream=drivingView();
            const auto renderBegan=measure?Clock::now():Clock::time_point{};
            render(dt,back || toggleMap || beforeTick!=screen_?Input{}:input,true,measure?&timing:nullptr,canStream);
            preloadMenuCity();
            if (canStream && drivingView()) {
                if (measure) {
                    const auto end=Clock::now();
                    measurement->finish();
                    timing.frameMs=Milliseconds(end-began).count();
                    timing.simulationMs=Milliseconds(renderBegan-began).count();
                    timing.renderMs=std::max(0.,Milliseconds(end-renderBegan).count()-timing.cityMs);
                    performanceTrace_->record(timing,renderer_.statistics(),race_->racers.front().vehicle.speed,menu_.vsync);
                }
                updateTemporalScale();
            }
        }
    } else {
        if (benchmarkSuite_) finishBenchmarkSuite("Display unavailable",false);
        else if (screen_==Screen::GraphicsTest) endBenchmark(true);
        frameRate_.reset();
    }
    if (quit_) {
        if (menu_.careerMode) { recordCareerCar(); saveCareer(); }
        savePrefs();
    }
    return !quit_;
} catch (const LoadingAborted&) {
    cancelLoading();
    return true;
}

} // namespace relay::app
