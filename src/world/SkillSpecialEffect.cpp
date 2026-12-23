// Ref CSession::LaunchSkillSpecialEffect — Ref/Session2.cpp:6673 (0x67B250).
#include "session/Session.h"
#include "ModernSkillEffects.h"
#include "core/File.h"
#include "core/Timer.h"
#include "res/EzEffectRes.h"
#include "DebugLog.h"
#include <cstdlib>
#include <memory>
#include "skill/SkillInfoz.h"
#include "lua/LuaBridge.h"
#include "RagEffectDurationTable.generated.inc"

#include "audio/Audio.h"
#include "gamemode/GameMode.h"
#include "gamemode/Mode.h"
#include "world/GameActor.h"
#include "world/RagEffect.h"
#include "world/World.h"

#include <algorithm>
#include <iterator>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace {

constexpr const char* kAsuraWave = "effect\\mon_\xBE\xC6\xBC\xF6\xB6\xF3 \xC6\xD0\xC8\xB2\xB1\xC7.wav";
constexpr const char* kNinjaThrowWave = "effect\\\xB4\xD1\xC0\xDA_\xB4\xF8\xC1\xF6\xB1\xE2.wav";
constexpr const char* kFireWallWave = "effect\\EF_FireWall.wav";
constexpr const char* kStoneCurseWave = "_stonecurse.wav";
constexpr const char* kAmonRaDieWave = "amon_ra_die01.wav";
constexpr const char* kWideSleepWave = "effect\\widesleep.wav";

void PlaySkillWave(const char* name)
{
    PlayWave(name, 0.0f, 0.0f, 0.0f);
}

CRagEffect* LaunchOn(CGameActor* actor, int effectId)
{
    if (actor == nullptr) {
        return nullptr;
    }
    return actor->LaunchEffect(effectId);
}

void AimEffect(CRagEffect* effect, const vector3d& pos)
{
    if (effect == nullptr) {
        return;
    }
    effect->SendMsg(nullptr, 14, reinterpret_cast<msgparam_t>(&pos), 0, 0);
}

void SetEffectCount(CRagEffect* effect, int count)
{
    if (effect == nullptr) {
        return;
    }
    effect->SendMsg(nullptr, 44, count, 0, 0);
}

CRagEffect* LaunchAimed(CGameActor* actor, int effectId, const vector3d& pos)
{
    CRagEffect* effect = LaunchOn(actor, effectId);
    AimEffect(effect, pos);
    return effect;
}

void SetEffectDuration(CRagEffect* effect, int duration)
{
    if (effect == nullptr) {
        return;
    }
    effect->SendMsg(nullptr, 80, duration, 0, 0);
}

CGameActor* LocalPlayer()
{
    CGameMode* gameMode = g_modeMgr.GetCurrentGameMode();
    if (gameMode == nullptr || gameMode->m_world == nullptr) {
        return nullptr;
    }
    return gameMode->m_world->m_player;
}

void ShakeCamera()
{
    CGameMode* gameMode = g_modeMgr.GetCurrentGameMode();
    if (gameMode != nullptr) {
        gameMode->SendMsg(135, 0, 0, 0);
    }
}

} // namespace

void CSession::LaunchSkillSpecialEffect(int skillId, int level, CGameActor* source, CGameActor* target)
{
    if (source == nullptr || target == nullptr) {
        return;
    }

    switch (skillId) {
    case 14:
        SetEffectCount(LaunchOn(target, 26), level);
        break;
    case 15:
        AimEffect(LaunchOn(source, 27), target->m_pos);
        break;
    case 17:
        AimEffect(LaunchOn(source, 24), target->m_pos);
        break;
    case 19:
        SetEffectCount(LaunchOn(target, 31), level);
        break;
    case 20:
        SetEffectCount(LaunchOn(target, 29), level);
        break;
    case 21:
        LaunchOn(target, 30);
        break;
    case 28:
        LaunchOn(target, 320);
        break;
    case 47: {
        CGameMode* gameMode = g_modeMgr.GetCurrentGameMode();
        if (gameMode == nullptr || gameMode->m_world == nullptr || gameMode->m_world->m_attr == nullptr) {
            break;
        }
        gameMode->MakeArrowEffectPos(source->m_pos, target->m_pos, 18.0f);
        int cellX = 0;
        int cellY = 0;
        gameMode->GetServerCoor(target->m_pos.x, target->m_pos.z, cellX, cellY);
        // Eight cells around the target. Order matches the qword table in Ref/Session2.cpp:7364.
        static const int kNeighborCells[8][2] = {
            { 1, 0 },
            { 1, 1 },
            { 1, -1 },
            { -1, 0 },
            { -1, 1 },
            { -1, -1 },
            { 0, 1 },
            { 0, -1 },
        };
        for (int index = 0; index < 8; ++index) {
            float cellClientX = 0.0f;
            float cellClientZ = 0.0f;
            gameMode->GetClientCoor(cellX + kNeighborCells[index][0],
                cellY + kNeighborCells[index][1],
                cellClientX,
                cellClientZ);
            const vector3d cellPos{
                cellClientX,
                gameMode->m_world->m_attr->GetHeight(cellClientX, cellClientZ),
                cellClientZ,
            };
            gameMode->MakeArrowEffectPos(source->m_pos, cellPos, 18.0f);
        }
        break;
    }
    case 56: {
        CRagEffect* effect = LaunchOn(source, 148);
        SetEffectCount(effect, level);
        AimEffect(effect, source->m_pos);
        break;
    }
    case 57:
        AimEffect(LaunchOn(target, 70), target->m_pos);
        break;
    case 58:
        AimEffect(LaunchOn(source, 150), target->m_pos);
        break;
    case 59:
        AimEffect(LaunchOn(source, 80), target->m_pos);
        AimEffect(LaunchOn(source, 151), source->m_pos);
        break;
    case 62:
        AimEffect(LaunchOn(source, 149), source->m_pos);
        break;
    case 77:
        AimEffect(LaunchOn(source, 82), target->m_pos);
        break;
    case 84:
    case 341:
        AimEffect(LaunchOn(source, 93), target->m_pos);
        break;
    case 86:
        AimEffect(LaunchOn(source, 117), target->m_pos);
        break;
    case 90:
        AimEffect(LaunchOn(target, 79), target->m_pos);
        break;
    case 136:
        AimEffect(LaunchOn(source, 121), target->m_pos);
        AimEffect(LaunchOn(source, 143), source->m_pos);
        break;
    case 137:
        AimEffect(LaunchOn(source, 123), target->m_pos);
        break;
    case 149:
        LaunchOn(target, 310);
        break;
    case 152:
        AimEffect(LaunchOn(source, 308), target->m_pos);
        break;
    case 153:
        LaunchOn(source, 170);
        break;
    case 160:
        AimEffect(LaunchOn(source, 80), target->m_pos);
        break;
    case 212:
        AimEffect(LaunchOn(source, 275), target->m_pos);
        break;
    case 219:
        AimEffect(LaunchOn(LocalPlayer(), 227), source->m_pos);
        break;
    case 230:
        AimEffect(LaunchOn(source, 298), target->m_pos);
        break;
    case 231:
        SetEffectCount(LaunchAimed(source, 299, target->m_pos), level);
        source->SetState(7);
        break;
    case 250:
        LaunchOn(target, 246);
        break;
    case 251:
        AimEffect(LaunchOn(source, 249), target->m_pos);
        break;
    case 253:
    case 338:
        LaunchOn(target, 245);
        break;
    case 254:
        LaunchOn(source, 226);
        break;
    case 263:
        AimEffect(LaunchOn(source, 329), target->m_pos);
        break;
    case 266:
        AimEffect(LaunchOn(source, 264), target->m_pos);
        AimEffect(LaunchOn(source, 267), target->m_pos);
        break;
    case 267:
        SetEffectCount(LaunchAimed(source, 265, target->m_pos), level);
        break;
    case 271:
        ShakeCamera();
        PlaySkillWave(kAsuraWave);
        LaunchOn(target, 266);
        break;
    case 337:
        AimEffect(LaunchOn(source, 494), target->m_pos);
        break;
    case 339:
        LaunchOn(source, 450);
        break;
    case 344:
        LaunchOn(target, 271);
        break;
    case 345:
        LaunchOn(target, 272);
        break;
    case 346:
        LaunchOn(target, 270);
        break;
    case 365:
        LaunchOn(target, 380);
        break;
    case 367:
        LaunchOn(target, 365);
        break;
    case 368:
        LaunchOn(source, 366);
        break;
    case 379:
        AimEffect(LaunchOn(source, 361), target->m_pos);
        ShakeCamera();
        PlaySkillWave(kAsuraWave);
        break;
    case 381:
        LaunchOn(target, 387);
        break;
    case 382:
        AimEffect(LaunchOn(source, 388), target->m_pos);
        break;
    case 394:
        AimEffect(LaunchOn(source, 393), target->m_pos);
        break;
    case 397:
        LaunchOn(target, 339);
        break;
    case 398:
        LaunchOn(source, 399);
        break;
    case 399:
        LaunchOn(source, 400);
        break;
    case 400:
        LaunchOn(target, 401);
        break;
    case 415:
        LaunchOn(target, 413);
        LaunchOn(target, 431);
        break;
    case 417:
        LaunchOn(target, 466);
        LaunchOn(target, 429);
        break;
    case 419:
        LaunchOn(target, 415);
        AimEffect(LaunchOn(source, 430), source->m_pos);
        break;
    case 421:
        LaunchOn(source, 457);
        AimEffect(LaunchOn(source, 439), target->m_pos);
        LaunchOn(target, 458);
        break;
    case 467:
        AimEffect(LaunchOn(source, 547), target->m_pos);
        LaunchOn(target, 550);
        break;
    case 468:
        AimEffect(LaunchOn(source, 555), target->m_pos);
        LaunchOn(target, 429);
        break;
    case 469:
        LaunchOn(target, 425);
        AimEffect(LaunchOn(source, 553), target->m_pos);
        LaunchOn(target, 431);
        LaunchOn(target, 554);
        break;
    case 480:
        LaunchOn(target, 520);
        break;
    case 485:
        LaunchOn(target, 518);
        break;
    case 490:
        SetEffectDuration(LaunchOn(target, 537), 100);
        break;
    case 501:
        LaunchOn(target, 548);
        break;
    case 502:
        LaunchOn(target, 648);
        break;
    case 503:
        LaunchOn(target, 649);
        break;
    case 507:
        LaunchOn(target, 644);
        break;
    case 512:
        LaunchOn(target, 647);
        break;
    case 514:
        AimEffect(LaunchOn(source, 623), target->m_pos);
        break;
    case 515:
        LaunchOn(target, 643);
        break;
    case 518:
        LaunchOn(target, 628);
        break;
    case 519:
        AimEffect(LaunchOn(source, 584), target->m_pos);
        break;
    case 520:
        AimEffect(LaunchOn(source, 645), target->m_pos);
        break;
    case 523:
        if (LaunchAimed(source, 613, target->m_pos) != nullptr) {
            PlaySkillWave(kNinjaThrowWave);
        }
        break;
    case 524:
        if (LaunchAimed(source, 614, target->m_pos) != nullptr) {
            PlaySkillWave(kNinjaThrowWave);
        }
        break;
    case 525:
        if (LaunchAimed(source, 615, target->m_pos) != nullptr) {
            PlaySkillWave(kNinjaThrowWave);
        }
        break;
    case 526:
        if (LaunchAimed(source, 616, target->m_pos) != nullptr) {
            PlaySkillWave(kNinjaThrowWave);
        }
        break;
    case 528:
        LaunchOn(target, 632);
        break;
    case 530:
        LaunchOn(target, 630);
        break;
    case 534:
        LaunchOn(target, 618);
        break;
    case 537:
        AimEffect(LaunchOn(target, 619), target->m_pos);
        break;
    case 540:
        SetEffectCount(LaunchAimed(source, 621, target->m_pos), level);
        break;
    case 542:
        AimEffect(LaunchOn(source, 624), target->m_pos);
        break;
    case 544:
        LaunchOn(target, 633);
        break;
    case 653:
        LaunchOn(source, 666);
        break;
    case 654:
        PlaySkillWave(kFireWallWave);
        break;
    case 659:
        LaunchOn(source, 668);
        break;
    case 661:
        LaunchOn(source, 409);
        break;
    case 665:
        LaunchOn(source, 669);
        break;
    case 666:
        PlaySkillWave(kStoneCurseWave);
        break;
    case 667:
        PlaySkillWave(kAmonRaDieWave);
        LaunchOn(source, 670);
        break;
    case 668:
        PlaySkillWave(kWideSleepWave);
        break;
    case 669:
        LaunchOn(source, 22);
        break;
    case 672:
        LaunchOn(target, 676);
        break;
    case 673:
        LaunchOn(target, 677);
        break;
    case 674:
        AimEffect(LaunchOn(LocalPlayer(), 227), source->m_pos);
        break;
    case 675:
        LaunchOn(source, 214);
        break;
    case 676:
        LaunchOn(source, 675);
        break;
    case 1004:
        AimEffect(LaunchOn(source, 600), target->m_pos);
        break;
    case 8009:
        if (level == 1) {
            LaunchOn(target, 565);
        } else if (level == 2) {
            LaunchOn(target, 566);
        } else {
            LaunchOn(target, 567);
        }
        break;
    case 8012:
        LaunchOn(target, 567);
        LaunchOn(target, 425);
        break;
    default:
        break;
    }
}

namespace modern_skill {
namespace {
enum class Aim { Self, Support, Attack, Ground };
struct Media {
    int id;
    Aim aim;
    int clips[6]; // cast, main and hit, each in floor / foreground order
    const char* wave;
};
#include "ModernSkillMedia.inc"
static_assert(std::size(archiveClips) <= SphereFirst - ArchiveFirst);

const Media* lookup(int id)
{
    const auto* entry = std::lower_bound(std::begin(media), std::end(media), id,
        [](const Media& row, int key) { return row.id < key; });
    if (entry == std::end(media) || entry->id != id) return nullptr;
    return skillinfoz::Find(parentSkill(id)) ? entry : nullptr;
}

int tagFor(int index) { return ArchiveFirst + index - 1; }

// kRO CEZ2StrEffect table at D156C0. Numeric effect IDs and skill IDs
// are distinct. Map to the same clips as the skill-specific fallback rows.
int luaClipIndex(int effect)
{
    switch (effect) {
    case 996: return 167;
    case 997: return 168;
    case 999: return 678;
    case 1001: return 679;
    case 1008: return 680;
    case 1009: return 681;
    case 1010: return 682;
    case 1011: return 683;
    case 1066: return 142;
    case 1067: return 155;
    case 1068: return 151;
    case 1078: return 143;
    case 1098: return 190;
    case 1123: return 195;
    case 1124: return 196;
    case 1133: return 147;
    case 1134: return 140;
    case 1137: return 144;
    case 1138: return 153;
    case 1140: return 150; // CFallenAngelEffect, penne.str
    case 1218: return 162;
    case 1219: return 161;
    case 1229: return 158;
    case 1230: return 157;
    default: return 0;
    }
}

bool available(int tag)
{
    const auto* asset = clip(tag);
    if (!asset) return false;
    auto exists = [](const char* path) {
        return g_fileMgr.IsDataExist((std::string("data\\texture\\effect\\") + path).c_str())
            || (g_session.m_isMinEffect && g_fileMgr.IsDataExist((std::string("data\\texture\\effect\\mineffect\\") + path).c_str()));
    };
    return (asset->preferredPath && exists(asset->preferredPath)) || exists(asset->path);
}

bool launch(CGameActor* actor, int tag, unsigned lifetime = 0, bool loop = false)
{
    if (!actor || !g_session.m_isEffectOn) return false;
    if (clip(tag) && tag != SacramentAura && tag != OffertoriumRing && !available(tag)) {
        DbgLog("[SkillFx] missing tag=%d path=%s\n",tag,clip(tag)->path);
        return false;
    }
    if (auto* effect = actor->LaunchEffect(tag)) {
        if (loop) effect->SetSkillLoop();
        effect->SetSkillLifetime(lifetime);
        return true;
    }
    return false;
}

void sound(CGameActor* actor, const std::string& path)
{
    if (!actor || path.empty() || path.find("..") != std::string::npos
        || path.find(':') != std::string::npos || path.size() > 230
        || !g_fileMgr.IsDataExist(("data\\wav\\" + path).c_str())) return;
    const auto* listener = g_world.m_player;
    const auto& origin = listener ? listener->m_pos : actor->m_pos;
    PlayWave(path.c_str(), actor->m_pos.x - origin.x, 0, actor->m_pos.z - origin.z, 250, 40, 1.0f);
}

bool attached(const CGameActor& actor, int tag, bool loopingOnly = false)
{
    for (const auto* effect : actor.m_effectList)
        if (effect && effect->GetEffectType() == tag && (!loopingOnly || effect->IsLooping())) return true;
    return false;
}


// A splash attack can produce many notifications for one cast. Coalesce
// the caster's sound and self animation, but keep each target's impact.
bool firstNotification(CGameActor* actor, int skill, unsigned windowMs = 75)
{
    if (!actor) return true;
    struct Recent { unsigned actor, skill, tick; };
    static Recent recent[64]{};
    const auto now = timeGetTime();
    auto& last = recent[(actor->m_gid ^ unsigned(skill)) % std::size(recent)];
    if (last.actor == actor->m_gid && last.skill == unsigned(skill) && now - last.tick < windowMs)
        return false;
    last = {unsigned(actor->m_gid), unsigned(skill), unsigned(now)};
    return true;
}

bool playPair(CGameActor* owner, const Media& row, int phase, unsigned lifetime = 0, bool loop = false)
{
    bool shown = false;
    for (int n = phase; n < phase + 2; ++n) {
        if (!row.clips[n]) continue;
        const int tag = tagFor(row.clips[n]);
        // An EFST start may precede the corresponding result packet.
        if (owner && phase == 2 && !loop && attached(*owner,tag,true)) shown = true;
        else shown |= launch(owner,tag,lifetime,loop);
    }
    return shown;
}
}

const Clip* archiveClip(int id)
{
    // CTetraBallEffect. Wire order is fire, wind, water, earth.
    static constexpr Clip balls[] = {
        {"tetravortex\\tetra_ball_01_fire\\tetra_01_fire.str",false,true},
        {"tetravortex\\tetra_ball_02_wind\\tetra_02_wind.str",false,true},
        {"tetravortex\\tetra_ball_04_water\\tetra_04_water.str",false,true},
        {"tetravortex\\tetra_ball_03_earth\\tetra_03_earth.str",false,true},
    };
    if (id >= SphereFirst && id < End) return &balls[(id - SphereFirst) % 4];
    const auto index = static_cast<unsigned>(id - ArchiveFirst);
    return index < std::size(archiveClips) ? &archiveClips[index] : nullptr;
}

// Offline preview only. Exercise the same archive and STR decoder as play.
void checkMedia()
{
    int clipsChecked = 0, waves = 0, errors = 0, active = 0;
    auto resource = std::make_unique<CEZeffectRes>();
    int previous = 0;
    auto check = [&](const Media& row) {
        ++active;
        for (int index : row.clips) {
            if (!index) continue;
            const auto* asset = clip(tagFor(index));
            if (!asset) { ++errors; continue; }
            const std::string folder = "data\\texture\\effect\\";
            const auto file = folder + (asset->preferredPath && g_fileMgr.IsDataExist((folder+asset->preferredPath).c_str())
                ? asset->preferredPath : asset->path);
            int size = 0;
            auto* bytes = g_fileMgr.GetData(file.c_str(), &size);
            if (!bytes || !resource->LoadFromBuffer(file.c_str(), bytes, size)
                || !resource->m_aniClips.cLayer) {
                ++errors;
                DbgAlways("[MediaAudit] Invalid STR %d %s\n",row.id,asset->path);
            }
            std::free(bytes);
            ++clipsChecked;
        }
        if (row.wave) {
            const auto file = std::string("data\\wav\\") + row.wave;
            int size = 0;
            auto* bytes = g_fileMgr.GetData(file.c_str(), &size);
            if (!bytes || size < 12 || std::memcmp(bytes,"RIFF",4) || std::memcmp(bytes+8,"WAVE",4)) {
                ++errors;
                DbgAlways("[MediaAudit] Invalid WAV %d %s\n",row.id,row.wave);
            }
            std::free(bytes);
            ++waves;
        }
    };
    for (const Media& row : media) {
        if (row.id <= previous) ++errors;
        previous = row.id;
        if (lookup(row.id)) check(row);
    }
    // Check Lua-only mappings even where no static skill row exists.
    for (int id : {3019,3022,3024,3026,3027,3029,5050,5051,5053}) {
        if (const auto* def = skillinfoz::Effect(id)) {
            for (const auto* list : {&def->effectIds,&def->targetIds})
                for (int fx : *list)
                    if (int index = luaClipIndex(fx))
                        check({id,Aim::Support,{0,0,0,index,0,0},nullptr});
        }
    }
    if (lookup(5218)) check({5218,Aim::Ground,{0,0,702,0,0,0},nullptr});
    if (lookup(5371)) check({5371,Aim::Ground,{0,0,703,0,0,0},nullptr});
    for (int i=0; i<4; ++i) {
        const int id = 5343-i, index = 704+2*i;
        if (lookup(id)) check({id,Aim::Ground,{0,0,index+1,index,0,0},nullptr});
    }
    if (lookup(5279)) check({5279,Aim::Ground,{674,675,676,677,0,0},nullptr});
    if (lookup(5227)) check({5227,Aim::Ground,{670,671,672,673,0,0},nullptr});
    for (const auto& row : grenade_fragment)
        if (available(tagFor(row.clips[3]))) check(row);
    for (const auto& row : statusLoops)
        if (available(tagFor(row.clips[3]))) check(row);
    for (const auto& row : four_charm)
        if (available(tagFor(row.clips[3]))) check(row);
    DbgAlways("[MediaAudit] active=%d clips=%d waves=%d errors=%d\n",active,clipsChecked,waves,errors);
}

// Empty Jack Frost casts can finish without a hit packet. Give results
// and interruptions priority, then play only the local presentation.
void finishCast(CGameActor& actor, unsigned now)
{
    if (actor.m_fieldNotice && actor.m_fieldNotice->pending && now - actor.m_fieldNotice->tick >= 100) {
        auto& pending = *actor.m_fieldNotice;
        pending.pending = false;
        if (const auto* row = lookup(pending.skill); row && g_session.m_isEffectOn) {
            if (auto* mode = g_modeMgr.GetCurrentGameMode()) {
                for (int n : {2,3})
                    if (!(pending.skill == 5217 && n == 3) && row->clips[n] && available(tagFor(row->clips[n])))
                        mode->PlaceEffect(pending.pos,tagFor(row->clips[n]),0,0);
            }
        }
    }
    if (!actor.m_jackFrostDue || int(now - *actor.m_jackFrostDue) < 0) return;
    actor.m_jackFrostDue.reset();
    result(&actor,&actor,2204,0);
    actor.m_jackFrostFallback = now;
}

void cancel(CGameActor& actor)
{
    actor.m_jackFrostDue.reset();
    for (auto it = actor.m_effectList.begin(); it != actor.m_effectList.end();) {
        auto* effect = *it++;
        if (!effect) continue;
        const int tag = effect->GetEffectType();
        const auto* asset = clip(tag);
        if (tag == 803 || (tag >= JudexCastFloor && tag <= JudexLoop) || (asset && asset->cast))
            actor.RemoveEffectById(tag);
    }
}

// Ref CSkill::SendMsg(45) creates fourth-job objects. The older skills
// enter through CSkill::OnProcess. Keep both attached to the server AID.
static constexpr UnitVisual fields[] = {
    {202,2044}, {207,2302}, {208,2303}, {214,2253}, {215,2254}, {217,2239}, {218,2414},
    {219,2418}, {230,2482}, {231,2485}, {261,2567}, {266,5216}, {267,5217},
    {269,5221}, {270,5218}, {271,5222}, {272,5227}, {273,5229}, {275,5267}, {276,5279}, {277,5321},
    {278,5340}, {279,5341}, {280,5342}, {281,5343}, {282,5370}, {283,5371}, {284,5372}, {293,5445}
};

const UnitVisual* unitVisual(int job)
{
    if (job < 202 || job > 293) return nullptr;
    for (const auto& unit : fields)
        if (unit.job == job) return skillinfoz::Find(unit.skill) ? &unit : nullptr;
    return nullptr;
}

static bool fieldMatch(const CSkill& unit, const CGameActor& owner, int job, const vector3d& pos)
{
    if (unit.m_fieldOwner != owner.m_gid || unit.m_job != job) return false;
    // Fire Rain is a line of units. Other ground acknowledgements specify the center.
    return job == 261 || (std::abs(unit.m_pos.x-pos.x) < 3 && std::abs(unit.m_pos.z-pos.z) < 3);
}

void tickField(CSkill& unit, unsigned age)
{
    const int job = unit.m_job;
    if (job == 207 || job == 208 || job == 218 || job == 230 || job == 231 || (job >= 214 && job <= 217)) return;
    // All non-emitter units own their looping clips until removal.
    if (unit.m_fieldStep >= 0 && job != 219 && job != 266 && job != 273 && job != 275 && job != 276) return;
    const auto* field = unitVisual(job);
    if (!field) return;
    const bool first = unit.m_fieldStep < 0;
    if (first) {
        CGameActor* owner = g_world.m_player;
        if (!owner || owner->m_gid != unit.m_fieldOwner) {
            owner = nullptr;
            if (const auto* mode = g_modeMgr.GetCurrentGameMode()) {
                const auto it = mode->m_runtimeActors.find(unit.m_fieldOwner);
                if (it != mode->m_runtimeActors.end()) owner = it->second;
            }
        }
        if (owner && owner->m_fieldNotice) {
            auto& cast = *owner->m_fieldNotice;
            if (cast.skill == field->skill && timeGetTime()-cast.tick < 1000 && fieldMatch(unit,*owner,job,cast.pos)) {
                cast.pending = false;
                unit.m_fieldLevel = cast.level;
            }
        }
    }

    // One deterministic stream per unit and emission. No use of combat RNG
    // and no queued bursts when the client resumes after a frame stall.
    const int level = std::clamp(unit.m_fieldLevel,1,10);
    int step = 0;
    switch (job) {
    case 219: step = int(age / 50); break; // 1276, every third 60 Hz update
    case 266: step = int(age * 60ull / (1000 * (4 - (std::min(level,5)+1)/2))); break;
    case 273: step = int(age / 300); break;
    case 275: step = int(age * 60ull / (1000 * (9 - level/3))); break;
    case 276: step = int(age / 100); break;
    }
    if (unit.m_fieldStep == step) return;
    const int previous = unit.m_fieldStep;
    unit.m_fieldStep = step;
    unsigned seed = unit.m_aid ^ (unsigned(step)*0x9e3779b9u);
    auto pick = [&](unsigned count) {
        seed = seed * 1664525u + 1013904223u;
        return (seed >> 8) % count;
    };
    auto scatter = [&](int cells) { return float(pick(cells*50+1))*.1f - cells*2.5f; };
    auto emit = [&](int index, bool loop = false, vector3d offset = {}, unsigned elapsed = 0) {
        const int tag = tagFor(index);
        if (!available(tag)) return;
        if (auto* effect = unit.LaunchEffect(tag,offset)) {
            if (loop) effect->SetSkillLoop();
            if (elapsed) effect->SetFieldAge(elapsed);
        }
    };
    switch (job) {
    case 270: emit(702,true); break;
    case 271: emit(240,true); emit(241,true); break;
    case 278: emit(707,true); emit(706,true); break;
    case 279: emit(711,true); emit(710,true); break;
    case 280: emit(709,true); emit(708,true); break;
    case 281: emit(705,true); emit(704,true); break;
    case 282: emit(504,true); emit(505,true); break;
    case 283: emit(703,true); break;
    case 284: emit(512,true); emit(513,true); break;
    case 202: emit(15,true); break; // 1654, plus 1655 handled by renderField
    case 219:
        if (first) sound(&unit,"effect\\rainstorm.wav");
        if (step <= 80) emit(105,false,{scatter(10),0,scatter(10)});
        break;
    case 261: emit(152); break;
    case 266: {
        const int width = 9 + 2*std::min(level,5);
        const vector3d offset{scatter(width),0,scatter(width)};
        emit(667,false,offset);
        emit(220,false,offset);
        if (pick(7) == 0) sound(&unit,"effect\\ag_rain_of_crystal.wav");
        break;
    }
    case 267: emit(223,true); break; // 1772, the center layer is part of the cast
    case 269: emit(672,true); emit(673,true); break; // 1894,1893
    case 272: emit(670,true); emit(671,true); break; // 1777,1776
    case 273: {
        if (first) emit(664);
        if (step >= 15) break;
        // CFloralFlareRoad samples independent radii and angles per axis.
        const float xRadius = float(pick(20));
        const float xAngle = pick(360)*.017453293f;
        const float zRadius = float(pick(20));
        const float zAngle = pick(360)*.017453293f;
        emit(665,false,{xRadius*std::cos(xAngle),0,zRadius*std::sin(zAngle)});
        sound(&unit,"effect\\ag_all_bloom.wav");
        break;
    }
    case 275: {
        if (first) emit(330,true);
        const int width = 3 + 2*(level/3);
        emit(331,false,{scatter(width),0,scatter(width)});
        break;
    }
    case 276: {
        if (first) {
            emit(674);
            sound(&unit,"effect\\cd_pneumaticus_procella.wav");
        }
        // CPneumaticusProcellaEffect schedules 40 strikes in 100 ms slots.
        static constexpr float x[] = {-12,-6,0,0,6,12};
        static constexpr float z[] = {-12,-10,-6,-4,0,4,6,10,12};
        const float scale = level == 1 ? 1.2f : level == 2 ? 1.4f : 1.8f;
        if (previous < 19 && age < 3000) {
            seed = unit.m_aid;
            for (int i = 0; i < 40; ++i) {
                const vector3d offset{x[pick(6)]*scale,-25,z[pick(9)]*scale};
                const int slot = int(pick(20));
                const int index = 674 + std::max(1,int(pick(4)));
                // Catch up at the correct STR frame after a slow update.
                if (slot > previous && slot <= step) emit(index,false,offset,age-unsigned(slot)*100);
            }
        }
        break;
    }
    case 277: emit(412,true); emit(413,true); break;
    case 293: emit(566,true); emit(567,true); break;
    }
}

int contact(int id, int damage, int legacy)
{
    // kRO CSession attacked-effect table (F1B314). Never turn the victim
    // with classic effect 122. Wind Cutter and Cross Impact have hit STRs.
    if (damage > 0 && playerSkill(id) && skillinfoz::Find(id)) {
        switch (id) {
        case 2210: return 216;
        case 2203: case 2204: case 2447: return 51;
        case 2449: return 182;
        case 2329: case 2448: case 2518: return 1;
        }
    }
    return legacy;
}

void ground(CGameActor& actor, int id, const vector3d& position, int level)
{
    if (!playerSkill(id)) return;
    cancel(actor);
    if (skillinfoz::Find(id)) {
        if (id == 2239) launch(&actor,585);
        if (id == 2254) launch(&actor,135);
        if (id == 2518) launch(&actor,886);
        if (id == 5023) launch(&actor,446);
    }
    const auto* row = lookup(id);
    if (!row || (row->aim != Aim::Ground && id != 5216)) return;
    // The basic 2008 stand packet has no skill level. Match either packet
    // order, falling back to the old one-shot STR on servers with no unit.
    for (const auto& field : fields) {
        if (field.skill != id || !row->clips[3]) continue;
        actor.m_fieldNotice = CGameActor::FieldNotice{id,level,position,timeGetTime(),true};
        for (auto* unit : g_world.m_skillList) {
            if (!unit || !fieldMatch(*unit,actor,field.job,position)) continue;
            unit->m_fieldLevel = level;
            actor.m_fieldNotice->pending = false;
        }
        if (id == 5217 && available(tagFor(224)) && g_session.m_isEffectOn) {
            if (auto* mode = g_modeMgr.GetCurrentGameMode()) mode->PlaceEffect(position,tagFor(224),0,0);
        }
        if (row->wave && id != 5216 && id != 5229 && id != 5279) sound(&actor,row->wave);
        return;
    }
    auto* mode = g_modeMgr.GetCurrentGameMode();
    if (mode && g_session.m_isEffectOn) {
        for (int n = 2; n < 4; ++n) {
            if (!row->clips[n]) continue;
            const int tag = tagFor(row->clips[n]);
            if (available(tag)) mode->PlaceEffect(position, tag, 0, 0);
        }
    }
    if (row->wave) sound(&actor, row->wave);
}

int begin(CGameActor& actor, int id, int milliseconds, int legacy)
{
    if (!playerSkill(id)) return legacy;
    cancel(actor);
    if (actor.m_skillAnnouncement.skill == id) actor.m_skillAnnouncement = {};
    if (id == 2212) actor.m_hellInfernoVisualTick.reset();
    if (id == 2204 && lookup(id)) {
        actor.m_jackFrostFallback.reset();
        actor.m_jackFrostDue = timeGetTime() + std::max(0,milliseconds) + 100;
    }
    if (id == 2206 && milliseconds > 0 && lookup(id) && launch(&actor,803)) return -1;
    if (id == 2038 && milliseconds > 0 && available(JudexCast)) {
        launch(&actor,JudexCastFloor,milliseconds);
        launch(&actor,JudexCast,milliseconds);
        launch(&actor,JudexLoopFloor,milliseconds);
        launch(&actor,JudexLoop,milliseconds);
        return -1;
    }
    if (milliseconds > 0) {
        // Effects 1446/1543 repeat Jack Frost's cast until completion.
        if (const auto* row = lookup(id); row && playPair(&actor,*row,0,milliseconds,id == 2204)) return -1;
    }
    if (const auto* def = skillinfoz::Effect(id)) {
        if (def->hasBeginEffectId && def->beginEffectId > 0 && def->beginEffectId < kRagEffectDurationCount)
            return def->beginEffectId;
    }
    // Never use the unrecognized skill's default EF_BASH for a spell.
    if ((id >= 2038 && id <= 2057) || id == 2515 || id == 5011) return 12;
    return legacy == 16 ? -1 : legacy;
}

// The skill level does not encode the charm element. Only live status
// packets identify it. Restoring an existing icon must not replay the burst.
void charmPower(CGameActor& actor, int statusId)
{
    if (statusId >= 1667 && statusId <= 1670)
        playPair(&actor,four_charm[statusId - 1667],2);
}

void prison(CGameActor& actor, bool enabled)
{
    if (!enabled) actor.RemoveEffectById(802);
    else if (skillinfoz::Find(2201)) launch(&actor,802);
}

void status(CGameActor& actor, int id, bool enabled, unsigned remainingMs, unsigned value1)
{
    if (id >= 363 && id <= 367 && skillinfoz::Find(2222)) {
        const int base = SphereFirst + (id - 363) * 4;
        for (int i = 0; i < 4; ++i) actor.RemoveEffectById(base + i);
        if (enabled && value1 >= 0x44 && value1 <= 0x47)
            launch(&actor, base + int(value1 - 0x44),remainingMs);
        return;
    }
    for (const auto& row : statusLoops) {
        if (row.id != id) continue;
        for (int n : {2,3})
            if (row.clips[n]) actor.RemoveEffectById(tagFor(row.clips[n]));
        // The same artwork can also be a one-shot result on older servers.
        // Only a status notification may keep it alive indefinitely.
        if (enabled) playPair(&actor,row,2,remainingMs,true);
        return;
    }
    int tag;
    switch (id) {
    case 350: tag = DupleOrbs; break;       // EFST_DUPLELIGHT
    case 472: tag = SacramentAura; break;   // EFST_AB_SECRAMENT
    case 716: tag = OffertoriumRing; break; // EFST_OFFERTORIUM
    default: return;
    }
    actor.RemoveEffectById(tag);
    if (enabled) launch(&actor,tag,remainingMs);
}

// Only immediate, unconditional launches from the kRO skill packet handlers.
// Preserve the archive sound and any separate cast phase.
static bool nativeResult(CGameActor* source, CGameActor* target, int id)
{
    if (!skillinfoz::Find(id)) return false;
    auto* recipient = target ? target : source;
    switch (id) {
    case 2003: launch(source,441); break;
    case 2026: launch(recipient,21); launch(recipient,768); break;
    case 2027: launch(source,771); break;
    case 2028: launch(source,768); break;
    case 2039: launch(recipient,441); break;
    case 2205: launch(target,729); launch(target,466); break;
    case 2207: launch(target,797); break;
    case 2209: launch(source,756); break;
    case 2230:
        if (source && target) source->LaunchEffect(751,target->m_pos);
        break;
    case 2259:
        if (source && target && firstNotification(source,id)) {
            launch(source,583);
            source->LaunchEffect(49,target->m_pos);
            sound(source,"effect\\\xC6\xF8\xBF\xB0\xB7\xE6.wav");
        }
        break;
    case 2263: launch(source,543); [[fallthrough]];
    case 2264: case 2265: launch(source,778); break;
    case 2269: launch(source,543); break;
    case 2274: launch(source,500); break;
    case 2337: launch(source,435); [[fallthrough]];
    case 2315: case 2333: case 2334: case 2335: case 2338:
    case 2345: case 2347: case 2348: launch(source,886); break;
    case 2341: case 2346:
        launch(source,886);
        if (target != source) launch(target,886);
        break;
    case 2350: case 2351: case 2352: launch(recipient,847); break;
    case 2381: case 2382: launch(recipient,848); break;
    case 2425: launch(recipient,864); break;
    case 2421: case 2423: launch(recipient,861); break;
    case 2461: launch(source,934); break;
    case 2464: case 2480: {
        auto* origin = id == 2464 ? source : target;
        if (!origin || !source) break;
        sound(source, id == 2464 ? "_heal_effect.wav" :
            "effect\\S\xB9\xD9\xC5\xA8\xC0\xCD\xBD\xBA\xC6\xAE\xB8\xB2.wav");
        if (g_session.m_isEffectOn) {
            if (auto* drain = origin->LaunchEffect(216))
                drain->SendMsg(drain, 14, reinterpret_cast<msgparam_t>(&source->m_pos), 0, 0);
        }
        break;
    }
    case 2565: launch(source,637); break;
    case 2581: launch(source,446); break;
    case 2605: launch(recipient,407); break;
    case 5313: launch(source,495); break;
    default: return false;
    }
    return true;
}

bool result(CGameActor* source, CGameActor* target, int id, int value, bool damagePacket)
{
    if (!playerSkill(id)) return false;
    // Rain of Crystal is emitted by the grounded object, not once per
    // damage packet on the walking caster.
    if (id == 5216 && source && lookup(id)) {
        if (!damagePacket) ground(*source,id,source->m_pos,value);
        return true;
    }
    // These attacks announce their primary target before delivering damage.
    // Consume a match once. Splash victims and subsequent hits still play.
    if (source && target && (id == 5264 || id == 5446 || id == 5234 || id == 5407 || id == 5460)
        && lookup(id)) {
        auto& pending = source->m_skillAnnouncement;
        const u32 now = timeGetTime();
        if (!damagePacket) pending = {id, target->m_gid, now};
        else if (pending.skill == id && pending.target == target->m_gid) {
            const bool paired = now - pending.tick < 650;
            pending = {};
            if (paired) return true;
        }
    }
    if (source && id == 2212 && lookup(id)) {
        // rAthena announces the center once, then sends fire and shadow
        // damage per victim 300 ms apart. Only coalesce presentation.
        // A fresh announcement always wins, even for an instant recast.
        const auto now = timeGetTime();
        if (damagePacket && source->m_hellInfernoVisualTick &&
            now - *source->m_hellInfernoVisualTick < 650) return true;
        source->m_hellInfernoVisualTick = now;
    }
    if (source && id == 2204 && source->m_jackFrostFallback &&
        timeGetTime() - *source->m_jackFrostFallback < 1000) return true;
    if (id >= 2218 && id <= 2221 && source && firstNotification(source,2217,1200)) {
        if (const auto* parent = lookup(2217); parent && parent->wave) sound(source,parent->wave);
    }
    if (source) cancel(*source);
    auto* recipient = target ? target : source;
    switch (id) {
    case 5404: {
        if (value < 1 || value > int(std::size(grenade_fragment))) return false;
        const auto& variant = grenade_fragment[value - 1];
        if (!available(tagFor(variant.clips[3]))) return false;
        playPair(recipient,variant,2);
        sound(recipient,variant.wave);
        break;
    }
    case 2038: // Judex broadcasts a separate damage packet for each target.
        if (source && !attached(*source,JudexLight)) {
            launch(source,JudexLightFloor);
            launch(source,JudexLight);
            sound(source,"effect\\ab_judex.wav");
        }
        launch(target,JudexTargetFloor);
        if (!launch(target,JudexTarget)) launch(target,152);
        break;
    case 2040:
        launch(target,AdoramusFloor);
        if (!launch(target,Adoramus)) launch(target,152);
        sound(target,"effect\\ab_adoramus.wav");
        break;
    case 2041: launch(recipient,42); break;  // party Blessing
    case 2042: launch(recipient,37); break;  // party Increase AGI
    case 2043: case 2051: // The result field is the amount healed, not a level.
        if (recipient && value > 0) {
            launch(recipient, value >= 4000 ? 325 : value >= 2000 ? 313 : 312);
            recipient->SendMsg(recipient,88,value,-16711936,114);
        }
        break;
    case 2045: launch(recipient,112); break; // Praefatio / Kyrie
    case 2046: launch(source,40); break;     // Oratio
    case 2047: case 2048: { // Lauda Agnus / Ramus
        const auto* row = lookup(id);
        if (!row || !playPair(recipient, *row, 2)) launch(recipient, id == 2047 ? 66 : 75);
        if (row && row->wave && firstNotification(source, id)) sound(source, row->wave);
        break;
    }
    case 2050:
        launch(recipient,345);
        sound(recipient,"effect\\ab_renovatio.wav");
        break;
    case 2052: launch(recipient,66); break;  // Clearance
    case 2053: launch(recipient,84); break;  // Expiatio
    case 2054:
        launch(recipient,152);
        sound(recipient,"effect\\ab_duplelight.wav");
        break;
    case 2055: case 2056: launch(target,152); break; // Duple Light procs
    case 2057: launch(source,87); break;     // Silentium
    case 2515:
        if (!launch(recipient,Sacrament)) launch(recipient,75);
        // kRO game_mode_packet2_03.cpp, 5FE68F plays Suffragium here.
        sound(recipient,"effect\\priest_suffragium.wav");
        break;
    case 5011:
        if (!launch(recipient,Offertorium)) launch(recipient,76);
        sound(recipient,"effect\\ab_offertorium.wav");
        break;
    default: {
        const bool native = nativeResult(source,target,id);
        const auto* def = skillinfoz::Effect(id);
        const auto* row = lookup(id);
        const bool first = (row || id == 3007) && firstNotification(source,id);
        if (row) {
            if (row->aim == Aim::Self) {
                if (first && id == 2203) launch(source,726);
                if (first) playPair(source, *row, 2);
            } else if (row->aim != Aim::Ground) {
                playPair(recipient, *row, 2);
            }
            if (target) playPair(target, *row, 4);
            if (first && row->aim != Aim::Ground && row->wave &&
                (!def || (def->wave.empty() && def->targetWave.empty())))
                sound(source ? source : target, row->wave);
        }
        if (!def) return native || row != nullptr;
        // The archive may describe effects newer than the renderer. Only
        // dispatch supported native IDs, without treating them as skill IDs.
        auto emit = [row,target,first](CGameActor* owner, const std::vector<int>& ids) {
            for (int effect : ids) {
                if (int index = luaClipIndex(effect)) {
                    // A matching STR already played through the packet row.
                    if (row && row->aim != Aim::Ground &&
                        std::find(row->clips+2,row->clips+6,index) != row->clips+6) continue;
                    launch(owner,tagFor(index));
                } else if (luaLifetime(effect)) {
                    if (!owner || !g_session.m_isEffectOn) continue;
                    if ((effect == 981 || effect == 986 || effect == 1223) && !first) continue;
                    if (effect == 989) {
                        auto& charms = owner->m_spiritCharms;
                        if (target && charms.count && (!charms.consumed || timeGetTime()-*charms.consumed < 700)) {
                            if (auto* volley = owner->LaunchEffect(LuaBase+effect,target->m_pos))
                                volley->SetCharmVolley(charms.element,charms.count);
                        }
                        charms = {};
                    } else {
                        owner->LaunchEffect(LuaBase+effect,target ? target->m_pos : owner->m_pos);
                    }
                } else if (effect > 0 && effect < kRagEffectDurationCount) {
                    launch(owner,effect);
                }
            }
        };
        emit(def->onTarget ? target : source,def->effectIds);
        emit(target,def->targetIds);
        // Swirling Petal uses a ground list in Lua but arrives as an
        // attack packet on servers using the single-target version.
        if (id == 3009 && target && g_session.m_isEffectOn)
            if (auto* mode = g_modeMgr.GetCurrentGameMode())
                for (int fx : def->groundIds)
                    if (luaLifetime(fx)) mode->PlaceEffect(target->m_pos,LuaBase+fx,0,0);
        sound(source,def->wave);
        sound(target,def->targetWave);
        break;
    }
    }
    return true;
}
} // namespace modern_skill
