#pragma once

#include "airport/air_traffic.hpp"
#include "northstar_entry.hpp"
#include "career.hpp"
#include "racing_line.hpp"
#include "parked_traffic.hpp"
#include "traffic.hpp"
#include "lane_indicator.hpp"
#include "world_weather.hpp"
#include <filesystem>
#include <map>
#include <memory>
#include <span>
#include <unordered_map>
#include <unordered_set>

namespace relay {
struct WorldArt;
enum class ResetMode { Position, Service };
constexpr unsigned fieldSize = 8;
constexpr unsigned roundCount = 4;
constexpr std::array<Venue,roundCount> seriesVenues{Venue::Westbank,Venue::River,Venue::Orchard,Venue::Lakeside};
constexpr std::array<Venue,roundCount> eliteSeriesVenues{Venue::MeridianCircuit,Venue::CrownSprint,
    Venue::QuaysideCircuit,Venue::GlassportEndurance};
inline auto championshipCourses(CarClass car,const Tune& tune) {
    const unsigned rank=careerCarRating(car,tune).raceClass;
    auto courses=rank>=12u?eliteSeriesVenues:seriesVenues;
    for (auto& round:courses) {
        if (raceAllows(round,rank)) continue;
        for (unsigned index=0;index<venueCount;++index) {
            const auto candidate=Venue(index);
            if (raceAllows(candidate,rank) && std::ranges::find(courses,candidate)==courses.end()) {
                round=candidate;
                break;
            }
        }
    }
    return courses;
}
constexpr std::array<int,fieldSize> racePoints{25,18,15,12,10,8,6,4};
using Order = std::array<unsigned,fieldSize>;
enum class RaceGrid { Full, Solo, Championship };
enum class RaceCheckpoint : unsigned { LegacyRoster=1, CurrentRoster, RivalTiming, Mustang, GtrR35, Challenger, AcuraNsx, Chiron300Plus, AudiTtRs, CorvetteC7, SupraA90 };
inline constexpr unsigned superchargerCheckpointVersion=25u;
inline constexpr unsigned seriesFormatVersion=unsigned(RaceCheckpoint::Mustang)+carCount+1u;
inline constexpr unsigned paintCheckpointVersion=26u;
inline constexpr unsigned partFinishCheckpointVersion=27u;
inline constexpr auto currentRaceCheckpoint=RaceCheckpoint(seriesFormatVersion+1u);
// 0.0.26 stored 51 vehicle slots. Read those sessions without restoring their roster.
inline constexpr unsigned maxReadableSeriesVersion=std::max(56u,seriesFormatVersion);
inline constexpr auto maxReadableRaceCheckpoint=RaceCheckpoint(maxReadableSeriesVersion+1u);
unsigned checkpointCarSlots(RaceCheckpoint);
inline constexpr bool nonPlayerActorsEnabled=false;

struct RivalInterval {
    unsigned racer{};
    std::optional<float> seconds;
};
struct RivalIntervals {
    std::optional<RivalInterval> ahead, behind;
};

struct Driver {
    std::string_view name, style;
    float pace, nerve, reaction, consistency, line;
    Color color;
    float power=1.f;
    unsigned identity{}, rating{};
};
inline constexpr unsigned rivalCount=50;
const Driver& driver(unsigned identity);
const Driver& gridDriver(Venue,DriverSkill,unsigned slot,bool championship=false);

struct Progress {
    int passed{};
    float distance{}, lapStart{}, best{}, lastLap{}, finish{};
    V3 previous{};
    Projection projection{};
    bool retired{};
    bool started() const { return passed>0; }
    bool done() const { return finish>0 || retired; }
    unsigned lap(const Track&,unsigned total) const;
    float completion(const Track&,unsigned totalLaps) const;
    void update(const Track&,V3 position,float elapsed,unsigned totalLaps,float tickSeconds=0.f);
    void relocate(const Track&,V3 position);
};
struct Racer {
    Vehicle vehicle;
    Progress progress;
    Control input;
    float stuck{}, reverseTime{}, impactCooldown{}, steerMemory{}, advanceMark{}, withoutProgress{}, caution{}, lastRescueAt{};
    unsigned recoveries{},consecutiveRescues{};
    float aiOffset{}, gridLane{}, gridStation{};
    float scrapeCooldown{};
    Tune gridTune{};
    LaneIndicator indicator{};
};
enum class GarageAccess { Away, Stop, Ready };
GarageAccess garageAccess(const Vehicle&);
GarageAccess garageAccess(const Vehicle&,const GarageSite&);
bool fuelBayReady(const Vehicle&,const FuelSite&);
// Player sliding along an immovable side face. Normal points away from
// the wall. Tangent and speed are metres per second, load and metal 0..1.
struct WallContact {
    V3 point{},normal{},tangent{};
    float speed{},load{},metal{};
};
struct RaceImpact {
    unsigned racer{}; // fieldSize identifies an ambient traffic impact.
    Impact impact;
    unsigned roadsideAppearance=~0u;
    float wallMetal=-1.f; // Negative for contacts other than a fixed wall.
};
struct RoadsideImpact {
    unsigned appearance{};
    RoadsideKind kind=RoadsideKind::Sign;
    V3 position, normal, velocity;
    float energy{};
    bool broke=true;
    jsd::Body body{};
};
struct Debris {
    jsd::Body body;
    CarClass model;
    CrashPart panel;
    BodyStyle bodyStyle;
    UpgradeTier aeroTier;
    Color color;
    V3 pivot;
    std::array<PanelScar,8> scars{};
    uint8_t scarCount{};
    V3 halfExtent{};
    Quat meshRotation{};
    float age{};
};
struct TrafficCone {
    static constexpr float halfHeight=.37f,radius=.19f;
    jsd::Body body;
};
struct RoadsideSign {
    static constexpr float massKg=11.4f;
    jsd::Body body{};
    unsigned appearance{};
    V3 position,halfExtent;
    bool broken{};
    RoadsideKind kind=RoadsideKind::Sign;
    float yaw{};
    jsd::BodyState cachedState{};
    double releaseTime{}, lastImpact=-10.;
    float restTime{};
    bool moving{}, pendingRelease{};
    bool barrierMounted{};
    unsigned releasePanel=~0u;
};

struct Entry {
    int points{}, wins{}, podiums{}, rankSum{};
};
class Championship {
public:
    CarClass model=CarClass::Boss302;
    Tune tune{};
    unsigned round{};
    bool active{};
    DriverSkill difficulty=DriverSkill::Skilled;
    std::array<Entry,fieldSize> entries{};
    void start(CarClass car,Tune selected,DriverSkill difficulty=DriverSkill::Skilled);
    void score(std::span<const unsigned> order,const std::array<bool,fieldSize>& classified);
    Order standings() const;
    const Driver& entrant(unsigned slot) const {
        return gridDriver(Venue::Westbank,difficulty,slot,true);
    }
    bool save(const std::filesystem::path&) const;
    bool load(const std::filesystem::path&);
    void write(std::ostream&) const;
    bool read(std::istream&);
};

class Race {
public:
    Race(Venue,CarClass,Tune,unsigned laps,const Order& grid,bool freeDrive=false,RaceGrid=RaceGrid::Full,
         std::optional<RaceRules> rules=std::nullopt);
    Race(const OpenWorld&, CarClass, Tune, V3 ground, V3 forward);
    struct DriveTimes {
        double traffic{},vehicle{},physics{},contacts{},cleanup{};
        unsigned npcContactStarts{};
    };
    void tick(float dt,const Control& input,bool demo=false,std::span<const V3> route={},DriveTimes* timing=nullptr,
              std::span<const V3> reservedLane={});
    // A successful fast travel starts a new journey, even before the first throttle input.
    void setArrivalHeading(V3 heading) { lastDrivingHeading_=rf::normalized({heading.x,0.f,heading.z}); }
    bool resetPlayer(ResetMode mode=ResetMode::Position,std::span<const V3> route={});
    void keepPlayerCondition() { persistentCondition_=true; }
    const Driver& opponent(unsigned index) const { return field_[index]; }
    void addObstacles(std::span<const WorldObstacle>);
    void addPromenade(const PromenadeGround&);
    void addCityScenery(const WorldArt&);
    static std::span<const airport::Barrier> accessBarriers();
    float gateLift(unsigned index,float alpha) const;
    void setAirTrafficClock(double seconds,unsigned seed) { airportClock_=seconds; airportSeed_=seed; }
    double airTrafficClock() const { return airportClock_>=0.?airportClock_:weather().seconds; }
    airport::AirTrafficFrame airTraffic() const;
    const ParkedTraffic& parkedTraffic() const { return parking_; }
    Order order() const;
    RivalIntervals rivalIntervals(const Order&) const;
    std::array<bool,fieldSize> classified() const;
    jsd::PhysicsWorld& world() { return world_; }
    const jsd::PhysicsWorld& world() const { return world_; }
    const WallContact& wallContact() const { return wallContact_; }
    bool motorwayBarrier(jsd::Body body) const { return body==motorwayStructure_; }
    float wallMetal(jsd::Body solid,V3 normal) const;
    bool finished() const { return finished_; }
    bool skipFinishSequence();
    float elapsed() const { return float(elapsed_); }
    float countdown() const { return countdown_; }
    unsigned laps() const { return laps_; }
    static constexpr float serviceSeconds=4.f;
    float pitProgress() const { return pitSeconds_/serviceSeconds; }
    bool freeDrive() const { return freeDrive_; }
    unsigned waterRecoveries() const { return waterRecoveries_; }
    bool carLights=true;
    unsigned litIndicators(unsigned racer) const { return racer==0u?0u:racers[racer].indicator.lit(); }
    const OpenWorld* openWorld() const { return openWorld_; }
    const TerrainSurface& terrain() const { return weatherSurface_; }
    void setWeather(const WeatherFrame& frame) { weatherSurface_.setWeather(frame); }
    const RacingLine& racingLine() const;
    const WeatherFrame& weather() const { return weatherSurface_.weather(); }
    Venue venue() const { return openWorld_?openWorld_->district(racers.front().vehicle.state.position):track.venue(); }
    std::vector<RaceImpact> takeImpacts();
    std::vector<RoadsideImpact> takeRoadsideImpacts();
    void writeCheckpoint(std::ostream&) const;
    void readCheckpoint(std::istream&,RaceCheckpoint format=currentRaceCheckpoint,bool migrateFleet=false);
    const std::vector<Debris>& debris() const { return debris_; }
    std::span<const TrafficCone> trafficCones() const { return trafficCones_; }
    std::span<const RoadsideSign> roadsideSigns() const { return roadsideSigns_; }
    std::span<const std::size_t> fallenRoadsideSigns() const { return fallenSigns_; }
    const RoadsideSign* roadsideProp(unsigned appearance) const;
    jsd::BodyState roadsideState(const RoadsideSign&,float alpha) const;
    std::span<const TrafficCar> traffic() const { return traffic_.cars(); }
    // Apply between simulation steps, including when a paused game has no ticks.
    void setTrafficEnabled(bool enabled);
    bool trafficEnabled() const { return trafficEnabled_; }
    float trafficBodyVisibilityReach() const { return traffic_.bodyVisibilityReach(); }
    float trafficTailVisibilityReach() const { return traffic_.tailVisibilityReach(); }
    std::vector<TrafficHorn> takeTrafficHorns() { return traffic_.takeHorns(); }

    Track track;
    std::vector<Racer> racers;

private:
    friend struct DriveSnapshot;
    struct PassageTrace {
        std::vector<float> marks;
        float distance=-1.f, time{};
    };
    Race(Venue,CarClass,Tune,unsigned,const Order&,bool,RaceGrid,const OpenWorld*,std::optional<RaceRules>);
    Control ai(unsigned index,float dt,bool cooling=false);
    void recordPassage(unsigned index,float from,V3 previous,bool started,float running);
    std::optional<float> interval(unsigned leader,unsigned follower) const;
    void settle();
    void rescue(Racer&,bool automatic);
    void placeReset(Racer&,float distance,float lane,float sign=1.f);
    void rememberHeading();
    V3 lastDrivingHeading_{};
    V3 recoveryHeading(std::span<const V3> route) const;
    bool recoverWater(Racer&,std::span<const V3> route={});
    void collisions(float dt,DriveTimes* timing=nullptr);
    void addAccessGates(const WorldArt&);
    void updateAccessGates(float dt);
    void fragment(const Vehicle&,const Impact&,CrashPart);
    void updateDebris(float dt);
    void refreshRoadsideBodies();
    void createRoadsideBody(std::size_t);
    void removeRoadsideBody(RoadsideSign&);
    void releaseRoadsideSigns(float dt);
    void settleRoadsideSigns(float dt);
    void detachDistrictPanel(const RoadsideSign& post);
    void collideRoadside(RoadsideSign&,const jsd::Contact&,bool vehicleContact);
    bool roadsideSpawnClear(V3 center,V3 halfExtent,V3 forward) const;
    void transferBarrierImpact(const jsd::Contact&,V3 direction);
    void emitRoadsideImpact(RoadsideSign&,V3 position,V3 normal,float joules,bool broke);
    static float roadsideStrikeSpeed(const RoadsideSign&,float closingSpeed);
    jsd::PhysicsWorld world_;
    jsd::Body motorwayStructure_{};
    std::unordered_set<uint32_t> wallBodies_;
    WallContact wallContact_{};
    float wallGap_{};
    AmbientTraffic traffic_;
    bool trafficEnabled_=true;
    ParkedTraffic parking_;
    struct AccessGate {
        jsd::Body body{},blocker{};
        float previousLift{},lift{},hold{};
        bool passageOpen{};
    };
    std::array<AccessGate,airport::entryBarrierCount+northstar::entryArms.size()> accessGates_;
    double airportClock_=-1.;
    unsigned airportSeed_=0x5ca7u;
    std::vector<RaceImpact> impacts_;
    std::vector<RoadsideImpact> roadsideImpacts_;
    std::vector<Debris> debris_;
    std::vector<TrafficCone> trafficCones_;
    std::vector<RoadsideSign> roadsideSigns_;
    std::vector<std::size_t> roadsideAppearances_;
    std::unordered_map<uint32_t,std::size_t> roadsideSignBodies_;
    using RoadsideTile=std::pair<int,int>;
    std::map<RoadsideTile,std::vector<std::size_t>> roadsideSignTiles_;
    std::vector<RoadsideTile> roadsideActorTiles_, sampledActorTiles_, activeRoadsideTiles_, sampledRoadsideTiles_;
    std::vector<std::size_t> fallenSigns_, movingRoadsideSigns_;
    double roadsideTime_{};
    std::array<Driver,fieldSize> field_;
    std::array<PassageTrace,fieldSize> passages_;
    float brakingMargin_=1.f;
    double elapsed_{};
    float countdown_=3.65f,afterPlayer_{},timeout_{};
    unsigned laps_{};
    void updatePitService(float dt);
    float pitSeconds_{};
    bool finished_{},freeDrive_{},persistentCondition_{};
    const OpenWorld* openWorld_{};
    WeatherSurface weatherSurface_;
    mutable std::optional<RacingLine> racingLine_;
    const PromenadeGround* promenade_{};
    unsigned waterRecoveries_{};
};
Order initialGrid();
}
