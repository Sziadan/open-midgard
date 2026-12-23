#pragma once

#include <array>

namespace qtui {

// HUD labels for every status the canonical client can draw.
// Legacy filenames come from StatusStateIconMap (HighPriest.exe GetStateFileName).
struct StatusIconCatalogEntry {
    int statusType;
    int skillId;
    const char* fallbackLabel;
    // Newer EFSTs outside the legacy map. Empty paths use the skill image.
    const char* effectPath = nullptr;
    const char* archiveSymbol = nullptr;
};

// EFST_SUMMON1..5 identify slots. rAthena sends e_wl_spheres in val1.
inline constexpr int SphereSkillId(int type, unsigned value1)
{
    if (type < 363 || type > 367) return 0;
    switch (value1) {
    case 0x44: return 2222; // Fire Ball
    case 0x45: return 2223; // Lightning Ball
    case 0x46: return 2224; // Water Ball
    case 0x47: return 2229; // Stone
    default: return 0; // Older packets omit the element.
    }
}

inline constexpr StatusIconCatalogEntry kStatusIconCatalog[] = {
    {0, 6, "Provoke"},
    {1, 8, "Endure"},
    {2, 60, "Two-Hand Quicken"},
    {3, 45, "Improve Concentration"},
    {4, 51, "Hiding"},
    {5, 135, "Cloaking"},
    {6, 138, "Enchant Poison"},
    {7, 139, "Poison React"},
    {8, 92, "Quagmire"},
    {9, 33, "Angelus"},
    {10, 34, "Blessing"},
    {11, 32, "Signum Crucis"},
    {12, 29, "Increase Agi"},
    {13, 30, "Decrease Agi"},
    {14, 71, "Slow Poison"},
    {15, 66, "Impositio Manus"},
    {16, 67, "Suffragium"},
    {17, 68, "Aspersio"},
    {18, 69, "Benedictio"},
    {19, 73, "Kyrie Eleison"},
    {20, 74, "Magnificat"},
    {21, 75, "Gloria"},
    {22, 78, "Lex Aeterna"},
    {23, 111, "Adrenaline Rush"},
    {24, 112, "Weapon Perfection"},
    {25, 113, "Over Thrust"},
    {26, 114, "Maximize Power"},
    {27, 63, "Pecopeco Ride"},
    {28, 127, "Falcon"},
    {29, 143, "Play Dead"},
    {30, 155, "Loud Exclamation"},
    {31, 157, "Energy Coat"},
    {32, 0, "Armor Broken"},
    {33, 0, "Weapon Broken"},
    {34, 0, "Hallucination"},
    {35, 0, "Overweight 50%"},
    {36, 0, "Overweight 90%"},
    {37, 0, "Concentration Potion"},
    {38, 0, "Awakening Potion"},
    {39, 0, "Berserk Potion"},
    {40, 0, "Speed Potion"},
    {41, 0, "Speed Potion"},
    {42, 0, "Increase Agi"},
    {50, 215, "Strip Weapon"},
    {51, 216, "Strip Shield"},
    {52, 217, "Strip Armor"},
    {53, 218, "Strip Helm"},
    {54, 234, "Chemical Protection Weapon"},
    {55, 235, "Chemical Protection Shield"},
    {56, 236, "Chemical Protection Armor"},
    {57, 237, "Chemical Protection Helm"},
    {58, 249, "Auto Guard"},
    {59, 252, "Reflect Shield"},
    {61, 256, "Providence"},
    {62, 257, "Defender"},
    {64, 0, "Holy Weapon"},
    {65, 279, "Auto Spell"},
    {68, 258, "Spear Quicken"},
    {90, 280, "Flame Launcher"},
    {91, 281, "Frost Weapon"},
    {92, 282, "Lightning Loader"},
    {93, 283, "Seismic Weapon"},
    {97, 0, "Undead"},
    {102, 0, "Status"},
    {104, 356, "Parrying"},
    {106, 358, "Tension Relax"},
    {110, 361, "Assumptio"},
    {112, 0, "Land Endowment"},
    {114, 378, "Enchant Deadly Poison"},
    {115, 380, "True Sight"},
    {116, 383, "Wind Walk"},
    {117, 384, "Meltdown"},
    {118, 387, "Cart Boost"},
    {120, 390, "Reject Sword"},
    {121, 396, "Marionette Control"},
    {122, 0, "Marionette Control"},
    {124, 0, "Bleeding"},
    {125, 399, "Joint Beat"},
    {130, 408, "Baby"},
    {132, 146, "Auto Berserk"},
    {135, 412, "Prepare Storm Kick"},
    {137, 414, "Prepare Down Kick"},
    {139, 416, "Prepare Turn Kick"},
    {141, 418, "Prepare Counter Kick"},
    {143, 420, "Dodge"},
    {145, 411, "Sprint"},
    {146, 0, "Shadow Weapon"},
    {147, 459, "Full Adrenaline Rush"},
    {148, 0, "Ghost Weapon"},
    {156, 462, "Kaizel"},
    {157, 463, "Kaahi"},
    {158, 464, "Kaupe"},
    {161, 495, "One-Hand Quicken"},
    {169, 431, "Comfort of the Sun"},
    {170, 432, "Comfort of the Moon"},
    {171, 433, "Comfort of the Stars"},
    {181, 475, "Preserve"},
    {182, 0, "Increase STR"},
    {186, 482, "Double Casting"},
    {188, 486, "Maximum Over Thrust"},
    {191, 489, "Tarot Card of Fate"},
    {197, 1002, "Shrink"},
    {198, 1006, "Sight Blaster"},
    {200, 1005, "Close Confine"},
    {201, 1005, "Close Confine"},
    {203, 504, "Madness Canceller"},
    {204, 517, "Gatling Fever"},
    {205, 0, "Earth Scroll"},
    {206, 531, "Cicada Skin Shed"},
    {207, 532, "Mirror Image"},
    {208, 543, "Ninpou"},
    {209, 505, "Adjustment"},
    {210, 506, "Increasing Accuracy"},
    {212, 0, "Pet"},
    {213, 0, "Mental"},
    {214, 0, "EXP Memory"},
    {215, 0, "Performance"},
    {216, 0, "Gain"},
    {217, 0, "Griffon"},
    {218, 0, "Drift"},
    {219, 0, "Wall Shift"},
    {220, 0, "Reincarnation"},
    {221, 0, "Attack Power"},
    {222, 0, "Attack Speed"},
    {223, 0, "Defense"},
    {224, 0, "Critical"},
    {225, 0, "Ranking"},
    {226, 0, "Triple Attack"},
    {227, 0, "Energy"},
    {228, 0, "Wave"},
    {229, 0, "Wave"},
    {230, 0, "Wave"},
    {231, 0, "Wave"},
    {232, 0, "Aura"},
    {233, 0, "Freezer"},
    {234, 0, "Punish"},
    {235, 0, "Barrier"},
    {236, 0, "Warning"},
    {239, 0, "Acceleration"},
    {240, 0, "Block"},
    {241, 0, "STR Food"},
    {242, 0, "AGI Food"},
    {243, 0, "VIT Food"},
    {244, 0, "DEX Food"},
    {245, 0, "INT Food"},
    {246, 0, "LUK Food"},
    {247, 0, "Flee Food"},
    {248, 0, "Hit Food"},
    {249, 0, "Critical Food"},
    {250, 0, "EXP Boost"},
    {251, 0, "Life Insurance"},
    {252, 0, "Item Drop Boost"},
    {254, 0, "Energy"},
    {255, 0, "First Slot"},
    {256, 0, "Head Defense"},
    {257, 0, "Space"},
    {258, 0, "Transform"},
    {259, 0, "Item Rebuild"},
    {260, 0, "Illusion"},
    {261, 0, "Dark Power"},
    {262, 0, "Earplug"},
    {263, 0, "Contract"},
    {264, 0, "Darkness"},
    {265, 0, "Magic Cart"},
    {266, 0, "Crystal"},
    {267, 0, "Rebuild"},
    {268, 0, "Darkness"},
    {269, 0, "Guardian"},
    {270, 0, "Timeout"},
    {271, 0, "STR Food"},
    {272, 0, "AGI Food"},
    {273, 0, "VIT Food"},
    {274, 0, "DEX Food"},
    {275, 0, "INT Food"},
    {276, 0, "LUK Food"},
    {282, 0, "Slow Cast"},
    {286, 0, "Critical Wound"},
    {289, 0, "Mounted Haste"},
    {290, 0, "Physical Defense Potion"},
    {291, 0, "Magic Defense Potion"},
    {292, 0, "Healing Potion"},
    {293, 0, "Small Life Potion"},
    {294, 0, "Medium Life Potion"},
    {295, 0, "Increase Critical"},
    {296, 0, "Flee Potion"},
    {300, 0, "SP Cost Reduction"},
    {301, 0, "Status Resistance"},
    {302, 0, "Armor Property"},
    {304, 0, "Hell Power"},
    {312, 0, "Job EXP Boost"},
    {313, 0, "Food"},
    {314, 0, "Angel Protect"},
    // Status IDs, not skill IDs. Only display these on a local status packet.
    {330, 2046, "Oratio", ""},
    {331, 2047, "Lauda Agnus", "effect\\laudaagnus.tga"},
    {332, 2048, "Lauda Ramus", "effect\\laudaramus.tga"},
    {336, 2050, "Renovatio", "effect\\\xb7\xb9\xb3\xeb\xb9\xd9\xc6\xbc\xbf\xc0.tga"},
    {340, 2053, "Expiatio", "effect\\expiatio.tga"},
    {350, 2054, "Duple Light", ""},
    {472, 2515, "Sacrament", "effect\\\xbc\xbc\xc5\xa9\xb6\xf3\xb8\xe0\xc6\xae.tga"},
    {716, 5011, "Offertorium", "effect\\offertorium.tga"},
#include "JobStatusIcons.inc"
};

inline const StatusIconCatalogEntry* FindStatusIconCatalogEntry(int statusType)
{
    static constexpr auto byStatus = [] {
        constexpr int last = kStatusIconCatalog[sizeof(kStatusIconCatalog)/sizeof(*kStatusIconCatalog)-1].statusType;
        std::array<const StatusIconCatalogEntry*,last+1> index{};
        for (const auto& entry : kStatusIconCatalog) index[entry.statusType] = &entry;
        return index;
    }();
    return static_cast<unsigned>(statusType) < byStatus.size() ? byStatus[statusType] : nullptr;
}

void CheckJobStatusIcons();

} // namespace qtui
