#pragma once
#include "UIWindow.h"
#include "ChatText.h"
#include "core/TextBoundaries.h"

#if RO_ENABLE_QT6_UI
// The Qt menu bridge supplies UTF-8 bytes. Commit a complete character at once
// so a packet field's byte limit can never split a multibyte character.
class UIFrontEdit final : public UIEditCtrl {
public:
    UIFrontEdit() { m_utf8Text = true; }

    void OnChar(char c) override
    {
        const auto unit = ro::CollectInputByte(m_pending, c);
        if (c == '\b') {
            if (m_text.empty()) return;
            ro::chat::EraseLastCharacter(m_text);
            Invalidate();
        } else if (static_cast<unsigned char>(c) < 0x80) {
            UIEditCtrl::OnChar(c);
        } else if (!unit.empty() &&
                   (m_maxchar <= 0 || m_text.size() + unit.size() <= static_cast<size_t>(m_maxchar))) {
            m_text += unit;
            Invalidate();
        }
    }

    void OnKeyDown(int key) override
    {
        if (key == VK_BACK) {
#if !RO_PLATFORM_WINDOWS
            OnChar('\b');
#endif
            return; // Windows delivers WM_CHAR separately.
        }
        UIEditCtrl::OnKeyDown(key);
    }
private:
    std::string m_pending;
};
#else
using UIFrontEdit = UIEditCtrl;
#endif
