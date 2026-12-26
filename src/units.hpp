#pragma once

namespace relay {
enum class UnitSystem { Metric, Imperial };

namespace units {
inline constexpr float metresPerMile=1609.344f;
inline constexpr float litresPerGallon=3.785411784f;
inline constexpr float poundsPerKg=2.204622622f;
inline constexpr float poundsPerNewton=.224808943f;
inline constexpr float poundFeetPerNm=.737562149f;

constexpr bool imperial(UnitSystem system) { return system==UnitSystem::Imperial; }
constexpr float power(float kilowatts,UnitSystem system) {
    return kilowatts/(imperial(system)?.745699872f:.73549875f);
}
constexpr const char* powerSuffix(UnitSystem system) { return imperial(system)?" HPS":" PS"; }
constexpr float speed(float metresPerSecond,UnitSystem system) {
    return metresPerSecond*(imperial(system)?3600.f/metresPerMile:3.6f);
}
constexpr float fuel(float litres,UnitSystem system) {
    return imperial(system)?litres/litresPerGallon:litres;
}
constexpr float mass(float kilograms,UnitSystem system) {
    return imperial(system)?kilograms*poundsPerKg:kilograms;
}
constexpr float force(float newtons,UnitSystem system) {
    return newtons*(imperial(system)?poundsPerNewton:.001f);
}
constexpr float torque(float newtonMetres,UnitSystem system) {
    return imperial(system)?newtonMetres*poundFeetPerNm:newtonMetres;
}
constexpr float fuelPrice(unsigned centsPerLitre,UnitSystem system) {
    return float(centsPerLitre)*.01f*(imperial(system)?litresPerGallon:1.f);
}
constexpr const char* speedSuffix(UnitSystem system) { return imperial(system)?" MPH":" KM/H"; }
constexpr const char* fuelSuffix(UnitSystem system) { return imperial(system)?" US GAL":" L"; }
constexpr const char* massSuffix(UnitSystem system) { return imperial(system)?" LB":" KG"; }
constexpr const char* forceSuffix(UnitSystem system) { return imperial(system)?" LBF":" KN"; }
constexpr const char* torqueSuffix(UnitSystem system) { return imperial(system)?" LB-FT":" NM"; }
constexpr const char* fuelPriceSuffix(UnitSystem system) { return imperial(system)?"/US GAL":"/L"; }
}
}
