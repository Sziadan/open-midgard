#pragma once

#include "UIFrameWnd.h"
#include "UIShopCommon.h"
#include "EquipmentLayout.h"

#include <array>
#include <string>
#include <unordered_map>
#include <vector>

class UIBitmapButton;
class QImage;
struct ITEM_INFO;

class UIEquipWnd : public UIFrameWnd {
public:
    struct QtButtonDisplay {
        int id = 0;
        int x = 0;
        int y = 0;
        int width = 0;
        int height = 0;
        std::string label;
        std::string icon;
        bool visible = true;
    };

    struct DisplaySlot {
        int x = 0;
        int y = 0;
        int width = 0;
        int height = 0;
        bool occupied = false;
        bool hovered = false;
        bool leftColumn = false;
        unsigned int itemId = 0;
        std::string label;
        std::string slotName;
        equipmentLayout::Rect card, name;
    };

    struct DisplayData {
        std::vector<DisplaySlot> displaySlots;
        equipmentLayout::Rect preview;
    };

    UIEquipWnd();
    ~UIEquipWnd() override;

    void SetShow(int show) override;
    void Move(int x, int y) override;
    bool IsUpdateNeed() override;
    msgresult_t SendMsg(UIWindow* sender, int msg, msgparam_t wparam, msgparam_t lparam, msgparam_t extra) override;
    void OnCreate(int x, int y) override;
    void OnDestroy() override;
    void OnDraw() override;
    void OnLBtnDown(int x, int y) override;
    void OnLBtnUp(int x, int y) override;
    void OnRBtnDown(int x, int y) override;
    void OnMouseMove(int x, int y) override;
    void OnMouseHover(int x, int y) override;
    void OnLBtnDblClk(int x, int y) override;
    void DragAndDrop(int x, int y, const DRAG_INFO* const info) override;
    void StoreInfo() override;
    bool IsMiniMode() const;
    bool IsCompactMode() const { return m_compactMode; }
    unsigned long long RefreshLayout();
    bool GetDisplayDataForQt(DisplayData* outData) const;
    bool GetHoveredItemForQt(shopui::ItemHoverInfo* outData) const;
    int GetQtSystemButtonCount() const;
    bool GetQtSystemButtonDisplayForQt(int index, QtButtonDisplay* outData) const;
    bool BuildQtPreviewImage(QImage* outImage) const;
    static bool BuildQtPreviewImage(QImage* outImage, const equipmentLayout::Appearance& look,
                                    int direction = 0, bool headOnly = false);
    static std::vector<const ITEM_INFO*> AssignSlots(const std::vector<const ITEM_INFO*>& equipped);

private:
    void EnsureCreated();
    void LayoutChildren();
    void LoadAssets();
    void ReleaseAssets();
    void SetMiniMode(bool miniMode);
    void UpdateHoveredSlot(int globalX, int globalY);
    std::vector<const ITEM_INFO*> BuildSlotAssignments() const;
    const shopui::BitmapPixels* GetItemIcon(const ITEM_INFO& item);
    unsigned long long BuildVisualStateToken() const;

    bool m_controlsCreated;
    bool m_visibilityPressed = false;
    int m_fullHeight;
    std::array<UIBitmapButton*, 3> m_systemButtons;
    shopui::BitmapPixels m_backgroundLeft;
    shopui::BitmapPixels m_backgroundMid;
    shopui::BitmapPixels m_backgroundRight;
    shopui::BitmapPixels m_backgroundFull;
    shopui::BitmapPixels m_titleBarLeft;
    shopui::BitmapPixels m_titleBarMid;
    shopui::BitmapPixels m_titleBarRight;
    mutable std::vector<shopui::SlotText> m_slotText;
    std::array<std::string, 11> m_measuredNames{};
    std::array<int, 11> m_measuredHeights{};
    std::unordered_map<unsigned int, shopui::BitmapPixels> m_iconCache;
    int m_hoveredSlot;
    bool m_dragArmed;
    POINT m_dragStartPoint;
    unsigned int m_dragItemId;
    unsigned int m_dragItemIndex;
    int m_dragItemEquipLocation;
    unsigned long long m_lastVisualStateToken;
    bool m_hasVisualStateToken;
    equipmentLayout::Layout m_layout = equipmentLayout::Build();
    unsigned long long m_layoutStateToken = 0;
    bool m_hasLayoutStateToken = false;
    bool m_compactMode = false;
};
