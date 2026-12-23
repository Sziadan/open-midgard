#pragma once

#include <algorithm>
#include <iterator>

namespace ro::jobs {

// Resource names are CP949 archive keys. Several palette and equipment
// directories use a different spelling from the body (including "elemetal").
struct Appearance {
    int id;
    const char* label;
    const char* body;
    int parent; // Next appearance to try if this ACT/SPR pair is unavailable.
    unsigned message;
    const char* palette = nullptr;
    const char* weapon = nullptr;
};

inline constexpr Appearance appearances[] = {
    {4054, "Rune Knight", "\xB7\xE9\xB3\xAA\xC0\xCC\xC6\xAE", 7, 1648},
    {4055, "Warlock", "\xBF\xF6\xB7\xCF", 9, 1649},
    {4056, "Ranger", "\xB7\xB9\xC0\xCE\xC1\xAE", 11, 1650, "\xB7\xB9\xC0\xCE\xC0\xFA"},
    {4057, "Archbishop", "\xBE\xC6\xC5\xA9\xBA\xF1\xBC\xF3", 8, 1651},
    {4058, "Mechanic", "\xB9\xCC\xC4\xC9\xB4\xD0", 10, 1652},
    {4059, "Guillotine Cross", "\xB1\xE6\xB7\xCE\xC6\xBE\xC5\xA9\xB7\xCE\xBD\xBA", 12, 1653},
    {4066, "Royal Guard", "\xB0\xA1\xB5\xE5", 14, 1654, "\xB7\xCE\xBE\xE2\xB0\xA1\xB5\xE5", "\xB7\xCE\xBE\xE2\xB0\xA1\xB5\xE5"},
    {4067, "Sorcerer", "\xBC\xD2\xBC\xAD\xB7\xAF", 16, 1655},
    {4068, "Minstrel", "\xB9\xCE\xBD\xBA\xC6\xAE\xB7\xB2", 19, 1656},
    {4069, "Wanderer", "\xBF\xF8\xB4\xF5\xB7\xAF", 20, 1657},
    {4070, "Sura", "\xBD\xB4\xB6\xF3", 15, 1658},
    {4071, "Geneticist", "\xC1\xA6\xB3\xD7\xB8\xAF", 18, 1659},
    {4072, "Shadow Chaser", "\xBD\xA6\xB5\xB5\xBF\xEC\xC3\xBC\xC0\xCC\xBC\xAD", 17, 1660},
    {4080, "Rune Knight", "\xB7\xE9\xB3\xAA\xC0\xCC\xC6\xAE\xBB\xDA\xB6\xEC", 4054, 1648, nullptr, "\xC6\xE4\xC4\xDA\xC6\xE4\xC4\xDA\x5F\xB7\xE9\xB3\xAA\xC0\xCC\xC6\xAE"},
    {4082, "Royal Guard", "\xB1\xD7\xB8\xAE\xC6\xF9\xB0\xA1\xB5\xE5", 4066, 1654, nullptr, "\xBD\xC5\xC6\xE4\xC4\xDA\xB7\xCE\xBE\xE2\xB0\xA1\xB5\xE5"},
    {4084, "Ranger", "\xB7\xB9\xC0\xCE\xC1\xAE\xB4\xC1\xB4\xEB", 4056, 1650, "\xBF\xEF\xC7\xC1\xB7\xB9\xC0\xCE\xC0\xFA"},
    {4086, "Mechanic", "\xB8\xB6\xB5\xB5\xB1\xE2\xBE\xEE", 4058, 1652, "\xB9\xCC\xC4\xC9\xB4\xD0\x5F\xB8\xB6\xB5\xB5\xB1\xE2\xBE\xEE"},
    {4088, "Rune Knight", "\xB7\xE9\xB3\xAA\xC0\xCC\xC6\xAE\xBB\xDA\xB6\xEC\x32", 4080, 1648, nullptr, "\xC6\xE4\xC4\xDA\xC6\xE4\xC4\xDA\x5F\xB7\xE9\xB3\xAA\xC0\xCC\xC6\xAE"},
    {4090, "Rune Knight", "\xB7\xE9\xB3\xAA\xC0\xCC\xC6\xAE\xBB\xDA\xB6\xEC\x33", 4080, 1648, nullptr, "\xC6\xE4\xC4\xDA\xC6\xE4\xC4\xDA\x5F\xB7\xE9\xB3\xAA\xC0\xCC\xC6\xAE"},
    {4092, "Rune Knight", "\xB7\xE9\xB3\xAA\xC0\xCC\xC6\xAE\xBB\xDA\xB6\xEC\x34", 4080, 1648, nullptr, "\xC6\xE4\xC4\xDA\xC6\xE4\xC4\xDA\x5F\xB7\xE9\xB3\xAA\xC0\xCC\xC6\xAE"},
    {4094, "Rune Knight", "\xB7\xE9\xB3\xAA\xC0\xCC\xC6\xAE\xBB\xDA\xB6\xEC\x35", 4080, 1648, nullptr, "\xC6\xE4\xC4\xDA\xC6\xE4\xC4\xDA\x5F\xB7\xE9\xB3\xAA\xC0\xCC\xC6\xAE"},
    {4190, "Super Novice", "\xBD\xB4\xC6\xDB\xB3\xEB\xBA\xF1\xBD\xBA", 23, 1682},
    {4211, "Kagerou", "kagerou", 25, 2404},
    {4212, "Oboro", "oboro", 25, 2405},
    {4215, "Rebellion", "rebellion", 24, 0, "\xB8\xAE\xBA\xA7\xB8\xAE\xBF\xC2"},
    {4218, "Summoner", "summoner", 23, 3019, "\xB9\xA6\xC1\xB7"},
    {4219, "Summoner", "cart_summoner", 4218, 3019, "\xB0\xED\xBE\xE7\xC0\xCC\xC4\xAB\xC6\xAE"},
    {4222, "Ninja", "\xB4\xD1\xC0\xDA", 25, 1684},
    {4225, "Taekwon", "\xC5\xC2\xB1\xC7\xBC\xD2\xB3\xE2", 4046, 1685},
    {4226, "Taekwon Master", "\xB1\xC7\xBC\xBA", 4047, 1686},
    {4227, "Soul Linker", "\xBC\xD2\xBF\xEF\xB8\xB5\xC4\xBF", 4049, 1687},
    {4228, "Gunslinger", "\xB0\xC7\xB3\xCA", 24, 1683},
    {4238, "Taekwon Master", "\xB1\xC7\xBC\xBA\xC0\xB6\xC7\xD5", 4048, 1686, "\xB1\xC7\xBC\xBA"},
    {4239, "Star Emperor", "\xBC\xBA\xC1\xA6", 4047, 3570},
    {4240, "Soul Reaper", "\xBC\xD2\xBF\xEF\xB8\xAE\xC6\xDB", 4049, 3571},
    {4243, "Star Emperor", "\xBC\xBA\xC1\xA6\xC0\xB6\xC7\xD5", 4239, 3570, nullptr, "\xBC\xBA\xC1\xA6"},
    {4252, "Dragon Knight", "dragon_knight", 4054, 0},
    {4253, "Meister", "meister", 4058, 0},
    {4254, "Shadow Cross", "shadow_cross", 4059, 0},
    {4255, "Arch Mage", "arch_mage", 4055, 0},
    {4256, "Cardinal", "cardinal", 4057, 0},
    {4257, "Windhawk", "windhawk", 4056, 0},
    {4258, "Imperial Guard", "imperial_guard", 4066, 0},
    {4259, "Biolo", "biolo", 4071, 0},
    {4260, "Abyss Chaser", "abyss_chaser", 4072, 0},
    {4261, "Elemental Master", "elemetal_master", 4067, 0},
    {4262, "Inquisitor", "inquisitor", 4070, 0},
    {4263, "Troubadour", "troubadour", 4068, 0},
    {4264, "Trouvere", "trouvere", 4069, 0},
    {4278, "Windhawk", "wolf_windhawk", 4257, 0, nullptr, "windhawk"},
    {4279, "Meister", "meister_madogear1", 4253, 0, nullptr, "meister_madogear"},
    {4280, "Dragon Knight", "dragon_knight_chicken", 4252, 0},
    {4281, "Imperial Guard", "imperial_guard_chicken", 4258, 0},
    {4302, "Sky Emperor", "sky_emperor", 4239, 0},
    {4303, "Soul Ascetic", "soul_ascetic", 4240, 0},
    {4304, "Shinkiro", "shinkiro", 4211, 0},
    {4305, "Shiranui", "shiranui", 4212, 0},
    {4306, "Night Watch", "night_watch", 4215, 0},
    {4307, "Hyper Novice", "hyper_novice", 4190, 0},
    {4308, "Spirit Handler", "spirit_handler", 4218, 0},
    {4316, "Sky Emperor", "sky_emperor2", 4302, 0, nullptr, "sky_emperor"},
};

struct Identity {
    int id;
    const char* symbol;
    int appearance;
};

// Transcendent and baby variants share artwork but keep distinct Lua IDs.
inline constexpr Identity identities[] = {
    {4054, "RUNE_KNIGHT", 4054},
    {4055, "WARLOCK", 4055},
    {4056, "RANGER", 4056},
    {4057, "ARCHBISHOP", 4057},
    {4058, "MECHANIC", 4058},
    {4059, "GUILLOTINE_CROSS", 4059},
    {4060, "RUNE_KNIGHT_H", 4054},
    {4061, "WARLOCK_H", 4055},
    {4062, "RANGER_H", 4056},
    {4063, "ARCHBISHOP_H", 4057},
    {4064, "MECHANIC_H", 4058},
    {4065, "GUILLOTINE_CROSS_H", 4059},
    {4066, "ROYAL_GUARD", 4066},
    {4067, "SORCERER", 4067},
    {4068, "MINSTREL", 4068},
    {4069, "WANDERER", 4069},
    {4070, "SURA", 4070},
    {4071, "GENETIC", 4071},
    {4072, "SHADOW_CHASER", 4072},
    {4073, "ROYAL_GUARD_H", 4066},
    {4074, "SORCERER_H", 4067},
    {4075, "MINSTREL_H", 4068},
    {4076, "WANDERER_H", 4069},
    {4077, "SURA_H", 4070},
    {4078, "GENETIC_H", 4071},
    {4079, "SHADOW_CHASER_H", 4072},
    {4080, "RUNE_CHICKEN", 4080},
    {4081, "RUNE_CHICKEN_H", 4080},
    {4082, "ROYAL_CHICKEN", 4082},
    {4083, "ROYAL_CHICKEN_H", 4082},
    {4084, "WOLF_RANGER", 4084},
    {4085, "WOLF_RANGER_H", 4084},
    {4086, "MADOGEAR", 4086},
    {4087, "MADOGEAR_H", 4086},
    {4088, "RUNE_CHICKEN2", 4088},
    {4089, "RUNE_CHICKEN2_H", 4088},
    {4090, "RUNE_CHICKEN3", 4090},
    {4091, "RUNE_CHICKEN3_H", 4090},
    {4092, "RUNE_CHICKEN4", 4092},
    {4093, "RUNE_CHICKEN4_H", 4092},
    {4094, "RUNE_CHICKEN5", 4094},
    {4095, "RUNE_CHICKEN5_H", 4094},
    {4096, "RUNE_KNIGHT_B", 4054},
    {4097, "WARLOCK_B", 4055},
    {4098, "RANGER_B", 4056},
    {4099, "ARCHBISHOP_B", 4057},
    {4100, "MECHANIC_B", 4058},
    {4101, "GUILLOTINE_CROSS_B", 4059},
    {4102, "ROYAL_GUARD_B", 4066},
    {4103, "SORCERER_B", 4067},
    {4104, "MINSTREL_B", 4068},
    {4105, "WANDERER_B", 4069},
    {4106, "SURA_B", 4070},
    {4107, "GENETIC_B", 4071},
    {4108, "SHADOW_CHASER_B", 4072},
    {4109, "RUNE_CHICKEN_B", 4080},
    {4110, "ROYAL_CHICKEN_B", 4082},
    {4111, "WOLF_RANGER_B", 4084},
    {4112, "MADOGEAR_B", 4086},
    {4190, "SUPERNOVICE2", 4190},
    {4191, "SUPERNOVICE2_B", 4190},
    {4211, "KAGEROU", 4211},
    {4212, "OBORO", 4212},
    {4215, "REBELLION", 4215},
    {4218, "DO_SUMMONER", 4218},
    {4219, "DO_CART_SUMMONER", 4219},
    {4220, "DO_SUMMONER_B", 4218},
    {4221, "DO_CART_SUMMONER_B", 4219},
    {4222, "NINJA_B", 4222},
    {4223, "KAGEROU_B", 4211},
    {4224, "OBORO_B", 4212},
    {4225, "TAEKWON_B", 4225},
    {4226, "STAR_B", 4226},
    {4227, "LINKER_B", 4227},
    {4228, "GUNSLINGER_B", 4228},
    {4229, "REBELLION_B", 4215},
    {4238, "STAR2_B", 4238},
    {4239, "STAR_EMPEROR", 4239},
    {4240, "SOUL_REAPER", 4240},
    {4241, "STAR_EMPEROR_B", 4239},
    {4242, "SOUL_REAPER_B", 4240},
    {4243, "STAR2_EMPEROR", 4243},
    {4244, "STAR2_EMPEROR_B", 4243},
    {4252, "DRAGON_KNIGHT", 4252},
    {4253, "MEISTER", 4253},
    {4254, "SHADOW_CROSS", 4254},
    {4255, "ARCH_MAGE", 4255},
    {4256, "CARDINAL", 4256},
    {4257, "WINDHAWK", 4257},
    {4258, "IMPERIAL_GUARD", 4258},
    {4259, "BIOLO", 4259},
    {4260, "ABYSS_CHASER", 4260},
    {4261, "ELEMENTAL_MASTER", 4261},
    {4262, "INQUISITOR", 4262},
    {4263, "TROUBADOUR", 4263},
    {4264, "TROUVERE", 4264},
    {4278, "WOLF_WINDHAWK", 4278},
    {4279, "MEISTER_MADOGEAR", 4279},
    {4280, "DRAGON_KNIGHT_CHICKEN", 4280},
    {4281, "IMPERIAL_GUARD_CHICKEN", 4281},
    {4302, "SKY_EMPEROR", 4302},
    {4303, "SOUL_ASCETIC", 4303},
    {4304, "SHINKIRO", 4304},
    {4305, "SHIRANUI", 4305},
    {4306, "NIGHT_WATCH", 4306},
    {4307, "HYPER_NOVICE", 4307},
    {4308, "SPIRIT_HANDLER", 4308},
    {4316, "SKY_EMPEROR2", 4316},
};

template<class T, size_t N>
inline const T* lookup(const T (&rows)[N], int id)
{
    if (id < rows[0].id || id > rows[N-1].id) return nullptr;
    const auto* it = std::lower_bound(rows, rows + N, id,
        [](const T& row, int key) { return row.id < key; });
    return it != rows + N && it->id == id ? it : nullptr;
}

inline const Appearance* appearance(int id)
{
    const auto* job = lookup(identities, id);
    return job ? lookup(appearances, job->appearance) : nullptr;
}

inline bool dualWeapons(int id)
{
    if (id == 12 || id == 4013 || id == 4035) return true;
    const auto* job = appearance(id);
    return job && (job->id == 4059 || job->id == 4254);
}

inline bool doram(int id)
{
    return (id >= 4218 && id <= 4221) || id == 4308;
}

} // namespace ro::jobs
