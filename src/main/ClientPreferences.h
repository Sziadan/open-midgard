#pragma once

#include "core/TipOfTheDay.h"
#include "session/Session.h"
#include "ui/UIWindowMgr.h"

namespace ro {
inline void LoadClientPreferences()
{
    g_session.LoadBattleMessageOptions();
    g_session.LoadWhisperOptions();
    g_session.LoadSourceCommandOptions();
    LoadSourceTipOptions();
    g_windowMgr.LoadChatWindowPreferences();
}

inline void InitializeClientOptions()
{
    g_windowMgr.InitializeSourceCommandFlags();
    g_session.InitMapNameTable();
}

// Reset snapshots the last positions before destroying the window owners.
inline void SaveClientPreferences()
{
    g_windowMgr.SaveChatWindowPreferences();
    g_session.SaveWhisperOptions();
    g_session.SaveSourceCommandOptions();
}
}
