#pragma once
#include "UIWindow.h"
#include "core/SourceTextCodec.h"
#include "core/TextBoundaries.h"

// Both name fields hold server bytes. Return uses the same confirmation as
// the Rename button. Escape restores the current name without closing the panel.
class UICompanionNameEdit : public UIEditCtrl {
public:
    void OnChar(char c) override
    {
        if (c != '\b') {
            UIEditCtrl::OnChar(c);
            return;
        }
        const int page = ro::SelectedSourceTextCodePage();
        std::size_t last = 0;
        for (std::size_t i = 0; i < m_text.size(); i = ro::NextSourceCharacter(m_text, i, page))
            last = i;
        m_text.resize(last);
        Invalidate();
    }

    void OnKeyDown(int key) override
    {
        if (key == VK_BACK) OnChar('\b');
        else if (key == VK_RETURN && m_parent) m_parent->SendMsg(this, 6, 118, 0, 0);
    }
};
