#pragma once

class CGameActor;
class CSkill;
struct vector3d;
struct matrix;

namespace modern_skill {
// Client-only tags, outside the server's 16-bit special effect namespace.
enum Effect {
    JudexCastFloor = 65536, JudexCast, JudexLoopFloor, JudexLoop,
    JudexLightFloor, JudexLight, JudexTargetFloor, JudexTarget,
    AdoramusFloor, Adoramus, Sacrament, SacramentAura, Offertorium, OffertoriumRing,
    DupleOrbs, ArchiveFirst, SphereFirst = ArchiveFirst + 1024, End = SphereFirst + 5 * 4
};
inline constexpr int LuaBase = 70000;
inline constexpr int luaLifetime(int fx) {
    switch (fx) {
    case 981: case 989: return 200;
    case 983: case 984: case 991: case 1002: return 300;
    case 986: case 1000: case 1223: return 500;
    case 1197: case 1198: case 1199: case 1202: return 600;
    case 990: case 1231: case 1233: case 1234: case 1242: return 5000; // ACT ends first
    default: return 0;
    }
}
struct Clip {
    const char* path;
    bool floor;
    bool loop;
    bool cast = false;
    float floorOffset = 0.f; // STR floor contact relative to canvas Y = 240, shared by paired layers
    const char* preferredPath = nullptr;
};
inline constexpr Clip clips[] = {
    {"new_judex\\new_judex_cast_bottom\\new_judex_cast_bottom.str", true, false},
    {"new_judex\\new_judex_cast\\new_judex_cast.str", false, false},
    {"new_judex\\new_judex_cast_loop_bottom\\new_judex_cast_loop_bottom.str", true, true},
    {"new_judex\\new_judex_cast_loop\\new_judex_cast_loop.str", false, true},
    {"new_judex\\new_judex_light_bottom\\new_judex_light_bottom.str", true, false},
    {"new_judex\\new_judex_light\\new_judex_light.str", false, false},
    {"new_judex\\new_judex_target_bottom\\new_judex_target_bottom.str", true, false},
    {"new_judex\\new_judex_target\\new_judex_target.str", false, false},
    {"new_adoramus\\new_adoramus_bottom\\new_adoramus_bottom.str", true, false},
    {"new_adoramus\\new_adoramus\\new_adoramus.str", false, false},
    {"new_secrament\\new_secrament\\new_secrament.str", false, false},
    {"new_secrament\\new_secrament_aura\\new_secrament_aura.str", false, true},
    {"ab_offertorium.str", false, false},
    {"ab_offertorium_ring.str", true, true},
};
static_assert(sizeof(clips)/sizeof(Clip) == DupleOrbs - JudexCastFloor);
const Clip* archiveClip(int id);
inline const Clip* clip(int id) {
    if (id >= ArchiveFirst && id < End) return archiveClip(id);
    return id >= JudexCastFloor && id < DupleOrbs ? &clips[id - JudexCastFloor] : nullptr;
}
// Secondary hit packets carry internal IDs. Names and availability
// belong to the learned skill, while the actual effects vary by hit.
inline constexpr int parentSkill(int id) {
    if (id == 2215) return 2214; // Chain Lightning
    if (id >= 2218 && id <= 2221) return 2217; // Tetra Vortex
    return id;
}
inline bool playerSkill(int id) {
    return (id >= 2001 && id <= 3045) || (id >= 5001 && id <= 6522);
}
struct UnitVisual { int job, skill; };
void tickField(CSkill& unit, unsigned age);
const UnitVisual* unitVisual(int job);
void renderField(const UnitVisual& unit, const vector3d& pos, const matrix& view, unsigned age);
int contact(int skill, int damage, int legacy);
void checkMedia();
void ground(CGameActor& actor, int id, const vector3d& position, int level);
void finishCast(CGameActor& actor, unsigned now);
void prison(CGameActor& actor, bool enabled);
void cancel(CGameActor& actor);
int begin(CGameActor& actor, int id, int milliseconds, int legacy);
bool result(CGameActor* source, CGameActor* target, int id, int value, bool damagePacket = false);
void charmPower(CGameActor& actor, int statusId);
void status(CGameActor& actor, int id, bool enabled, unsigned remainingMs, unsigned value1 = 0);
}
