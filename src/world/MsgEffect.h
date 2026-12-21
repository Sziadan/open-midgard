#pragma once

#include "GameActor.h"
#include "World.h"

inline constexpr int kDamageBurstAction = 2;

inline vector3d EmotionWorldPosition(const CGameActor& actor)
{
    vector3d position = actor.m_pos;
    position.y -= 20.0f;
    return position;
}

void RenderFrozenActorEffectPass(CMsgEffect& effect, matrix* viewMatrix,
    const CWorld::BillboardScreenEntry& owner);

bool QueueQueuedMsgEffectsQuads();
bool GetQueuedMsgEffectsBounds(RECT* outRect);
void ClearQueuedMsgEffects();
bool HasQueuedMsgEffects();
bool HasActiveMsgEffects();
bool RenderAttachedActorEffectPass(CMsgEffect& effect,
	matrix* viewMatrix,
	float ownerDepthKey,
	float ownerScreenY,
	bool afterOwner,
	u32 frameId);
