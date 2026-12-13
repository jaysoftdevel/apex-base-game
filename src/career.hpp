#pragma once

#include "workshop.hpp"
#include "car_rating.hpp"
#include "city_layout.hpp"
#include "career_profile.hpp"
#include <algorithm>
#include <filesystem>
#include <optional>
#include <span>

namespace relay {
enum class PerformanceClass { Street, Sport, Pro, Elite, Count };
enum class DriverSkill { Rookie, Skilled, Expert, Count };
inline constexpr unsigned performanceClassCount=unsigned(PerformanceClass::Count);
inline constexpr unsigned driverSkillCount=unsigned(DriverSkill::Count);
inline constexpr std::array<std::string_view,performanceClassCount> performanceNames{"Street","Sport","Pro","Elite"};
inline constexpr std::array<std::string_view,driverSkillCount> skillNames{"Rookie","Skilled","Expert"};

struct RaceRules {
    PerformanceClass performance;
    DriverSkill skill;
};
struct VenueChallenge {
    std::string_view specialty;
    float pace, nerve, reaction, line, braking;
    unsigned purse;
};
const VenueChallenge& venueChallenge(Venue,DriverSkill);
PerformanceClass performanceClass(CarClass,const Tune& tune={});
bool raceAllows(Venue,PerformanceClass);
bool raceAllows(Venue,unsigned carClass);
unsigned raceRequiredLevel(Venue);
bool raceUnlocked(Venue,unsigned carClass,unsigned driverLevel);
std::string raceClasses(Venue);
std::string raceEntryRequirement(Venue);
unsigned carPrice(CarClass);
std::vector<CarClass> dealerStock(DealerTier);
Tune divisionTune(PerformanceClass);
unsigned eventLaps(Venue,PerformanceClass);
unsigned eventPrize(Venue,RaceRules,unsigned place);
unsigned careerEventPrize(Venue,RaceRules,unsigned carClass,unsigned place);

enum class Service { Roadworthy, Restore };
struct OwnedCar {
    Damage wear{};
    float fuel{}, nitrous{};
    unsigned kilometres{};
    Tune tune;
    WorkshopProgress workshop;
    BodyProgress body;

    void record(const Vehicle&);
    void install(Vehicle&) const;
    void service(CarClass,Service);
    bool disabled() const;
};
struct RacePayout {
    unsigned prize{}, withheld{}, experience{}, previousLevel{1}, level{1};
};
struct CareerRecord { unsigned finishes{}, podiums{}; };
inline constexpr unsigned towCharge=195;
inline constexpr unsigned careerMaximumLevel=20;

constexpr unsigned careerExperienceForLevel(unsigned level) {
    const unsigned steps=std::clamp(level,1u,careerMaximumLevel)-1u;
    return steps*(102u+18u*steps);
}
constexpr unsigned careerLevelForExperience(unsigned experience) {
    unsigned level=1;
    while (level<careerMaximumLevel && experience>=careerExperienceForLevel(level+1u)) ++level;
    return level;
}

struct FuelPurchase { float litres{}; unsigned cost{}; };
FuelPurchase quoteFuel(float room,unsigned centsPerLitre,uint64_t balance);

void writeWear(std::ostream&,const Damage&,unsigned format=2);
void readWear(std::istream&,Damage&,unsigned format=2);

class Career {
public:
    explicit Career(CareerCharacter character=CareerCharacter::MiraSantos);
    uint64_t funds() const { return funds_; }
    uint64_t balanceDue() const { return debt_; }
    CarClass active() const { return active_; }
    CareerCharacter character() const { return character_; }
    unsigned experience() const { return experience_; }
    unsigned level() const { return careerLevelForExperience(experience_); }
    OwnedCar& car() { return *cars_[unsigned(active_)]; }
    const OwnedCar& car() const { return *cars_[unsigned(active_)]; }
    bool owns(CarClass model) const { return playableCar(model) && cars_[unsigned(model)].has_value(); }
    const OwnedCar* owned(CarClass model) const {
        return owns(model)?&*cars_[unsigned(model)]:nullptr;
    }
    std::vector<CarClass> garage() const;
    bool select(CarClass);
    bool purchase(CarClass);
    bool spend(unsigned);
    bool tow();
    bool repair(Service);
    bool allows(Service) const;
    unsigned quote(Service) const;
    bool licensed(PerformanceClass) const;
    const CareerRecord& record(PerformanceClass c) const { return records_[unsigned(c)]; }
    RacePayout finish(Venue,RaceRules,unsigned place);
    void save(const std::filesystem::path&) const;
    static std::optional<Career> load(const std::filesystem::path&);
    void write(std::ostream&) const;
    static Career read(std::istream&);

private:
    void chargeEmergency(unsigned);
    uint64_t funds_=2000,debt_{};
    CareerCharacter character_;
    unsigned experience_{};
    std::array<CareerRecord,performanceClassCount> records_{};
    CarClass active_=careerStarterCar;
    bool convertedConceptFleet_{};
    std::array<std::optional<OwnedCar>,carCount> cars_{};
};
}
