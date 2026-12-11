#include "driving_condition.hpp"
#include "race.hpp"

#include <istream>
#include <ostream>
#include <stdexcept>

namespace relay::app {

DrivingCondition::DrivingCondition(const Vehicle& car)
    : wear(car.damage), fuel(car.fuel), nitrous(car.nitrousKg), dirt(car.bodyDirt), wetness(car.bodyWetness) {}

void DrivingCondition::apply(Vehicle& car) const {
    car.damage=wear;
    car.fuel=rf::clamp(fuel,0.f,car.spec().tank);
    car.nitrousKg=rf::clamp(nitrous,0.f,car.setup.nitrousCapacity);
    car.bodyDirt=dirt;
    car.bodyWetness=wetness;
}
void DrivingCondition::write(std::ostream& out) const {
    out<<"PLAYER_CONDITION "<<fuel<<' '<<nitrous<<' '<<dirt<<' '<<wetness<<' ';
    writeWear(out,wear);
    out<<'\n';
}
DrivingCondition DrivingCondition::read(std::istream& in,const CarSpec& spec,const Tune& tune) {
    DrivingCondition value;
    const auto valid=[](float v,float maximum) { return std::isfinite(v) && v>=0.f && v<=maximum; };
    if (!(in>>value.fuel>>value.nitrous>>value.dirt>>value.wetness) ||
        !valid(value.fuel,spec.tank) || !valid(value.nitrous,setupFor(spec,tune).nitrousCapacity) ||
        !valid(value.dirt,1.f) || !valid(value.wetness,1.f))
        throw std::runtime_error("Invalid open-world car condition");
    readWear(in,value.wear);
    return value;
}

} // namespace relay::app
