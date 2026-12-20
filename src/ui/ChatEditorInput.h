#pragma once
#include "UIWhisperWnd.h"
#include "UIAutoMessageWnd.h"
#include "UIChatRoomWnd.h"
#include "UIChatRoomSettingsWnd.h"
#include "UIChatRoomEntry.h"

inline bool IsUtf8ChatEditor(UIWindow* edit)
{
    return edit && edit->m_show && (dynamic_cast<UIWhisperWnd*>(edit) ||
        dynamic_cast<UIAutoMessageWnd*>(edit) || dynamic_cast<UIChatRoomWnd*>(edit) ||
        dynamic_cast<UIChatRoomSettingsWnd*>(edit) || dynamic_cast<UIChatRoomPasswordWnd*>(edit));
}
