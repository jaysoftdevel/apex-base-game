#pragma once

#include "scene/city_detail.hpp"
#include "scene/junction_forecast.hpp"
#include "scene/city_preparation.hpp"
#include "scene/stream_window.hpp"
#include "scene/steam_budget.hpp"
#include "scene/runtime_budget.hpp"
#include "scene/traffic_stream.hpp"

#include "race.hpp"

#include "camera_orbit.hpp"
#include "driver_art.hpp"
#include "graphics.hpp"
#include "occlusion_grid.hpp"
#include "race_effects.hpp"
#include "scene/windshield_weather.hpp"
#include "surface_maps.hpp"
#include "vehicle_art.hpp"
#include "body_focus.hpp"
#include "world_art.hpp"
#include <future>

namespace relay {
struct LoadingCar;

enum class CareerCharacter : unsigned char;
namespace scene_detail { struct ViewBounds; template<class> class VehicleJob; }

// Keep existing indices stable for saved camera preferences.
enum class CameraView { Chase, Close, Hood, Cockpit, Bumper, FarChase, Count };

constexpr CameraView nextCameraView(CameraView view) {
    return static_cast<CameraView>((unsigned(view)+1u)%unsigned(CameraView::Count));
}

class Scene {
public:
    Scene(gfx::Renderer&,const OpenWorld&);
    ~Scene();
    void prepare(const LoadingProgress& loading={},std::optional<V3> start={},
                 std::unique_ptr<CityBuild> preloaded={},V3 preloadOrigin={});
    // Build the same ordered set during city work and during the final join.
    std::vector<CarClass> pendingDrivingVehicles(const Race&,bool exactFleet=false);
    void startTrafficNetwork(const Race&);
    bool stepDrivingVehicle(CarClass);
    void prepareDrivingVehicles(const Race&,const LoadingProgress& loading={});
    void prepareCareerDriver(CareerCharacter character) { drivers_.prepareCareerHead(unsigned(character)); }
    void warmCity(V3 center,float radius=CityBuild::entryRadius,const LoadingProgress& loading={});
    bool preloadDrivingView(const Race&,RaceEffects&,CameraView,std::optional<CareerCharacter>,
                            const LoadingProgress& loading={});
    void streamCity(float dt);
    std::size_t pendingCityClusters() const { return cityBuild_?cityBuild_->pendingClusters():0; }
    struct CityStreamingStats {
        unsigned tileWorkers{},visibilityWorkers{};
        unsigned visibleTextureRequests{}, visibleMipsPending{}, lookAheadTextureRequests{};
        unsigned buildingTilesDetailed{}, buildingTilesWaiting{}, buildingLookAheadMeshes{};
        unsigned visibleStructuresPending{}, routeStructuresRetained{}, routeStructuresQueued{};
        unsigned routeMaterialsPrepared{}, routeBuildingMeshesRetained{}, cornerStructuresRetained{};
        float horizonMetres{}, predictionMetres{}, cpuLeadMetres{}, uploadLeadMetres{};
        // Nested within scene setup, recorded only when profiling is enabled.
        double planningMs{}, lightingMs{}, visibilitySubmitMs{}, finishingMs{}, trafficServiceMs{};
    };
    const CityStreamingStats& cityStreamingStats() const { return cityStreamingStats_; }
    struct Residency {
        gfx::ResourceFootprint meshes,textures;
        unsigned meshCount{},readyMeshes{},textureCount{},textureAtTarget{};
    };
    struct CityResidency { Residency registered,nearby,ahead; };
    CityResidency cityResidency(V3 center,float radius) const;
    unsigned missingProfiledCityMeshes() const;
    bool cityReady() const { return bool(city_); }
    const WorldArt& cityArt() const { return *city_; }
    gfx::Camera garage(float time,bool title,bool centered=false,
                       const OrbitInput& input={},float dt=1.f/60.f,const BodyStyle& style={},float rideOffset=0.f,
                       CarClass model=productionCar,std::optional<Facility> showroom={},
                       std::optional<WorkshopRoom> workshop={},bool headlights=false,const Damage* wear=nullptr,
                       const GarageSite* site=nullptr,bool livePreview=false,BodyFocus inspection={});
    gfx::Camera race(const Race&,RaceEffects&,CameraView view,float alpha,float dt,const OrbitInput& orbit={},
                     const gfx::Camera* filmCamera=nullptr,bool frontView=false,const Navigation* navigation=nullptr,
                     std::optional<CareerCharacter> character=std::nullopt,bool preloadView=false,
                     bool adaptDetail=true);
    VehicleArt& vehicleArt(CarClass);
    bool streamGarage(CarClass,std::span<const CarClass> order,int direction);
    struct OpeningCar {
        CarClass model{};
        std::future<jsd::SceneAsset> asset;
    };
    void startGarage(OpeningCar);
    bool streamLoadingCar(CarClass);
    void preparePreviewRoom(WorkshopRoom);
    void previewGarage(const gfx::Camera&,V3 target,float time,float dt,CarClass=productionCar,
                       WorkshopRoom=WorkshopRoom::Performance,float headlights=0.f);
    void loadingShot(const LoadingCar&,float seconds,bool livePreview=false);
    void cameraCut();
    float cityCameraSurface(V3 position) const;
    static constexpr float garageCameraMinimum=.22f;
    void setGraphics(const GraphicsOptions& options) {
        setGraphics(options,options==graphics(GraphicsPreset::Minimal)?GraphicsPreset::Minimal:
            isPerformancePreset(options)?GraphicsPreset::Performance:GraphicsPreset::Custom);
    }
    void setGraphics(const GraphicsOptions& options,GraphicsPreset preset) {
        options_=options;
        minimalPreset_=options==graphics(GraphicsPreset::Minimal);
        const bool previouslyAdaptive=runtimeBudget_.active();
        runtimeBudget_.configure(preset);
        if (previouslyAdaptive && !runtimeBudget_.active()) {
            // A stationary camera in the LOD deadband must not retain an
            // earlier low-preset card or proxy after a quality upgrade.
            cityPreparation_.distantGroves.clear();
            if (city_) for (auto& prop:city_->roadsideSigns) {
                prop.proxySelected=false;
                prop.lodFrame=0;
            }
        }
    }
    void setViewport(int width,int height) {
        viewportHeight_=std::max(1,height);
        viewportWidth_=std::max(1,width);
        aspect_=float(viewportWidth_)/float(viewportHeight_);
    }
    unsigned navigationMarks() const { return drawnNavigation_?navigationArrowCount_:0u; }

private:
    struct OutdoorLight {
        const WeatherFrame& weather;
        float fixtures, streetLamps;
        V3 sunDirection;
        float shadowDistance,shadowReceiverLead;
        bool planarWater;
        const Race* race{};
        float alpha=1.f;
        float deltaSeconds{};
        bool preloadView{};
    };
    struct CityLighting { float beamPower, beamScattering, night, rearRoadFilm; };
    enum class Shot { Garage, Chase, Close, Hood, Orbit, Cockpit };
    void resetCameraTracking();
    void primeCityView(const scene_detail::ViewBounds&);
    void forecastRoadAhead(V3 car,V3 velocity,float dt,const Navigation*);
    void applyLens(gfx::Camera&,Shot,float dt,float subjectDistance=0.f);
    CityLighting beginCityFrame(const gfx::Camera&,const scene_detail::ViewBounds&,const WeatherFrame&,V3 car,float speed,float inspect,float dt,
                                const gfx::SpeedEffects& speedEffects={},const Race* race=nullptr,float alpha=1.f,
                                bool preloadView=false);
    void drawCityWeather(const WeatherFrame&,V3 car,V3 ahead);
    void drawAirport(const WorldArt&,const scene_detail::ViewBounds&,const OutdoorLight&,float limit);
    void drawMetro(const WorldArt&,const scene_detail::ViewBounds&,const OutdoorLight&,float limit);
    void drawAircraft(const WorldArt&,const scene_detail::ViewBounds&,const OutdoorLight&,float limit);
    void drawPlayerLights(const VehicleArt&,unsigned lod,const Mat4&,const VehicleLook&,const CityLighting&,
                          std::span<const Wheel>,V3 eye);
    void drawTurnLights(const VehicleArt&,unsigned lod,const Mat4&,const VehicleLook&,V3 eye,float distance,unsigned carIndex);
    void drawNpcBeam(const VehicleArt&,unsigned lod,const Mat4&,float distance,float headlight,const Damage&,
                     unsigned carIndex);
    void drawHeadlightOptics(const VehicleArt&,unsigned lod,const Mat4&,const Damage&,const scene_detail::ViewBounds&,
                            float pixelsAtOneMetre,float distance,float power,float night,float reach,bool player);
    struct RearLights {
        const VehicleArt* art{};
        const Damage* damage{};
        Mat4 pose{};
        unsigned lod{}, index{};
        float distance=1.e6f, brake{}, running{}, visibility{};
        V3 eye{};
        std::span<const Wheel> wheels{};
    };
    void drawRearLensGlow(const RearLights&,float gain,float night);
    void addNpcRearGlow(const RearLights&,const scene_detail::ViewBounds&,float pixelsAtOneMetre,
        float night,float fog,float reach);
    void drawRearLightSpill(const RearLights&,float roadFilm,float capacityFade,bool player=false);
    void drawWorld(WorldArt&,const gfx::Camera&,const scene_detail::ViewBounds&,float time,V3 reflectionAnchor,const OutdoorLight* outdoor=nullptr,float fixtureGain=1.f);
    void drawPedestrians(const WorldArt&,const scene_detail::ViewBounds&,const WeatherFrame&);
    bool vehicleOccluded(const VehicleArt&,const Mat4&,float distance) const;
    void drawParkedCars(const ParkedTraffic&,const scene_detail::ViewBounds&,float wetness);
    void drawRoute(const Race&,const scene_detail::ViewBounds&);
    void drawNavigation(const Navigation&);
    void drawGarageVehicle(WorldArt&,const gfx::Camera&,gfx::Environment,V3 pivot,CarClass,
                           const VehicleLook&,float rideOffset,bool cinema=false,bool livePreview=false);
    enum class VehicleUse { Drive, Preview, Predict, Interleave, Drain, Traffic };
    scene_detail::TrafficStream trafficStream_;
    void streamTraffic();
    VehicleArt& trafficArt(CarClass,std::uint64_t id,float distance,bool visible,float rank,Mat4& pose);
    bool advanceVehicle(CarClass,VehicleUse,std::future<jsd::SceneAsset> first={});
    bool serviceVehicle(CarClass requested,VehicleUse use);
    void retainPreview(CarClass);
    void touchPreview(CarClass);
    gfx::Renderer& renderer_;
    const OpenWorld& map_;
    DriverArt drivers_;
    std::array<std::unique_ptr<VehicleArt>,carModelCount> vehicles_;
    // A small LRU owns only cars prepared for the gallery. The race and
    // traffic pools remove their cars from this list before use.
    std::vector<CarClass> previewCars_;
    std::unique_ptr<scene_detail::VehicleJob<VehicleArt>> vehicleJob_;
    CarClass buildingModel_{};
    std::array<bool,carModelCount> predictionFailed_{};
    bool trafficPrepared_{};
    std::future<void> trafficNetwork_;
    bool minimalPreset_{};
    GraphicsOptions options_=graphics(GraphicsPreset::Performance);
    float aspect_=16.f/9.f;
    int viewportWidth_=1920,viewportHeight_=1080;
    std::unique_ptr<CityBuild> cityBuild_;
    WorldArt* city_{};
    V3 cityStreamEye_{},cityStreamAhead_{};
    std::optional<rf::CullingFrustum> cityStreamGuard_;
    bool cityViewNeedsPrime_{};
    std::array<std::unique_ptr<WorldArt>,unsigned(WorkshopRoom::Count)> workshopRooms_;
    std::array<std::unique_ptr<WorldArt>,unsigned(WorkshopRoom::Count)> siteRooms_;
    const GarageSite* previewSite_{};
    void releaseWorldArt(const WorldArt&);
    std::array<std::unique_ptr<WorldArt>,4> dealerRooms_;
    std::unique_ptr<WorldArt> showcase_;
    unsigned lastLoadingShot_=~0u;
    float lastLoadingTime_{};
    WorldArt garage_;
    std::optional<CarClass> garagePreviewModel_;
    const WorldArt* garagePreviewRoom_{};
    unsigned garagePreviewDetail_{};
    gfx::MeshId markerMesh_{},trafficConeMesh_{},tyreShade_{};
    struct EventMarker { gfx::MeshId ring, halo; };
    std::array<EventMarker,venueCount> eventMarkers_{};
    gfx::MeshId fuelPad_{}, fuelHalo_{};
    gfx::MeshId signalLens_{},navigationMesh_{},raceLineMesh_{};
    gfx::TextureId navigationInk_{},raceLineInk_{};
    gfx::MeshId pedestrianBody_{},pedestrianHead_{};
    std::array<gfx::MeshId,64> streetWalkers_{};
    void prepareStreetWalkers();
    MeshBuilder navigationMeshData_,raceLineMeshData_;
    const Navigation* drawnNavigation_{};
    uint64_t navigationRevision_{};
    float navigationProgress_{};
    unsigned navigationArrowCount_{};
    std::vector<gfx::ParticleSprite> sceneSprites_;
    scene_detail::SteamBudget steamBudget_;
    scene_detail::RuntimeBudget runtimeBudget_;
    struct WorldTextureDemand {
        int edge{};
        float distance{};
        int prefetchEdge{};
        int prepareEdge{};
        float prefetchDistance{};
    };
    CityStreamingStats cityStreamingStats_{};
    scene_detail::CityPreparation cityPreparation_;
    std::optional<OcclusionGrid> cityOcclusion_;
    std::vector<gfx::MeshId> profiledCityMeshes_;
    uint64_t worldTextureFrame_{};
    std::vector<WorldTextureDemand> worldTextureDemands_;
    std::vector<gfx::TextureId> pendingWorldTextures_;
    struct CityTextureScan {
        struct Cursor {
            std::vector<unsigned> pending;
            std::size_t nextRoot{};
            unsigned nextBatch{}, endBatch{};
        };
        std::array<Cursor,scene_detail::cityTextureBands.size()> bands;
        const WorldArt* world{};
        V3 position{}, direction{};
    } cityTextureScan_;
    struct RoadReadAhead {
        static constexpr std::size_t sampleCount=49;
        struct MeshRequest { unsigned batch; float arrival,rank; };
        std::array<V3,sampleCount> points{};
        struct Requests {
            std::array<MeshRequest,112> meshes{};
            // Resident asphalt still needs a texture forecast independent of missing meshes.
            std::array<MeshRequest,24> roadSurfaces{};
            unsigned meshCount{}, surfaceCount{};
        } current{},pending{};
        scene_detail::RoadForecastScan scan;
        bool publishPartial{};
        struct Arrival { float nearest{},branch{}; };
        std::vector<Arrival> buildingArrival;
        V3 heading{};
        scene_detail::RouteMomentum momentum{};
        scene_detail::CornerRetention corner{};
        scene_detail::JunctionForecast junctions{};
        float speed{}, delay{},buildingCorridor{};
        uint64_t routeRevision{};
    } roadReadAhead_;
    V3 cameraPosition_{},cameraTarget_{},cameraAnchor_{};
    float focusDistance_{},cameraClearance_=1.f,followSpeed_{},followYaw_{};
    float nitrousView_{},nitrousLag_{};
    scene_detail::WindshieldWeather windshieldWeather_;
    float garageYaw_{},garagePitch_{};
    struct PreviewFraming {
        float distance=1.f,x{},y{};
        void apply(const OrbitInput&,V3& eye,V3& target);
    } titleFraming_,garageFraming_;
    struct {
        BodyShot shot=BodyShot::Normal;
        float turn{},tilt{},scale=1.f,x{},y{};
        BodyStyle style;
    } bodyCamera_;
    CameraOrbit orbit_,titleOrbit_;
    bool cut_=true,frontView_{},cockpitOrbit_{};
};

} // namespace relay
