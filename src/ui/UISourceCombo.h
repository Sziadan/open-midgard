#pragma once

#include "UIWindow.h"
#include "core/ChatScrollBar.h"

#include <functional>

struct SourceComboDisplay {
    RECT bounds{};
    std::vector<std::string> rows;
    int selection = -1;
    RECT track{}, thumb{}, up{}, down{};
};

class UISourceCombo final : public UIWindow {
public:
    bool UsesHandCursor(int, int) const override { return true; }
    using SelectRow = std::function<void(int, const std::string&)>;
    using DrawLabel = void (*)(HDC, const RECT&, const std::string&);

    UISourceCombo(UIWindow& owner, UISourceCombo*& ownerSlot, int width, std::vector<std::string> rows,
        int selection, SelectRow selectRow, DrawLabel drawLabel = nullptr, int maxVisibleRows = 5);
    ~UISourceCombo() override;

    void AnchorTo(std::function<RECT()> field, bool preferAbove = false);
    void RefreshPlacement();
    SourceComboDisplay Display() const;
    void CancelPointerCapture();
    void OnKeyDown(int key) override;
    msgresult_t SendMsg(UIWindow*, int msg, msgparam_t, msgparam_t, msgparam_t) override;
    void OnLBtnDown(int x, int y) override;
    void OnLBtnUp(int x, int y) override;
    void OnMouseMove(int x, int y) override;
    void OnMouseHover(int x, int y) override;
    void OnWheel(int delta) override;
    void OnDraw() override;

private:
    int PageSize() const;
    ro::chat::ScrollBar GetScrollBar() const;
    RECT GetScrollRect() const;
    void Scroll(int delta);
    void KeepSelectionVisible();
    int RowAt(int x, int y) const;
    void Choose(int index);

    std::function<RECT()> m_field;
    bool m_preferAbove = false;
    UIWindow& m_owner;
    UISourceCombo*& m_ownerSlot;
    std::vector<std::string> m_rows;
    SelectRow m_selectRow;
    DrawLabel m_drawLabel;
    int m_maxVisibleRows;
    int m_selection;
    int m_first = 0;
    ro::chat::ScrollDrag m_scrollDrag;
    bool m_scrollGesture = false;
    bool m_scrollDragging = false;
};
