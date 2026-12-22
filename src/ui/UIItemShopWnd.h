#pragma once

#include "UIFrameWnd.h"
#include "UIShopCommon.h"
#include "item/Item.h"

#include <unordered_map>
#include <vector>

namespace shopui {
inline constexpr int kWindowWidth = 320;
inline constexpr int kWindowHeight = 364;
inline constexpr int kListTop = 26;
inline constexpr int kListSideMargin = 8;
inline constexpr int kRowHeight = 28;
inline constexpr int kCatalogFooter = 28;
inline constexpr int kCartFooter = 84;
inline constexpr int kCashFooter = 112;
}

class UIItemShopWnd : public UIFrameWnd {
public:
    UIItemShopWnd();
    ~UIItemShopWnd() override;

    void SetShow(int show) override;
    bool IsUpdateNeed() override;
    void StoreInfo() override;
    void OnDraw() override;
    void OnLBtnDown(int x, int y) override;
    void OnRBtnDown(int x, int y) override;
    void OnLBtnDblClk(int x, int y) override;
    void OnLBtnUp(int x, int y) override;
    void OnMouseMove(int x, int y) override;
    void DragAndDrop(int x, int y, const DRAG_INFO* const info) override;
    void OnWheel(int delta) override;
    void HandleKeyDown(int virtualKey);
    struct CatalogRow {
        int sourceIndex;
        int quantity;
    };
    std::vector<CatalogRow> GetVisibleCatalogRows() const;
    int GetViewOffset() const;
    RECT WholeStackRect() const;
    bool WholeStackPressed() const { return m_stackPressed; }
    int GetHoverRow() const;
    int GetVisibleRowCountForQt() const;

    const shopui::BitmapPixels* GetItemIcon(const ITEM_INFO& item);

private:
    int GetVisibleRowCount() const;
    std::vector<CatalogRow> CatalogRows() const;
    int ClampOffset(int offset, int count) const;
    bool HitWholeStack(int x, int y) const;
    RECT GetListRect() const;
    int HitTestSourceRow(int x, int y) const;
    unsigned long long BuildDisplayStateToken() const;

    void ArmRowDrag(int rowIndex, int x, int y);
    void UpdateRowDrag(int x, int y);

    int m_viewOffset;
    int m_hoverRow;
    bool m_stackPressed = false;
    bool m_dragArmed;
    int m_dragStartX;
    int m_dragStartY;
    int m_dragRow;
    std::unordered_map<unsigned int, shopui::BitmapPixels> m_iconCache;
    unsigned long long m_lastDrawStateToken;
    bool m_hasDrawStateToken;
};

void BeginNpcShopItemDrag(int dragSource, int sourceRow, unsigned int itemId, int itemType, int count);
void RequestNpcShopQuantityTransfer(int sourceRow, bool removeFromCart);
int FindNpcShopSourceRow(unsigned int sourceItemIndex, unsigned int itemId);
