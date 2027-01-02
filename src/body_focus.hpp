#pragma once

#include "vehicle.hpp"

namespace relay {
enum class BodyShot : unsigned {
    Normal, FullFront, FullRear, Front, Rear, Sills, Wing, Hood, Arch, RearArch, Rim, Glass, Count
};
struct BodyFocus {
    BodyShot shot=BodyShot::Normal;
    unsigned option{};
    bool operator==(const BodyFocus&) const=default;
};
constexpr BodyShot bodyPartShot(BodyPart part) {
    switch (part) {
    case BodyPart::FrontBumper: return BodyShot::Front;
    case BodyPart::RearBumper: return BodyShot::Rear;
    case BodyPart::Skirts: return BodyShot::Sills;
    case BodyPart::Wing: return BodyShot::Wing;
    case BodyPart::Hood: return BodyShot::Hood;
    case BodyPart::Flares: return BodyShot::Arch;
    case BodyPart::Rims: return BodyShot::Rim;
    case BodyPart::Tint: return BodyShot::Glass;
    default: return BodyShot::FullFront;
    }
}
constexpr BodyPart bodyShotPart(BodyShot shot) {
    switch (shot) {
    case BodyShot::Front: return BodyPart::FrontBumper;
    case BodyShot::Rear: return BodyPart::RearBumper;
    case BodyShot::Sills: return BodyPart::Skirts;
    case BodyShot::Wing: return BodyPart::Wing;
    case BodyShot::Hood: return BodyPart::Hood;
    case BodyShot::Arch: case BodyShot::RearArch: return BodyPart::Flares;
    case BodyShot::Rim: return BodyPart::Rims;
    case BodyShot::Glass: return BodyPart::Tint;
    default: return BodyPart::Count;
    }
}
constexpr BodyFocus bodyInspection(unsigned view,const BodyStyle& proposed) {
    const auto shot=view<unsigned(BodyShot::Count)?BodyShot(view):BodyShot::Normal;
    const auto part=bodyShotPart(shot);
    return {shot,part==BodyPart::Count?0u:unsigned(proposed.options[unsigned(part)])};
}
inline constexpr std::array<std::string_view,unsigned(BodyShot::Count)> bodyShotNames{
    "Free orbit","Full front","Full rear","Front bumper","Rear bumper","Side skirts",
    "Rear wing","Hood","Front arch","Rear arch","Wheel","Windows"};
}
