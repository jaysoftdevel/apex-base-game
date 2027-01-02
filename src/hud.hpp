#pragma once

#include "airport/air_traffic.hpp"
#include "benchmark_telemetry.hpp"
#include "race.hpp"
#include "career_workshops.hpp"
#include "car_rating.hpp"

#include "scene.hpp"
#include "race_records.hpp"
#include "units.hpp"
#include "screenshot_format.hpp"
#include "hud/speed_display.hpp"
#include "hud/drive_timeline.hpp"
#include "hud/minimap_location.hpp"
#include "hud/vehicle_diagram.hpp"
#include <algorithm>
#include <array>
#include <filesystem>
#include <map>

namespace relay {
struct DriveReadout {
    std::string_view preset,sector;
    float progress{};
    double wallSeconds{};
    BenchmarkUsage usage;
    std::optional<float> preview;
    std::string_view previewSector;
    std::string_view stageName{};
    unsigned stage=9;
    bool paused{};
    double simulationSeconds{};
    bool layerToast{};
};
enum class CareerCharacter : unsigned char;
enum class Screen { Title, Difficulty, Garage, Tuning, Tournament, Settings, Graphics,
    Audio, Controls, Race, Pause, Results, Career, Repair, CareerEvent, Dealer, PaintShop, Safehouse,
    CareerRoster, CareerProgress, Credits, MusicCredits,
#ifndef NDEBUG
    DebugWeather
#endif
};
constexpr float audioGain(unsigned level) { return float(std::min(level,10u))*.1f; }
struct AudioLevels {
    unsigned master=8,game=10,radio=8;
    bool operator==(const AudioLevels&) const=default;
};
enum TitleRow { TitleContinue, TitleOpenWorld, TitleGarage, TitleSettings, TitleControls,
    TitleLoad, TitleCareer, TitleExit };
enum SettingsRow { SettingsGraphics, SettingsAudio, SettingsUnits, SettingsTransmission, SettingsHud, SettingsFps, SettingsScreenshot, SettingsCredits, SettingsBack };
enum GarageRow { GarageEngineMap, GarageAero, GarageEconomy, GarageTuning, GaragePaint, GarageBack, GarageModel };
enum PaintRow { PaintSelect, PaintApply, PaintBack, PaintCategory, PaintCoating, PaintInspect, PaintCompare, PaintMaterial };
enum SafehouseRow { SafehouseBrowse, SafehouseDrive, SafehouseBack };
constexpr int PauseDayNight=10;
constexpr int PauseTraffic=PauseDayNight+1;
// Keep the row after traffic free for the debug time controls.
constexpr int PauseWeatherFirst=PauseTraffic+2;
constexpr int PauseWeatherCount=1+int(Weather::Count);
#ifndef NDEBUG
constexpr int PauseWorldConditions=PauseTraffic+1;
enum DebugWeatherRow { DebugTime, DebugWeatherCondition, DebugWeatherBack };
#endif
struct MenuState {
    ScreenshotFormat screenshotFormat=ScreenshotFormat::Jpeg;
    CarClass model=productionCar;
    Tune tune{};
    Venue venue=Venue::River;
    bool fullscreen=true, vsync=true, showFps=true, tournamentRace{}, worldReturn{}, audioAvailable=true;
    bool driveInGarage{};
    bool careerMode{};
    bool canContinue{},hasManualSave{},hasCareer{};
    bool radioOn=true,radioAvailable=true,radioMuted{};
    DriverSkill difficulty=DriverSkill::Skilled;
    RacePayout payout{};
    uint64_t careerFunds{};
    AudioLevels audio;
    UnitSystem units=UnitSystem::Metric;
    bool automaticTransmission=true;
    bool compactDrivingHud{};
    bool npcTraffic=true;
    uint64_t shopSpend{};
    GraphicsPreset preset=GraphicsPreset::Performance;
    PerformanceTier graphicsTier=PerformanceTier::Compatible;
    GraphicsOptions graphics=relay::graphics(preset);
    DisplaySize resolution{}, selectedResolution{};
    std::string status;
    // Career changes cars through its ownership-aware garage and safehouse.
    bool carModelSelection() const { return !careerMode; }
    std::size_t garageModelIndex() const {
        const auto& cars=carsByPerformance();
        return std::size_t(std::ranges::find(cars,model)-cars.begin());
    }
    bool stepGarageModel(int direction,const std::array<Tune,carCount>& presets) {
        if (!carModelSelection() || !direction) return false;
        const auto& cars=carsByPerformance();
        const auto index=garageModelIndex();
        const auto next=index==cars.size()?0u:
            (index+(direction<0?cars.size()-1u:1u))%cars.size();
        if (cars[next]==model) return false;
        model=cars[next];
        tune=presets[unsigned(model)];
        status.clear();
        return true;
    }
};
struct UiInput {
    float x{}, y{};
    int navigate{}, adjust{}, tab{};
    bool moved{}, click{}, accept{}, back{}, clearWaypoint{};
    float mapPanX{},mapPanY{};
    int mapZoom{};
    bool zoomAtCursor{},centerMap{},fastTravel{};
};
struct Choice { int row=-1, direction=1, tab=-1, finish=-1; };
struct TuningState {
    int part{};
    UpgradeTier tier{};
};
struct TuningDisplay {
    Choice action;
    int part{};
    UpgradeTier tier{};
    bool applyHovered{};
};
struct MapChoice {
    std::optional<Waypoint> waypoint;
    std::optional<Waypoint> fastTravel;
    bool clear{};
};
struct DriveMap {
    struct Stop { V3 position; std::string_view name; float metres, hour; };
    std::array<Stop,5> stops{};
    std::vector<V3> line;
};
struct MapView {
    static constexpr unsigned categoryCount=4,areaCount=3;
    // Only the upper canvas handles gestures. The bottom rail belongs to the scale and legend.
    static constexpr float left=48.f,top=124.f,width=768.f,frameHeight=522.f,height=470.f;
    static constexpr float minZoom=1.f,maxZoom=20.f;
    static constexpr bool contains(float x,float y,float inset=0.f) {
        return x>=left+inset && x<left+width-inset && y>=top+inset && y<top+height-inset;
    }
    static float steppedZoom(float current,int steps) {
        const auto factor=std::pow(1.27f,float(std::clamp(steps,-20,20)));
        return std::clamp(current*factor,minZoom,maxZoom);
    }
    static int scaleBar(float scale,bool imperial) {
        constexpr std::array metres{1000,500,200,100,50,20,10};
        constexpr std::array feet{3000,1500,750,300,150,75,30};
        const auto& lengths=imperial?feet:metres;
        for (auto length:lengths) if (length*scale*(imperial?.3048f:1.f)<=55.f) return length;
        return lengths.back();
    }
    V3 center{};
    float zoom=minZoom;
    int listOffset{};
    unsigned category{},area{};
    std::optional<V3> distanceOrigin;
    std::vector<float> distances;
    bool ready{},previewDestination{};
};

class Interface {
public:
    Interface(gfx::Renderer&,const std::filesystem::path& assets);
    ~Interface();
    void previewPending(float seconds,bool title);
    void loadingStrip(const LoadingCar&,std::string_view phase,float completion,float seconds,bool cancelable);
    Choice menu(Screen,const MenuState&,const Championship&,const Race*,const UiInput&,int& focus,
        const EventLeaderboard* records=nullptr,const RecordedRun* result=nullptr,std::string_view recordsStatus={},
        const BodyStyle& look={},const GarageSite* site=nullptr);
    static TuningDisplay tuningInput(const MenuState&,const WorkshopProgress&,const UiInput&,TuningState&,bool rotating,
        unsigned level=20,const WorkshopAccess& access={});
    void tuning(const MenuState&,const WorkshopProgress&,const TuningDisplay&,const UiInput&,unsigned level=20,
        const WorkshopAccess& access={},const BodyStyle& look={});
    Choice musicCredits(const UiInput&,int& focus);
    Choice graphicsMenu(const MenuState&,const UiInput&,int& focus);
#ifndef NDEBUG
    Choice debugWeatherMenu(const WorldWeather&,const UiInput&,int& focus);
#endif
    Choice dealer(const GarageSite&,CarClass,const Tune&,const Career*,unsigned index,unsigned count,
                  std::string_view status,const UiInput&,int& focus,const BodyStyle& look={});
    Choice safehouse(CarClass,const Tune&,bool career,bool active,bool disabled,unsigned index,unsigned count,
                     std::string_view status,const UiInput&,int& focus,const BodyStyle& look={});
    void prepareCareerPortraits();
    Choice careerRoster(const UiInput&,int& focus);
    Choice career(const Career&,std::string_view status,const UiInput&,int& focus);
    Choice careerProgress(const Career&,const UiInput&,int& focus);
    Choice repairs(CarClass,const OwnedCar&,const Career*,bool towing,std::string_view location,std::string_view status,
        const UiInput&,int& focus);
    Choice paintShop(const MenuState&,const BodyProgress&,unsigned category,unsigned preview,const UiInput&,int& focus,
        unsigned level,const WorkshopAccess& access={},bool pack=false,unsigned lens=0,bool comparing=false,
        BodyMaterial material=BodyMaterial::Mixed);
    Choice careerEvent(const Career&,const Track&,RaceRules,std::string_view status,const UiInput&,int& focus);
    void fps(double framesPerSecond,bool racing);
    void screenshotToast(float opacity,bool driving=false);
    void radioToast(std::string_view station,std::string_view track,float opacity,bool driving=false);
    void radioDisplay(std::string_view station,std::string_view track,bool muted,bool driving,const WeatherFrame&);
    void setUnits(UnitSystem units) { units_=units; }
    void setCompactDrivingHud(bool value) { compactDrivingHud_=value; }
    MapChoice worldMap(const OpenWorld&,V3 position,V3 heading,std::optional<Venue> activeRoute,const Navigation*,
                      const UiInput&,int& focus,MapView&,const WorldArt&,unsigned carClass,const Career* career=nullptr,
                      std::span<const airport::Aircraft> flights={},double metroClock=0.,const RaceRecords* records=nullptr,DriverSkill mapSkill=DriverSkill::Skilled,
                      const DriveMap* driveMap=nullptr);
    std::optional<Waypoint> minimapPin(const Race&,float x,float y) const;
    void minimapPointer(const Race&,const UiInput&,float dt);
    void driving(const Race&,const OpenWorld&,const VehicleFitment&,CameraView,bool frontView,bool tournament,unsigned round,CareerCarRating,std::string_view message={},
                 const Navigation* navigation=nullptr,std::span<const MapBuilding> buildings={},const Career* career=nullptr,
                 float dt=1.f/60.f,const EventLeaderboard* records=nullptr,float interpolation=1.f,const DriveReadout* drive=nullptr);
private:
    void drivingCondition(const Vehicle&,const VehicleFitment&);
    void drivingStatus(const Career*,CareerCarRating,float integrity);
    enum Face { Regular, Display, Mono };
    struct Glyph {
        int width{},height{},x{},y{};
        float advance{};
        gfx::ImageRegion region;
        std::vector<unsigned char> data;
    };
    struct Font { std::array<Glyph,95> glyphs; int size{}; };
    struct PlacedGlyph { const Glyph* shape; float x; };
    struct TextRun {
        float advance{};
        std::vector<PlacedGlyph> glyphs;
    };
    struct Caption { gfx::TextureId texture; gfx::ImageRegion region; int x,y,width,height; };
    struct CaptionPage { gfx::TextureId texture; int x{},y{},row{}; };
    struct TextFace {
        std::map<std::string,std::optional<Caption>,std::less<>> captions;
        std::map<std::string,TextRun,std::less<>> runs;
        std::string last;
        TextRun transient;
    };
    struct Button {
        std::string name,value;
        bool adjust{},enabled=true;
        std::optional<bool> toggle{};
    };
    struct Rect { float x,y,w,h; };
    struct HubAction {
        int row;
        Rect bounds;
        std::string_view title, detail{};
        bool enabled=true, primary=false, adjust=false;
    };
    void label(std::string_view text,float x,float y,float size,Color color,Face face=Regular);
    void mono(std::string_view text,float x,float y,float size,Color color);
    void right(std::string_view text,float x,float y,float size,Color color,Face face=Regular);
    float measure(std::string_view text,float size,Face face) const;
    const Glyph& glyph(Face face,char c) const;
    bool loadFonts(const std::filesystem::path&);
    void fallbackFonts();
    void prepareTextAtlas();
    const TextRun& textRun(std::string_view,Face) const;
    std::optional<Caption> bakeCaption(const TextRun&);
    std::optional<std::array<int,3>> textAtlasRegion(int width,int height);
    void panel(Rect,Color background,Color accent);
    void partCard(Rect,std::string_view name,std::string_view status,
                  std::string_view price,Color accent,bool selected,bool fitted,bool ready);
    bool settingArrow(Rect,const UiInput&,int direction,bool enabled);
    Choice buttons(std::span<const Button>,Rect,float step,const UiInput&,int& focus,bool active=true);
    Choice pauseWeather(const WeatherFrame&,const UiInput&,int& focus);
    void map(const Track&,Rect,Color,const Race* race=nullptr);
    void header(std::string_view eyebrow,std::string_view heading);
    void standings(const Championship&,float x,float y,float width);
    void recordSummary(Rect,const EventLeaderboard*,const RecordedRun* result=nullptr);
    Choice titleMenu(const MenuState&,const UiInput&,int& focus);
    Choice hubActions(std::span<const HubAction>,const UiInput&,int& focus);
    void hubBackdrop();
    void hubFooter(std::string_view);
    void footer(std::string_view);
    bool creditLinkFailed_=false;
    gfx::Renderer& renderer_;
    std::array<Font,3> fonts_{};
    std::array<CaptionPage,2> captionPages_{};
    mutable std::array<TextFace,3> textFaces_;
    int atlasWidth_{},atlasHeight_{};
    gfx::TextureId titleShade_{};
    gfx::TextureId diagramAtlas_{};
    hud_detail::VehicleDiagram diagram_;
    std::array<gfx::TextureId,2> careerPortraitAtlases_{};
    gfx::TextureId careerRosterPhoto_{};
    bool careerPortraitsPrepared_{};
    SpeedDisplay speedDisplay_;
    UnitSystem units_=UnitSystem::Metric;
    bool compactDrivingHud_{};
    struct MinimapPin { V3 badge; Waypoint place; };
    std::vector<MinimapPin> minimapPins_;
    float pointerTime_{};
    float minimapRange_{};
    const Race* minimapRace_{};
    hud_detail::MinimapLocation minimapLocation_;
    std::span<const MapBuilding> minimapBuildingSource_;
    std::vector<std::size_t> minimapBuildings_;
    V3 minimapBuildingCenter_{};
    float minimapBuildingRange_{};
    std::vector<const CityStreet*> minimapRoads_;
    std::vector<unsigned> minimapJunctions_;
    V3 minimapRoadCenter_{};
    float minimapRoadRange_{};
};
}
