#include "preferences.hpp"
#include "car_expansions.hpp"
#include "paint_finishes.hpp"
#include "legacy_vehicle_limits.hpp"
#include "sdl_game.hpp"

#include <algorithm>
#include <charconv>
#include <fstream>
#include <iomanip>
#include <iterator>
#include <iostream>
#include <jsd/filesystem.hpp>
#include <jsd/project.hpp>
#include <limits>
#include <locale>
#include <sstream>

namespace relay::app {

std::filesystem::path userData() {
    char* path=SDL_GetPrefPath("ApexRelay","ApexRelay");
    if (!path) return {};
    const auto result=jsd::utf8_path(path);
    SDL_free(path);
    return result;
}

namespace {
constexpr unsigned superchargerPrefsVersion=36u, partFinishPrefsVersion=37u;
constexpr unsigned currentPrefsVersion=16u+carCount;

// Reconstruct the old stock preset before applying the older migrations below.
// Never infer Max from a handful of settings or modify a saved Custom profile.
GraphicsOptions stockMax92() {
    auto options=graphics(GraphicsPreset::Max);
    auto& s=options.renderer;
    s.visibilityBuffer=true;
    s.renderScale=.95f;
    s.temporalWeight=.86f;
    s.sharpening=.12f;
    s.motionBlurStrength=.24f;
    s.aperture=.70f;
    s.maximumBlur=6.f;
    s.focusAdaptation=5.f;
    s.exposureCompensation=-.12f;
    s.exposureAdaptation=3.f;
    s.maxExposureEV=1.05f;
    s.localExposure=.11f;
    s.contrast=1.057f;
    s.saturation=1.f;
    s.bloomThreshold=1.76f;
    s.bloomStrength=.145f;
    return options;
}
}

// Career and sandbox use separate garages. Remember the most recent committed
// selection by asset ID, without altering either mode's saved setup.
void rememberCar(const std::filesystem::path& directory,CarClass car) {
    if (directory.empty() || !playableCar(car)) return;
    try {
        jsd::project::atomicWrite(directory/"last-car.txt",std::string(vehicleAssetStem(car))+"\n");
    } catch (const std::exception& error) {
        std::cerr<<"Apex Relay could not remember the selected vehicle: "<<error.what()<<'\n';
    }
}

CarClass benchmarkCar(const std::filesystem::path& directory,std::optional<CarClass> savedModel,
                      CarClass fallback) {
    if (!directory.empty()) {
        std::ifstream saved(directory/"last-car.txt");
        std::string id;
        if (saved>>std::setw(96)>>id)
            for (auto model:playableCars)
                if (vehicleAssetStem(model)==id) return model;
    }
    // Migrate existing profiles. An absent/invalid save retains the old default.
    return savedModel && playableCar(*savedModel)?*savedModel:fallback;
}

static std::string sandboxExpansions(CarClass model,std::span<const Tune> tuning,
    std::span<const WorkshopProgress> workshop,std::span<const BodyProgress> body) {
    expansions::Report report(model);
    const BodyProgress factory;
    for (auto car:playableCars) {
        const auto i=unsigned(car);
        if (i<tuning.size() && i<workshop.size())
            report.add(car,i<body.size()?body[i]:factory,tuning[i],workshop[i]);
    }
    return report.finish();
}

Preferences loadPreferences(const std::filesystem::path& path) {
    Preferences result;
    result.menu.compactDrivingHud=true;
    if (path.empty()) return result;
    std::ifstream in(path/"preferences.txt");
    std::string version;
    unsigned preset=2,volume=8,model=0;
    bool fullscreen=true,vsync=true,legacyMixedGrid=false;
    if (!(in>>version>>preset>>volume>>fullscreen>>vsync>>model>>legacyMixedGrid)) return result;
    auto& m=result.menu;
    // In existing profiles an absent HUD tag means the driver chose telemetry.
    m.compactDrivingHud=false;
    constexpr std::string_view prefix="AR_PREFS_";
    unsigned release{};
    bool currentRoster=false;
    if (version.starts_with(prefix)) {
        const auto first=version.data()+prefix.size();
        const auto end=version.data()+version.size();
        const auto [last,error]=std::from_chars(first,end,release);
        currentRoster=error==std::errc{} && last==end && release>=15u && release<=std::max(currentPrefsVersion,16u+conceptFleetEnd);
    }
    const bool withSupercharger=currentRoster && release>=superchargerPrefsVersion;
    const bool withPartFinishes=currentRoster && release>=partFinishPrefsVersion;
    const unsigned rosterSlots=currentRoster?release-14u-unsigned(withSupercharger)-unsigned(withPartFinishes):retiredCarCount;
    const bool expandedBody=version=="AR_PREFS_14" || currentRoster;
    const bool withStrands=version=="AR_PREFS_13" || expandedBody;
    const bool withBody=version=="AR_PREFS_12" || withStrands;
    const bool withCutsceneBag=version=="AR_PREFS_11" || withBody;
    const bool withNitrous=version=="AR_PREFS_10" || withCutsceneBag;
    unsigned savedCars=originalCarCount;
    const bool singleFile=version=="AR_PREFS_9" || withNitrous;
    const bool legacy=version=="AR_PREFS_3";
    const auto storedPreset=version=="AR_PREFS_2"?std::min(preset,2u)+1u:legacy?std::min(preset,4u):preset;
    const auto oldPreset=storedPreset<=unsigned(LegacyGraphicsPreset::Cinematic)?
        std::optional(LegacyGraphicsPreset(storedPreset)):std::nullopt;
    const auto legacyProfile=[&](PresetRevision revision=PresetRevision::LastRelease) {
        return oldPreset?legacyGraphics(*oldPreset,revision):graphics(GraphicsPreset::Performance);
    };
    if (version=="AR_PREFS_2") {
        m.graphics=legacyProfile();
    } else if (version=="AR_PREFS_3" || version=="AR_PREFS_4" || version=="AR_PREFS_5" || version=="AR_PREFS_6" ||
        version=="AR_PREFS_7" || version=="AR_PREFS_8" || singleFile) {
        m.graphics=legacyProfile(legacy?PresetRevision::Legacy:
            version=="AR_PREFS_4"?PresetRevision::Previous:PresetRevision::LastRelease);
        unsigned clouds=0;
        auto& g=m.graphics;
        if (!(in>>m.showFps>>m.resolution.width>>m.resolution.height>>g.fieldOfView>>g.materialDetail>>
              g.terrainDetail>>g.clutter>>g.clutterRange>>g.particles>>g.localLights>>g.geometry>>g.decals>>
              g.atmosphere>>g.haze>>clouds)) return {};
        g.strandHair=false;
        if (withStrands && !(in>>g.strandHair)) return {};
        g.fieldOfView=std::clamp(std::isfinite(g.fieldOfView)?g.fieldOfView:46.f,38.f,88.f);
        for (auto* tier:{&g.materialDetail,&g.terrainDetail,&g.clutter,&g.particles,&g.localLights,&g.geometry})
            *tier=std::min(*tier,3u);
        g.clutterRange=std::clamp(g.clutterRange,25u,100u);
        g.clouds=static_cast<gfx::Quality>(std::min(clouds,4u));
        if (m.resolution.width<960 || m.resolution.height<540 || m.resolution.width>16384 || m.resolution.height>16384)
            m.resolution={};
        std::string error;
        if (!singleFile) gfx::loadSettings(path/"graphics.ini",g.renderer,error);
        if (legacy) {
            if (g==legacyProfile(PresetRevision::Legacy)) g=legacyProfile();
            else g.streetReflections=legacyProfile().streetReflections;
        } else {
            unsigned street=0,venue=0;
            if (!(in>>street>>venue)) return {};
            g.streetReflections=static_cast<StreetReflections>(std::min(street,3u));
            m.venue=static_cast<Venue>(std::min(venue,venueCount-1u));
            if (withCutsceneBag && (!(in>>savedCars) || savedCars==0 || savedCars>rosterSlots)) return {};
            if (version=="AR_PREFS_4" && (g==legacyProfile(PresetRevision::BeforeLens) ||
                                         g==legacyProfile(PresetRevision::Previous)))
                g=legacyProfile();
        }
    } else {
        return result;
    }
    m.audio.master=std::min(volume,10u);
    if (currentRoster && model>=rosterSlots) return {};
    m.model=currentRoster && playableCar(CarClass(model))?CarClass(model):productionCar;
    m.fullscreen=fullscreen;
    m.vsync=vsync;
    m.selectedResolution=m.resolution;
    const bool hasWorkshop=version=="AR_PREFS_7" || version=="AR_PREFS_8" || singleFile;
    const auto tuneFormat=withSupercharger?TuneFormat::Supercharger:withNitrous?TuneFormat::Nitrous:
        (version=="AR_PREFS_6" || hasWorkshop)?TuneFormat::Parts:TuneFormat::Maps;
    for (unsigned car=0;car<savedCars;++car) {
        Tune tune;
        if (!readTune(in,tune,tuneFormat)) {
            if (singleFile) return {};
            break;
        }
        if (currentRoster && car<carCount) result.tuning[car]=tune;
    }
    if (hasWorkshop) for (unsigned car=0;car<savedCars;++car) {
        for (unsigned i=0;i<tunePartCount(tuneFormat);++i) {
            unsigned value{};
            if (!(in>>value)) {
                if (singleFile) return {};
                break;
            }
            if (currentRoster && car<carCount && value<(1u<<upgradeTiers.size())) result.workshop[car].owned[i]|=value;
        }
    }
    if (version=="AR_PREFS_8" || singleFile) {
        bool retiredIntroFlag=false;
        in>>retiredIntroFlag;
    }
    if (singleFile) {
        unsigned camera=0,retiredReel=0;
        std::string error;
        if (!(in>>camera>>m.automaticTransmission) || camera>=unsigned(CameraView::Count) ||
            (withNitrous && !(in>>retiredReel))) return {};
        if (withBody) {
            if (!(in>>m.shopSpend) || m.shopSpend>100'000'000u) return {};
            for (unsigned car=0;car<savedCars;++car) {
                for (unsigned part=0;part<(expandedBody?bodyPartCount:originalBodyPartCount);++part) {
                    unsigned installed=0,mask=0;
                    if (!(in>>installed>>mask) || !expansions::validOption(BodyPart(part),installed,mask)) return {};
                    if (currentRoster && car<carCount) {
                        result.body[car].installed.options[part]=static_cast<unsigned char>(installed);
                        result.body[car].owned[part]=static_cast<unsigned char>(mask);
                    }
                }
                BodyStyle retiredStyle;
                auto& style=car<carCount?result.body[car].installed:retiredStyle;
                if (withPartFinishes && !readPartFinishes(in,style)) return {};
            }
            in>>std::ws;
            // Put units first so older releases can still read them and skip the audio comment.
            for (unsigned optionIndex=0;optionIndex<6u && in.peek()=='#';++optionIndex) {
                std::string option;
                std::getline(in,option);
                if (!option.empty() && option.back()=='\r') option.pop_back();
                if (option=="# apex_relay_units=imperial") m.units=UnitSystem::Imperial;
                if (option=="# apex_relay_hud=compact") m.compactDrivingHud=true;
                if (option=="# apex_relay_screenshot=png") m.screenshotFormat=ScreenshotFormat::Png;
                if (option=="# apex_relay_npc_traffic=off") m.npcTraffic=false;
                constexpr std::string_view audioTag="# apex_relay_audio=";
                if (option.starts_with(audioTag)) {
                    unsigned game{},radio{};
                    std::istringstream levels(option.substr(audioTag.size()));
                    if (levels>>game>>radio) {
                        m.audio.game=std::min(game,10u);
                        m.audio.radio=std::min(radio,10u);
                        bool enabled{};
                        if (levels>>enabled) m.radioOn=enabled;
                        if (levels>>enabled) m.radioMuted=enabled;
                    }
                }
                constexpr std::string_view paintTag="# apex_relay_paint=";
                if (currentRoster && option.starts_with(paintTag)) {
                    std::istringstream finishes(option.substr(paintTag.size()));
                    for (unsigned car=0;car<savedCars;++car) {
                        unsigned index{};
                        if (!(finishes>>index) || !validPaint(index)) return {};
                        if (car<carCount) result.body[car].installed.paint=static_cast<unsigned char>(index);
                    }
                }
            }
        }
        if (!gfx::readSettings(in,m.graphics.renderer,error)) return {};
        result.view=static_cast<CameraView>(camera);
    }
    constexpr std::array revisions{PresetRevision::LastRelease,PresetRevision::BeforePassOrdering,
        PresetRevision::BeforeLightingUpdate,PresetRevision::BeforeSurfaceUpdate,PresetRevision::BeforeEngineIntegration,
        PresetRevision::BeforeViewDistance,PresetRevision::BeforeGrounding,PresetRevision::BeforeRendering,
        PresetRevision::BeforePerformance,PresetRevision::Previous,PresetRevision::BeforeLens,PresetRevision::Legacy};
    for (const auto current:graphicsPresets) {
        if (storedPreset!=unsigned(current)) continue;
        const auto updated=graphics(current);
        // Only migrate exact stock settings. Treat any user adjustment to
        // lighting or other options as custom, including small bloom edits.
        auto stock61=updated;
        if (current==GraphicsPreset::Max || current==GraphicsPreset::High) {
            const bool maximum=current==GraphicsPreset::Max;
            stock61.renderer.bloomThreshold=maximum?1.48f:1.81f;
            stock61.renderer.bloomStrength=maximum?.132f:.105f;
            if (m.graphics==stock61) m.graphics=updated;
        }
        if (current==GraphicsPreset::Max) {
            // 0.1.2 and earlier stock profiles requested the picking pass.
            // Match the entire stored preset so custom preferences survive.
            auto previous=stock61;
            previous.renderer.visibilityBuffer=true;
            if (m.graphics==previous) m.graphics=updated;
            previous.renderer.viewDistance*=.5f;
            if (m.graphics==previous) m.graphics=updated;
        }
        const auto lastStock=current==GraphicsPreset::Max?stockMax92():stock61;
        if (m.graphics==lastStock) m.graphics=updated;
        if (current==GraphicsPreset::Minimal) {
            auto original=updated;
            original.renderer.anisotropy=2;
            original.materialDetail=original.terrainDetail=0;
            if (m.graphics==original) m.graphics=updated;
            auto shortRange=original;
            shortRange.renderer.viewDistance*=.5f;
            if (m.graphics==shortRange) m.graphics=updated;
            original.renderer.renderScale=.50f;
            original.renderer.upscaler=rf::gfx::Upscaler::Off;
            original.renderer.anisotropy=1;
            original.renderer.sharpening=0.f;
            original.streetReflections=StreetReflections::Off;
            if (m.graphics==original) m.graphics=updated;
            original.renderer.gpuTargetHz=0;
            if (m.graphics==original) m.graphics=updated;
        }
        constexpr std::array tiers{PerformanceTier::Software,PerformanceTier::Compatible,PerformanceTier::Accelerated};
        // Migrate only unmodified stock profiles. Older saves can have
        // half the current scenery range, including the accelerated tier.
        if (current==GraphicsPreset::Performance) for (auto tier:tiers) {
            const auto stock=graphics(current,tier);
            auto old=stock;
            // Through 0.2.6 only the software tier disabled both passes.
            // Compare the entire original profile before changing either.
            if (tier!=PerformanceTier::Software)
                old.renderer.shadows=old.renderer.ambientOcclusion=gfx::Quality::Low;
            const auto matches=[&](GraphicsOptions previous) {
                if (m.graphics==previous) return true;
                previous.renderer.viewDistance*=.5f;
                return m.graphics==previous;
            };
            if (matches(old)) {
                m.graphics=stock;
                break;
            }
            old.renderer.renderScale=tier==PerformanceTier::Accelerated?.90f:tier==PerformanceTier::Software?.60f:.75f;
            if (tier==PerformanceTier::Accelerated) old.renderer.viewDistance=1200.f;
            if (matches(old)) {
                m.graphics=stock;
                break;
            }
        }
        const bool doubledRange=std::ranges::any_of(tiers,[&](PerformanceTier tier) {
            auto old=current==GraphicsPreset::Max?lastStock:graphics(current,tier);
            old.renderer.viewDistance*=.5f;
            return m.graphics==old;
        });
        auto priorRange=lastStock;
        priorRange.renderer.viewDistance=current==GraphicsPreset::Max?1600.f:priorRange.renderer.viewDistance*.5f;
        auto priorScale=priorRange;
        if (current==GraphicsPreset::Max) priorScale.renderer.renderScale=2.f;
        auto priorColor=priorScale;
        if (current==GraphicsPreset::High || current==GraphicsPreset::Max) {
            const bool max=current==GraphicsPreset::Max;
            auto& previous=priorColor.renderer;
            previous.toneMapper=max?gfx::ToneMapper::Filmic:gfx::ToneMapper::ACES;
            previous.exposureCompensation=max?.14f:0.f;
            previous.minExposureEV=-2.f;
            previous.maxExposureEV=2.f;
            previous.localExposure=max?.25f:0.f;
            previous.contrast=1.025f;
            previous.vignette=.03f;
            previous.bloomThreshold=max?1.50f:1.72f;
            previous.bloomStrength=max?.18f:.10f;
        }
        auto lastPreset=priorColor;
        if (current==GraphicsPreset::High) {
            auto& previous=lastPreset.renderer;
            previous.renderScale=1.f;
            previous.depthOfField=gfx::Quality::Medium;
            previous.temporalWeight=.86f;
            previous.sharpening=.12f;
            previous.gpuTargetHz=0;
            previous.exposureCompensation=.10f;
            previous.bloomThreshold=1.50f;
            previous.bloomStrength=.13f;
        }
        auto previousUpscaling=lastPreset;
        if (current==GraphicsPreset::High || current==GraphicsPreset::Max)
            previousUpscaling.renderer.upscaler=gfx::Upscaler::Spatial;
        auto previousDistance=previousUpscaling;
        if (current==GraphicsPreset::High) previousDistance.renderer.viewDistance=685.f;
        if (current==GraphicsPreset::Max) previousDistance.renderer.viewDistance=800.f;
        if (doubledRange || m.graphics==priorRange || m.graphics==priorScale || m.graphics==priorColor || m.graphics==lastPreset ||
            m.graphics==previousUpscaling || m.graphics==previousDistance ||
            std::any_of(revisions.begin(),revisions.end(),
                [&](PresetRevision revision){ return m.graphics==legacyProfile(revision); }))
            m.graphics=updated;
    }
    m.graphics.renderer.viewDistance=std::max(cityMinimumViewDistance,m.graphics.renderer.viewDistance);
    result.adaptivePerformance=storedPreset==unsigned(GraphicsPreset::Performance) && isPerformancePreset(m.graphics);
    m.preset=result.adaptivePerformance?GraphicsPreset::Performance:matchGraphicsPreset(m.graphics,m.graphicsTier);
    for (unsigned i=0;i<carCount;++i) {
        if (retiredConcept(i)) {
            // Keep the serialized position but clear vehicle-specific customization.
            result.tuning[i]={};
            result.workshop[i]={};
            result.body[i]={};
            continue;
        }
        result.workshop[i].includeInstalled(CarClass(i),result.tuning[i]);
    }
    // Only the retired, non-indexed roster loses obsolete body IDs.
    if (!currentRoster) for (auto& car:result.body) car.retainPaint();
    if (currentRoster && playableCar(CarClass(model))) result.savedModel=m.model;
    m.tune=result.tuning[unsigned(m.model)];
    expansions::repair(path/"preferences.txt",[&] {
        return sandboxExpansions(m.model,result.tuning,result.workshop,result.body);
    },jsd::project::atomicWrite);
    return result;
}

void writePreferences(const std::filesystem::path& file,const MenuState& m,
    std::span<const Tune> tuning,std::span<const WorkshopProgress> workshop,
    CameraView view,std::span<const BodyProgress> body) {
    std::ostringstream out;
    out.imbue(std::locale::classic());
    const auto& g=m.graphics;
    out<<std::setprecision(std::numeric_limits<float>::max_digits10)
       <<"AR_PREFS_"<<currentPrefsVersion<<' '<<unsigned(matchGraphicsPreset(g,m.graphicsTier))<<' '
       <<m.audio.master<<' '<<m.fullscreen<<' '<<m.vsync<<' '
       <<unsigned(m.model)<<" 0 "<<m.showFps<<' '<<m.resolution.width<<' '<<m.resolution.height<<' '
       <<g.fieldOfView<<' '<<g.materialDetail<<' '<<g.terrainDetail<<' '<<g.clutter<<' '<<g.clutterRange<<' '
       <<g.particles<<' '<<g.localLights<<' '<<g.geometry<<' '<<g.decals<<' '<<g.atmosphere<<' '<<g.haze<<' '<<unsigned(g.clouds)<<' '
       <<g.strandHair<<' '<<unsigned(g.streetReflections)<<' '<<unsigned(m.venue)<<' '<<tuning.size()<<'\n';
    for (const auto& tune:tuning) writeTune(out,tune)<<'\n';
    for (const auto& progress:workshop) {
        for (const auto mask:progress.owned) out<<mask<<' ';
        out<<'\n';
    }
    out<<0<<' '<<unsigned(view)<<' '<<m.automaticTransmission<<' '<<0<<'\n';
    {
        out<<m.shopSpend<<'\n';
        const BodyProgress factoryBody{};
        for (std::size_t i=0;i<tuning.size();++i) {
            const auto& car=i<body.size()?body[i]:factoryBody;
            for (unsigned part=0;part<bodyPartCount;++part) {
                if (part) out<<' ';
                out<<unsigned(car.installed.options[part])<<' '<<unsigned(car.owned[part]);
            }
            writePartFinishes(out,car.installed)<<'\n';
        }
        if (units::imperial(m.units)) out<<"# apex_relay_units=imperial\n";
        out<<"# apex_relay_audio="<<m.audio.game<<' '<<m.audio.radio<<' '<<m.radioOn<<' '<<m.radioMuted<<'\n';
        out<<"# apex_relay_paint=";
        for (std::size_t i=0;i<tuning.size();++i)
            out<<unsigned(i<body.size()?body[i].installed.paint:0u)<<' ';
        out<<'\n';
        if (m.compactDrivingHud) out<<"# apex_relay_hud=compact\n";
        if (!m.npcTraffic) out<<"# apex_relay_npc_traffic=off\n";
        if (m.screenshotFormat==ScreenshotFormat::Png) out<<"# apex_relay_screenshot=png\n";
    }
    gfx::writeSettings(out,g.renderer);
    if (std::filesystem::exists(file)) {
        auto backup=file;
        backup+=".previous";
        if (!std::filesystem::exists(backup)) {
            std::ifstream current(file,std::ios::binary);
            std::string version;
            if (current>>version && version!="AR_PREFS_"+std::to_string(currentPrefsVersion)) {
                current.seekg(0);
                const std::string original{std::istreambuf_iterator<char>(current),std::istreambuf_iterator<char>()};
                jsd::project::atomicWrite(backup,original);
            }
        }
    }
    expansions::commit(file,out.str(),sandboxExpansions(m.model,tuning,workshop,body),jsd::project::atomicWrite);
}

} // namespace relay::app
