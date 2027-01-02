#pragma once

#include "career_workshops.hpp"
#include "paint_finishes.hpp"
#include <algorithm>
#include <cstddef>

namespace relay::body_shop {

// The body workshop is also accessible from the standalone garage. Keep the
// existing film, wheel and panel finishes on cars without geometry packs.
inline constexpr unsigned paint=0u, full=1u;
inline constexpr std::array<BodyPart,8> parts{
    BodyPart::FrontBumper,BodyPart::RearBumper,BodyPart::Skirts,BodyPart::Wing,
    BodyPart::Hood,BodyPart::Flares,BodyPart::Rims,BodyPart::Tint};
inline constexpr std::array<std::string_view,5> kitNames{
    "Factory","Street","Sport","Circuit","Custom"};
inline constexpr std::array<std::string_view,4> kitDetails{
    "Restore all six panels. Keep paint, wheels and tint.",
    "Six matching extensions with a closed hood and low rear lip.",
    "Six parts with an intake hood and raised rear wing.",
    "Six parts with intake hood, wide arches and a twin wing."};

constexpr unsigned categoryCount(bool pack) { return pack?2u+unsigned(parts.size()):6u; }
constexpr bool complete(unsigned section,bool pack) { return pack && section==full; }
constexpr BodyPart partAt(unsigned section,bool pack) {
    if (!section || section>=categoryCount(pack) || complete(section,pack)) return BodyPart::Count;
    return pack?parts[section-2u]:bodyKitParts[section-1u];
}
inline std::string_view name(unsigned section,bool pack) {
    if (section==paint) return "Paint";
    if (complete(section,pack)) return "Full kit";
    return bodyPartName(partAt(section,pack));
}
inline unsigned current(const BodyStyle& look,unsigned section,bool pack) {
    if (section==paint) return look.paint;
    if (complete(section,pack)) return installedBodyKit(look);
    const auto part=partAt(section,pack);
    return part==BodyPart::Count?0u:look[part];
}

inline bool materialAvailable(unsigned section,bool pack) {
    return pack && (complete(section,pack) || carbonEligible(partAt(section,pack)));
}
inline BodyMaterial currentMaterial(const BodyStyle& look,unsigned section,bool pack) {
    if (!pack) return BodyMaterial::BodyColor;
    if (complete(section,pack)) {
        const auto count=std::count_if(bodyAeroParts.begin(),bodyAeroParts.end(),
            [&](BodyPart part){return look.carbon(part);});
        if (count>0 && count<std::ptrdiff_t(bodyAeroParts.size())) return BodyMaterial::Mixed;
        return count?BodyMaterial::Carbon:BodyMaterial::BodyColor;
    }
    return look.carbon(partAt(section,pack))?BodyMaterial::Carbon:BodyMaterial::BodyColor;
}
constexpr std::string_view materialName(BodyMaterial material) {
    return material==BodyMaterial::Mixed?"Mixed":material==BodyMaterial::Carbon?"Carbon":"Body color";
}

struct Offer {
    BodyProgress proposed;
    BodyKit item{};
    UpgradeTier stage=UpgradeTier::Factory;
    unsigned installed{};
    bool changed{},valid{};
    bool released(const WorkshopAccess& access,unsigned level) const {
        return valid && access.permits(level) && access.stocks(stage) && level>=item.level;
    }
};

// One quote powers rendering, the purchase button and the actual transaction.
// Preview never writes into an OwnedCar, even for an unaffordable full kit.
inline Offer quote(const BodyProgress& saved,unsigned section,unsigned selection,bool pack,
                   BodyMaterial material=BodyMaterial::Mixed) {
    Offer result{saved};
    if (section>=categoryCount(pack)) return result;
    result.installed=current(saved.installed,section,pack);
    result.changed=result.installed!=selection;
    if (section==paint) {
        if (!validPaint(selection)) return result;
        result.item=paintQuote(selection);
        result.stage=paintWorkshopStage(result.item.level);
        result.proposed.installed.paint=static_cast<unsigned char>(selection);
    } else {
        const auto add=[&](BodyPart part,unsigned choice) {
            const auto partQuote=pack?bodyKit(part,choice):originalBodyFinish(part,choice);
            if (partQuote.name.empty() || !result.proposed.apply(part,choice,20u)) return false;
            // The geometry purchase includes both finishes. A mixed kit keeps
            // each fitted slot's finish, with new panels defaulting to paint.
            if (pack && carbonEligible(part)) {
                const bool carbon=material==BodyMaterial::Mixed?saved.installed.carbon(part):
                    material==BodyMaterial::Carbon;
                auto& target=result.proposed.installed;
                target.setCarbon(part,carbon);
                if (target.carbon(part)!=saved.installed.carbon(part)) result.changed=true;
            }
            result.stage=std::max(result.stage,UpgradeTier(bodyTierFor(part,choice)));
            if (!saved.has(part,choice)) {
                result.item.price+=partQuote.price;
                result.item.level=std::max(result.item.level,partQuote.level);
            }
            return true;
        };
        if (complete(section,pack)) {
            if (selection>=bodyOptionCount) return result;
            result.item={kitNames[selection],kitDetails[selection],1,0};
            for (const auto part:bodyAeroParts)
                if (!add(part,bodyKitChoice(part,selection))) return result;
        } else {
            const auto part=partAt(section,pack);
            const auto kit=pack?bodyKit(part,selection):originalBodyFinish(part,selection);
            result.item={kit.name,kit.description,1,0};
            if (!add(part,selection)) return result;
        }
    }
    result.valid=true;
    return result;
}
} // namespace relay::body_shop
