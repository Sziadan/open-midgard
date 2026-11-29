#pragma once

#include "UIFrameWnd.h"
#include "core/QuestDisplayCatalog.h"

#include <string>
#include <vector>

class UIQuestWnd final : public UIFrameWnd {
public:
    struct Row {
        u32 id;
        std::string title;
        bool active;
        bool selected;
    };

    struct Display {
        std::vector<Row> rows;
        std::string title;
        std::string description;
        std::string expiry;
        std::vector<std::string> objectives;
        std::string action;
        int tab = 0;
        int footer = 0;
        int objectivesTop = 0;
        bool previous = false;
        bool next = false;
    };

    explicit UIQuestWnd(int windowId);
    void RestorePlacement();
    void StoreInfo() override;
    bool IsCollapsed() const;
    Display GetDisplay() const;
    Display GetDisplay(u64 now) const;
    void OnDraw() override;
    bool IsUpdateNeed() override;
    void OnLBtnDown(int x, int y) override;
    void OnLBtnUp(int x, int y) override;
    void OnMouseMove(int x, int y) override;
    void OnWheel(int delta) override;
    void CancelPointerCapture();

private:
    enum class Tab { Active, Inactive, All };
    int Hit(int x, int y) const;
    std::vector<u32> QuestIds() const;
    u32 SelectedId(const std::vector<u32>& ids) const;
    u32 RowId(const std::vector<u32>& ids, int row) const;
    std::size_t PageOffset(std::size_t size) const;
    int FooterTop() const;
    std::size_t PageSize() const;
    void FitExpandedFrame();
    std::string Title(u32 id) const;

    ro::QuestDisplayCatalog m_catalog;
    Tab m_tab = Tab::Active;
    int m_expandedHeight;
    bool m_resizing = false;
    POINT m_resizeStart{};
    SIZE m_resizeSize{};
    u32 m_selectedId = 0;
    u32 m_pressedId = 0;
    std::size_t m_offset = 0;
    int m_pressed = 0;
    bool m_requestedActive = false;
};
