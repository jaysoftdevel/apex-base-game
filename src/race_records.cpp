#include "race_records.hpp"
#include "legacy_vehicle_limits.hpp"

#include <cmath>
#include <fstream>
#include <iterator>
#include <jsd/project.hpp>
#include <sstream>
#include <stdexcept>

namespace relay {
namespace {
constexpr unsigned maxTime=86'400'000;
constexpr unsigned maxEvents=venueCount*(3+2*performanceClassCount*driverSkillCount);

bool validKey(RaceEventKey key) {
    return unsigned(key.venue)<venueCount && unsigned(key.format)<unsigned(RaceFormat::Count) &&
        unsigned(key.performance)<performanceClassCount && unsigned(key.skill)<driverSkillCount &&
        (usesRaceRules(key.format) || (key.performance==PerformanceClass::Street && key.skill==DriverSkill::Rookie));
}

bool validTime(const TimeRecord& time,unsigned limit=carCount) {
    return time.time>0 && time.time<=maxTime && time.lap>0 && time.lap<=time.time &&
        unsigned(time.car)<limit && time.place>0 && time.place<=time.entries && time.entries<=8;
}
}

RaceEventKey raceEventKey(Venue venue,RaceFormat format,std::optional<RaceRules> rules) {
    RaceEventKey key{venue,format};
    if (rules && usesRaceRules(format)) {
        key.performance=rules->performance;
        key.skill=rules->skill;
    }
    return key;
}

unsigned raceEventLaps(RaceEventKey key) {
    return usesRaceRules(key.format)?eventLaps(key.venue,key.performance):trackInfo(key.venue).laps;
}

unsigned timeMilliseconds(double seconds) {
    return std::isfinite(seconds) && seconds>0.0 && seconds<=double(maxTime)*.001?
        unsigned(std::llround(seconds*1000.0)):0u;
}

const EventLeaderboard* RaceRecords::find(RaceEventKey key) const {
    const auto at=boards_.find(key);
    return at==boards_.end()?nullptr:&at->second;
}

unsigned RaceRecords::courseBest(Venue venue,unsigned laps) const {
    unsigned best=0;
    for (const auto& [key,board]:boards_) {
        if (key.venue!=venue || raceEventLaps(key)!=laps || board.runs.empty()) continue;
        const unsigned time=board.runs.front().time;
        if (!best || time<best) best=time;
    }
    return best;
}

RecordedRun RaceRecords::record(RaceEventKey key,TimeRecord time) {
    if (!validKey(key) || !validTime(time) || retiredConcept(unsigned(time.car)))
        throw std::invalid_argument("Invalid classified race time");
    auto& board=boards_[key];
    auto& runs=board.runs;
    const bool bestTime=runs.empty() || time.time<runs.front().time;
    const bool bestLap=!board.bestLap || time.lap<board.bestLap;
    if (bestLap) board.bestLap=time.lap;
    const auto at=std::upper_bound(runs.begin(),runs.end(),time.time,
        [](unsigned clock,const TimeRecord& run){ return clock<run.time; });
    const auto rank=unsigned(at-runs.begin())+1u;
    if (rank>eventRankingSize) return {0,false,bestLap};
    runs.insert(at,time);
    if (runs.size()>eventRankingSize) runs.pop_back();
    return {rank,bestTime,bestLap};
}

void RaceRecords::save(const std::filesystem::path& path) const {
    std::ostringstream out;
    out<<"AR_RECORDS_2 "<<boards_.size()<<'\n';
    for (const auto& [event,board]:boards_) {
        out<<unsigned(event.venue)<<' '<<unsigned(event.format)<<' '<<unsigned(event.performance)<<' '<<unsigned(event.skill)
            <<' '<<board.bestLap<<' '<<board.runs.size()<<'\n';
        for (const auto& run:board.runs)
            out<<run.time<<' '<<run.lap<<' '<<unsigned(run.car)<<' '<<run.place<<' '<<run.entries<<'\n';
    }
    if (std::filesystem::is_regular_file(path)) {
        std::ifstream previous(path,std::ios::binary);
        std::string version;
        auto backup=path;
        backup+=".previous";
        if (previous>>version && version=="AR_RECORDS_1" && !std::filesystem::exists(backup)) {
            previous.seekg(0);
            const std::string bytes{std::istreambuf_iterator<char>(previous),std::istreambuf_iterator<char>()};
            jsd::project::atomicWrite(backup,bytes);
        }
    }
    jsd::project::atomicWrite(path,out.str());
}

RaceRecords RaceRecords::load(const std::filesystem::path& path) {
    RaceRecords result;
    if (!std::filesystem::exists(path)) return result;
    if (std::filesystem::file_size(path)>96*1024) throw std::runtime_error("Race records file is too large");
    std::ifstream in(path);
    std::string version;
    unsigned count=0;
    if (!(in>>version>>count) || (version!="AR_RECORDS_2" && version!="AR_RECORDS_1") || count>maxEvents)
        throw std::runtime_error("Invalid race records header");
    if (version=="AR_RECORDS_1") return result;
    for (unsigned i=0;i<count;++i) {
        unsigned venue=0,format=0,performance=0,skill=0,lap=0,runs=0;
        if (!(in>>venue>>format>>performance>>skill>>lap>>runs) || runs==0 || runs>eventRankingSize || lap==0)
            throw std::runtime_error("Invalid event standings");
        const RaceEventKey key{Venue(venue),RaceFormat(format),PerformanceClass(performance),DriverSkill(skill)};
        if (!validKey(key) || result.boards_.contains(key)) throw std::runtime_error("Invalid or duplicate race event");
        auto& board=result.boards_[key];
        board.bestLap=lap;
        bool retiredBestLap=false;
        unsigned previousTime{};
        for (unsigned row=0;row<runs;++row) {
            TimeRecord time;
            unsigned car=0;
            if (!(in>>time.time>>time.lap>>car>>time.place>>time.entries))
                throw std::runtime_error("Incomplete race time");
            time.car=CarClass(car);
            if (!validTime(time,std::max(carCount,conceptFleetEnd)) || time.lap<lap || time.time<previousTime)
                throw std::runtime_error("Invalid race time");
            previousTime=time.time;
            if (retiredConcept(car)) retiredBestLap|=time.lap==lap;
            else board.runs.push_back(time);
        }
        // A faster, unranked lap has no car ID. Preserve it unless the retirement
        // actually removes the recorded lap, then use the fastest surviving entry.
        if (retiredBestLap && !board.runs.empty())
            board.bestLap=std::ranges::min_element(board.runs,{},&TimeRecord::lap)->lap;
    }
    std::erase_if(result.boards_,[](const auto& entry) { return entry.second.runs.empty(); });
    if ((in>>std::ws).peek()!=std::char_traits<char>::eof())
        throw std::runtime_error("Unexpected data after race records");
    return result;
}
}
