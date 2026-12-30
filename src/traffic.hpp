#pragma once

#include "vehicle.hpp"
#include "road_markings.hpp"
#include <array>
#include <span>

namespace relay {
class CityLayout;
struct CityStreet;
struct WeatherFrame;


struct TrafficCar {
    TrafficCar(jsd::PhysicsWorld&,CarClass,Color,unsigned id);
    Vehicle vehicle;
    unsigned id;
    unsigned occupiedSeats=1u;
    bool airportDelivery{};
    const CityStreet* routeStreet{};
    int turnSignal{};
    unsigned litIndicators() const;
    float lightFadeSeconds{};
    float impactCooldown{},scrapeCooldown{};
    // Includes stopped followers, propagated from the head of the queue.
    bool waitingAtSignal() const { return redQueue; }
    bool inService() const { return serviceLine!=~0u; }
    bool atBusStop() const { return serviceDwell>0.f; }
    void respondToImpact(float severity);
    void requestHorn(bool impact=true);
private:
    friend class AmbientTraffic;
    void queueHorn(bool impact,bool sound);
    void updatePlayerHorn(float dt);
    unsigned lane{},next{};
    unsigned hornSequence{};
    unsigned serviceLine=~0u,serviceSegment{};
    float serviceDwell{};
    bool stopServed{};
    float station{},wait{},targetSpeed{},hornCooldown{},recovering{},laneError{};
    float stuckSeconds{},progressMark{},laneChangeSeconds{},queueSeconds{},changeCooldown{};
    float playerWait{},playerHornTime{};
    float indicatorPhase{};
    int laneChangeSignal{};
    bool enterNext{},sawCrossing{},hornPending{},impactHorn{};
    bool blockedByPlayer{},junctionGrant{},obstruction{},signalStop{},queued{},redQueue{};
};

struct TrafficHorn {
    unsigned id;
    V3 position;
    bool impact{};
};

class AmbientTraffic {
public:
    static constexpr unsigned maxCars=56;
    static unsigned targetPopulation(bool motorway,float urbanDensity,float hours);
    static std::span<const CarClass> parkingModels();
    static std::array<CarClass,3> visitingModels(CarClass player);
    static CarClass modelFor(unsigned seed);
    static CarClass modelAt(unsigned seed,V3 position,bool carrierFits);
    static unsigned occupantsFor(CarClass model,unsigned seed);
    static float cruiseFactor(unsigned driver);
    static constexpr float streetCruise(float posted,float driverFactor) {
        // Keep low limits for terminal roads, checkpoints and paddocks.
        return std::min(posted,50.f/3.6f)*(.90f+.10f*driverFactor);
    }
    static constexpr float governedSpeed(float speed,float governor) {
        // A zero governor means no mechanical limiter, including long GLB light trucks.
        return governor>0.f?std::min(speed,governor):speed;
    }
    static constexpr unsigned freightClass(CarClass model) {
        // Some light commercial GLBs are shorter than the importer's truck
        // threshold but still have a long wheelbase and a truck turning circle.
        if (npcGlb(model) && !publicTransport(model) && vehicleEntry(model).wheelbase>=3.6f)
            return std::max(1u,truckSize(model));
        return truckSize(model);
    }
    static constexpr float motorwayLimit(CarClass model) {
        return (freightClass(model)?80.f:100.f)/3.6f;
    }
    static void prepareNetwork();
    static unsigned publicTransportRoutes(CarClass);
    void clear(jsd::PhysicsWorld&);
    void apply(jsd::PhysicsWorld&,const TerrainSurface&,const Vehicle& player,const WeatherFrame&,float dt,
               std::span<const V3> reservedLane={});
    void finishTick(jsd::PhysicsWorld&);
    std::span<TrafficCar> cars() { return cars_; }
    std::span<const TrafficCar> cars() const { return cars_; }
    float bodyVisibilityReach() const { return bodyVisibilityReach_; }
    float tailVisibilityReach() const { return tailVisibilityReach_; }
    TrafficCar* find(jsd::Body);
    std::vector<TrafficHorn> takeHorns();
private:
    friend struct DriveSnapshot;
    void plan(jsd::PhysicsWorld&,const Vehicle& player,const WeatherFrame&,std::span<const V3> reservedLane);
    bool passObstruction(jsd::PhysicsWorld&,TrafficCar&,const Vehicle& player,const WeatherFrame&);
    bool recoverLane(jsd::PhysicsWorld&,TrafficCar&,const Vehicle& player);
    std::vector<TrafficCar> cars_;
    unsigned spawnSerial_{};
    bool initialPopulation_=true;
    float spawnTime_{},planTime_{};
    float bodyVisibilityReach_=182.f,tailVisibilityReach_=309.f;
};
}
