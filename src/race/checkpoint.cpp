#include "race.hpp"
#include "paint_finishes.hpp"
#include "legacy_vehicle_limits.hpp"

#include <jsd/project.hpp>
#include <algorithm>
#include <cmath>
#include <sstream>
#include <stdexcept>
#include <fstream>
#include <map>
#include <numeric>
#include <tuple>
#include <utility>
#include <vector>
#include "race/timing.hpp"

namespace relay {

using namespace race_detail;

namespace {
std::ostream& writeVector(std::ostream& out,V3 value) {
    return out<<value.x<<' '<<value.y<<' '<<value.z<<' ';
}
void readVector(std::istream& in,V3& value) {
    in>>value.x>>value.y>>value.z;
}
bool within(float value,float lower,float upper) {
    return std::isfinite(value) && value>=lower && value<=upper;
}
bool saneVector(V3 value,float limit) {
    return within(value.x,-limit,limit) && within(value.y,-limit,limit) && within(value.z,-limit,limit);
}
float highwayRestoreLift(const Vehicle& car,const jsd::BodyState& saved) {
    // The survey can raise an existing deck by up to 1.25 m. Allow a small
    // suspension margin without mistaking the street below for the deck.
    constexpr float maxLift=1.45f;
    const auto deck=cityLayout().highway().contact(saved.position,maxLift);
    if (!deck || std::abs(rf::dot(saved.velocity,deck->normal))>1.5f) return 0.f;
    const auto& spec=car.spec();
    if (deck->height-(saved.position.y-spec.halfHeight)<=.15f) return 0.f;
    const auto orientation=rf::compose({},rf::normalize(saved.rotation));
    if (rf::transformVector(orientation,{0,1,0}).y<.94f) return 0.f;
    const float ride=std::max(spec.halfHeight,spec.ride+car.setup.rideOffset);
    const float lift=deck->height+ride+.025f-saved.position.y;
    return lift<=maxLift?lift:0.f;
}
}
void Race::writeCheckpoint(std::ostream& out) const {
    out<<racers.size()<<' '<<countdown_<<' '<<elapsed_<<' '<<afterPlayer_<<' '<<waterRecoveries_<<'\n';
    for (const auto& racer:racers) {
        const auto& v=racer.vehicle;
        const auto& p=racer.progress;
        out<<unsigned(v.model)<<' '<<v.fuel<<' '<<v.gear<<' '<<v.rpm<<' '<<v.steering<<' '<<v.tireHeat
           <<' '<<v.nitrousKg<<' '<<v.bodyDirt<<' '<<v.bodyWetness<<' ';
        for (auto option:v.bodyStyle.options) out<<unsigned(option)<<' ';
        out<<unsigned(v.bodyStyle.paint)<<' ';
        writeVector(out,v.state.position);
        writeVector(out,v.state.velocity);
        writeVector(out,v.state.angularVelocity);
        const auto q=v.state.rotation;
        out<<q.x<<' '<<q.y<<' '<<q.z<<' '<<q.w<<'\n';
        for (const auto& wheel:v.wheels)
            out<<wheel.omega<<' '<<wheel.angle<<' '<<wheel.steer<<' '<<wheel.temperature<<' '<<wheel.brakeHeat<<' '<<wheel.soil<<' ';
        out<<'\n';
        out<<p.passed<<' '<<p.distance<<' '<<p.lapStart<<' '<<p.best<<' '<<p.lastLap<<' '<<p.finish<<' '<<p.retired<<' ';
        writeVector(out,p.previous)<<'\n';
        out<<racer.recoveries<<' '<<racer.consecutiveRescues<<' '<<racer.lastRescueAt<<' '
           <<racer.steerMemory<<' '<<racer.advanceMark<<' '<<racer.withoutProgress<<' '<<racer.caution<<'\n';
        writeWear(out,v.damage);
        out<<'\n';
    }
    if (racers.size()>1u) {
        out<<"RIVAL_TIMING\n";
        for (const auto& passage:std::span(passages_).first(racers.size())) {
            out<<passage.distance<<' '<<passage.time<<' '<<passage.marks.size();
            for (float time:passage.marks) out<<' '<<time;
            out<<'\n';
        }
    }
    out<<"PART_FINISHES\n";
    for (const auto& racer:racers) writePartFinishes(out,racer.vehicle.bodyStyle)<<'\n';
}
unsigned checkpointCarSlots(RaceCheckpoint format) {
    if (format>=RaceCheckpoint::Mustang && format<=maxReadableRaceCheckpoint)
        return std::min(std::max(carCount,conceptFleetEnd),unsigned(format)-unsigned(RaceCheckpoint::Mustang)+1u-
            unsigned(unsigned(format)>=superchargerCheckpointVersion)-unsigned(unsigned(format)>=paintCheckpointVersion)-
            unsigned(unsigned(format)>=partFinishCheckpointVersion));
    return retiredCarCount;
}

void Race::readCheckpoint(std::istream& in,RaceCheckpoint format,bool migrateFleet) {
    const auto invalid=[] { throw std::runtime_error("Invalid race checkpoint"); };
    const bool previousRoster=format<RaceCheckpoint::Mustang;
    const bool earliest=format==RaceCheckpoint::LegacyRoster;
    std::size_t count{};
    if (!(in>>count>>countdown_>>elapsed_>>afterPlayer_>>waterRecoveries_) || count!=racers.size() ||
        !within(countdown_,0.f,3.65f) || !std::isfinite(elapsed_) || elapsed_<0 || elapsed_>1e8 ||
        !within(afterPlayer_,0.f,float(elapsed_))) invalid();
    std::vector<bool> discardFitment;
    discardFitment.reserve(racers.size());
    const float maxDistance=track.length()*float(laps_+2u)+100.f;
    for (auto& racer:racers) {
        auto& v=racer.vehicle;
        auto& p=racer.progress;
        unsigned model{};
        const auto sourceSlots=earliest?earlyCheckpointRide.size():priorCheckpointRide.size();
        if (!(in>>model)) invalid();
        const bool rival=&racer!=&racers.front();
        // In old checkpoints traffic IDs followed the saved catalog sentinel.
        // Decode before testing playable IDs. Slots 53-55 are now production cars.
        const unsigned trafficFirst=format==RaceCheckpoint(37)?32u:format==RaceCheckpoint(58)?53u:
            format==currentRaceCheckpoint?unsigned(CarClass::GritlineCompact):0u;
        const auto trafficModels=unsigned(CarClass::Portliner)-unsigned(CarClass::GritlineCompact);
        if (rival && trafficFirst && model>=trafficFirst && model<trafficFirst+trafficModels)
            model=unsigned(CarClass::GritlineCompact)+(model-trafficFirst);
        const bool trafficModel=rival && trafficFirst &&
            model<unsigned(CarClass::Portliner) && trafficVariant(CarClass(model));
        if (!trafficModel && model>=(previousRoster?sourceSlots:checkpointCarSlots(format))) invalid();
        const bool changedModel=!previousRoster && model!=unsigned(v.model);
        if (changedModel && !migrateFleet) invalid();
        discardFitment.push_back(changedModel);
        const auto& spec=v.spec();
        const auto source=changedModel?(trafficModel?carSpec(CarClass(model)):checkpointVehicleSpec(CarClass(model))):spec;
        const bool legacyRival=rival && migrateFleet;
        const bool recalibrated=migrateFleet && source.stats && !previousRoster;
        const float maxFuel=previousRoster?150.f:recalibrated?savedTankLimit(source):source.tank;
        const int maxGear=(previousRoster || recalibrated)?9:source.gearCount;
        const float maxRpm=previousRoster?19500.f:recalibrated?33000.f:source.redline*2.f;
        const float maxNitrous=previousRoster || changedModel || legacyRival?20.f:
            (recalibrated?savedNitrousLimit(spec,v.setup.nitrousCapacity):v.setup.nitrousCapacity)+.001f;
        if (!(in>>v.fuel>>v.gear>>v.rpm>>v.steering>>v.tireHeat>>v.nitrousKg>>v.bodyDirt>>v.bodyWetness) ||
            !within(v.fuel,0.f,maxFuel) || v.gear < -1 || v.gear>maxGear ||
            !within(v.rpm,0.f,maxRpm) || !within(v.steering,-2.f,2.f) || !within(v.tireHeat,0.f,5.f) ||
            !within(v.nitrousKg,0.f,maxNitrous) || !within(v.bodyDirt,0.f,1.f) ||
            !within(v.bodyWetness,0.f,1.f)) invalid();
        if (recalibrated) {
            v.fuel=std::min(v.fuel,source.tank);
            v.gear=std::min(v.gear,source.gearCount);
            v.rpm=rf::clamp(v.rpm,source.idle,source.redline*1.10f);
            v.nitrousKg=std::min(v.nitrousKg,v.setup.nitrousCapacity);
        }
        for (unsigned part=0;part<bodyPartCount;++part) {
            unsigned index{};
            if (!(in>>index) || index>=bodyOptionsFor(BodyPart(part))) invalid();
            v.bodyStyle.options[part]=static_cast<unsigned char>(index);
        }
        v.bodyStyle.paint=0;
        v.bodyStyle.finishes={};
        if (unsigned(format)>=paintCheckpointVersion) {
            unsigned paint{};
            if (!(in>>paint) || !validPaint(paint)) invalid();
            v.bodyStyle.paint=static_cast<unsigned char>(paint);
        }
        jsd::BodyState state;
        readVector(in,state.position);
        readVector(in,state.velocity);
        readVector(in,state.angularVelocity);
        auto& q=state.rotation;
        in>>q.x>>q.y>>q.z>>q.w;
        if (!in || !saneVector(state.position,10000.f) || !saneVector(state.velocity,500.f) ||
            !saneVector(state.angularVelocity,100.f) || !within(q.x*q.x+q.y*q.y+q.z*q.z+q.w*q.w,.98f,1.02f)) invalid();
        for (auto& wheel:v.wheels) {
            if (!(in>>wheel.omega>>wheel.angle>>wheel.steer>>wheel.temperature>>wheel.brakeHeat>>wheel.soil) ||
                !within(wheel.omega,-20000.f,20000.f) || !within(wheel.angle,-1e8f,1e8f) || !within(wheel.steer,-2.f,2.f) ||
                !within(wheel.temperature,0.f,5.f) || !within(wheel.brakeHeat,0.f,5.f) || !within(wheel.soil,0.f,1.f)) invalid();
        }
        in>>p.passed>>p.distance>>p.lapStart>>p.best>>p.lastLap>>p.finish>>p.retired;
        readVector(in,p.previous);
        if (!in || p.passed < 0 || p.passed>(track.gateCount()*int(laps_+1u)+1) || !within(p.distance,-maxDistance,maxDistance) ||
            !within(p.lapStart,0.f,float(elapsed_)) || !within(p.best,0.f,float(elapsed_)) ||
            !within(p.lastLap,0.f,float(elapsed_)) || !within(p.finish,0.f,float(elapsed_)) || !saneVector(p.previous,10000.f)) invalid();
        if (!(in>>racer.recoveries>>racer.consecutiveRescues>>racer.lastRescueAt>>racer.steerMemory>>racer.advanceMark
                >>racer.withoutProgress>>racer.caution) || !within(racer.lastRescueAt,-1e8f,1e8f) ||
            !within(racer.steerMemory,-2.f,2.f) || !within(racer.advanceMark,-maxDistance,maxDistance) ||
            !within(racer.withoutProgress,0.f,1e8f) || !within(racer.caution,0.f,1e8f)) invalid();
        readWear(in,v.damage);
        if (changedModel) {
            state.position.y+=spec.ride-source.ride;
            v.fuel=v.fuel/source.tank*spec.tank;
            v.gear=std::min(v.gear,spec.gearCount);
            const auto rpmFraction=rf::clamp((v.rpm-source.idle)/(source.redline-source.idle));
            v.rpm=spec.idle+(spec.redline-spec.idle)*rpmFraction;
        }
        if (changedModel || legacyRival) v.nitrousKg=std::min(v.nitrousKg,v.setup.nitrousCapacity);
        if (previousRoster) {
            state.position.y+=spec.ride-(earliest?earlyCheckpointRide[model]:priorCheckpointRide[model]);
            v.fuel=std::min(v.fuel,spec.tank);
            v.gear=std::min(v.gear,spec.gearCount);
            v.rpm=rf::clamp(v.rpm,spec.idle,spec.redline);
            v.nitrousKg=0;
            v.bodyStyle={};
        }
        if (previousRoster || changedModel) {
            v.damage.detached=0;
            v.damage.hoodLost=v.damage.wingLost=false;
            v.damage.scarCount=0;
        }
        const float lift=highwayRestoreLift(v,state);
        state.position.y+=lift;
        p.previous.y+=lift;
        p.projection=track.project(state.position);
        v.restoreMotion(world_,state);
        v.settleWheelContacts(terrain());
    }
    passages_={};
    if (format>=RaceCheckpoint::RivalTiming && racers.size()>1u) {
        std::string tag;
        if (!(in>>tag) || tag!="RIVAL_TIMING") invalid();
        const float total=track.length()*float(laps_);
        const auto maxMarks=std::size_t(total/timingSpacing)+1u;
        for (auto& passage:std::span(passages_).first(racers.size())) {
            std::size_t marks{};
            if (!(in>>passage.distance>>passage.time>>marks) || marks>maxMarks ||
                (passage.distance!=missedPassage && !within(passage.distance,0.f,total)) ||
                !within(passage.time,0.f,elapsed())) invalid();
            passage.marks.resize(marks);
            float previous=0.f;
            for (auto& time:passage.marks) {
                if (!(in>>time) || (time!=missedPassage && !within(time,previous,elapsed()))) invalid();
                if (time!=missedPassage) previous=time;
            }
        }
    }
    if (unsigned(format)>=partFinishCheckpointVersion) {
        std::string tag;
        if (!(in>>tag) || tag!="PART_FINISHES") invalid();
        for (auto& racer:racers) if (!readPartFinishes(in,racer.vehicle.bodyStyle)) invalid();
    }
    // Resuming a current car is not a migration. Discard old parts only
    // when the checkpoint predates stable IDs or a vehicle was replaced.
    if (migrateFleet) {
        for (unsigned i=0;i<racers.size();++i)
            if (previousRoster || discardFitment[i]) racers[i].vehicle.bodyStyle.retainPaint();
    }
}

} // namespace relay
