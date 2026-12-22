// Offline leaderboard generation. Run with an output directory and optional
// job IDs (difficulty index * venueCount + venue ID). The normal race loop handles gridding, recovery, timing and DNFs.
#include "race.hpp"
#include "race_records.hpp"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>

using namespace relay;
namespace {
void run(const std::filesystem::path& out,unsigned id,DriverSkill difficulty) {
    if (id>=venueCount) throw std::invalid_argument("Invalid course");
    const auto venue=Venue(id);
    const auto& info=trackInfo(venue);
    // Pick a legal stock entry, preferring the middle of the class window.
    const auto target=(info.minimumClass+info.maximumClass)/2u;
    unsigned best=~0u;
    auto model=productionCar;
    for (auto c:playableCars) {
        const auto rank=careerCarRating(c).raceClass;
        if (!raceAllows(venue,rank)) continue;
        const unsigned delta=std::max(rank,target)-std::min(rank,target);
        if (delta<best) { best=delta; model=c; }
    }
    if (best==~0u) throw std::runtime_error("No eligible car for "+std::string(info.name));
    const auto key=raceEventKey(venue,RaceFormat::CityEvent);
    const auto laps=raceEventLaps(key);
    std::cout<<"Starting "<<id<<"  "<<info.name<<"  "<<laps<<" laps"<<std::endl;
    Race race(venue,model,{},laps,initialGrid(),false,RaceGrid::Full,
        RaceRules{performanceClass(model),difficulty});
    WeatherFrame weather;
    weather.wind={}; weather.hours=14.f;
    race.setWeather(weather);
    unsigned ticks=0;
    while (!race.finished()) {
        race.tick(1.f/240.f,{},true);
        race.takeImpacts();
        ++ticks;
    }
    std::ofstream file(out/(std::to_string(unsigned(difficulty))+"-"+std::to_string(id)+".csv"));
    file.exceptions(std::ios::badbit|std::ios::failbit);
    file<<"venue,laps,position,driver,model,total_ms,lap_ms,recoveries,passed,ticks\n";
    unsigned finishers=0;
    for (auto i:race.order()) {
        const auto& r=race.racers[i];
        const auto total=timeMilliseconds(r.progress.finish);
        const auto rank=total?++finishers:0;
        file<<id<<','<<laps<<','<<rank<<','<<race.opponent(i).identity<<','<<unsigned(r.vehicle.model)<<','<<total
            <<','<<timeMilliseconds(r.progress.best)<<','<<r.recoveries<<','<<r.progress.passed<<','<<ticks<<'\n';
    }
    std::cout<<"Finished "<<id<<"  "<<finishers<<" classified  "<<ticks<<" ticks"<<std::endl;
}
}
int main(int argc,char** argv) try {
    if (argc<2) throw std::invalid_argument("Usage: relay-simulate-times DIRECTORY [tier * venueCount + venue ID ...]");
    std::filesystem::create_directories(argv[1]);
    const auto generate=[&](unsigned job) {
        if (job>=venueCount*driverSkillCount) throw std::invalid_argument("Invalid simulation job");
        run(argv[1],job%venueCount,DriverSkill(job/venueCount));
    };
    if (argc==2) for (unsigned i=0;i<venueCount*driverSkillCount;++i) generate(i);
    for (int i=2;i<argc;++i) generate(unsigned(std::stoul(argv[i])));
    return 0;
} catch (const std::exception& e) { std::cerr<<e.what()<<'\n'; return 1; }
