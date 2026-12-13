#pragma once

#include <frontier/math.hpp>

#include <array>
#include <string_view>

namespace relay {

// Keep these values stable. Career saves store the selected driver's index.
enum class CareerCharacter : unsigned char {
    MiraSantos, JonahReed, NadiaChen, EliasOkafor, TessaKovac, OwenMalik, Count
};

inline constexpr unsigned careerCharacterCount=unsigned(CareerCharacter::Count);

struct CareerProfile {
    std::string_view name,occupation;
    unsigned age;
    bool woman;
    rf::Color accent,skin,hair,shirt;
    std::array<std::string_view,3> story;
};

inline constexpr std::array<CareerProfile,careerCharacterCount> careerProfiles{{
    {"Mira Santos","Transit mechanic",29,true,{.98f,.69f,.31f,1},{.67f,.42f,.29f,1},{.15f,.08f,.06f,1},{.59f,.34f,.13f,1},{
        "Mira kept Westbank's last night buses on the road. When the depot closed, her aunt Rosa left her the little house beyond the Beltway and a garage full of labeled tools.",
        "Rosa taught her to change a clutch in that garage, with a secondhand radio and a floor jack. Mira used her last depot pay to get a faded Gritline 16 through inspection.",
        "She plans to build a two-bay repair shop. At the first Street event, the mechanic who always stood behind the pit wall finally gets to drive. Every repair bill comes out of her own pocket."
    }},
    {"Jonah Reed","Line cook",26,false,{.99f,.52f,.42f,1},{.86f,.62f,.53f,1},{.37f,.22f,.13f,1},{.52f,.25f,.19f,1},{
        "Jonah worked the evening line at a Foundry diner. A burst water main shut the kitchen the week he was due to take over. He turned down another night shift and bought the old caretaker's cottage from the retiring owner.",
        "He put the last of his savings into a Gritline with a primer fender. On Sundays he used to time his sister's autocross laps with the kitchen's spare stopwatch.",
        "She entered him in the next Street meet after he paid back the money she lent for the move. He wants to put his name on a food truck. Getting the old hatch across the line is today's job."
    }},
    {"Nadia Chen","Traffic analyst",32,true,{.55f,.89f,.73f,1},{.76f,.55f,.36f,1},{.10f,.075f,.061f,1},{.32f,.48f,.43f,1},{
        "Nadia wrote signal timings for Eastbank. Months of night surveys showed her how the same corner could change with rain, traffic and temperature. When her contract ended, she kept the logbooks and moved into her mother's unused house beyond the ring.",
        "She sold her city scooter and bought a Gritline 16 to test what those notebooks could tell her at a closed-course practice. Her instructor noticed she saved more time braking than chasing horsepower.",
        "Now the local racing club wants her to run the first full Street card. She wants to make the grid on pace, with the repairs, tires and entry fees paid by her own results."
    }},
    {"Elias Okafor","Warehouse electrician",34,false,{.48f,.75f,1.f,1},{.43f,.25f,.17f,1},{.095f,.064f,.052f,1},{.23f,.40f,.60f,1},{
        "Elias repaired the conveyor motors at Glassport's container yards. He saved for seven years to buy his father's small house outside the Beltway, where they used to practice finding electrical faults at a crowded workbench.",
        "The sale took most of his savings. His father let the old Gritline go with it, on the condition Elias fixed the charging circuit and brought it to the Sunday meet himself.",
        "When the yard offered him another overnight rotation, he asked for daytime shifts so he could race. He wants an electrical diagnostic bay with his own name on the door. His father has already booked a place at the fence."
    }},
    {"Tessa Kovac","Recovery technician",24,true,{.94f,.66f,.78f,1},{.88f,.68f,.57f,1},{.42f,.16f,.10f,1},{.44f,.24f,.37f,1},{
        "Tessa spent her apprenticeship recovering cars from winter ditches. Her mentor sold her a plain cottage beyond the ring when he retired. He left a floor jack, a shop manual and the keys to a Gritline 16 she had helped put back on the road.",
        "She kept driving relief shifts to pay for the house. The first night she slept there, she heard her old boss on the radio training a new apprentice to cover her run.",
        "Winning enough to fit a proper recovery bay is the long bet. The short one is making it through her first Street grid without another driver needing her old tow truck."
    }},
    {"Owen Malik","Freelance photographer",31,false,{.68f,.70f,1.f,1},{.62f,.40f,.26f,1},{.115f,.080f,.062f,1},{.25f,.29f,.49f,1},{
        "Owen photographed weekend races from outside the barriers for years. When a magazine folded without paying his last three invoices, he moved into the little house his uncle had left him at the far side of the Beltway.",
        "He sold his second camera body and bought a Gritline 16 from a club marshal. It came with one mismatched hubcap, an inspection receipt and a print of the owner's first start tucked in the handbook.",
        "He has promised the marshal a new photo from inside the cockpit. If he can turn those first Street starts into regular finishes, he can keep the house and tell the rest of the season from the driver's seat."
    }},
}};

constexpr const CareerProfile& careerProfile(CareerCharacter character) {
    const unsigned index=unsigned(character);
    return careerProfiles[index<careerCharacterCount?index:0u];
}

} // namespace relay
