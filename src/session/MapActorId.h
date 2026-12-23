#pragma once

#include "session/Session.h"

namespace ro::session {
// Player map packets use the map actor ID (account ID). Never treat a
// second actor as local just because its ID matches our character record.
inline u32 LocalMapActorId()
{
    return g_session.m_aid != 0 ? g_session.m_aid : g_session.m_gid;
}

inline bool IsLocalMapActor(u32 id)
{
    return id != 0 && id == LocalMapActorId();
}
}
