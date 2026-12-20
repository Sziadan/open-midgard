#pragma once

#include "UIFrameWnd.h"
#include <array>
#include <vector>
#include <string>

class UIProhibitionHistoryWnd : public UIFrameWnd {
public:
    enum Action { Append, Erase, Reduce, ActionCount };

    UIProhibitionHistoryWnd();
    void SetTarget(u32 aid, std::string server);
    u32 GetTargetAid() const { return m_aid; }
    const std::string& GetTargetServer() const { return m_server; }
    struct Line { int y; std::string text; };
    std::vector<Line> VisibleLines();
    const auto& Labels() const { return m_labels; }
    Action PressedAction() const { return m_pressedAction; }
    bool ClosePressed() const { return m_closePressed; }
    void OnDraw() override;
    void OnLBtnDown(int x, int y) override;
    void OnLBtnUp(int x, int y) override;
    void OnKeyDown(int key) override;
    void OnWheel(int delta) override;

    RECT CloseRect() const;
    RECT ActionRect(Action action) const;
private:
    Action HitAction(int x, int y) const;
    std::array<std::string, ActionCount> m_labels;
    Action m_pressedAction = ActionCount;
    u32 m_aid = 0;
    std::string m_server;
    bool m_closePressed = false;
    int m_firstRow = 0;
};
