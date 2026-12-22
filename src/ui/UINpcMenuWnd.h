#pragma once

#include "UIFrameWnd.h"

#include <string>
#include <vector>
#include <memory>
class UIStylist;
class UIRefine;

class UINpcMenuWnd : public UIFrameWnd {
public:
    UINpcMenuWnd();
    ~UINpcMenuWnd() override;

    void SetShow(int show) override;
    void Move(int x, int y) override;
    void StoreInfo() override;
    void OnDraw() override;
    void OnLBtnDown(int x, int y) override;
    void OnMouseMove(int x, int y) override;
    void OnLBtnUp(int x, int y) override;

    void SetMenu(u32 npcId, const std::vector<std::string>& options);
    void HideMenu();
#if RO_ENABLE_QT6_UI
    const UIStylist* Stylist() const { return m_stylist.get(); }
    const UIRefine* Refine() const { return m_refine.get(); }
    bool WaitingForRefine(u32 npcId) const;
    bool SubmitRefineInput(u32 npcId);
    bool WaitingForStylist(u32 npcId) const;
    bool SubmitStylistInput(u32 npcId);
    void OnProcess() override;
#endif
    msgresult_t SendMsg(UIWindow* sender, int msg, msgparam_t wparam, msgparam_t lparam, msgparam_t extra) override;
    bool HandleKeyDown(int virtualKey);
    u32 GetNpcId() const;
    const std::vector<std::string>& GetOptions() const;
    int GetSelectedIndex() const;
    int GetHoverIndex() const;
    bool IsOkPressed() const;
    bool IsCancelPressed() const;
    bool GetOkRectForQt(RECT* outRect) const;
    bool GetCancelRectForQt(RECT* outRect) const;

private:
    enum class ClickTarget {
        None = 0,
        Option,
        Ok,
        Cancel,
    };

    RECT GetOptionRect(int index) const;
    RECT GetOkRect() const;
    RECT GetCancelRect() const;
    bool IsPointInRect(const RECT& rect, int x, int y) const;
    void StartDragging(int x, int y);
    void StopDragging();
    u8 GetSelectedChoice() const;
    void SubmitSelection(u8 choice);
    void DrawButton(HDC hdc, const RECT& rect, const char* label, bool hovered, bool pressed) const;

#if RO_ENABLE_QT6_UI
    std::unique_ptr<UIRefine> m_refine;
    void RefineAction(int action);
    void CloseRefine();
    std::unique_ptr<UIStylist> m_stylist;
    int m_menuX = 0, m_menuY = 0;
    void StyleAction(int action);
    void FinishStylist(bool cancel);
    friend struct StylistReplayAccess;
    bool m_refreshing = false;
    u32 m_openTick = 0, m_applyTick = 0;
#endif
    u32 m_npcId;
    std::vector<std::string> m_options;
    int m_selectedIndex;
    int m_hoverIndex;
    ClickTarget m_pressedTarget;
};
