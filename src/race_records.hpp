#pragma once

#include "career.hpp"
#include <compare>
#include <map>
#include <vector>

namespace relay {
enum class RaceFormat { TimeTrial, QuickRace, CityEvent, Championship, Career, Count };
inline constexpr std::array<std::string_view,unsigned(RaceFormat::Count)> raceFormatNames{
    "Time Trial", "Quick Race", "Open World Event", "Championship", "Career"
};
constexpr bool usesRaceRules(RaceFormat format) {
    return format==RaceFormat::QuickRace || format==RaceFormat::Career;
}
struct RaceEventKey {
    Venue venue=Venue::Westbank;
    RaceFormat format=RaceFormat::TimeTrial;
    PerformanceClass performance=PerformanceClass::Street;
    DriverSkill skill=DriverSkill::Rookie;
    auto operator<=>(const RaceEventKey&) const = default;
};
RaceEventKey raceEventKey(Venue,RaceFormat,std::optional<RaceRules> rules={});
unsigned raceEventLaps(RaceEventKey);
unsigned timeMilliseconds(double seconds);

struct TimeRecord {
    unsigned time{}, lap{};
    CarClass car{};
    unsigned place{}, entries{};
};
inline constexpr unsigned eventRankingSize=8;
struct EventLeaderboard {
    std::vector<TimeRecord> runs;
    unsigned bestLap{};
};
struct RecordedRun {
    unsigned rank{};
    bool bestTime{}, bestLap{};
};

class RaceRecords {
public:
    const EventLeaderboard* find(RaceEventKey) const;
    unsigned courseBest(Venue,unsigned laps) const;
    RecordedRun record(RaceEventKey,TimeRecord);
    void save(const std::filesystem::path&) const;
    static RaceRecords load(const std::filesystem::path&);
private:
    std::map<RaceEventKey,EventLeaderboard> boards_;
};
}
