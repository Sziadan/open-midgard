#pragma once
#include "UIWindow.h"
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
        if (c == '\b') UIEditCtrl::OnChar(c);
        else InsertText(unit);
    }

private:
    std::string m_pending;
};
#else
using UIFrontEdit = UIEditCtrl;
#endif
