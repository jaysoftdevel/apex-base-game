#include "race.hpp"
#include "northstar.hpp"
#include "legacy_vehicle_limits.hpp"

#include <jsd/project.hpp>
#include <algorithm>
#include <cmath>
#include <sstream>
#include <stdexcept>
#include <fstream>
#include <numeric>
#include "race/timing.hpp"

namespace relay {

using namespace race_detail;

namespace {
template<class Before>
Order sortField(std::size_t count,Before before) {
    Order sorted{};
    std::iota(sorted.begin(),sorted.end(),0u);
    // At most eight racers. Insertion keeps ties in field order without
    // allocating the temporary buffer of the general-purpose stable sort.
    for (std::size_t i=1;i<count;++i) {
        const unsigned racer=sorted[i];
        std::size_t position=i;
        while (position>0 && before(racer,sorted[position-1])) {
            sorted[position]=sorted[position-1];
            --position;
        }
        sorted[position]=racer;
    }
    return sorted;
}
}

Order initialGrid() { return {1,2,3,4,0,6,5,7}; }
unsigned Progress::lap(const Track& track,unsigned total) const {
    return std::min(total,1u+unsigned(std::max(0,passed-1)/track.gateCount()));
}
float Progress::completion(const Track& track,unsigned totalLaps) const {
    if (finish>0.f) return 1.f;
    if (!started() || totalLaps==0) return 0.f;
    return rf::clamp(distance/(track.length()*float(totalLaps)),0.f,.9999f);
}
void Progress::relocate(const Track& track,V3 position) {
    previous=position;
    projection=track.project(position);
}
void Progress::update(const Track& track,V3 position,float elapsed,unsigned totalLaps,float tickSeconds) {
    const V3 from=previous;
    relocate(track,position);
    if (done())
        return;
    // Northstar's working lane crosses the very same timing planes as the
    // main straight. Accept only the surveyed strip and retain gate order,
    // direction, height and anti-teleport checks on both routes.
    const auto onPit=[&](V3 p) {
        return northstarRace(track.venue()) && p.z>northstar::origin.z+214.f &&
            std::abs(p.x-northstar::origin.x)<231.f &&
            std::abs(p.y-northstar::origin.y)<4.f &&
            northstar::edge(p,northstar::Route::Pit)<=.12f;
    };
    const float next=track.gateDistance(passed);
    const auto gate=track.at(next);
    V3 forward=gate.tangent;
    forward.y=0;
    const float a=rf::dot(from-gate.position,forward);
    const float b=rf::dot(position-gate.position,forward);
    if (a<=0 && b>0 && b-a<10.f && std::abs(track.gap(track.wrap(next),projection.s))<13.f) {
        const float fraction=-a/(b-a);
        const V3 crossing=rf::mix(from,position,fraction);
        const float lateral=rf::dot(crossing-gate.position,gate.side);
        if ((std::abs(lateral)<=track.gateHalfWidth(passed)+.12f || onPit(crossing)) &&
            std::abs(crossing.y-gate.position.y)<4.f) {
            if (passed%track.gateCount()==0) {
                const float crossedAt=std::max(0.f,elapsed-tickSeconds*(1.f-fraction));
                if (passed>0) {
                    const float time=crossedAt-lapStart;
                    lastLap=time;
                    best=best>0?std::min(time,best):time;
                    if (passed>=int(totalLaps)*track.gateCount())
                        finish=crossedAt;
                }
                lapStart=crossedAt;
            }
            ++passed;
        }
    }
    if (projection.distance<track.edgeOffset()+.40f || onPit(position)) {
        const float checkpoint=track.gateDistance(passed);
        const float previousGate=passed>0?track.gateDistance(passed-1):-35.f;
        const float span=checkpoint-previousGate;
        const float delta=track.gap(track.wrap(checkpoint),projection.s);
        if (delta>=-span-7.f && delta<12.f)
            distance=checkpoint+rf::clamp(delta,-span,0.f);
    }
    if (finish>0)
        distance=track.length()*float(totalLaps);
}

void Championship::start(CarClass car,Tune selected,DriverSkill skill) {
    difficulty=skill;
    model=car;
    tune=selected;
    round=0;
    active=true;
    entries={};
}
void Championship::score(std::span<const unsigned> order,const std::array<bool,fieldSize>& classified) {
    if (!active || round>=roundCount)
        return;
    for (unsigned rank=0;rank<order.size();++rank) {
        const unsigned id=order[rank];
        auto& entry=entries[id];
        entry.rankSum+=int(rank+1);
        if (classified[id]) {
            entry.points+=racePoints[rank];
            entry.wins+=rank==0;
            entry.podiums+=rank<=2;
        }
    }
    ++round;
}
Order Championship::standings() const {
    if (!round)
        return initialGrid();
    return sortField(entries.size(),[this](unsigned a,unsigned b) {
        const Entry& left=entries[a];
        const Entry& right=entries[b];
        if (left.points!=right.points) return left.points>right.points;
        if (left.wins!=right.wins) return left.wins>right.wins;
        if (left.podiums!=right.podiums) return left.podiums>right.podiums;
        return left.rankSum<right.rankSum;
    });
}
void Championship::write(std::ostream& out) const {
    out<<"APEX_RELAY_SERIES "<<seriesFormatVersion<<'\n'<<active<<' '<<round<<' '<<unsigned(model)<<' '<<unsigned(difficulty)<<' ';
    writeTune(out,tune)<<'\n';
    for (const auto& entry:entries)
        out<<entry.points<<' '<<entry.wins<<' '<<entry.podiums<<' '<<entry.rankSum<<'\n';
}
bool Championship::save(const std::filesystem::path& path) const {
    std::ostringstream stream;
    write(stream);
    try { jsd::project::atomicWrite(path,stream.str()); }
    catch (const std::exception&) { return false; }
    return true;
}
bool Championship::load(const std::filesystem::path& path) {
    std::ifstream in(path);
    return read(in);
}
bool Championship::read(std::istream& in) {
    Championship next;
    unsigned version{}, modelIndex{};
    std::string magic;
    if (!(in>>magic>>version) || magic!="APEX_RELAY_SERIES" || version<1 || version>maxReadableSeriesVersion)
        return false;
    const unsigned slots=version>=5?checkpointCarSlots(RaceCheckpoint(version-1)):retiredCarCount;
    unsigned difficultyIndex=unsigned(DriverSkill::Skilled);
    if (!(in>>next.active>>next.round>>modelIndex) || next.round>roundCount ||
        modelIndex>=slots ||
        (version>=4 && (!(in>>difficultyIndex) || difficultyIndex>=driverSkillCount)) ||
        !readTune(in,next.tune,version>superchargerCheckpointVersion?TuneFormat::Supercharger:
            version>=3?TuneFormat::Nitrous:version==2?TuneFormat::Parts:TuneFormat::Maps))
        return false;
    if (version<5) next.tune={};
    else next.model=CarClass(modelIndex);
    next.difficulty=DriverSkill(difficultyIndex);
    for (auto& entry:next.entries) {
        if (!(in>>entry.points>>entry.wins>>entry.podiums>>entry.rankSum) || entry.points<0 || entry.points>int(next.round)*25 ||
            entry.wins<0 || entry.wins>int(next.round) || entry.podiums<entry.wins || entry.podiums>int(next.round) ||
            entry.rankSum<(version<3?int(next.round):0) || entry.rankSum>int(next.round*fieldSize))
            return false;
    }
    *this=next;
    return true;
}

Order Race::order() const {
    return sortField(racers.size(),[this](unsigned a,unsigned b) {
        const auto& left=racers[a].progress;
        const auto& right=racers[b].progress;
        if (left.finish>0 || right.finish>0) {
            if (left.finish==0 || right.finish==0)
                return left.finish>0;
            return left.finish<right.finish;
        }
        if (left.retired!=right.retired)
            return !left.retired;
        return left.distance>right.distance;
    });
}
void Race::recordPassage(unsigned index,float from,V3 previous,bool started,float running) {
    const auto& racer=racers[index];
    const auto& progress=racer.progress;
    if (!progress.started() || progress.retired) return;
    auto& trace=passages_[index];
    float fromTime=float(elapsed_-double(running));
    if (!started) {
        trace.distance=from=0.f;
        trace.time=fromTime=progress.lapStart;
        trace.marks.assign(1u,progress.lapStart);
    }

    const float to=progress.distance;
    if (to+.65f<trace.distance) {
        // A recovery or reversal can move a racer back across measured positions.
        // Keep the earlier marks and measure the next forward crossing again.
        const auto retained=std::size_t(std::max(0.f,to)/timingSpacing)+1u;
        if (trace.marks.size()>retained) trace.marks.resize(retained);
        trace.distance=missedPassage;
        trace.time=0.f;
    }
    if (to<=std::max({0.f,from,trace.distance})) return;
    const float advance=to-from;
    if (advance>.80f && advance>.50f+2.25f*rf::flatDistance(previous,racer.vehicle.state.position))
        return;

    const float now=progress.finish>0.f?progress.finish:elapsed();
    const auto first=std::size_t(std::max({0.f,from,trace.distance})/timingSpacing)+1u;
    const auto last=std::size_t(to/timingSpacing);
    if (first<=last) {
        if (trace.marks.size()<=last) trace.marks.resize(last+1u,missedPassage);
        for (auto i=first;i<=last;++i) {
            const float distance=float(i)*timingSpacing;
            trace.marks[i]=rf::mix(std::min(fromTime,now),now,rf::clamp((distance-from)/advance));
        }
    }
    trace.distance=to;
    trace.time=now;
}

std::optional<float> Race::interval(unsigned leader,unsigned follower) const {
    const auto& front=racers[leader].progress;
    const auto& rear=racers[follower].progress;
    if (front.finish>0.f && rear.finish>0.f) return std::max(0.f,rear.finish-front.finish);
    if (!front.started() || !rear.started() || rear.distance<0.f) return {};
    const auto& trace=passages_[leader];
    const auto mark=std::size_t(rear.distance/timingSpacing);
    if (mark>=trace.marks.size() || trace.marks[mark]==missedPassage) return {};
    if (front.distance-rear.distance<.05f) return 0.f;

    // Compare the trailing car's race clock with the leader's passage at the same
    // course position. Interpolate between marks or the last measured position.
    const float low=float(mark)*timingSpacing;
    float passedAt=trace.marks[mark];
    if (rear.distance>low) {
        const bool next=mark+1u<trace.marks.size() && trace.marks[mark+1u]!=missedPassage;
        const float high=next?low+timingSpacing:trace.distance;
        if (high<rear.distance || high>low+timingSpacing) return {};
        passedAt=rf::mix(passedAt,next?trace.marks[mark+1u]:trace.time,(rear.distance-low)/(high-low));
    }
    return std::max(0.f,elapsed()-passedAt);
}

RivalIntervals Race::rivalIntervals(const Order& sorted) const {
    RivalIntervals result;
    bool playerSeen=false;
    for (unsigned index=0;index<racers.size();++index) {
        const auto id=sorted[index];
        if (id==0) {
            if (racers.front().progress.retired) return {};
            playerSeen=true;
        } else if (!racers[id].progress.retired) {
            if (playerSeen) {
                result.behind=RivalInterval{id,interval(0,id)};
                break;
            }
            result.ahead=RivalInterval{id,std::nullopt};
        }
    }
    if (result.ahead) result.ahead->seconds=interval(result.ahead->racer,0);
    return result;
}
std::array<bool,fieldSize> Race::classified() const {
    std::array<bool,fieldSize> result{};
    for (unsigned i=0;i<racers.size();++i)
        result[i]=racers[i].progress.finish>0;
    return result;
}

} // namespace relay
