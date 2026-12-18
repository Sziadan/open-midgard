#pragma once

#include "CompanionAiTypes.h"

#include <string>
#include <utility>
#include <vector>

class CGameActor;

namespace companion_ai {

struct Position {
    int x = -1;
    int y = -1;
    bool valid() const { return x >= 0 && y >= 0; }
};

enum class SkillSendResult { Invalid, Retry, Sent };
enum class TraceToggleResult { Enabled, Disabled, Failed };

class Runtime {
public:
    explicit Runtime(Kind kind);

    Kind kind() const { return m_kind; }

    void Trace(const char* text) const;
    static TraceToggleResult ToggleTrace();

    u32 OwnerId() const;
    Position GetPosition(u32 id) const;
    int GetMotion(u32 id) const;
    int GetAttackRange(u32 id) const;
    int GetSkillAttackRange(u32 id, int skillId) const;
    u32 GetTarget(u32 id) const;
    int GetHomunType(u32 id) const;
    int GetMerType(u32 id) const;
    int GetHp(u32 id) const;
    int GetSp(u32 id) const;
    int GetMaxHp(u32 id) const;
    int GetMaxSp(u32 id) const;

    std::vector<u32> GetActors() const;
    bool IsMonster(u32 id) const;
    bool CanTargetForAttack(u32 id) const;
    u32 GetWalkCellDuration(u32 id) const;

    Msg2Ai ConsumeMsg(u32 myId);
    Msg2Ai ConsumeResMsg(u32 myId);

    bool Move(u32 id, int x, int y);
    bool MoveToOwner(u32 id);
    void Attack(u32 id, u32 enemyId, u32 now);
    bool StopAttack(u32 id);
    void RetainAttackSelectionFor(u32 enemyId) const;
    SkillSendResult SkillObject(u32 id, int level, int skillId, u32 targetId);
    SkillSendResult SkillGround(u32 id, int level, int skillId, int x, int y);

    int GetDistance(int x1, int y1, int x2, int y2) const;
    int GetDistance2(u32 id1, u32 id2) const;
    int GetDistanceFromOwner(u32 id) const;
    bool IsOutOfSight(u32 id1, u32 id2) const;
    bool IsInAttackSight(u32 id1, u32 id2, int skillId) const;

    static bool QueueCommand(Kind kind, const Msg2Ai& msg, bool reserved);
    static CGameActor* FindCompanionActor(Kind kind);

private:
    CGameActor* FindActor(u32 id) const;
    bool IsOwnedCompanion(u32 id) const;
    bool IsHiddenFromAi(const CGameActor& actor, u32 id) const;
    int AttackIntervalMs() const;
    bool SendAttackInterruptingPacket(const void* packet, int length);

    Kind m_kind;
    mutable std::string m_lastTraceState;
    u32 m_lastAttackTarget = 0;
    u32 m_lastAttackTick = 0;
};

} // namespace companion_ai
