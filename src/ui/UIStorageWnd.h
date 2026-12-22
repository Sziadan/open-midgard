#pragma once

#include "UIFrameWnd.h"
#include "UIShopCommon.h"
#include "ItemGridOrder.h"

#include <array>
#include <string>
#include <unordered_map>
#include <vector>

class UIBitmapButton;
struct ITEM_INFO;

class UIStorageWnd : public UIFrameWnd {
public:
    // Cart and storage share one preference, including direct transfers between them.
    static bool WholeStack();
    static void ToggleWholeStack();
    static bool TransferItem(int message, unsigned index, int count, unsigned itemId);
    bool IsWholeStackPoint(int x, int y) const;
    bool UsesHandCursor(int x, int y) const override { return IsTabPoint(x, y) || IsWholeStackPoint(x, y); }
    struct QtButtonDisplay {
        int id = 0;
        int x = 0;
        int y = 0;
        int width = 0;
        int height = 0;
        std::string label;
        bool visible = true;
        bool active = false;
    };

    struct DisplaySlot {
        int x = 0;
        int y = 0;
        int width = 0;
        int height = 0;
        bool occupied = false;
        bool hovered = false;
        int count = 0;
        unsigned int itemId = 0;
        std::string label;
        std::string tooltip;
    };

    struct DisplayData {
        std::string title;
        int currentTab = 0;
        int currentItemCount = 0;
        int maxItemCount = 0;
        int viewOffset = 0;
        int maxViewOffset = 0;
        bool scrollBarVisible = false;
        int scrollTrackX = 0;
        int scrollTrackY = 0;
        int scrollTrackWidth = 0;
        int scrollTrackHeight = 0;
        int scrollThumbX = 0;
        int scrollThumbY = 0;
        int scrollThumbWidth = 0;
        int scrollThumbHeight = 0;
        std::vector<DisplaySlot> displaySlots;
    };

    UIStorageWnd();
    ~UIStorageWnd() override;

    void SetShow(int show) override;
    void Move(int x, int y) override;
    bool IsUpdateNeed() override;
    msgresult_t SendMsg(UIWindow* sender, int msg, msgparam_t wparam, msgparam_t lparam, msgparam_t extra) override;
    void OnCreate(int x, int y) override;
    void OnDestroy() override;
    void OnDraw() override;
    void OnLBtnDblClk(int x, int y) override;
    void OnLBtnDown(int x, int y) override;
    void OnLBtnUp(int x, int y) override;
    void OnRBtnDown(int x, int y) override;
    void OnMouseMove(int x, int y) override;
    void OnMouseHover(int x, int y) override;
    void OnWheel(int delta) override;
    void DragAndDrop(int x, int y, const DRAG_INFO* const info) override;
    void StoreInfo() override;
    void DrawHoverOverlay(HDC hdc, const RECT& clientRect) const;
    void DrawNativeToHdc(HDC hdc);
    void DrawNativeHoverOverlay(HDC hdc, const RECT& clientRect) const;
    bool IsMiniMode() const;
    bool GetDisplayDataForQt(DisplayData* outData) const;
    bool GetHoveredItemForQt(shopui::ItemHoverInfo* outData) const;
    int GetQtSystemButtonCount() const;
    bool GetQtSystemButtonDisplayForQt(int index, QtButtonDisplay* outData) const;
    int GetQtTabCount() const;
    bool GetQtTabDisplayForQt(int index, QtButtonDisplay* outData) const;

private:
    struct VisibleItem {
        const ITEM_INFO* item;
        RECT rect;
    };

    void EnsureCreated();
    void LayoutChildren();
    void LoadAssets();
    void ReleaseAssets();
    void SetMiniMode(bool miniMode);
    void SetCurrentTab(int tabIndex);
    void RefreshVisibleItemsForInteractionState();
    void UpdateHoveredItem(int globalX, int globalY);
    bool IsTabPoint(int x, int y) const;
    int GetTabAtPoint(int globalX, int globalY) const;
    int GetItemColumns() const;
    int GetItemRows() const;
    int GetInventoryItemCount() const;
    int GetInventorySlotCapacity() const;
    int GetMaxViewOffset(int itemCount) const;
    RECT GetScrollTrackRect() const;
    RECT GetScrollThumbRect(int itemCount) const;
    bool IsScrollBarVisible(int itemCount) const;
    void UpdateScrollFromThumbPosition(int globalY, int itemCount);
    mutable ro::item::ItemGridOrder<ITEM_INFO> m_gridOrder;
    const std::vector<const ITEM_INFO*>& GetFilteredItems() const;
    const shopui::BitmapPixels* GetItemIcon(const ITEM_INFO& item);
    std::string GetTitleText() const;
    unsigned long long BuildVisualStateToken() const;

    bool m_controlsCreated;
    int m_currentTab;
    int m_viewOffset;
    int m_hoveredItemIndex;
    int m_fullHeight;
    const ITEM_INFO* m_hoverOverlayItem;
    RECT m_hoverOverlayRect;
    std::array<UIBitmapButton*, 3> m_systemButtons;
    shopui::BitmapPixels m_backgroundLeft;
    shopui::BitmapPixels m_backgroundMid;
    shopui::BitmapPixels m_backgroundRight;
    shopui::BitmapPixels m_titleBarBitmap;
    std::array<shopui::BitmapPixels, 3> m_tabBitmaps;
    shopui::BitmapPixels m_hoverBitmap;
    mutable std::vector<shopui::SlotText> m_slotText;
    std::unordered_map<unsigned int, shopui::BitmapPixels> m_iconCache;
    std::vector<VisibleItem> m_visibleItems;
    bool m_stackPressed = false;
    bool m_dragArmed;
    POINT m_dragStartPoint;
    unsigned int m_dragItemId;
    unsigned int m_dragItemIndex;
    int m_dragItemCount;
    int m_dragItemEquipLocation;
    bool m_isDraggingScrollThumb;
    int m_scrollDragOffsetY;
    unsigned long long m_lastVisualStateToken;
    bool m_hasVisualStateToken;
};
