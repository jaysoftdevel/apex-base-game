#pragma once

#include "vehicle.hpp"
#include <algorithm>
#include <array>
#include <cstdint>
#include <optional>
#include <vector>

namespace relay::scene_detail {

// Only the owner thread reads or updates this demand. It never keeps a
// pointer to a TrafficCar or to a simulation frame across a physics tick.
struct TrafficStream {
    static constexpr unsigned role(CarClass model) {
        return publicTransport(model)?3u:std::min(truckSize(model),2u);
    }
    using Pool=std::array<std::optional<CarClass>,4>;
    static Pool representatives(CarClass player,bool moving,bool parking) {
        Pool result{};
        if (!moving && !parking) return result;
        // A medium car makes a better stand-in for either extreme than
        // the smallest city car. Prefer the actual installed traffic fleet
        // over compatibility slots, as the simulation does.
        constexpr std::array idealLength{4.45f,7.f,13.f,12.f};
        const auto consider=[&](CarClass model) {
            if (!installedTraffic(model)) return;
            const auto group=role(model);
            if (group && !moving) return;
            auto& current=result[group];
            if (current && !npcGlb(model) && npcGlb(*current)) return;
            const auto score=[&](CarClass c) { return std::abs(carSpec(c).length-idealLength[group]); };
            if (!current || score(model)<score(*current)) current=model;
        };
        for (auto i=firstNpc;i<carModelCount;++i) consider(CarClass(i));
        for (auto i=unsigned(CarClass::GritlineCompact);i<firstNpc;++i) consider(CarClass(i));
        // A player-only checkout has no dedicated passenger car.
        if (!result[0]) result[0]=player;
        return result;
    }

    Pool resident{};
    std::optional<CarClass> next;
    float best{};
    std::vector<std::uint64_t> previous,closeStandIns;
    bool enabled{};
    void cut() {
        next.reset();
        previous.clear();
        closeStandIns.clear();
    }
    void begin() {
        previous.swap(closeStandIns);
        closeStandIns.clear();
        next.reset();
    }
    // Nearest visible bodies win. Cars approaching the drawing range
    // outrank receding or hidden ones. Rebuild demand every frame so
    // a camera cut or a benchmark seek cannot leave a long obsolete FIFO.
    void request(CarClass model,float rank) {
        if (!next || rank<best) {
            next=model;
            best=rank;
        }
    }
    bool useStandIn(bool ready,std::uint64_t id,float distance,bool visible) {
        const bool close=visible && distance<35.f;
        if (ready && (!close || std::ranges::find(previous,id)==previous.end())) return false;
        // Do not change the outline of a car alongside the player. Hand
        // over to the true model once it exits the view or moves away.
        if (close) closeStandIns.push_back(id);
        return true;
    }
    static Mat4 fit(const Mat4& pose,const CarSpec& target,const CarSpec& source) {
        const V3 scale{target.width/source.width,target.height/source.height,target.length/source.length};
        // Both models rotate around their respective centres of mass.
        // Match ground level, footprint and height without moving physics.
        return pose*rf::compose({0,source.ride*scale.y-target.ride,
            source.massCenter()*scale.z-target.massCenter()},{},scale);
    }
};

} // namespace relay::scene_detail
