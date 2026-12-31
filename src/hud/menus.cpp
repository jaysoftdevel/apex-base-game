#include "hud_detail.hpp"
#include "map_symbols.hpp"
#include "career_workshops.hpp"

#include <algorithm>
#include <array>
#include <cstdio>
#include <numeric>

namespace relay {

using namespace hud_detail;

namespace {
const std::array<std::string,3> power{"Factory", "Sport", "Race"};
const std::array<std::string,3> aero{"Low drag", "Balanced", "High downforce"};
const std::array<std::string,3> economy{"Sprint", "Endurance", "Economy"};
}

void Interface::recordSummary(Rect box,const EventLeaderboard* records,const RecordedRun* result) {
    panel(box,ink,lime);
    const float x=box.x+17.f,y=box.y+13.f,rightEdge=box.x+box.w-17.f;
    label("EVENT RECORDS",x,y,13,lime,Mono);
    if (result) {
        const auto note=result->bestTime?"NEW RACE RECORD":result->bestLap?"NEW LAP RECORD":"";
        right(note,rightEdge,y,12,lime,Mono);
    }
    if (!records || records->runs.empty()) {
        label("No recorded finishes",x,y+38.f,17,muted);
        return;
    }
    label("FASTEST LAP  "+recordTime(records->bestLap),x,y+24.f,12,muted,Mono);
    if (result) right(result->rank?"LOCAL RANK "+std::to_string(result->rank):
        "OUTSIDE TOP "+std::to_string(eventRankingSize),rightEdge,y+24.f,12,muted,Mono);
    renderer_.rect(x,y+44.f,rightEdge-x,1.f,rule);
    for (std::size_t i=0;i<std::min<std::size_t>(3,records->runs.size());++i) {
        const auto& run=records->runs[i];
        const float at=y+50.f+float(i)*23.f;
        const auto color=i==0?lime:white;
        mono(std::to_string(i+1),x,at,14,color);
        label(carSpec(run.car).name,x+31.f,at-1.f,15,white);
        right(recordTime(run.time),rightEdge,at,14,color,Mono);
    }
}

void Interface::map(const Track& track,Rect r,Color color,const Race* race) {
    const auto bounds=track.bounds();
    const float width=bounds.hi.x-bounds.lo.x,height=bounds.hi.z-bounds.lo.z;
    const float scale=std::min((r.w-16.f)/std::max(1.f,width),(r.h-16.f)/std::max(1.f,height));
    const float x=r.x+r.w*.5f,z=r.y+r.h*.5f;
    const auto pixel=[&](V3 p){ return V3{x+(p.x-(bounds.hi.x+bounds.lo.x)*.5f)*scale,0,z-(p.z-(bounds.hi.z+bounds.lo.z)*.5f)*scale}; };
    const int steps=r.w>300?240:162;
    for (int pass=0;pass<2;++pass) {
        V3 before=pixel(track.at(0).position);
        for (int i=1;i<=steps;++i) {
            const V3 after=pixel(track.at(track.length()*float(i)/float(steps)).position);
            renderer_.line(before.x,before.z,after.x,after.z,pass==0?Color{.030f,.040f,.049f,1}:color,pass==0?6.0f:2.55f);
            before=after;
        }
    }
    const auto s=pixel(track.at(0.f).position);
    renderer_.rect(s.x-3,s.z-3,6,6,{.97f,.98f,.97f,1});
    if (race) {
        for (unsigned id=1;id<race->racers.size();++id) {
            if (!race->racers[id].progress.done()) {
                const auto p=pixel(race->racers[id].vehicle.state.position);
                renderer_.rect(p.x-2.f,p.z-2.f,4,4,{.96f,.97f,.95f,.89f});
            }
        }
        const auto p=pixel(race->racers[0].vehicle.state.position);
        const float u=rf::clamp(p.x,r.x+4.f,r.x+r.w-4.f),v=rf::clamp(p.z,r.y+4.f,r.y+r.h-4.f);
        renderer_.rect(u-3.5f,v-3.5f,7,7,lime);
    }
}
void Interface::standings(const Championship& series,float x,float y,float w) {
    if (!series.active) {
        panel({x,y,w,152},ink,lime);
        label("SERIES PROGRESS",x+22,y+15,22,white,Display);
        label(std::to_string(series.round)+" / "+std::to_string(roundCount)+" ROUNDS COMPLETED",x+23,y+55,13,white,Mono);
        right(std::to_string(series.entries[0].points)+" PTS",x+w-22,y+52,19,lime,Mono);
        for (unsigned i=0;i<roundCount;++i) {
            const float cell=(w-49.f)/float(roundCount);
            const auto color=i<series.round?lime:rule;
            renderer_.roundedRect(x+23.f+float(i)*cell,y+103.f,cell-5.f,5.f,2.5f,color);
        }
        return;
    }
    const auto order=series.standings();
    panel({x,y,w,362},ink,lime);
    label("STANDINGS",x+23,y+15,23,white,Display);
    right("PTS",x+w-21,y+20,13,lime,Mono);
    right("WINS",x+w-101,y+20,13,faint,Mono);
    for (unsigned row=0;row<fieldSize;++row) {
        const auto id=order[row];
        const auto& entry=series.entries[id];
        const float at=y+53.f+float(row)*36.7f;
        if (id==0) renderer_.rect(x+9,at-2,w-18,34,{.20f,.30f,.13f,.61f});
        renderer_.rect(x+17,at+32,w-34,1,{rule.r,rule.g,rule.b,.34f});
        renderer_.rect(x+52,at+9,4,12,series.entrant(id).color);
        mono(std::to_string(row+1),x+23,at+3,14,id==0?lime:muted);
        label(series.entrant(id).name,x+64,at+2,15,id==0?lime:white,Mono);
        right(std::to_string(entry.wins),x+w-103,at+3,14,muted,Mono);
        right(std::to_string(entry.points),x+w-22,at+0,18,id==0?lime:white,Mono);
    }
}

#ifndef NDEBUG
Choice Interface::debugWeatherMenu(const WorldWeather& weather,const UiInput& input,int& focus) {
    renderer_.rect(0,0,1280,720,{.015f,.021f,.029f,.26f});
    panel({43,76,520,260},ink,lime);
    label("World conditions",63,117,43,white,Display);
    const auto condition=weather.weatherOverride();
    const std::array<Button,3> rows{{
        {"Time of day",std::string(debugTimeName(weather.debugTime())),true},
        {"Weather",condition?std::string(weatherName(*condition)):"Automatic",true},
        {"Back",""}
    }};
    footer("UP / DOWN  SELECT      LEFT / RIGHT  ADJUST      ESC  BACK");
    return buttons(rows,{63,191,480,34},39.f,input,focus);
}
#endif

Choice Interface::pauseWeather(const WeatherFrame& frame,const UiInput& input,int& focus) {
    constexpr float left=884.f,width=353.f,x=left+20.f,w=width-40.f;
    constexpr float first=219.f,pitch=51.f,h=46.f;
    const int active=frame.secondsUntilChange<0.f?1+int(frame.kind):0;
    const bool daylight=frame.hours>=6.f && frame.hours<18.f;
    const auto rowY=[](int i) { return first+pitch*float(i); };
    bool click=false;
    // Keep the action list and its existing shortcuts independent from this
    // radio group. Hover and navigation move focus without changing weather.
    if (focus>=PauseWeatherFirst) {
        if (input.tab || input.adjust<0) focus=0;
        else if (input.navigate)
            focus=PauseWeatherFirst+(focus-PauseWeatherFirst+input.navigate+PauseWeatherCount)%PauseWeatherCount;
    } else if (input.tab || (input.adjust>0 && focus!=PauseTraffic)) {
        focus=PauseWeatherFirst+active;
    }
    if (input.moved || input.click) {
        for (int i=0;i<PauseWeatherCount;++i) {
            if (!pointsAt(input,x,rowY(i),w,h)) continue;
            focus=PauseWeatherFirst+i;
            click=input.click;
            break;
        }
    }
    panel({left,76,width,579},ink,lime);
    label("WORLD CONDITIONS",x,122,14,lime,Mono);
    label("Weather",x-3.f,154,47,white,Display);
    right(active?"MANUAL":"LIVE",x+w,180,13,lime,Mono);
    for (int i=0;i<PauseWeatherCount;++i) {
        const float y=rowY(i),center=y+h*.5f;
        const bool current=i==active,focused=focus==PauseWeatherFirst+i;
        const auto color=current?lime:focused?white:muted;
        const auto name=i?weatherName(Weather(i-1)):std::string_view{"Automatic"};
        renderer_.roundedRect(x,y,w,h,6.f,focused?Color{.132f,.179f,.101f,.98f}:slate);
        if (focused) renderer_.roundedRect(x+4.f,y+8.f,3.f,h-16.f,1.5f,lime);
        renderer_.arc(x+26.f,center,8.f,0.f,2.f*rf::pi,1.75f,color,color);
        if (current) disk(renderer_,x+26.f,center,4.6f,lime);
        label(name,x+48.f,center-12.f,19.f,current || focused?white:muted);
        if (i) weatherIcon(renderer_,Weather(i-1),daylight,x+w-24.f,center,color);
        else if (!active) right(upper(weatherName(frame.kind)),x+w-15.f,center-8.f,12.f,lime,Mono);
    }
    // Report the film used by the tires instead of inferring it from the sky.
    const float wet=rf::clamp(frame.wetness);
    const bool drying=frame.rain==0.f && wet>.01f;
    label("ROAD WETNESS",x,550,13,muted,Mono);
    right(std::to_string(int(std::lround(100.f*wet)))+"%",x+w,550,13,white,Mono);
    renderer_.roundedRect(x,580,w,4,2,rule);
    if (wet>0.f) renderer_.roundedRect(x,580,w*wet,4,2,{.37f,.8f,.98f,1});
    label(drying?"Roads dry gradually after rain.":active?"Select Automatic to resume the forecast.":
        "Weather changes as you drive.",x,605,15,muted);
    if (focus>=PauseWeatherFirst && (click || input.accept)) return {focus};
    return {};
}

Choice Interface::menu(Screen screen,const MenuState& m,const Championship& series,const Race* race,
                       const UiInput& input,int& focus,const EventLeaderboard* records,const RecordedRun* result,
                       std::string_view recordsStatus,const BodyStyle& look,const GarageSite* site) {
    if (screen==Screen::Title) return titleMenu(m,input,focus);
    const auto& spec=carSpec(m.model);
    std::vector<Button> rows;
    const bool modelSelector=screen==Screen::Garage && m.carModelSelection();
    Rect list{43,408,392,42};
    float step=49;
    if (screen==Screen::Difficulty) {
        header("DRIVER SETUP","Choose difficulty");
        panel({43,124,498,309},ink,lime);
        label("Each race has seven AI drivers of increasing skill.",63,148,18,white);
        rows={{"Rookie","EARLIER BRAKING"},{"Skilled","BALANCED PACE"},{"Expert","FASTER GRID"},{"Back",""}};
        list={63,199,458,42}; step=50;
        footer("UP / DOWN  SELECT     ENTER  START     ESC  BACK");
    } else if (screen==Screen::Garage) {
        header(site?site->label():std::string_view("Garage"),"Vehicle setup");
        panel({42,124,335,430},ink,lime);
        const auto size=std::min(20.f,20.f*303.f/std::max(1.f,measure(spec.name,20.f,Display)));
        label(spec.name,59,139,size,white,Display);
        const auto rating=careerCarRating(m.model,m.tune,look);
        label(ratingLine(rating),59,168,12,lime,Mono);
        const auto access=workshopAccess(site,m.careerMode);
        const auto setup=setupFor(spec,m.tune);
        const float kw=tunedPowerKw(spec,setup);
        const auto number=[](float value){return std::to_string(std::lround(value));};
        rows={{"Engine map",upper(power[m.tune.power]),true},
              {"Aero balance",upper(aero[m.tune.aero]),true},{"Efficiency",upper(economy[m.tune.efficiency]),true},
              {"Performance upgrades",site && m.careerMode?upper(access.grade):std::string{}},
              {m.careerMode?"Body workshop":"Paint studio",site && m.careerMode?"USE A BODY SHOP":"",
                false,!m.careerMode || !site},
              {m.driveInGarage?"Return to driving":"Back",""}};
        if (modelSelector) {
            const auto index=m.garageModelIndex();
            const auto count=carsByPerformance().size();
            rows.insert(rows.begin(),{"Car model",std::to_string(index<count?index+1:0)+" / "+std::to_string(count),true});
        }
        list={56,194,307,35}; step=42;
        const bool rearWing=spec.aero.surfaces[AeroRearWing].area>0.f;
        const auto* stats=spec.stats;
        const bool imperial=units::imperial(units_);
        const bool boosted=stats && (stats->turboBoostBar>0.f || setup.superchargerBoostBar>0.f);
        const float aeroY=stats?(boosted?357.f:336.f):283.f;
        panel({949,124,288,aeroY-124.f+(rearWing?58.f:35.f)},ink,lime);
        label("PEAK POWER",967,140,12,lime,Mono);
        right(number(spec.powerRpm)+" RPM",1218,140,12,muted,Mono);
        const auto horsepower=number(units::power(kw,units_));
        label(horsepower,966,158,36,white,Display);
        label(units::powerSuffix(units_),970+measure(horsepower,36,Display),177,12,muted,Mono);
        right(number(kw)+" kW",1218,174,16,white,Mono);
        renderer_.rect(967,209,252,1,rule);
        label(number(units::torque(tunedPeakTorque(spec,setup),units_))+units::torqueSuffix(units_),967,220,15,white,Mono);
        right(number(units::mass(spec.mass,units_))+units::massSuffix(units_),1218,220,15,muted,Mono);
        const auto line=[&](std::string_view text,float y,float fontSize,Color color) {
            const float fitted=std::min(fontSize,fontSize*251.f/std::max(1.f,measure(text,fontSize,Mono)));
            label(text,967,y,fitted,color,Mono);
        };
        line(spec.drivetrain,247,12,lime);
        if (stats) {
            // The font atlas is ASCII-only. CC and CU IN denote swept volume.
            const auto volume=[&](float cc) {
                return imperial?decimal(cc/16.387064f,1)+" CU IN":number(cc)+" CC";
            };
            const auto pressure=[&](float bar) {
                return imperial?decimal(bar*14.503774f,1)+" PSI":decimal(bar,2)+" BAR";
            };
            const auto row=[&](float y,std::string_view key,std::string_view value) {
                const float width=measure(key,11,Mono)+measure(value,11,Mono);
                const float fontSize=11.f*std::min(1.f,240.f/std::max(1.f,width));
                label(key,967,y,fontSize,muted,Mono);
                right(value,1218,y,fontSize,white,Mono);
            };
            if (spec.electric) {
                row(269,"BATTERY",decimal(spec.tank,1)+" kWh");
            } else {
                const auto type=stats->rotors?std::to_string(stats->rotors)+" ROTORS":
                    std::to_string(stats->valves)+" VALVES";
                const auto kind=stats->layout=="boxer"?" BOXER":stats->rotors?" WANKEL":" ENGINE";
                row(269,upper(stats->position)+kind,volume(float(stats->displacementCc))+" / "+type);
                if (stats->superchargerLevel>0)
                    row(290,"SC LEVEL "+std::to_string(stats->superchargerLevel),
                        volume(stats->superchargerCc)+"/REV / "+pressure(setup.superchargerBoostBar));
                else if (stats->turboBoostBar>0.f && setup.superchargerBoostBar>0.f)
                    row(290,"TURBO / SC",pressure(stats->turboBoostBar)+" / "+pressure(setup.superchargerBoostBar));
                else if (boosted)
                    row(290,stats->induction=="twin-turbo"?"TWIN TURBO":spec.turbo?"TURBO BOOST":"SUPERCHARGER",
                        pressure(stats->turboBoostBar+setup.superchargerBoostBar));
            }
            const float drop=std::max(0.f,-1000.f*setup.rideOffset);
            row(aeroY-46.f,"LIMIT "+number(spec.redline)+" RPM",
                "DROP "+(imperial?decimal(drop/25.4f,2)+" IN":decimal(drop,1)+" MM"));
        }
        renderer_.rect(967,aeroY-13.f,252,1,rule);
        const auto loads=aerodynamicLoads(spec,setup,{},{.speed=200.f/3.6f,.frontRideDelta=setup.rideOffset,
            .rearRideDelta=setup.rideOffset,.spoilerDeployment=1.f});
        const auto front=std::to_string(std::lround(100.f*loads.front/std::max(1.f,loads.downforce())));
        line(decimal(units::force(loads.downforce(),units_),imperial?0:1)+units::forceSuffix(units_)+
            " DOWN  /  "+front+"% FRONT AT "+(imperial?"124 MPH":"200 KM/H"),aeroY,11,muted);
        if (rearWing)
            label("REAR FOIL  "+decimal(aeroIncidence(spec,setup,AeroRearWing,1.f)*180.f/rf::pi)+" DEG",967,aeroY+23.f,11,muted,Mono);
        footer(modelSelector && focus==0?
            "LEFT / RIGHT  CHANGE CAR    DOWN  SETUP    SCROLL  ZOOM    MIDDLE DRAG  ORBIT    ESC  BACK":
            "LEFT / RIGHT  ADJUST    SCROLL  ZOOM    RIGHT DRAG  PAN    MIDDLE DRAG  ORBIT    ESC  BACK");
    } else if (screen==Screen::Tournament) {
        const bool complete=series.active && series.round==roundCount;
        const bool live=series.active && !complete;
        header("TOURNAMENT",complete?"Final standings":"Relay Championship");
        panel({43,121,463,509},ink,lime);
        label(complete?"ALL FOUR ROUNDS COMPLETE":live?"ROUND "+std::to_string(series.round+1)+" OF 4":
            "EIGHT-CAR CHAMPIONSHIP",62,140,13,lime,Mono);
        label(live?carSpec(series.model).name:spec.name,62,168,28,white,Display);
        if (complete) label(std::string(series.entrant(series.standings()[0]).name)+" WINS THE SERIES",62,203,13,lime,Mono);
        else label(upper(skillNames[unsigned(live?series.difficulty:m.difficulty)])+" DIFFICULTY",62,203,13,muted,Mono);
        const auto& courses=championshipCourses(series.active?series.model:m.model,series.active?series.tune:m.tune);
        for (unsigned i=0;i<courses.size();++i) {
            const auto& t=trackInfo(courses[i]);
            const float y=239.f+float(i)*41.f;
            const bool focusRound=i==series.round;
            const Color color=focusRound?lime:i<series.round?muted:white;
            mono(std::to_string(i+1),63,y,14,focusRound?lime:muted);
            label(t.name,88,y-3,19,color);
            right(i<series.round?"COMPLETE":std::to_string(t.laps)+" LAPS",486,y+1,12,muted,Mono);
            renderer_.rect(62,y+29,419,1,{rule.r,rule.g,rule.b,.41f});
        }
        rows={{complete?"Start new championship":live?"Start next round":"Enter championship",""},
              {"Garage","",false,!live},{"Main menu",""}};
        list={61,435,426,42}; step=47;
        standings(series,663,121,569);
        label("25 / 18 / 15 / 12 / 10 / 8 / 6 / 4 POINTS",671,500,13,muted,Mono);
        label("Progress saves after each round.",671,530.f,16,white);
        footer("UP / DOWN  SELECT      ENTER  CONFIRM      ESC  BACK");
    } else if (screen==Screen::Settings) {
        header("PREFERENCES", "Settings");
        panel({43,122,472,464},ink,lime);
        rows={{"Graphics",""},{"Audio",""},
              {"Units",units::imperial(m.units)?"IMPERIAL":"METRIC",true},
              {"Transmission",m.automaticTransmission?"AUTOMATIC":"MANUAL",true},
              {"Driving HUD",m.compactDrivingHud?"COMPACT":"TELEMETRY",true},
              {"FPS counter",m.showFps?"ON":"OFF"},
              {"Screenshot format",screenshotLabel(m.screenshotFormat),true},{"Credits",""},{"Back",""}};
        list={59,148,440,40}; step=48;
        footer("UP / DOWN  SELECT    LEFT / RIGHT  ADJUST    ENTER  CONFIRM    ESC  BACK");
    } else if (screen==Screen::Credits) {
        header("SETTINGS","Credits");
        panel({43,122,472,238},ink,lime);
        label("APEX RELAY",65,148,24,white,Display);
        label("JSD GAME ENGINE",65,187,15,muted,Mono);
        rows={{"Music credits",""},{"Back",""}};
        list={59,240,440,40}; step=48;
        footer("UP / DOWN  SELECT    ENTER  OPEN    ESC  BACK");
    } else if (screen==Screen::Audio) {
        header("SETTINGS","Audio");
        panel({43,122,472,326},ink,lime);
        const auto level=[](unsigned steps) { return std::to_string(steps*10u)+"%"; };
        rows={{"Master volume",level(m.audio.master),true},{"Game volume",level(m.audio.game),true},
              {"Radio volume",level(m.audio.radio),true},{"Back",""}};
        list={59,149,440,40}; step=48;
        label("Effects and menu music follow Game volume.",62,350,14,muted);
        const auto radioStatus=!m.radioAvailable?"Radio tracks unavailable.":
            m.audio.radio==0u?"Raise radio volume to enable the radio controls.":
            m.radioOn?(m.radioMuted?"Radio muted. Press - to restore sound.":"Radio on. + / # changes music. - mutes it."):
            "Radio off. Press T in the car or workshop to turn it on.";
        label(radioStatus,62,376,14,muted);
        if (!m.audioAvailable) label("No audio output is available.",62,402,14,warning);
        footer("UP / DOWN  SELECT     LEFT / RIGHT  ADJUST     ESC  BACK");
    } else if (screen==Screen::Controls) {
        header("DRIVING", "Controls");
        panel({43,120,607,540},ink,lime);
        constexpr std::array<std::array<std::string_view,3>,22> keys{{
            {{"Throttle","W / UP","RIGHT TRIGGER"}},{{"Brake / reverse","S / DOWN","LEFT TRIGGER"}},
            {{"Steering","A D / LEFT RIGHT","LEFT STICK"}},{{"Handbrake","SPACE","X"}},{{"NOS (fitted and charged)","SHIFT","LEFT-STICK CLICK"}},
            {{"Gear down / up","Q / E","LB / RB"}},
            {{"Orbit showroom camera","MIDDLE MOUSE / DRAG","RIGHT STICK"}},{{"Automatic / manual","SHIFT+T","Y"}},{{"Change camera","V","RIGHT-STICK CLICK"}},
            {{"Look back (hold)","C","RIGHT STICK DOWN"}},
            {{"Horn (hold)","F","RIGHT STICK UP"}},
            {{"Reset position","R","VIEW / BACK (TAP)"}},{{"Reset + service","O",""}},{{"Full map","M","D-PAD DOWN"}},{{"Enter facility / refuel","ENTER","A"}},
            {{"Toggle car lights","L","D-PAD UP"}},
            {{"Toggle FPS counter","F3",""}},{{"Capture screenshot","F12",""}},{{"Pause","ESC","START"}},
            {{"Toggle radio","T","VIEW + D-PAD UP"}},{{"Next song / station","+ / #","VIEW + D-PAD L/R"}},{{"Mute / unmute radio","-","VIEW + D-PAD DOWN"}}
        }};
        label("KEYBOARD",283,142,12,lime,Mono);
        label("CONTROLLER",458,142,12,lime,Mono);
        for (unsigned i=0;i<keys.size();++i) {
            const float y=173.f+float(i)*20.f;
            const bool inactive=m.audio.radio==0u && i>=keys.size()-3u;
            label(keys[i][0],62,y-1,17,inactive?muted:white);
            label(inactive?"DISABLED IN AUDIO":keys[i][1],283,y+1,13,muted,Mono);
            if (!inactive) label(keys[i][2],458,y+1,13,muted,Mono);
            renderer_.rect(61,y+19.f,571,1,{rule.r,rule.g,rule.b,.44f});
        }
        panel({674,120,557,163},ink,lime);
        label("Drifting",695,137,27,white,Display);
        label("Tap the handbrake while turning to start a slide.",695,179,17,muted);
        label("Countersteer and use the throttle to hold the angle.",695,208,17,muted);
        label("Hold Overdrive for more torque at the driven wheels.",695,238,17,muted);
        panel({674,302,557,100},ink,lime);
        label("Reversing",695,317,25,white,Display);
        label("After stopping, release and hold the brake again.",695,356,17,muted);
        panel({674,420,557,143},ink,lime);
        label("Controller navigation",695,434,25,white,Display);
        label("D-pad or left stick to select. A confirms, B goes back.",695,471,16,muted);
        label("Map: right stick pans, LB / RB zoom, Y filters, X travels.",695,499,16,muted);
        label("Showroom: triggers zoom, hold right-stick click to pan.",695,527,16,muted);
        rows={{"Back",""}};
        list={61,616,570,34};
        footer("UP / DOWN  SELECT      ENTER  CONFIRM      ESC  BACK");
    } else if (screen==Screen::Pause && race) {
        renderer_.rect(0,0,1280,720,{.015f,.021f,.029f,.57f});
        panel({43,76,461,579},ink,lime);
        label(upper(trackInfo(race->venue()).name),63,122,14,lime,Mono);
        label(race->freeDrive()?"Drive paused":"Race paused",60,154,53,white,Display);
        rows={{"Resume driving",""},{"Reset position","",false,race->countdown()<=0.f && !race->racers.front().progress.done()},
              {race->openWorld()?"Rejoin the road":race->freeDrive()?"Restart drive":"Restart race",""},{"Settings",""},{"Controls",""},
              {m.careerMode?"Career garage":m.worldReturn?"Return to open world":"Main menu",""},{"Tow to repair shop",""},
              {"Save Game",""},{"Load Game","",false,m.hasManualSave},{"Save and exit to main menu",""}};
        const int minutes=race->weather().minuteOfDay();
        char clock[24];
        std::snprintf(clock,sizeof(clock),"DEBUG   %02d:%02d",minutes/60,minutes%60);
        rows.push_back({"Day / night  +12 h",clock});
        rows.push_back({"NPC traffic","",false,true,race->trafficEnabled()});
        list={62,219,420,29}; step=32;
#ifndef NDEBUG
        rows.push_back({"World conditions","DEBUG"});
        list.h=27;
        step=29.5f;
#endif
        if (!m.status.empty()) label(m.status,62,609,14,warning);
        footer("ESC  RESUME      TAB / LB / RB  SWITCH PANEL      UP / DOWN  SELECT      ENTER / A  CONFIRM");
        if (focus>=PauseWeatherFirst && (input.moved || input.click) &&
            pointsAt(input,list.x,list.y,list.w,step*float(rows.size()))) focus=0;
        const auto weather=pauseWeather(race->weather(),input,focus);
        const bool main=focus<PauseWeatherFirst;
        const auto action=buttons(rows,list,step,input,focus,main);
        return main?action:weather;
    } else if (screen==Screen::Results && race) {
        const bool solo=race->racers.size()==1;
        header(m.careerMode?"CAREER RACING":m.tournamentRace?"CHAMPIONSHIP ROUND "+std::to_string(series.round):m.worldReturn?"CITY EVENT":solo?"TIME TRIAL":"RACE","Results");
        panel({43,124,368,solo?169.f:419.f},ink,lime);
        const auto order=race->order();
        const auto venue=race->track.venue();
        const auto name=trackInfo(venue).name;
        const float titleSize=std::min(22.f,22.f*286.f/std::max(1.f,measure(name,22.f,Display)));
        label(name,61,139,titleSize,white,Display);
        right("TIME",390,147,12,lime,Mono);
        label(eventEntryLabel(venue,m.careerMode),61,164,11,lime,Mono);
        for (unsigned i=0;i<race->racers.size();++i) {
            const auto id=order[i];
            const auto& r=race->racers[id];
            const float y=188.f+float(i)*44.6f;
            if (id==0) renderer_.rect(53,y-1,348,39,{.22f,.33f,.125f,.67f});
            if (!solo) mono(std::to_string(i+1),64,y+5,16,id==0?lime:muted);
            label(solo?"ELAPSED":race->opponent(id).name,solo?67.f:96.f,y+5,16,id==0?lime:white,Mono);
            right(r.progress.finish>0?timeText(r.progress.finish):"DNF",390,y+4,16,id==0?lime:white,Mono);
            renderer_.rect(61,y+39,331,1,{rule.r,rule.g,rule.b,.40f});
        }
        if (solo) {
            const auto& progress=race->racers.front().progress;
            label("BEST LAP",67,248,13,muted,Mono);
            right(timeText(progress.best),390,245,18,white,Mono);
        }
        if (m.careerMode) {
            panel({860,123,361,154},ink,lime);
            label("RACE PAYOUT",881,141,13,lime,Mono);
            label(dollars(m.payout.prize-m.payout.withheld),880,164,30,white,Display);
            if (m.payout.withheld) label(dollars(m.payout.withheld)+" PAID TOWARD REPAIR CREDIT",881,224,12,muted,Mono);
            if (m.payout.experience)
                label("+"+std::to_string(m.payout.experience)+" XP   /   LEVEL "+std::to_string(m.payout.level),
                    881,246,13,lime,Mono);
        } else if (m.tournamentRace) standings(series,860,124,361);
        const float recordsY=m.careerMode?289.f:m.tournamentRace?496.f:124.f;
        recordSummary({860,recordsY,361,141},records,result);
        if (!recordsStatus.empty()) label(recordsStatus,860,recordsY+146.f,10,warning);
        rows={{m.careerMode&&race->racers.front().vehicle.disabled()?"Tow to Harbor Auto Repair":
            m.worldReturn?"Return to open world":m.tournamentRace?(solo?"Series progress":"Tournament standings"):
            solo?"Run again":"Race again",""},{m.careerMode?"Career garage":"Main menu",""}};
        list={43,solo?319.f:550.f,368,31}; step=34;
        footer("UP / DOWN  SELECT      ENTER  CONFIRM      ESC  MAIN MENU");
    }
    if (!m.status.empty() && screen==Screen::Tournament)
        label(m.status,671,562,14,warning);
    auto selection=buttons(rows,list,step,input,focus);
    if (modelSelector && selection.row>=0)
        selection.row=selection.row==0?int(GarageModel):selection.row-1;
    return selection;
}

} // namespace relay
