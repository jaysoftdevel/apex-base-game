#include "game.hpp"
#include "body_pack.hpp"
#include "body_catalog.hpp"
#include "geometry.hpp"

#include <iostream>

namespace relay::app {

void Game::captureWorkshop(const std::filesystem::path& out) {
    std::filesystem::create_directories(out);
    constexpr float dt=1.f/60.f;
    const auto capture=[&](std::string_view name,Input input={}) {
        render(dt,input,false);
        renderer_.check();
        renderer_.validateFrame();
        renderer_.screenshot(out/(std::string(name)+".ppm"));
    };
    const auto previous=menu_;
    show(Screen::Title);
    capture("main-hub");
    Input select;
    select.ui.x=81.f;
    select.ui.y=376.f;
    select.ui.click=true;
    render(dt,select,false);
    if (screen_!=Screen::Garage) throw std::runtime_error("The main hub did not open the garage tile");
    capture("daybreak-20-garage");
    Input turn;
    turn.orbit={350.f,36.f,true};
    capture("daybreak-20-rear",turn);
    act({GaragePaint});
    if (screen_!=Screen::PaintShop) throw std::runtime_error("The paint studio did not open");
    const auto installed=bodyPartsForCar();
    act({PaintSelect});
    capture("daybreak-20-paint-studio");
    if (bodyPartsForCar()!=installed) throw std::runtime_error("Paint preview changed the installed finish");
    goBack();
    act({GarageTuning});
    turn.orbit.horizontal=-turn.orbit.horizontal;
    turn.orbit.vertical=-turn.orbit.vertical;
    capture("daybreak-20-performance-tuning",turn);
    goBack();
    const auto high=graphics(GraphicsPreset::High);
    renderer_.setSettings(high.renderer);
    scene_.setGraphics(high);
    enterDealer(Facility::MotorExchange);
    capture("dealer-motor-exchange");
    menu_=previous;
    setGraphics();
    menu_.careerMode=true;
    menu_.model=career_.active();
    menu_.tune=career_.car().tune;
    show(Screen::Career);
    capture("career-hub");
    menu_=previous;
    show(Screen::Garage);
    unsigned sites=0;
    for (const auto& site:cityLayout().garages()) {
        if (site.workshopBranch()==WorkshopBranch::Count) continue;
        const auto room=site.kind==Facility::Tuning?WorkshopRoom::Performance:
            site.kind==Facility::BodyWorks?WorkshopRoom::Paint:WorkshopRoom::Repair;
        scene_.cameraCut();
        const auto camera=scene_.garage(0.f,false,true,{},dt,{},0.f,productionCar,
            std::nullopt,room,false,nullptr,&site);
        const auto bounds=workshopCameraBounds(site);
        if (camera.position.x<bounds.minimum.x-.001f || camera.position.x>bounds.maximum.x+.001f ||
            camera.position.z<bounds.minimum.z-.001f || camera.position.z>bounds.maximum.z+.001f)
            throw std::runtime_error("A workshop camera went through the end or side walls");
        renderer_.end();
        renderer_.check();
        renderer_.validateFrame();
        renderer_.screenshot(out/("workshop-"+std::to_string(unsigned(site.workshopBranch()))+".ppm"));
        ++sites;
    }
    if (sites!=unsigned(WorkshopBranch::Count)) throw std::runtime_error("A city workshop was omitted from capture");
    std::cout<<"Daybreak 20 garage, paint studio, tuning and showroom verified\n";
    std::cout<<sites<<" city workshops plus main and career hubs captured\n";
}

void Game::captureCar(const std::filesystem::path& out,CarClass model) {
    std::filesystem::create_directories(out);
    constexpr float dt=1.f/60.f;
    const auto save=[&](std::string_view name) {
        renderer_.check();
        renderer_.validateFrame();
        renderer_.screenshot(out/(std::string(name)+".ppm"));
    };
    menu_.model=model;
    menu_.tune=garageTuning_[unsigned(model)];
    show(Screen::Garage);
    render(dt,{},false);
    if (renderer_.statistics().pendingStreamedMeshes)
        throw std::runtime_error("The first garage frame still needs car meshes");
    save("garage");
    const auto high=graphics(GraphicsPreset::High);
    renderer_.setSettings(high.renderer);
    scene_.setGraphics(high);
    const auto& spec=carSpec(model);
    const auto roof=spec.height;
    const auto distance=spec.length/4.4f;
    const V3 target{0,roof*.49f,.12f};
    const auto showroom=[&](std::string_view name,V3 eye) {
        scene_.cameraCut();
        const gfx::Camera camera{eye,rf::normalized(target-eye),34.f,.055f,std::nullopt};
        for (unsigned i=0;i<12;++i) {
            scene_.previewGarage(camera,target,0.f,dt,model);
            renderer_.end();
            if (i==0 && renderer_.statistics().pendingStreamedMeshes)
                throw std::runtime_error("The first close-up frame still needs car meshes");
        }
        save(name);
    };
    showroom("showroom",{-3.93f*distance,roof*.96f+.31f,4.07f*distance});
    showroom("rear",{-4.14f*distance,roof+.35f,-4.05f*distance});
    if (bodyPackAvailable(model)) {
        // Exercise the same controls as the interactive workshop. Keep the
        // player's real style and spending untouched throughout the capture.
        const auto initial=bodyPartsForCar();
        const auto spend=menu_.shopSpend;
        openPaintShop(Screen::Garage);
        act({PaintCategory});
        if (!body_shop::complete(bodyCategory_,bodyPack_))
            throw std::runtime_error("Body workshop did not open the kit catalogue");
        const auto preview=[&](std::string_view name,BodyShot shot) {
            act({PaintInspect,int(shot)-int(bodyView_)});
            for (unsigned frame=0;frame<4;++frame) render(dt,{},false);
            save(std::string("body-")+std::string(name));
        };
        bodyMaterial_=BodyMaterial::BodyColor;
        for (unsigned kit=1;kit<=3u;++kit) {
            act({PaintSelect,int(kit)-int(paintSelection_)});
            preview(body_shop::kitNames[kit],BodyShot::FullFront);
        }
        preview("tail",BodyShot::FullRear);
        preview("splitter",BodyShot::Front);
        preview("diffuser",BodyShot::Rear);
        preview("skirts",BodyShot::Sills);
        preview("wing",BodyShot::Wing);
        preview("arch",BodyShot::Arch);
        preview("rear-arch",BodyShot::RearArch);
        preview("hood-intake",BodyShot::Hood);
        act({PaintMaterial,1});
        if (bodyMaterial_!=BodyMaterial::Carbon) throw std::runtime_error("Body material selection failed");
        preview("carbon",BodyShot::FullFront);
        preview("carbon-tail",BodyShot::FullRear);
        preview("carbon-hood",BodyShot::Hood);
        preview("carbon-arch",BodyShot::Arch);
        act({PaintCategory,5});
        if (body_shop::partAt(bodyCategory_,bodyPack_)!=BodyPart::Hood)
            throw std::runtime_error("Body workshop hood selection failed");
        act({PaintSelect,3-int(bodyTierFor(BodyPart::Hood,paintSelection_))});
        bodyMaterial_=BodyMaterial::BodyColor;
        if (paintSelection_>3u) act({PaintCoating});
        preview("hood-closed",BodyShot::Hood);
        act({PaintCoating});
        if (paintSelection_!=6u) throw std::runtime_error("Body workshop intake toggle failed");
        goBack();
        if (initial!=bodyPartsForCar() || menu_.shopSpend!=spend)
            throw std::runtime_error("Body workshop preview mutated the active car");
    }
    setGraphics();
    startOpenWorld(Venue::Westbank);
    if (!race_ || !race_->openWorld() || race_->racers.front().vehicle.model!=model)
        throw std::runtime_error("Open World did not load the requested car");
    auto& car=race_->racers.front().vehicle;
    const auto forward=rf::transformVector(car.pose(1.f),{0,0,1});
    race_->world().velocity(car.body,forward*20.f);
    car.finishTick(race_->world());
    car.speed=20.f;
    car.rpm=car.spec().redline*.57f;
    car.gear=std::min(3,car.spec().gearCount);
    view_=CameraView::Cockpit;
    scene_.cameraCut();
    const auto camera=render(dt,{},false);
    if (rf::distance(camera.position,car.state.position)>1.65f ||
        rf::dot(camera.direction,forward)<.94f)
        throw std::runtime_error("Cockpit camera missed the driver's seat");
    save("cockpit");
    std::cout<<spec.name<<" garage, streamed detail levels, driving model and cockpit verified\n";
}

void Game::captureFleet(const std::filesystem::path& out) {
    std::filesystem::create_directories(out);
    auto high=graphics(GraphicsPreset::High);
    renderer_.setSettings(high.renderer);
    scene_.setGraphics(high);
    constexpr std::array angles{
        std::pair{"front",V3{-3.95f,1.90f,4.27f}},std::pair{"rear",V3{-3.95f,1.96f,-4.27f}},
        std::pair{"profile",V3{-5.88f,1.42f,0.f}}};
    for (const auto model:playableCars) {
        const auto& spec=carSpec(model);
        const auto& art=scene_.vehicleArt(model);
        const std::string name(vehicleAssetStem(model));
        for (const auto kind:{VehicleLampKind::Head,VehicleLampKind::Tail,VehicleLampKind::Reverse,
                             VehicleLampKind::FrontSignal,VehicleLampKind::RearSignal}) {
            const float end=(kind==VehicleLampKind::Head || kind==VehicleLampKind::FrontSignal)?1.f:-1.f;
            for (unsigned lod=0;lod<vehicleMeshLods;++lod) for (unsigned side=0;side<2;++side) {
                const auto& mount=art.lamp(kind,side,lod);
                const auto p=mount.position+V3{0,spec.ride,spec.massCenter()};
                if (std::abs(p.x)>spec.width*.58f || p.y<.15f || p.y>.83f*spec.height ||
                    p.z*end<spec.length*.22f || p.z*end>spec.length*.57f)
                    throw std::runtime_error(name+" has an optic outside its fascia at LOD "+
                        std::to_string(lod)+", lamp "+std::to_string(unsigned(kind))+", side "+std::to_string(side));
            }
        }
        const V3 target{0,spec.height*.47f,0};
        for (const auto& [label,view]:angles) {
            const V3 eye=view*(spec.length/4.55f);
            const gfx::Camera camera{eye,rf::normalized(target-eye),44.f,.065f,std::nullopt};
            scene_.cameraCut();
            for (unsigned frame=0;frame<2;++frame) {
                scene_.previewGarage(camera,target,0.f,1.f/60.f,model,WorkshopRoom::Performance,1.f);
                renderer_.end();
            }
            renderer_.validateFrame();
            renderer_.check();
            renderer_.screenshot(out/(name+"-"+label+".ppm"));
        }
        std::cout<<spec.name<<" close-up geometry and fitted light mounts at all three LODs verified\n";
    }
}

void Game::captureCareer(const std::filesystem::path& out) {
    std::filesystem::create_directories(out);
    const auto capture=[&](std::string_view name) {
        render(1.f/60.f,{},false);
        if (drivingView()) renderer_.validateFrame();
        else renderer_.check();
        renderer_.screenshot(out/(std::string(name)+".ppm"));
    };
    chooseCareerCharacter();
    capture("career-roster");
    act({int(CareerCharacter::MiraSantos)});
    act({int(DriverSkill::Rookie)});
    if (screen_!=Screen::Race || !race_ || !race_->openWorld() || activeModel_!=careerStarterCar ||
        career_.character()!=CareerCharacter::MiraSantos || career_.funds()!=2000u)
        throw std::runtime_error("A new career did not start in the Gritline 16");
    capture("career-status-driving");
    setMap(true);
    capture("career-status-map");
    setMap(false);
    careerHub();
    capture("gritline-16-career");
    act({5});
    capture("career-progression");
    goBack();
    act({1});
    capture("gritline-16-career-event");
    act({3});
    if (screen_!=Screen::Race || race_->racers.size()!=fieldSize)
        throw std::runtime_error("The Gritline 16 career race did not open with a full grid");
    if (std::ranges::any_of(race_->racers,[](const auto& racer) {
            return careerCarRating(racer.vehicle.model,racer.gridTune).raceClass!=1u;
        }) || std::ranges::all_of(race_->racers,[](const auto& racer) { return racer.vehicle.model==careerStarterCar; }))
        throw std::runtime_error("The starter race did not use a varied class 1 field");
    capture("gritline-16-career-grid");
    view_=CameraView::Cockpit;
    scene_.cameraCut();
    capture("gritline-16-cockpit");
    const auto file=out/"career-verification.txt";
    career_.save(file);
    const auto loaded=Career::load(file);
    if (!loaded || loaded->funds()!=career_.funds() || loaded->car().wear.engine!=career_.car().wear.engine)
        throw std::runtime_error("Gritline 16 career save lost its balance or condition");
}

} // namespace relay::app
