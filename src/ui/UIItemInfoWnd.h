#pragma once

#include "item/Item.h"
#include "UIFrameWnd.h"
#include "UIShopCommon.h"
#include "ItemInfoSource.h"
#include "core/PetState.h"

#include <array>
#include <optional>
#include <string>
#include <vector>

class UIItemInfoWnd : public UIFrameWnd {
public:
    struct DisplayButton {
        int x = 0;
        int y = 0;
        int width = 0;
        int height = 0;
        bool hovered = false;
        bool pressed = false;
        bool enabled = true;
        bool visible = true;
        std::string label;
    };

    struct DisplaySlot {
        int x = 0;
        int y = 0;
        int width = 0;
        int height = 0;
        bool available = false;
        bool occupied = false;
        bool hovered = false;
        unsigned int itemId = 0;
        std::string tooltip;
    };

    struct DisplayData {
        std::string title;
        unsigned int itemId = 0;
        bool identified = false;
        std::string name;
        bool previewUsesCollection = false;
        std::vector<std::string> detailLines;
        std::string description;
        RECT previewRect{};
        RECT nameRect{};
        RECT descriptionRect{};
        unsigned int descriptionGeneration = 0;
        std::string slotTooltip;
        RECT slotTooltipAnchor{};
        DisplayButton closeButton;
        DisplayButton graphicsButton;
        std::vector<DisplaySlot> slotEntries;
    };

    explicit UIItemInfoWnd(ItemDetailKind kind = ItemDetailKind::Main);
    ~UIItemInfoWnd() override = default;

    void OnDraw() override;
    void OnProcess() override;
    void DrawNativeToHdc(HDC hdc);
    void DrawHoverOverlay(HDC hdc) const;
    void OnLBtnDown(int x, int y) override;
    void OnLBtnUp(int x, int y) override;
    void OnRBtnDown(int x, int y) override;
    void OnMouseMove(int x, int y) override;
    void OnMouseHover(int x, int y) override;
    void Move(int x, int y) override;
    void StoreInfo() override;
    void SetItemInfo(const ITEM_INFO& item, int preferredX, int preferredY, ItemInfoSource source = ItemInfoSource::Snapshot);
    // Source factory12/message29 reuses the ordinary detail owner and item.
    void SetPetSummary(const ro::pet::Status& wireStatus);
    bool HasPetSummary() const { return m_petSummaryLevel != -1; }
    bool HasContent() const { return m_hasItem || HasPetSummary(); }
    bool RefreshBoundItem();
    void OnBoundOwnerItemsChanged(ItemInfoSource source);
    void OnBoundOwnerReset(ItemInfoSource source);
    void OnInventoryRefineResult(unsigned int itemIndex, bool refreshExpected);
    void OnInventoryRefineRemoval(unsigned int itemIndex);
    void OnInventoryItemReceived(unsigned int itemIndex);
    bool MatchesSelection(const ITEM_INFO& item) const;
    bool GetDisplayDataForQt(DisplayData* outData) const;
    bool HasItem() const;
    ItemDetailKind GetKind() const { return m_kind; }
    void ScrollDescriptionWheel(int delta);
    int GetNativeDescriptionScrollOffset() const { return m_descriptionScrollOffset; }

private:
    RECT GetCloseButtonRect() const;
    RECT GetGraphicsButtonRect() const;
    RECT GetPreviewRect() const;
    RECT GetNameRect() const;
    RECT GetDescriptionRect() const;
    RECT GetSlotRect(int slotIndex) const;
    RECT GetSlotTooltipAnchor(int slotIndex) const;
    void UpdateInteraction(int x, int y);
    void RefreshPreviewAndSlots();
    int GetDesiredWindowHeight() const;
    bool HasSlotRow() const;
    void ResetDescriptionScroll();
    std::string BuildViewerText() const;
    bool HasViewButton() const;
    int GetDeclaredSlotCount() const;
    bool ShouldShowSlots() const;
    int GetCardSlotAtPoint(int x, int y) const;
    std::string BuildTitle() const;
    std::string BuildDisplayName() const;
    std::vector<std::string> BuildDetailLines() const;
    std::string BuildDescriptionText() const;
    std::string BuildPetSummaryText() const;

    ItemDetailKind m_kind;
    ITEM_INFO m_item;
    mutable std::string m_rawDescription, m_normalizedDescription;
    ItemInfoSource m_source = ItemInfoSource::Snapshot;
    struct InventoryRefineRefresh {
        u32 startedAt;
        bool awaitingItem = false;
    };
    std::optional<InventoryRefineRefresh> m_refineRefresh;
    bool m_hasItem;
    std::int16_t m_petSummaryLevel = -1;
    std::int16_t m_petSummaryFullness = -1;
    std::int16_t m_petSummaryRelationship = -1;
    std::uint16_t m_petSummaryAccessory = 0xffff;
    std::uint8_t m_petSummaryModified = 0;
    std::string m_petSummaryName;
    bool m_closeHovered;
    bool m_closePressed;
    bool m_graphicsHovered;
    bool m_graphicsPressed;
    UIWindow* m_descriptionInput = nullptr;
    int m_descriptionScrollOffset = 0;
    int m_descriptionWheelRemainder = 0;
    unsigned int m_descriptionGeneration = 0;
    bool m_previewUsesCollection;
    int m_hoveredSlotIndex;
    shopui::BitmapPixels m_previewBitmap;
    std::array<unsigned int, 4> m_slotItemIds;
    std::array<shopui::BitmapPixels, 4> m_slotBitmaps;
};
