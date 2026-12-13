#pragma once

#include "workshop.hpp"
#include "city_layout.hpp"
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
std::string raceClasses(Venue);
unsigned carPrice(CarClass);
std::vector<CarClass> dealerStock(DealerTier);
Tune divisionTune(PerformanceClass);
unsigned eventLaps(Venue,PerformanceClass);
unsigned eventPrize(Venue,RaceRules,unsigned place);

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
    unsigned prize{}, withheld{};
};
struct CareerRecord { unsigned finishes{}, podiums{}; };
inline constexpr unsigned towCharge=195;

struct FuelPurchase { float litres{}; unsigned cost{}; };
FuelPurchase quoteFuel(float room,unsigned centsPerLitre,uint64_t balance);

void writeWear(std::ostream&,const Damage&,unsigned format=2);
void readWear(std::istream&,Damage&,unsigned format=2);

class Career {
public:
    Career();
    uint64_t funds() const { return funds_; }
    uint64_t balanceDue() const { return debt_; }
    CarClass active() const { return active_; }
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
    uint64_t funds_=2200,debt_{};
    std::array<CareerRecord,performanceClassCount> records_{};
    CarClass active_=productionCar;
    bool convertedConceptFleet_{};
    std::array<std::optional<OwnedCar>,carCount> cars_{};
};
}
