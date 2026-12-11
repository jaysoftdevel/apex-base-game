#include "game.hpp"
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
    show(Screen::Garage);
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
    capture("daybreak-20-performance-tuning");
    goBack();
    const auto high=graphics(GraphicsPreset::High);
    renderer_.setSettings(high.renderer);
    scene_.setGraphics(high);
    enterDealer(Facility::MotorExchange);
    capture("dealer-motor-exchange");
    show(Screen::Garage);
    setGraphics();
    std::cout<<"Daybreak 20 garage, paint studio, tuning and showroom verified\n";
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

void Game::captureCareer(const std::filesystem::path& out) {
    std::filesystem::create_directories(out);
    const auto capture=[&](std::string_view name) {
        render(1.f/60.f,{},false);
        renderer_.validateFrame();
        renderer_.screenshot(out/(std::string(name)+".ppm"));
    };
    enterCareer();
    capture("daybreak-20-career");
    act({1});
    capture("daybreak-20-career-event");
    act({3});
    if (screen_!=Screen::Race || race_->racers.size()!=fieldSize)
        throw std::runtime_error("The Daybreak 20 career race did not open with a full grid");
    capture("daybreak-20-career-grid");
    view_=CameraView::Cockpit;
    scene_.cameraCut();
    capture("daybreak-20-cockpit");
    const auto file=out/"career-verification.txt";
    career_.save(file);
    const auto loaded=Career::load(file);
    if (!loaded || loaded->funds()!=career_.funds() || loaded->car().wear.engine!=career_.car().wear.engine)
        throw std::runtime_error("Daybreak 20 career save lost its balance or condition");
}

} // namespace relay::app
