#include "map_symbols.hpp"

#include <cmath>

namespace relay {

using namespace hud_detail;

Choice Interface::career(const Career& profile,std::string_view status,const UiInput& input,int& focus) {
    header(careerProfile(profile.character()).name,"Your garage");
    panel({43,118,490,511},ink,lime);
    label(carSpec(profile.active()).name,61,139,26,white,Display);
    const auto& car=profile.car();
    const auto health=std::to_string(std::lround(100.f*(1.f-std::max(car.wear.body,car.wear.engine))))+"% CONDITION";
    label(health+"   /   "+odometer(car.kilometres,units_),62,184,13,muted,Mono);
    std::vector<Button> rows{
        {"Drive in Glassport","",false,!profile.car().disabled()},
        {"Race events",""},
        {profile.car().disabled()?"Tow to Harbor Auto Repair":"Route to Harbor Auto Repair",""},
        {"Main menu",""},
        {"Current car",std::string(carSpec(profile.active()).name),true,profile.garage().size()>1u},
        {"Progression tree","LEVEL "+std::to_string(profile.level())+" / 20"},
        {"Start new career","ARCHIVES CURRENT"},
    };
    panel({874,119,356,194},ink,lime);
    label("BANK BALANCE",891,136,13,lime,Mono);
    label(dollars(profile.funds()),890,161,31,white,Display);
    if (profile.balanceDue()) label("REPAIR CREDIT   "+dollars(profile.balanceDue()),891,209,13,warning,Mono);
    label("DRIVER EXPERIENCE",891,244,12,lime,Mono);
    label(std::to_string(profile.experience())+" XP   /   LEVEL "+std::to_string(profile.level()),891,271,13,white,Mono);
    const auto rating=careerCarRating(profile.active(),car.tune,car.body.installed);
    label(ratingLine(rating)+"   /   MAX CLASS "+std::to_string(rating.classLimit),62,206,11,lime,Mono);
    if (!status.empty()) label(status,58,645,14,warning);
    footer("UP / DOWN  SELECT    ENTER  CONFIRM    ESC  BACK");
    return buttons(rows,{60,223,456,38},45.f,input,focus);
}
Choice Interface::dealer(const GarageSite& site,CarClass model,const Tune& tune,const Career* profile,
        unsigned index,unsigned count,std::string_view status,const UiInput& input,int& focus,const BodyStyle& look) {
    const auto& spec=carSpec(model);
    const unsigned tier=unsigned(site.tier());
    constexpr std::array labels{"Used cars","Mid-priced cars","Premium cars","Exotic cars"};
    constexpr std::array premiums{"Under $25,000","$25,000 to $74,999","$75,000 to $159,999","From $160,000"};
    constexpr std::array accents{Color{.55f,.80f,.85f,1},Color{.48f,.78f,1.f,1},
        Color{.79f,.70f,.53f,1},Color{1.f,.72f,.41f,1}};
    const auto accent=accents[tier];
    header(labels[tier],site.label());
    panel({43,125,337,386},ink,accent);
    label("Showroom",59,144,26,white,Display);
    label(premiums[tier],61,177,13,accent,Mono);
    if (profile) label("BALANCE  "+dollars(profile->funds()),61,204,13,muted,Mono);
    const bool owned=profile && profile->owns(model);
    const auto price=carPrice(model);
    const bool affordable=!profile || owned || profile->funds()>=price;
    const std::array<Button,3> rows{{
        {"Browse cars",std::to_string(index+1u)+" / "+std::to_string(count),true},
        {profile?(owned?"Drive owned car":"Buy and drive"):"Select and drive",
            owned?"OWNED":profile?dollars(price):"",false,affordable},
        {"Return to driving",""}
    }};
    const auto action=buttons(rows,{58,250,307,42},53.f,input,focus);
    if (!status.empty()) label(status,59,446,13,warning);
    else if (!affordable) label("You need "+dollars(price-profile->funds())+" more.",59,446,13,warning);

    panel({930,125,307,221},ink,accent);
    const auto nameSize=std::min(22.f,22.f*270.f/std::max(1.f,measure(spec.name,22.f,Display)));
    label(spec.name,947,142,nameSize,white,Display);
    const auto rating=careerCarRating(model,tune,look);
    label(ratingLine(rating),948,175,12,accent,Mono);
    label(spec.drivetrain,949,199,11,muted,Mono);
    const auto power=std::to_string(std::lround(tunedPowerKw(spec,setupFor(spec,tune))/.745699872f));
    label(power+" BHP   /   "+std::to_string(std::lround(units::mass(spec.mass,units_)))+units::massSuffix(units_),
        949,232,13,white,Mono);
    label(owned?"OWNED":dollars(price),949,272,23,accent,Display);
    label("MAX CLASS "+std::to_string(rating.classLimit),949,308,11,muted,Mono);
    footer("LEFT / RIGHT  BROWSE    SCROLL  ZOOM    RIGHT DRAG  PAN    MIDDLE DRAG  ORBIT    ESC  BACK");
    return action;
}
Choice Interface::safehouse(CarClass model,const Tune& tune,bool careerMode,bool active,bool disabled,
        unsigned index,unsigned count,std::string_view status,const UiInput& input,int& focus,const BodyStyle& look) {
    constexpr Color mint{.56f,.92f,.81f,1};
    const auto& spec=carSpec(model);
    header("PRIVATE GARAGE",GarageSite::safehouseName);
    panel({43,125,330,316},ink,mint);
    label(careerMode?"Stored cars":"Open World fleet",59,146,25,white,Display);
    const std::array<Button,3> rows{{
        {"Browse cars",std::to_string(index+1u)+" / "+std::to_string(count),true,count>1},
        {active?"Drive current car":"Switch and drive","",false,!disabled},
        {"Return to driving",""}
    }};
    const auto action=buttons(rows,{58,204,300,42},52.f,input,focus);
    if (!status.empty()) label(status,59,386,14,warning);
    else if (disabled) label("This car needs repairs.",59,386,14,warning);

    panel({930,125,307,171},ink,mint);
    const float nameSize=std::min(23.f,23.f*270.f/std::max(1.f,measure(spec.name,23.f,Display)));
    label(spec.name,947,144,nameSize,white,Display);
    const auto rating=careerCarRating(model,tune,look);
    label(ratingLine(rating),948,180,13,mint,Mono);
    label(spec.drivetrain,948,208,12,muted,Mono);
    label("MAX CLASS "+std::to_string(rating.classLimit),948,232,11,muted,Mono);
    label(active?"CURRENT CAR":careerMode?"STORED":"AVAILABLE",948,258,12,mint,Mono);
    footer("LEFT / RIGHT  BROWSE    SCROLL  ZOOM    RIGHT DRAG  PAN    MIDDLE DRAG  ORBIT    ESC  BACK");
    return action;
}
Choice Interface::repairs(CarClass model,const OwnedCar& car,const Career* profile,bool towing,std::string_view location,
        std::string_view status,const UiInput& input,int& focus) {
    header(towing?"TOW SERVICE":"REPAIR SHOP",location);
    panel({43,122,510,481},ink,lime);
    label(carSpec(model).name,62,143,27,white,Display);
    label(towing?"VEHICLE RECOVERY":"REPAIR ESTIMATE",63,177,12,lime,Mono);
    const auto remaining=[](float damage){return std::to_string(std::lround((1.f-damage)*100.f))+"%";};
    label("BODY "+remaining(car.wear.body)+"   ENGINE "+remaining(car.wear.engine)+
        "   FUEL "+fuelText(car.fuel,units_),63,201,13,muted,Mono);
    if (profile) {
        label("BALANCE   "+dollars(profile->funds()),63,233,14,lime,Mono);
        if (profile->balanceDue())
            right("CREDIT "+dollars(profile->balanceDue()),529,234,13,warning,Mono);
    }
    std::vector<Button> rows;
    if (towing) {
        label("Send this car to the repair bay.",63,280,17,white);
        if (profile && car.disabled() && profile->funds()<towCharge)
            label("Any unpaid amount comes out of future race winnings.",63,311,14,muted);
        rows={{"Tow this car",profile?dollars(towCharge):"FREE",false,!profile||profile->funds()>=towCharge||car.disabled()},
            {"Cancel recovery",""}};
    } else {
        label("Roadworthy service fixes essential parts and tops up fuel.",63,277,15,muted);
        label("Full restoration replaces damaged bodywork and worn parts.",63,305,15,muted);
        rows={{"Roadworthy service",profile?dollars(profile->quote(Service::Roadworthy)):"FREE",false,!profile||profile->allows(Service::Roadworthy)},
            {"Full restoration",profile?dollars(profile->quote(Service::Restore)):"FREE",false,!profile||profile->allows(Service::Restore)},
            {"Return to driving",""}};
    }
    if (!status.empty()) label(status,63,548,15,muted);
    footer("UP / DOWN  SELECT    ENTER / A  CONFIRM    ESC  BACK");
    return buttons(rows,{60,370,473,43},51.f,input,focus);
}
Choice Interface::careerEvent(const Career& profile,const Track& track,RaceRules rules,std::string_view status,
        const UiInput& input,int& focus) {
    const auto& venue=trackInfo(track.venue());
    header("CAREER RACING",venue.name);
    panel({43,123,550,511},ink,venue.accent);
    label(upper(venue.kind),63,143,13,venue.accent,Mono);
    const auto& car=profile.car();
    label(carSpec(profile.active()).name,63,173,26,white,Display);
    const auto rating=careerCarRating(profile.active(),car.tune,car.body.installed);
    const bool classAllowed=raceAllows(track.venue(),rating.raceClass);
    const bool unlocked=raceUnlocked(track.venue(),rating.raceClass,profile.level());
    const bool eligible=unlocked && !car.disabled();
    label(ratingLine(rating)+"   /   "+
        std::to_string(eventLaps(track.venue(),rules.performance))+" LAP(S)   /   8 CARS",63,217,13,muted,Mono);
    label(eventEntryLabel(track.venue(),true)+"    /    YOUR LEVEL "+std::to_string(profile.level()),63,240,12,
        unlocked?venue.accent:warning,Mono);
    std::string explanation;
    if (car.disabled()) explanation="Repair this car before entering an event.";
    else if (!classAllowed) explanation="Choose a car in the eligible class range.";
    else if (!unlocked) explanation="Earn more driving experience to enter this event.";
    else explanation="First place pays "+dollars(careerEventPrize(track.venue(),rules,rating.raceClass,0))+".";
    label(explanation,64,272,15,eligible?muted:warning);
    const std::array<Button,5> rows{{
        {"Track",upper(venue.name),true},
        {"Your car class",std::to_string(rating.raceClass)+" / "+std::to_string(maximumRaceClass),false,false},
        {"Opponent skill",upper(skillNames[unsigned(rules.skill)]),false,false},
        {"Enter race","",false,eligible},
        {"Back",""}
    }};
    panel({808,124,426,336},soft,venue.accent);
    label("COURSE MAP",829,139,13,venue.accent,Mono);
    map(track,{823,167,395,219},venue.accent);
    label(venueChallenge(track.venue(),rules.skill).specialty,829,406,15,white);
    if (!status.empty()) label(status,64,620,14,warning);
    footer("UP / DOWN  SELECT    LEFT / RIGHT  ADJUST    ENTER / A  CONFIRM    ESC  BACK");
    return buttons(rows,{62,315,507,42},51.f,input,focus);
}

} // namespace relay
