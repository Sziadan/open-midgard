#pragma once
#include "UIWindow.h"
#include "core/SourceTextCodec.h"
#include "core/TextBoundaries.h"

// Both name fields hold server bytes. Return uses the same confirmation as
// the Rename button. Escape restores the current name without closing the panel.
class UICompanionNameEdit : public UIEditCtrl {
public:
    UICompanionNameEdit() { m_inputCodePage = ro::SelectedSourceTextCodePage(); }

    void OnKeyDown(int key) override
    {
        if (key == VK_RETURN && m_parent) m_parent->SendMsg(this, 6, 118, 0, 0);
        else UIEditCtrl::OnKeyDown(key);
    }
};
