#include "career.hpp"
#include "car_expansions.hpp"
#include "paint_finishes.hpp"
#include "legacy_vehicle_limits.hpp"
#include <jsd/project.hpp>
#include <algorithm>
#include <cmath>
#include <fstream>
#include <iterator>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <vector>

namespace relay {
namespace {
constexpr uint64_t moneyLimit=999000000;

// Pace, commitment, response, use of the road and the braking look-ahead
// are calibrated per difficulty on each of Glassport's four surfaces.
constexpr VenueChallenge challenges[4][driverSkillCount]{
    {{"Early braking",.71f,.71f,.78f,.72f,1.33f,3100},
     {"Tighter lines and late braking",.86f,.94f,.93f,.90f,1.05f,4200},
     {"Fast sweepers and short braking",1.00f,1.12f,1.14f,1.15f,.87f,5800}},
    {{"Cautious bridge entries",.67f,.66f,.81f,.69f,1.46f,3500},
     {"Bridge braking and wet lines",.86f,.94f,1.04f,.87f,1.17f,4700},
     {"Wet grip and rapid transitions",1.01f,1.09f,1.23f,1.08f,.94f,6500}},
    {{"Conservative gravel lines",.65f,.64f,.84f,.52f,1.47f,2850},
     {"Loose-surface control",.84f,.88f,1.03f,.77f,1.20f,3950},
     {"Gravel exits and controlled rotation",.97f,1.04f,1.24f,.99f,.96f,5500}},
    {{"Wide lines and early braking",.67f,.69f,.83f,.67f,1.40f,2950},
     {"Apex precision",.87f,.92f,1.07f,.94f,1.06f,4200},
     {"Fast direction changes",1.02f,1.10f,1.27f,1.19f,.81f,6100}},
};

bool checkRange(float value,float low,float high) {
    return std::isfinite(value) && value>=low && value<=high;
}
unsigned prizeShare(Venue venue,DriverSkill skill,unsigned multiplier,unsigned place) {
    constexpr std::array payouts{100u,76u,62u,51u,45u,39u,35u,31u};
    return place<payouts.size()?(venueChallenge(venue,skill).purse*multiplier*payouts[place]/1000u)*10u:0u;
}
}
void readWear(std::istream& in,Damage& damage,unsigned format) {
    unsigned hood{},wing{};
    if (!(in>>damage.body>>damage.engine>>damage.aero>>damage.alignment>>hood>>wing) ||
        !checkRange(damage.body,0,1) || !checkRange(damage.engine,0,1) ||
        !checkRange(damage.aero,0,1) || !checkRange(damage.alignment,-1,1) || hood>1 || wing>1)
        throw std::runtime_error("Invalid career vehicle condition");
    damage.hoodLost=hood!=0;
    damage.wingLost=wing!=0;
    for (auto& tire:damage.tires)
        if (!(in>>tire) || !checkRange(tire,0,1))
            throw std::runtime_error("Invalid career tire condition");
    if (format<2) {
        damage.detached=0;
        damage.scarCount=0;
        return;
    }
    // Local contact coordinates are measured from the chassis origin.
    // The longest GLB vehicles can reach 20 x 3.6 x 5 m, plus panel margins.
    constexpr float maxContactDistance=12.f;
    unsigned count{};
    if (!(in>>damage.detached>>count) || (damage.detached&~(allCrashParts&~classicCrashParts)) || count>damage.scars.size())
        throw std::runtime_error("Invalid career panel condition");
    damage.scarCount=static_cast<uint8_t>(count);
    for (auto& scar:std::span(damage.scars).first(count)) {
        if (!(in>>scar.center.x>>scar.center.y>>scar.center.z>>scar.offset.x>>scar.offset.y>>scar.offset.z
              >>scar.travel.x>>scar.travel.y>>scar.travel.z>>scar.radius>>scar.abrasion) ||
            !checkRange(rf::length(scar.center),0.f,maxContactDistance) || !checkRange(scar.radius,.02f,1.3f) ||
            !checkRange(rf::length(scar.offset),0.f,scar.radius*.48f) ||
            !checkRange(rf::length(scar.travel),.9f,1.1f) || !checkRange(scar.abrasion,0.f,1.f))
            throw std::runtime_error("Invalid career panel damage coordinates");
    }
}
void writeWear(std::ostream& out,const Damage& wear,unsigned format) {
    out<<wear.body<<' '<<wear.engine<<' '<<wear.aero<<' '<<wear.alignment<<' '<<wear.hoodLost<<' '<<wear.wingLost;
    for (float tire:wear.tires) out<<' '<<tire;
    if (format<2) return;
    out<<' '<<wear.detached<<' '<<unsigned(wear.scarCount);
    for (const auto& scar:std::span(wear.scars).first(wear.scarCount))
        out<<' '<<scar.center.x<<' '<<scar.center.y<<' '<<scar.center.z<<' '
            <<scar.offset.x<<' '<<scar.offset.y<<' '<<scar.offset.z<<' '
            <<scar.travel.x<<' '<<scar.travel.y<<' '<<scar.travel.z<<' '<<scar.radius<<' '<<scar.abrasion;
}

const VenueChallenge& venueChallenge(Venue venue,DriverSkill skill) {
    static constexpr VenueChallenge drag[driverSkillCount]{
        {"Conservative standing start",.74f,.72f,.91f,.8f,1.15f,2600},
        {"Clean shifts and steady power",.89f,.91f,1.f,1.f,1.03f,3400},
        {"Hard launches and quick shifts",1.01f,1.10f,1.17f,1.f,.92f,4300}};
    static constexpr VenueChallenge endurance[driverSkillCount]{
        {"Conservative endurance pace",.72f,.70f,.85f,.74f,1.33f,6000},
        {"Consistent race pace",.88f,.95f,1.06f,.94f,1.08f,8900},
        {"Fast laps and late braking",1.00f,1.09f,1.19f,1.12f,.92f,12400}};
    static constexpr VenueChallenge suburban[driverSkillCount]{
        {"Early braking on narrow roads",.70f,.69f,.83f,.66f,1.43f,3200},
        {"Smooth lines through rolling turns",.87f,.88f,.99f,.85f,1.10f,4500},
        {"Fast sweeps and controlled braking",1.01f,1.08f,1.18f,1.08f,.89f,6250}};
    const auto type=trackInfo(venue).type;
    if (type==EventType::Drag || type==EventType::Staging) return drag[unsigned(skill)];
    if (type==EventType::Endurance) return endurance[unsigned(skill)];
    if (venue>=Venue::HighridgeCircuit) return suburban[unsigned(skill)];
    return challenges[unsigned(venue)%std::size(challenges)][unsigned(skill)];
}
PerformanceClass performanceClass(CarClass model,const Tune& tune) {
    // Career events and the HUD use the same installed-hardware rating.
    // Leave historical, non-playable checkpoint calibrations on their original scale.
    if (playableCar(model)) {
        const auto band=careerCarRating(model,tune).raceClass;
        return band<=4u?PerformanceClass::Street:band<=9u?PerformanceClass::Sport:
            band<=13u?PerformanceClass::Pro:PerformanceClass::Elite;
    }
    const auto& spec=carSpec(model);
    Tune installed;
    installed.parts=tune.parts;
    const auto setup=setupFor(spec,installed);
    const auto tier=[&](UpgradePart part) { return float(installed.parts[unsigned(part)]); };
    const float score=tunedPowerKw(spec,setup)*1000.f/spec.mass+2.2f*tier(UpgradePart::Tires)+
        1.4f*tier(UpgradePart::Brakes)+1.2f*tier(UpgradePart::Transmission)+
        1.1f*tier(UpgradePart::Suspension)+1.3f*tier(UpgradePart::Aero)+(setup.nitrousCapacity>0.f?8.f:0.f);
    return score<151.f?PerformanceClass::Street:score<163.f?PerformanceClass::Sport:
        score<178.f?PerformanceClass::Pro:PerformanceClass::Elite;
}
bool raceAllows(Venue venue,PerformanceClass group) {
    return unsigned(venue)<venueCount && unsigned(group)<performanceClassCount &&
        (trackInfo(venue).classes&(1u<<unsigned(group)))!=0u;
}
bool raceAllows(Venue venue,unsigned carClass) {
    if (unsigned(venue)>=venueCount || carClass<1u || carClass>maximumRaceClass) return false;
    const auto& event=trackInfo(venue);
    return carClass>=event.minimumClass && carClass<=event.maximumClass;
}
unsigned raceRequiredLevel(Venue venue) {
    const auto& event=trackInfo(venue);
    const unsigned base=std::max(3u,event.minimumClass)-2u;
    const unsigned endurance=event.type==EventType::Endurance?3u:0u;
    return std::min(careerMaximumLevel,base+endurance);
}
bool raceUnlocked(Venue venue,unsigned carClass,unsigned driverLevel) {
    return raceAllows(venue,carClass) && driverLevel>=raceRequiredLevel(venue);
}
std::string raceClasses(Venue venue) {
    const auto& event=trackInfo(venue);
    if (event.minimumClass==event.maximumClass) return "Class "+std::to_string(event.minimumClass);
    return "Classes "+std::to_string(event.minimumClass)+"-"+std::to_string(event.maximumClass);
}
std::string raceEntryRequirement(Venue venue) {
    return "Level "+std::to_string(raceRequiredLevel(venue))+"+ / "+raceClasses(venue);
}
Tune divisionTune(PerformanceClass division) {
    const auto tier=static_cast<UpgradeTier>(division);
    Tune tune;
    tune.parts[unsigned(UpgradePart::Engine)]=tier;
    tune.parts[unsigned(UpgradePart::Tires)]=tier;
    tune.parts[unsigned(UpgradePart::Brakes)]=tier;
    return tune;
}
unsigned eventLaps(Venue venue,PerformanceClass group) {
    if (unsigned(venue)>=4u) return trackInfo(venue).laps;
    return unsigned(group)<unsigned(PerformanceClass::Pro)?1u:
        std::min(2u,unsigned(trackInfo(venue).laps));
}
unsigned eventPrize(Venue venue,RaceRules rules,unsigned place) {
    constexpr std::array tiers{1u,4u,13u,36u};
    return prizeShare(venue,rules.skill,tiers[unsigned(rules.performance)],place);
}
unsigned careerEventPrize(Venue venue,RaceRules rules,unsigned carClass,unsigned place) {
    const unsigned rank=std::clamp(carClass,1u,maximumRaceClass)-1u;
    return prizeShare(venue,rules.skill,1u+rank*rank/12u,place);
}
bool OwnedCar::disabled() const { return wear.body>=.995f || wear.engine>=.98f || fuel<=.001f; }
void OwnedCar::record(const Vehicle& vehicle) {
    wear=vehicle.damage;
    fuel=vehicle.fuel;
    nitrous=vehicle.nitrousKg;
}
void OwnedCar::install(Vehicle& vehicle) const {
    vehicle.damage=wear;
    vehicle.fuel=rf::clamp(fuel,0.f,vehicle.spec().tank);
    vehicle.nitrousKg=rf::clamp(nitrous,0.f,vehicle.setup.nitrousCapacity);
    vehicle.bodyStyle=body.installed;
    vehicle.bodyDirt=wear.body*.65f;
    for (auto& wheel:vehicle.wheels) wheel.soil=wear.body*.29f;
}
void OwnedCar::service(CarClass model,Service kind) {
    if (kind==Service::Restore) wear={};
    else {
        wear.body=std::min(wear.body,.44f);
        wear.engine=std::min(wear.engine,.22f);
        wear.alignment=rf::clamp(wear.alignment,-.075f,.075f);
        wear.detached&=~wheelCrashParts;
        for (auto& tire:wear.tires) tire=std::min(tire,.36f);
    }
    fuel=std::max(fuel,carSpec(model).tank*(kind==Service::Restore?.90f:.55f));
    nitrous=setupFor(carSpec(model),tune).nitrousCapacity;
}
unsigned carPrice(CarClass model) {
    if (model==careerStarterCar) return 3900u;
    constexpr std::array<unsigned,legacyCarCount> prices{
        43500,151000,57000,172000,3650000,48500,46500,49000,12500,3900,98000,
        8900,5600,32000,89000,118000,52000,19500,105000,138000,84000};
    return importedCar(model)?importedCarPrice(model):prices.at(unsigned(model));
}
std::vector<CarClass> dealerStock(DealerTier tier) {
    std::vector<CarClass> stock;
    for (const auto model:carsByPerformance()) {
        const auto price=carPrice(model);
        const auto segment=price<25000u?DealerTier::Budget:price<75000u?DealerTier::Mainstream:
            price<160000u?DealerTier::Premium:DealerTier::Exotic;
        if (segment==tier) stock.push_back(model);
    }
    return stock;
}
Career::Career(CareerCharacter character) : character_(character) {
    if (unsigned(character_)>=careerCharacterCount) throw std::invalid_argument("Invalid career character");
    auto& starter=cars_[unsigned(active_)].emplace();
    starter.wear={.31f,.18f,.12f,.026f,{.28f,.26f,.24f,.25f}};
    starter.fuel=carSpec(active_).tank*.48f;
    starter.kilometres=184620;
}
std::vector<CarClass> Career::garage() const {
    std::vector<CarClass> models;
    for (const auto model:carsByPerformance()) if (owns(model)) models.push_back(model);
    return models;
}
bool Career::select(CarClass model) {
    if (!owns(model)) return false;
    active_=model;
    return true;
}
bool Career::purchase(CarClass model) {
    if (!playableCar(model)) return false;
    if (owns(model)) return select(model);
    if (!spend(carPrice(model))) return false;
    auto& bought=cars_[unsigned(model)].emplace();
    bought.fuel=carSpec(model).tank*.62f;
    if (carPrice(model)<25000u) {
        bought.wear={.12f,.06f,.08f,.014f,{.16f,.14f,.15f,.12f}};
        bought.kilometres=63000u;
    }
    active_=model;
    return true;
}
FuelPurchase quoteFuel(float room,unsigned centsPerLitre,uint64_t balance) {
    if (room<=.025f) return {};
    if (centsPerLitre==0) return {room,0};
    const double available=double(balance)*100.0/double(centsPerLitre);
    const double litres=std::min(double(room),available);
    if (litres<=.025) return {};
    const auto price=unsigned(std::min(double(balance),std::ceil(litres*centsPerLitre*.01-1e-7)));
    return {float(litres),price};
}

bool Career::spend(unsigned amount) {
    if (amount>funds_) return false;
    funds_-=amount;
    return true;
}
void Career::chargeEmergency(unsigned amount) {
    const auto paid=std::min<uint64_t>(amount,funds_);
    funds_-=paid;
    debt_=std::min(moneyLimit,debt_+amount-paid);
}
bool Career::tow() {
    if (spend(towCharge)) return true;
    if (!car().disabled()) return false;
    chargeEmergency(towCharge);
    return true;
}
unsigned Career::quote(Service service) const {
    const auto& condition=car();
    const auto& wear=condition.wear;
    const float tire=*std::max_element(wear.tires.begin(),wear.tires.end());
    constexpr float scale=1.65f;
    const float fuel=std::max(0.f,carSpec(active()).tank*(service==Service::Restore?.90f:.55f)-condition.fuel);
    const float nitrous=std::max(0.f,setupFor(carSpec(active()),condition.tune).nitrousCapacity-condition.nitrous);
    // A scrape can strip paint without structural damage. Include every
    // retained stroke, with refinishing already covered by major bodywork.
    float refinishing=0.f;
    if (service==Service::Restore) {
        for (const auto& scar:std::span(wear.scars).first(wear.scarCount))
            if (scar.abrasion>0.f) refinishing+=6.f+scar.abrasion*(8.f+24.f*scar.radius);
    }
    const float work=service==Service::Restore?
        std::max(2700.f*wear.body,refinishing)+3100.f*wear.engine+550.f*wear.aero+390.f*std::abs(wear.alignment)+
        540.f*tire+(wear.hoodLost?290.f:0.f)+(wear.wingLost?260.f:0.f):
        475.f*std::max(0.f,wear.body-.44f)+940.f*std::max(0.f,wear.engine-.22f)+
        375.f*std::max(0.f,tire-.36f)+200.f*std::max(0.f,std::abs(wear.alignment)-.075f);
    const float supplies=fuel*1.60f+nitrous*9.5f;
    if (work<.011f && supplies<.011f) return 0;
    return unsigned(std::ceil((work*scale+supplies+78.f)/5.f))*5u;
}
bool Career::allows(Service service) const {
    const unsigned price=quote(service);
    return price!=0 && (funds_>=price || (service==Service::Roadworthy && car().disabled()));
}
bool Career::repair(Service service) {
    if (!allows(service)) return false;
    chargeEmergency(quote(service));
    car().service(active(),service);
    return true;
}
bool Career::licensed(PerformanceClass group) const {
    switch(group) {
    case PerformanceClass::Street: return true;
    case PerformanceClass::Sport: return records_[0].finishes>=2;
    case PerformanceClass::Pro: return licensed(PerformanceClass::Sport) &&
        (records_[1].finishes>=5 || (records_[1].finishes>=3 && records_[1].podiums>0));
    case PerformanceClass::Elite: return licensed(PerformanceClass::Pro) &&
        (records_[2].finishes>=6 || (records_[2].finishes>=4 && records_[2].podiums>0));
    default: return false;
    }
}
RacePayout Career::finish(Venue venue,RaceRules rules,unsigned place) {
    const auto rating=careerCarRating(active_,car().tune);
    const unsigned prize=careerEventPrize(venue,rules,rating.raceClass,place);
    if (!prize) return {};
    auto& earned=records_[unsigned(rules.performance)];
    earned.finishes=std::min(999999u,earned.finishes+1);
    earned.podiums=std::min(999999u,earned.podiums+unsigned(place<3));
    const auto payment=unsigned(std::min<uint64_t>(debt_,prize/2));
    debt_-=payment;
    funds_=std::min(moneyLimit,funds_+prize-payment);
    const unsigned before=level();
    const unsigned award=84u+(rating.raceClass-1u)*6u+unsigned(rules.skill)*12u+8u*(7u-place);
    const unsigned awarded=std::min(award,careerExperienceForLevel(careerMaximumLevel)-experience_);
    experience_+=awarded;
    return {prize,payment,awarded,before,level()};
}
void Career::write(std::ostream& out) const {
    auto models=garage();
    // Hidden cars retain their ownership and setup if the same asset returns.
    for (unsigned id=0;id<cars_.size();++id)
        if (cars_[id] && !playableCar(CarClass(id))) models.push_back(CarClass(id));
    out<<"APEX_CAREER 9\n"<<funds_<<' '<<debt_<<' '<<unsigned(active_)<<' '<<models.size()<<' '
       <<unsigned(character_)<<' '<<experience_<<'\n';
    for (const auto& record:records_) out<<record.finishes<<' '<<record.podiums<<' ';
    out<<'\n';
    for (const auto model:models) {
        const auto& entry=*cars_[unsigned(model)];
        out<<unsigned(model)<<' '<<entry.kilometres<<' '<<entry.fuel<<' '<<entry.nitrous<<' ';
        writeWear(out,entry.wear);
        out<<' ';
        writeTune(out,entry.tune);
        for (unsigned levels:entry.workshop.owned) out<<' '<<levels;
        for (unsigned part=0;part<bodyPartCount;++part)
            out<<' '<<unsigned(entry.body.installed.options[part])<<' '<<unsigned(entry.body.owned[part]);
        out<<' '<<unsigned(entry.body.installed.paint);
        writePartFinishes(out,entry.body.installed)<<'\n';
    }
}
static std::string careerExpansions(const Career& career) {
    expansions::Report report(career.active(),careerProfile(career.character()).name,unsigned(career.character()));
    for (auto model:playableCars)
        if (const auto* owned=career.owned(model))
            report.add(model,owned->body,owned->tune,owned->workshop);
    return report.finish();
}

void Career::save(const std::filesystem::path& path) const {
    std::ostringstream out;
    out.precision(std::numeric_limits<float>::max_digits10);
    write(out);
    if (std::filesystem::exists(path)) {
        auto backup=path;
        backup+=convertedConceptFleet_?".pre-0.0.27":".previous";
        if (!std::filesystem::exists(backup)) {
            std::ifstream previous(path,std::ios::binary);
            if (!previous) throw std::runtime_error("Could not read the previous career save");
            std::string header;
            std::getline(previous,header);
            if (convertedConceptFleet_ || header!="APEX_CAREER 9") {
                previous.seekg(0);
                const std::string original{std::istreambuf_iterator<char>(previous),std::istreambuf_iterator<char>()};
                jsd::project::atomicWrite(backup,original);
            }
        }
    }
    expansions::commit(path,out.str(),careerExpansions(*this),jsd::project::atomicWrite);
}
std::optional<Career> Career::load(const std::filesystem::path& path) {
    if (!std::filesystem::exists(path)) return {};
    std::ifstream in(path);
    auto game=read(in);
    std::string remainder;
    if (in>>remainder) throw std::runtime_error("Invalid career save contents");
    expansions::repair(path,[&] { return careerExpansions(game); },jsd::project::atomicWrite);
    return game;
}
Career Career::read(std::istream& in) {
    Career game;
    game.cars_={};
    std::string magic;
    unsigned format{},active{},count{};
    if (!(in>>magic>>format>>game.funds_>>game.debt_>>active>>count) || magic!="APEX_CAREER" || format<1 || format>9)
        throw std::runtime_error("Invalid career save");
    const auto slots=format<4?unsigned(retiredCarCount):format==4?1u:format==8?conceptFleetEnd:carCount;
    if (game.funds_>moneyLimit || game.debt_>moneyLimit || active>=slots || count==0 || count>slots)
        throw std::runtime_error("Invalid career inventory size");
    if (format>=9) {
        unsigned character{};
        if (!(in>>character>>game.experience_) || character>=careerCharacterCount ||
            game.experience_>careerExperienceForLevel(careerMaximumLevel))
            throw std::runtime_error("Invalid career character or experience");
        game.character_=CareerCharacter(character);
    }
    for (auto& result:game.records_)
        if (!(in>>result.finishes>>result.podiums) || result.finishes>999999 || result.podiums>result.finishes)
            throw std::runtime_error("Invalid career race record");
    if (format<9) {
        uint64_t experience=0;
        for (unsigned group=0;group<performanceClassCount;++group)
            experience+=uint64_t(game.records_[group].finishes)*(106u+22u*group)+40u*game.records_[group].podiums;
        game.experience_=unsigned(std::min<uint64_t>(experience,careerExperienceForLevel(careerMaximumLevel)));
    }
    std::array<bool,std::max({retiredCarCount,carCount,conceptFleetEnd})> seen{};
    for (unsigned i=0;i<count;++i) {
        unsigned id{};
        if (!(in>>id) || id>=slots || seen[id])
            throw std::runtime_error("Invalid career car inventory");
        seen[id]=true;
        OwnedCar car;
        const auto model=format>=5?CarClass(id):CarClass::Boss302;
        const bool removed=retiredConcept(unsigned(model));
        const auto source=checkpointVehicleSpec(model);
        const float capacity=source.tank;
        const float priorCapacity=format<4?150.f:savedTankLimit(source);
        if (!(in>>car.kilometres>>car.fuel>>car.nitrous) || !checkRange(car.fuel,0.f,std::max(capacity,priorCapacity)) ||
            !checkRange(car.nitrous,0.f,20.f) || car.kilometres>9999999u)
            throw std::runtime_error("Invalid saved vehicle mileage or fuel");
        car.fuel=std::min(car.fuel,capacity);
        readWear(in,car.wear,format);
        const auto tuneFormat=format>=6?TuneFormat::Supercharger:TuneFormat::Nitrous;
        if (!readTune(in,car.tune,tuneFormat)) throw std::runtime_error("Invalid saved vehicle tune");
        if (source.stats) car.nitrous=std::min(car.nitrous,setupFor(source,car.tune).nitrousCapacity);
        for (auto& levels:std::span(car.workshop.owned).first(tunePartCount(tuneFormat)))
            if (!(in>>levels) || levels>15u || !(levels&1u)) throw std::runtime_error("Invalid saved performance parts");
        if (!removed && playableCar(model)) car.workshop.includeInstalled(model,car.tune);
        for (unsigned part=0;part<(format>=3?bodyPartCount:originalBodyPartCount);++part) {
            unsigned installed{},owned{};
            if (!(in>>installed>>owned) || !expansions::validOption(BodyPart(part),installed,owned))
                throw std::runtime_error("Invalid saved body parts");
            car.body.installed.options[part]=static_cast<unsigned char>(installed);
            car.body.owned[part]=static_cast<unsigned char>(owned);
        }
        if (format>=7) {
            unsigned paint{};
            if (!(in>>paint) || !validPaint(paint)) throw std::runtime_error("Invalid saved paint finish");
            car.body.installed.paint=static_cast<unsigned char>(paint);
        }
        if (format>=8 && !readPartFinishes(in,car.body.installed))
            throw std::runtime_error("Invalid saved body part finishes");
        if (format<9) car.body.retainPaint();
        // Older profiles retain their balance and race licences. The new
        // chassis starts with its own mechanical condition and fitments.
        if (removed) {
            game.convertedConceptFleet_=true;
            game.funds_=std::min(moneyLimit,game.funds_+retiredVehicle(id).price);
        } else if (format>=5 && unsigned(model)<carCount) game.cars_[unsigned(model)]=std::move(car);
    }
    if (!seen[active])
        throw std::runtime_error("Invalid career save contents");
    game.active_=format>=5 && game.owns(CarClass(active))?CarClass(active):productionCar;
    if (format>=5 && !playableCar(CarClass(active))) {
        // Use an owned car when possible. Grant the installed starter only if none are available.
        for (auto model:carsByPerformance()) if (game.owns(model)) { game.active_=model; break; }
        if (!game.owns(game.active_)) {
            game.active_=careerStarterCar;
            game.cars_[unsigned(game.active_)].emplace().fuel=carSpec(game.active_).tank*.48f;
        }
    }
    if (!game.owns(game.active_)) {
        if (format>=9) throw std::runtime_error("Invalid saved career vehicle");
        auto& fallback=game.cars_[unsigned(productionCar)].emplace();
        fallback.wear={.22f,.13f,.16f,.034f,{.28f,.26f,.24f,.25f}};
        fallback.fuel=22.f;
        fallback.kilometres=118570u;
    }
    return game;
}
}
