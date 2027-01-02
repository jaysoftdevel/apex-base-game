#pragma once

#include "audio.hpp"
#include "scene.hpp"
#include "driving_condition.hpp"
#include "driving_pipeline.hpp"
#include "drive_scenario.hpp"
#include "input.hpp"
#include "preferences.hpp"
#include "temporal_scale_budget.hpp"

#include <chrono>
#include <jsd/game_shell.hpp>
#include <jsd/timing.hpp>
#include <random>


namespace relay::app {

using Clock=std::chrono::steady_clock;
inline constexpr unsigned drivingHz=240;
inline constexpr unsigned maxDrivingSteps=drivingHz*2/15;
inline constexpr double drivingStep=1./drivingHz;

unsigned cycle(unsigned value,int direction,unsigned count);
class PerformanceTrace;
class LoadingScreen;
class CityPreload;
namespace drive { struct Itinerary; }
class CareerAutosave;
struct FramePhases;
enum class RouteProfile { Standard, Minimal, Max, Raster, Rtx, Max30 };

struct DrivingAdvance {
    std::vector<RoadsideImpact> roadside;
    unsigned waterRecoveries{};
    bool skipped{};
};
using DrivingFrames=DrivingPipeline<Controls,DrivingAdvance>;

struct DriveConfig {
    drive::Scenario scenario;
    bool sampled{},presetScale{},fixedStep{},snapshot{},native{};
    float initialScale(GraphicsPreset preset,float scale,int height) const {
        if (native) return 1.f;
        if (!presetScale && preset==GraphicsPreset::Minimal) return MinimalFrameBudget{}.reset(height);
        return scale;
    }
    unsigned seconds{}; // Optional short frontend test, zero runs the complete route.
};

class Game {
public:
    Game(rf::Platform&,gfx::Renderer&,RacingAudio&,Interface&,std::filesystem::path data,Preferences);
    ~Game();
    bool frame(double seconds,const Input& input,DrivingFrames* frames=nullptr);
    void startInteractive(PerformanceTrace*,LoadingScreen&,Scene::OpeningCar);
    void openShowroom();
    // Owner-thread only, between presentations or completed shader jobs.
    void preloadMenuCity();
    bool drivingView() const { return screen_==Screen::Race && !mapOpen_; }
    bool mapOpen() const { return mapOpen_; }
    bool canOrbit() const {
        return (screen_==Screen::Title || screen_==Screen::Garage || screen_==Screen::Tuning ||
            screen_==Screen::Career || screen_==Screen::Repair || screen_==Screen::Dealer ||
            screen_==Screen::PaintShop || screen_==Screen::Safehouse ||
            (race_ && drivingView()));
    }
    void capture(const std::filesystem::path& out);
    void captureRenderProfile(const std::filesystem::path& out);
    void captureRouteProfile(const std::filesystem::path& out,RouteProfile mode);
    drive::Itinerary beginBenchmark(const DriveConfig&,Scene::OpeningCar,bool liveWindow);
    void serviceBenchmarkPreload(CarClass);
    void driveBenchmark(const std::filesystem::path&,GraphicsPreset,DriveConfig,const drive::Itinerary&,
                        Clock::time_point launched,LoadingScreen*);
    void captureNightReference(const std::filesystem::path& out,bool daylight,bool roads,bool architecture,bool streetscape);
    void captureLoading(const std::filesystem::path& out);
    void captureWorkshop(const std::filesystem::path& out);
    void captureCar(const std::filesystem::path& out, CarClass model);
    void captureFleet(const std::filesystem::path& out);
    void captureCareer(const std::filesystem::path& out);
    void verifySession();
    static const HighwayGuideSign* verifyMotorwaySigns(const CityLayout&,const WorldArt&);
    static void verifyAdvanceSigns(const CityLayout&,const WorldArt&);
    enum class CityCheck { Complete, Barriers, DrivingHud, Entry, Speedway, Condition, Network, NetworkMap, BenchmarkMap, Southhaven, Freight, Stadium, Materials };
    void verifyCityUpdate(const std::filesystem::path&,CityCheck focus=CityCheck::Complete);
private:
    void show(Screen next);
    void setMap(bool open);
    bool routeAvailable(const Waypoint&) const;
    void fastTravelTo(const Waypoint&);
    void act(Choice);
    void goBack();
    void actGraphics(Choice);
    void setGraphics();
    void syncAudioSettings();
    void toggleFullscreen();
    void toggleVSync();
    void toggleFps();
    void toggleTransmission();
#ifndef _WIN32
    void cycleResolution(int);
    void applyResolution();
#endif
    bool resetCar(bool service=false);
    void startRace(Venue,CarClass,Tune,bool tournament,bool freeDrive=false,bool worldEvent=false,
        std::optional<RaceRules> rules=std::nullopt);
    void startOpenWorld(std::optional<Venue> after=std::nullopt);
    std::pair<V3,V3> openWorldSpawn(std::optional<Venue> after) const;
    std::unique_ptr<Race> prepareOpenWorldRace(CarClass,Tune,const std::pair<V3,V3>& spawn,
                                               const OwnedCar* owner=nullptr,const DrivingCondition* condition=nullptr);
    void saveOpenPosition();
    void beginDriving(Venue,CarClass,Tune);
    void enterGarage(const GarageSite&);
    void leaveGarage();
    void enterSafehouse(const GarageSite&);
    void departSafehouse(bool useSelectedCar);
    void openPaintShop(Screen returnTo);
    void enterDealer(Facility);
    void selectDealerCar();
    CarClass showroomCar() const { return showroomCars_.at(showroomSelection_); }
    void enterCareer();
    void chooseCareerCharacter();
    static std::pair<V3,V3> newCareerSpawn();
    void startNewCareer();
    void archiveCareer() const;
    enum class StartMode { Career, City, Championship };
    void chooseDifficulty(StartMode);
    StartMode startMode_=StartMode::Career;
    void careerHub(bool leave=false);
    void startCareerWorld(std::optional<std::pair<V3,V3>> spawn=std::nullopt,
        std::optional<Facility> destination=std::nullopt,std::optional<Career> pending=std::nullopt);
    void chooseCareerEvent(std::optional<Venue> venue=std::nullopt);
    void cycleCareerEvent(int direction);
    void startCareerRace();
    void recordCareerCar(bool updatePosition=true);
    void refuel(const FuelSite&);
    bool saveCareer(bool periodic=false);
    void checkCareerAutosave(bool flush=false);
    WorkshopProgress& performanceParts();
    BodyProgress& bodyPartsForCar();
    void openRepair(bool towing,const GarageSite* site=nullptr);
    void confirmTow();
    void repairCar(Service);
    void recordPlayerFinish();
    void complete();
    void tickResults(float dt);
    DrivingAdvance advanceDriving(float dt,const Input&);
    void tick(float dt,const Input&,const DrivingAdvance* prepared=nullptr);
    gfx::Camera render(float dt,const Input&,bool present=true,FramePhases* timing=nullptr,bool streamCity=false,
                       DrivingFrames* frames=nullptr);
    void updateDrivingScale(double frameMs);
    void saveScreenshot();
    bool workshopRadio() const {
        return screen_==Screen::Garage || screen_==Screen::Tuning ||
            screen_==Screen::PaintShop || screen_==Screen::Repair || screen_==Screen::Dealer || screen_==Screen::Safehouse;
    }
    enum class MusicMode { Game, Benchmark, BenchmarkPaused };
    void updateMusic(const Input&,MusicMode mode=MusicMode::Game);
    void drawRadio(bool driving,const WeatherFrame&);
    enum class SessionKind { City, Race, Career, Championship, CityReturn };
    void refreshSaveActions();
    bool saveSession(bool manual);
    void loadSession(bool manual);
    bool savePrefs() const;
    void saveSeries();
    std::unique_ptr<CityBuild> joinCityPreload(const Race*,const LoadingProgress&,std::size_t& overlapped);
    void prepareCity(std::optional<V3> start={},Race* race=nullptr,float radius=CityBuild::entryRadius);
    void prepareDrivingView(Race&,const WeatherFrame&,bool headlights,
                            std::optional<CareerCharacter> character=std::nullopt);
    void startCityPreload(V3 origin,bool background);
    void cancelLoading(const char* message);
    rf::Platform& platform_;
    gfx::Renderer& renderer_;
    const std::filesystem::path persistence_;
    const OpenWorld layout_;
    Scene scene_;
    Interface& ui_;
    RacingAudio& audio_;
    MenuState menu_;
    PerformanceTrace* performanceTrace_{};
    LoadingScreen* loadingScreen_{};
    std::unique_ptr<CityPreload> cityPreload_;
    bool loadingDistrictVisible_{};
    int previewDirection_=1;
    float previewWait_{};
    V3 preloadOrigin_{};
    bool preloadUnavailable_{};
    MinimalFrameBudget minimalBudget_;
    TemporalScaleBudget temporalScale_;
    SixtyHzBudget sixtyBudget_;
    bool adaptiveSixty_{};
    bool interactiveTuning_{},adaptiveTemporalScale_{},adaptiveMinimal_{};
    std::array<Tune,carCount> garageTuning_{};
    std::array<WorkshopProgress,carCount> workshop_{};
    std::array<BodyProgress,carCount> body_{};
    Career career_;
    std::unique_ptr<CareerAutosave> careerAutosave_;
    std::optional<CareerCharacter> pendingCareerCharacter_;
    Facility showroom_=Facility::MotorExchange;
    std::vector<CarClass> showroomCars_;
    unsigned showroomSelection_{};
    std::vector<CarClass> safehouseCars_;
    unsigned safehouseSelection_{};
    bool careerSaveReady_{},careerSaveBlocked_{},towPending_{};
    bool newChampionshipChosen_{};
    std::pair<CarClass,Tune> sandboxSetup_{};
    RaceRules careerRules_{PerformanceClass::Street,DriverSkill::Skilled};
    std::optional<RaceRules> activeRules_;
    Screen eventReturn_=Screen::Career,repairReturn_=Screen::Race,paintReturn_=Screen::Garage;
    unsigned paintSelection_{},bodyCategory_{};
    unsigned bodyView_{};
    BodyMaterial bodyMaterial_=BodyMaterial::BodyColor;
    bool compareBody_{},bodyPack_{};
    const GarageSite* activeWorkshop_{};
    const GarageSite* activeRepair_{};
    std::optional<std::pair<V3,V3>> careerPosition_;
    float careerTrip_{},careerSaveTime_{};
    Championship championship_;
    RaceRecords records_;
    std::optional<RaceEventKey> activeEvent_;
    std::optional<RecordedRun> recordedFinish_;
    bool recordsSaveBlocked_{};
    std::string recordsNotice_;
    float screenshotToastTime_{},radioToastTime_{};
    RadioInfo radioToast_;
    std::unique_ptr<Race> race_;
    std::optional<std::pair<V3,V3>> lastOpenPosition_;
    std::array<std::optional<DrivingCondition>,carCount> openCondition_{};
    std::optional<DrivingCondition> finishCondition_;
    Navigation navigation_;
    RaceEffects effects_;
    jsd::FrameRateCounter frameRate_;
    jsd::FixedStep step_{drivingStep,maxDrivingSteps};
    WorldWeather weather_{std::random_device{}()};
    double airTrafficTime_{};
    unsigned airTrafficSeed_=std::random_device{}();
    Screen screen_=Screen::Title, subReturn_=Screen::Title, garageReturn_=Screen::Title;
    CameraView view_=CameraView::Chase;
    CarClass activeModel_=productionCar;
    Venue activeVenue_=Venue::Westbank;
    Tune activeTune_{};
    bool quit_{}, mapOpen_{};
    static constexpr std::array resultShotLength_{3.2f,4.2f,3.9f,3.7f};
    unsigned resultShot_{};
    float resultShotTime_{}, roadsideStation_{};
    int focus_{}, mapFocus_{}, previousCountdown_=4;
    TuningState tuning_;
    MapView mapView_;
    float time_{}, reverseHold_{}, resetNotice_{}, fuelNoticeTime_{};
    std::string fuelNotice_;
    bool reverseRequiresRelease_{},waterReset_{},lightsOn_=true;
    std::vector<RaceImpact> impacts_;
};

} // namespace relay::app
