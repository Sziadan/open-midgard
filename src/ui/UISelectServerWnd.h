#pragma once

#include "UIFrameWnd.h"

#include <string>
#include <vector>
#include "platform/WindowsCompat.h"

struct SERVER_ADDR;

class UISelectServerWnd : public UIFrameWnd {
public:
    struct Entry { std::string label; std::string detail; };

    UISelectServerWnd();
    ~UISelectServerWnd() override;

    void SetShow(int show) override;
    void OnCreate(int cx, int cy) override;
    void OnDraw() override;
    void OnLBtnDown(int x, int y) override;
    void OnLBtnDblClk(int x, int y) override;
    void OnMouseMove(int x, int y) override;
    void OnKeyDown(int virtualKey) override;
    bool HandleQtMouseDown(int x, int y);
    int GetHoverIndex() const { return m_hoverIndex; }
    void SetCharacterServers(const SERVER_ADDR* servers, int count);
    bool IsCharacterServerPicker() const { return !m_characterServers.empty(); }
    int GetEntryCount() const;
    int GetSelectedIndex() const;
    int GetFirstServerIndex() const { return m_firstServer; }
    Entry GetEntry(int row) const;

private:
    void EnsureCreated();
    void SyncGeometry();
    int ComputeWindowHeight() const;
    void RebuildEntryRects();
    int HitTestEntry(int x, int y) const;
    int CharacterRows() const;
    void ChooseEntry(int row);

    bool m_controlsCreated;
    int m_hoverIndex;
    std::vector<RECT> m_entryRects;
    std::vector<Entry> m_characterServers;
    int m_firstServer = 0;
    int m_selectedRow = 0;
};
