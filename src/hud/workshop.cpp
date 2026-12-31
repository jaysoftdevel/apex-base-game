#include "hud_detail.hpp"
#include "paint_finishes.hpp"

#include <array>
#include <cmath>
#include <span>

namespace relay {

using namespace hud_detail;

namespace {
constexpr float branchX=56.f, branchY=177.f, branchWidth=293.f, branchHeight=37.f, branchStep=42.f;
constexpr float kitX=816.f,kitY=176.f,kitWidth=200.f,kitHeight=77.f,kitGap=9.f;
constexpr float applyX=816.f,applyY=608.f,applyWidth=409.f,applyHeight=40.f;
constexpr float kitLowerX=816.f,kitHigherX=1195.f,kitArrowY=131.f,kitArrowW=29.f,kitArrowH=30.f;
float cardX(unsigned i) { return kitX+float(i%2u)*(kitWidth+kitGap); }
float cardY(unsigned i) { return kitY+float(i/2u)*(kitHeight+kitGap); }
struct KitRows { std::array<UpgradeTier,4> stages{}; int count{}; };
KitRows kitRows(CarClass model,UpgradePart part,const WorkshopProgress& progress) {
    KitRows rows;
    for (unsigned i=0;i<upgradeTiers.size();++i) {
        const auto tier=static_cast<UpgradeTier>(i);
        if (progress.shows(model,part,tier)) rows.stages[rows.count++]=tier;
    }
    return rows;
}
WorkshopKit kitLabel(CarClass model,UpgradePart part,UpgradeTier tier) {
    auto kit=workshopKit(model,part,tier);
    if (kit.name.empty()) kit={"Legacy installation","Retained from your existing profile."};
    return kit;
}
struct Metric {
    std::string_view label,unit;
    float candidate{},installed{},minimum{},maximum{};
    int decimals{};
    bool lowerBetter{};
};
std::array<Metric,3> upgradeMetrics(const CarSpec& spec,UpgradePart part,const Setup& selected,const Setup& installed,UnitSystem system) {
    switch (part) {
    case UpgradePart::Engine:
        return {{{"PEAK POWER",units::powerSuffix(system),units::power(tunedPowerKw(spec,selected),system),
                  units::power(tunedPowerKw(spec,installed),system),
                  units::power(spec.powerKw,system)*.66f,units::power(spec.powerKw,system)*1.49f},
                 {"PEAK TORQUE"," NM",tunedPeakTorque(spec,selected),tunedPeakTorque(spec,installed),spec.torque*.66f,spec.torque*1.49f},
                 {spec.electric?"ENERGY RATE":"FUEL RATE","%",selected.consumption*100.f,installed.consumption*100.f,70.f,150.f,0,true}}};
    case UpgradePart::Transmission:
        if (spec.electric)
            return {{{"FINAL DRIVE",":1",selected.finalDrive,installed.finalDrive,spec.finalDrive*.8f,spec.finalDrive*1.22f,2},{},{}}};
        return {{{"SHIFT TIME"," MS",selected.shiftSeconds*1000.f,installed.shiftSeconds*1000.f,
                  spec.shiftSeconds*520.f,spec.shiftSeconds*1140.f,0,true},
                 {"FINAL DRIVE",":1",selected.finalDrive,installed.finalDrive,spec.finalDrive*.8f,spec.finalDrive*1.22f,2},{}}};
    case UpgradePart::Brakes:
        return {{{"BRAKE TORQUE"," NM",selected.brakeTorque,installed.brakeTorque,spec.brakeTorque*.72f,spec.brakeTorque*1.42f},
                 {"HEAT CAPACITY","%",selected.brakeHeatCapacity*100.f,installed.brakeHeatCapacity*100.f,80.f,160.f},{}}};
    case UpgradePart::Tires:
        return {{{"DRY GRIP","%",100.f*selected.grip/spec.grip,100.f*installed.grip/spec.grip,86.f,120.f},
                 {"WET GRIP","%",100.f*selected.grip*selected.rainGrip/spec.grip,100.f*installed.grip*installed.rainGrip/spec.grip,
                  86.f,120.f},{}}};
    case UpgradePart::Suspension:
        return {{{"SPRING RATE"," KN/M",selected.spring*.001f,installed.spring*.001f,spec.spring*.0008f,spec.spring*.00136f,1},
                 {"FLOOR CLEARANCE"," MM",1000.f*(spec.aero.floorClearance+selected.rideOffset),
                  1000.f*(spec.aero.floorClearance+installed.rideOffset),spec.aero.floorClearance*650.f,
                  spec.aero.floorClearance*1050.f},
                 {"ACTUAL DROP"," MM",std::max(0.f,-1000.f*selected.rideOffset),
                  std::max(0.f,-1000.f*installed.rideOffset),0.f,
                  spec.stats?std::max(1.f,spec.stats->loweringMm.back()):33.f,1}}};
    case UpgradePart::Aero: {
        const auto loads=[&](const Setup& s) {
            return aerodynamicLoads(spec,s,{}, {.speed=200.f/3.6f,.frontRideDelta=s.rideOffset,
                .rearRideDelta=s.rideOffset,.spoilerDeployment=1.f});
        };
        const auto a=loads(selected),b=loads(installed);
        const float base=std::max(.45f,loads(setupFor(spec,{})).downforce()*.001f);
        return {{{"DOWNFORCE AT 200 KM/H"," KN",a.downforce()*.001f,b.downforce()*.001f,0.f,base*1.72f,2},
                 {"DRAG AT 200 KM/H"," KN",a.drag*.001f,b.drag*.001f,0.f,b.drag*.001f*1.4f,2,true},
                 {"FRONT AERO BALANCE","%",100.f*a.front/std::max(1.f,a.downforce()),
                  100.f*b.front/std::max(1.f,b.downforce()),0.f,100.f}}};
    }
    case UpgradePart::Nitrous:
        return {{{"BOTTLE CAPACITY"," KG",selected.nitrousCapacity,installed.nitrousCapacity,0.f,3.80f,2},
                 {"FULL-BOOST TIME"," S",selected.nitrousCapacity/nitrousFlowKgPerSecond,
                  installed.nitrousCapacity/nitrousFlowKgPerSecond,0.f,18.f,1},
                 {"MAX EXTRA TORQUE","%",selected.nitrousCapacity>0.f?100.f*nitrousTorqueBonus:0.f,
                  installed.nitrousCapacity>0.f?100.f*nitrousTorqueBonus:0.f,0.f,35.f}}};
    case UpgradePart::Supercharger: {
        const auto increase=[&](const Setup& setup) {
            return 100.f*(tunedPeakTorque(spec,setup)/setup.torque-1.f);
        };
        return {{{"CHARGER BOOST"," BAR",selected.superchargerBoostBar,installed.superchargerBoostBar,0.f,
                  std::max(.65f,spec.upgrades.superchargerBoostBar),2},
                 {"PEAK POWER",units::powerSuffix(system),units::power(tunedPowerKw(spec,selected),system),
                  units::power(tunedPowerKw(spec,installed),system),
                  units::power(spec.powerKw,system)*.70f,units::power(spec.powerKw,system)*1.72f},
                 {"PEAK ADDED TORQUE","%",increase(selected),increase(installed),0.f,38.f}}};
    }
    case UpgradePart::Count: return {};
    }
    return {};
}
}

TuningDisplay Interface::tuningInput(const MenuState& menu,const WorkshopProgress& progress,const UiInput& input,
                                    TuningState& state,bool rotating,unsigned level,const WorkshopAccess& access) {
    const int back=int(upgradePartCount);
    const int parts=carSpec(menu.model).electric?int(UpgradePart::Nitrous):back;
    if (state.part>=parts && state.part<back) state.part=back;
    TuningDisplay result{{},state.part,state.tier};
    const auto changePart=[&](int part) {
        state.part=part;
        state.tier=part<back?menu.tune.parts[unsigned(part)]:UpgradeTier::Factory;
    };
    if (input.navigate) {
        const int row=state.part==back?parts:state.part;
        const int next=(row+input.navigate+parts+1)%(parts+1);
        changePart(next==parts?back:next);
    }
    int hoveredBranch=-1;
    if (!rotating && !input.navigate && !input.adjust) {
        for (int i=0;i<=parts;++i) {
            if (pointsAt(input,branchX,branchY+i*branchStep,branchWidth,branchHeight)) hoveredBranch=i==parts?back:i;
        }
    }
    if (input.click && hoveredBranch>=0) changePart(hoveredBranch);
    if (state.part==back && (input.accept || (input.click && hoveredBranch==back)))
        result.action={back};
    result.part=hoveredBranch>=0?hoveredBranch:state.part;
    if (result.part==back) return result;

    const auto part=static_cast<UpgradePart>(result.part);
    const auto installed=menu.tune.parts[unsigned(part)];
    const auto rows=kitRows(menu.model,part,progress);
    int shift=input.adjust;
    if (input.click && !rotating) {
        if (pointsAt(input,kitLowerX,kitArrowY,kitArrowW,kitArrowH)) shift=-1;
        if (pointsAt(input,kitHigherX,kitArrowY,kitArrowW,kitArrowH)) shift=1;
    }
    if (shift && rows.count>0) {
        const auto begin=rows.stages.begin();
        const int position=int(std::find(begin,begin+rows.count,state.tier)-begin);
        state.tier=rows.stages[(position+shift+rows.count)%rows.count];
    }
    int hoveredKit=-1;
    if (!rotating && !input.navigate && !input.adjust) {
        for (int i=0;i<rows.count;++i) {
            if (pointsAt(input,cardX(unsigned(i)),cardY(unsigned(i)),kitWidth,kitHeight)) hoveredKit=i;
        }
    }
    if (input.click && hoveredKit>=0) {
        state.tier=rows.stages[hoveredKit];
    }
    if (input.click && pointsAt(input,branchX+branchWidth,90.f,kitX-branchX-branchWidth,580.f)) {
        state.tier=installed;
    }
    result.tier=hoveredKit>=0?rows.stages[hoveredKit]:result.part==state.part?state.tier:installed;
    result.applyHovered=!rotating && pointsAt(input,applyX,applyY,applyWidth,applyHeight);
    if ((input.accept || (input.click && result.applyHovered)) && result.tier!=installed &&
        access.permits(level) && access.stocks(result.tier) && progress.canApply(menu.model,part,result.tier,level)) {
        state.tier=result.tier;
        result.action={result.part,1,int(result.tier)};
    }
    return result;
}

void Interface::partCard(Rect r,std::string_view name,std::string_view status,
                         std::string_view price,Color accent,bool selected,bool fitted,bool ready) {
    renderer_.roundedRect(r.x,r.y,r.w,r.h,7.f,selected?accent:Color{.175f,.252f,.300f,.82f});
    renderer_.roundedRect(r.x+1.3f,r.y+1.3f,r.w-2.6f,r.h-2.6f,6.f,
        selected?Color{.085f,.148f,.175f,1}:Color{.043f,.075f,.097f,1});
    if (selected || fitted) renderer_.rect(r.x+4.f,r.y+16.f,r.w-8.f,1.f,
        {accent.r,accent.g,accent.b,selected?.79f:.39f});
    const float nameSize=std::min(14.2f,14.2f*(r.w-17.f)/std::max(1.f,measure(name,14.2f,Regular)));
    label(name,r.x+9.f,r.y+25.f,nameSize,selected?white:muted);
    label(status,r.x+9.f,r.y+48.f,9.4f,fitted?accent:ready?muted:faint,Mono);
    right(price,r.x+r.w-9.f,r.y+48.f,10.3f,ready?white:faint,Mono);
}

void Interface::tuning(const MenuState& menu,const WorkshopProgress& progress,const TuningDisplay& view,
                       const UiInput& input,unsigned level,const WorkshopAccess& access,const BodyStyle& look) {
    const auto& spec=carSpec(menu.model);
    header(access.name.empty()?"GARAGE":access.name,"Performance upgrades");
    const int parts=spec.electric?int(UpgradePart::Nitrous):int(upgradePartCount);
    const auto upgradeName=[&](unsigned index) {
        if (spec.electric && index==unsigned(UpgradePart::Engine)) return std::string_view("Motors");
        if (spec.electric && index==unsigned(UpgradePart::Transmission)) return std::string_view("Reduction gear");
        return upgradeParts[index];
    };
    panel({42,118,321,527},ink,lime);
    const auto nameSize=std::min(21.f,21.f*291.f/std::max(1.f,measure(spec.name,21.f,Display)));
    label(spec.name,58,130,nameSize,white,Display);
    const auto rating=careerCarRating(menu.model,menu.tune,look);
    label("CLASS "+std::to_string(rating.raceClass)+" / SCORE "+std::to_string(rating.score)+
        " / CAP "+std::to_string(rating.classLimit),58,158,11,lime,Mono);
    std::vector<Button> branches;
    for (int i=0;i<parts;++i)
        branches.push_back({std::string(upgradeName(unsigned(i))),upper(upgradeTiers[unsigned(menu.tune.parts[i])])});
    branches.push_back({"Back",""});
    int focus=std::min(view.part,parts);
    buttons(branches,{branchX,branchY,branchWidth,branchHeight},branchStep,{},focus);
    renderer_.rect(branchX,559.f,branchWidth,1.f,rule);
    label(menu.careerMode?"LEVEL "+std::to_string(level)+"  /  CASH":"TOTAL SHOP SPEND",branchX,578.f,11,muted,Mono);
    right(dollars(menu.careerMode?menu.careerFunds:menu.shopSpend),branchX+branchWidth,568.f,21,white,Mono);
    if (menu.careerMode) label(upper(access.grade)+" SHOP  /  "+upper(upgradeTiers[unsigned(access.highest)])+" KITS",branchX,604.f,10,muted,Mono);
    if (!menu.status.empty()) label(menu.status,branchX,623.f,11,lime);
    footer("UP / DOWN  PART    LEFT / RIGHT  KIT    ENTER  FIT    SCROLL  ZOOM    RIGHT DRAG  PAN    ESC  BACK");
    if (view.part==int(upgradePartCount)) return;

    const auto part=static_cast<UpgradePart>(view.part);
    const auto installed=menu.tune.parts[unsigned(part)];
    const auto rows=kitRows(menu.model,part,progress);
    panel({803,118,435,543},ink,lime);
    const auto heading=upgradeName(unsigned(part));
    label(heading,1020.f-measure(heading,23.f,Display)*.5f,133,23,white,Display);
    settingArrow({kitLowerX,kitArrowY,kitArrowW,kitArrowH},input,-1,rows.count>1);
    settingArrow({kitHigherX,kitArrowY,kitArrowW,kitArrowH},input,1,rows.count>1);
    for (int i=0;i<rows.count;++i) {
        const auto tier=rows.stages[i];
        const bool selected=view.tier==tier,fitted=tier==installed;
        const bool owned=progress.has(part,tier),stock=access.stocks(tier),
            ready=access.permits(level) && stock && progress.canApply(menu.model,part,tier,level);
        const unsigned required=workshopUnlockLevel(part,tier);
        const auto stage=upper(upgradeTiers[unsigned(tier)]);
        const std::string status=stage+(fitted?" / FITTED":!stock?" / ELSEWHERE":owned?" / OWNED":
            level<required?" / LV "+std::to_string(required):ready?"":" / LOCKED");
        std::string name(part==UpgradePart::Nitrous && tier==UpgradeTier::Factory?"No bottle fitted":kitLabel(menu.model,part,tier).name);
        if (part==UpgradePart::Suspension && spec.stats && tier!=UpgradeTier::Factory) {
            const float mm=spec.stats->loweringMm[unsigned(tier)];
            name+=units::imperial(units_)?"  /  "+decimal(mm/25.4f,2)+" IN":"  /  "+decimal(mm,1)+" MM";
        }
        partCard({cardX(unsigned(i)),cardY(unsigned(i)),kitWidth,kitHeight},name,status,
            owned?"":dollars(workshopPrice(menu.model,part,tier)),lime,selected,fitted,ready);

    }
    const bool noKit=part==UpgradePart::Nitrous && view.tier==UpgradeTier::Factory;
    const auto detail=kitLabel(menu.model,part,view.tier).description;
    const float detailSize=13.7f;
    renderer_.rect(applyX-1.f,515.f,applyWidth+2.f,81.f,{.04f,.072f,.095f,.94f});
    auto split=detail.size();
    while (split>0 && measure(detail.substr(0,split),detailSize,Regular)>applyWidth) {
        const auto previous=detail.rfind(' ',split-1);
        if (previous==detail.npos) break;
        split=previous;
    }
    label(noKit?"Stock fuel system with no nitrous hardware.":detail.substr(0,split),applyX,474.f,detailSize,muted);
    if (!noKit && split<detail.size()) label(detail.substr(split+1),applyX,491.f,detailSize,muted);
    const auto baseline=setupFor(spec,menu.tune);
    auto candidate=menu.tune;
    candidate.parts[unsigned(part)]=view.tier;
    const auto next=setupFor(spec,candidate);
    const auto preview=careerCarRating(menu.model,candidate,look);
    if (view.tier!=installed)
        right("AFTER FITTING  CLASS "+std::to_string(preview.raceClass)+"  /  SCORE "+std::to_string(preview.score),1220,104,10,lime,Mono);
    const auto metrics=upgradeMetrics(spec,part,next,baseline,units_);
    for (unsigned i=0;i<metrics.size();++i) {
        auto m=metrics[i];
        if (units::imperial(units_)) {
            float factor=1.f;
            if (m.unit==" NM") { factor=units::poundFeetPerNm; m.unit=" LB-FT"; }
            if (m.unit==" KG") { factor=units::poundsPerKg; m.unit=" LB"; }
            if (m.unit==" KN") { factor=1000.f*units::poundsPerNewton; m.unit=" LBF"; m.decimals=0; }
            if (m.unit==" KN/M") { factor=25.4f*units::poundsPerNewton; m.unit=" LBF/IN"; }
            if (m.unit==" MM") { factor=1.f/25.4f; m.unit=" IN"; m.decimals=2; }
            if (m.unit==" BAR") { factor=14.503774f; m.unit=" PSI"; m.decimals=1; }
            if (m.label=="DOWNFORCE AT 200 KM/H") m.label="DOWNFORCE AT 124 MPH";
            if (m.label=="DRAG AT 200 KM/H") m.label="DRAG AT 124 MPH";
            m.candidate*=factor;
            m.installed*=factor;
            m.minimum*=factor;
            m.maximum*=factor;
        }
        if (m.label.empty()) break;
        constexpr float metricWidth=128.f,metricY=528.f;
        const float x=applyX+i*(metricWidth+12.5f);
        const float difference=m.candidate-m.installed;
        const bool changed=std::abs(difference)>=.5f*std::pow(.1f,float(m.decimals));
        const bool benefit=m.lowerBetter?difference<0.f:difference>0.f;
        const Color delta=changed?(benefit?lime:warning):muted;
        const auto width=[&](float value) { return metricWidth*rf::clamp((value-m.minimum)/(m.maximum-m.minimum)); };
        const float size=std::min(10.5f,10.5f*metricWidth/std::max(1.f,measure(m.label,10.5f,Mono)));
        label(m.label,x,metricY,size,muted,Mono);
        label(decimal(m.candidate,m.decimals)+std::string(m.unit),x,metricY+15.f,14,white,Mono);
        renderer_.rect(x,metricY+38.f,metricWidth,4.f,rule);
        renderer_.rect(x,metricY+38.f,width(m.candidate),4.f,delta);
        renderer_.rect(x+std::clamp(width(m.installed),0.f,metricWidth-1.f),metricY+36.f,1.4f,8.f,white);
        if (changed) label(std::string(difference>0.f?"+":"")+decimal(difference,m.decimals)+std::string(m.unit),
            x,metricY+47.f,10.2f,delta,Mono);
    }
    const auto needed=progress.prerequisite(menu.model,part,view.tier);
    const unsigned cost=progress.has(part,view.tier)?0u:workshopPrice(menu.model,part,view.tier);
    const bool affordable=!menu.careerMode || menu.careerFunds>=cost;
    const unsigned required=workshopUnlockLevel(part,view.tier);
    const bool stocked=access.stocks(view.tier);
    const bool unlocked=access.permits(level) && stocked && progress.canApply(menu.model,part,view.tier,level);
    const bool allowed=view.tier!=installed && unlocked && affordable;
    renderer_.roundedRect(applyX,applyY,applyWidth,applyHeight,6.f,
        allowed?(view.applyHovered?Color{.86f,1.f,.46f,1}:lime):slate);
    const std::string button=view.tier==installed?"Currently installed":
        !stocked?"Visit a higher-grade workshop":
        !access.permits(level)?"Shop opens at level "+std::to_string(access.enterLevel):
        !progress.has(part,view.tier) && level<required?"Unlocks at level "+std::to_string(required):
        !unlocked?"Requires "+std::string(upgradeTiers[unsigned(needed)]):
        !affordable?"Need "+dollars(cost-menu.careerFunds)+" more":
        cost?"Buy & fit  "+dollars(cost):"Fit owned part";
    label(button,applyX+(applyWidth-measure(button,18.f,Display))*.5f,applyY+8.f,18.f,allowed?ink:muted,Display);

}

} // namespace relay
