#pragma once

#include "UIFrameWnd.h"
#include "core/ChatScrollBar.h"

#include <string>
#include <vector>

class UISayDialogWnd : public UIFrameWnd {
public:
    UISayDialogWnd();
    ~UISayDialogWnd() override;

    void SetShow(int show) override;
    void Resize(int w, int h) override;
    void Move(int x, int y) override;
    void StoreInfo() override;
    void OnDraw() override;
    void DrawNativeFrame(HDC hdc) const;
    void OnLBtnDown(int x, int y) override;
    void OnMouseMove(int x, int y) override;
    void OnLBtnUp(int x, int y) override;
    void OnWheel(int delta) override;
    msgresult_t SendMsg(UIWindow* sender, int msg, msgparam_t wparam, msgparam_t lparam, msgparam_t extra) override;

    void AppendText(u32 npcId, const std::string& text);
    void ShowNext(u32 npcId);
    void ShowClose(u32 npcId);
    void ClearAction();
    void ClearText();
    void HideConversation();
    bool HandleKeyDown(int virtualKey);
    u32 GetNpcId() const;
    std::string GetDisplayText() const;
    std::string GetVisibleText() const;
    bool HasActionButton() const;
    bool IsNextAction() const;
    bool IsHoveringAction() const;
    bool IsPressingAction() const;
    bool GetActionRectForQt(RECT* outRect) const;
    ro::chat::ScrollBar GetScrollBar() const;
    RECT GetScrollRect() const;
    void CancelPointerCapture();

private:
    void SubmitAction();
    enum class ActionButton {
        None = 0,
        Next,
        Close,
    };

    RECT GetActionRect() const;
    RECT GetTextRect() const;
    bool IsPointInRect(const RECT& rect, int x, int y) const;
    void StartDragging(int x, int y);
    void StopDragging();
    void DrawActionButton(HDC hdc, const RECT& rect) const;
    std::string BuildDisplayText(size_t first, size_t count) const;
    size_t GetViewerRowCount() const;
    void ScrollText(int rows);
    void ClearViewer();

    u32 m_npcId;
    std::vector<std::string> m_textLines;
    std::string m_textColor;
    size_t m_textOffset = 0;
    ro::chat::ScrollDrag m_scrollDrag;
    bool m_scrollDragging = false;
    ActionButton m_actionButton;
    bool m_clearOnNextText;
    bool m_hoverAction;
    bool m_pressAction;
};
