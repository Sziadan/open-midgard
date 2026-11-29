#pragma once

#include "UIFrameWnd.h"
#include <array>
#include "UIShopCommon.h"

#include <string>
#include <unordered_map>
#include <vector>

// Selection dialog for skills that wait on a player choice after the cast.
// Warp Portal and Teleport level 2 list map names from ZC_WARPLIST (0x011C).
// Create Arrow lists material items from ZC_MAKINGARROW_LIST (0x01AD).
// Auto Spell lists selectable skills from ZC_AUTOSPELLLIST (0x01CD).
class UISkillSelectWnd : public UIFrameWnd {
public:
    struct DisplayButton {
        int x = 0;
        int y = 0;
        int width = 0;
        int height = 0;
        bool hovered = false;
        bool pressed = false;
        bool enabled = true;
        std::string label;
    };

    struct DisplayScrollBar {
        bool visible = false;
        int trackX = 0;
        int trackY = 0;
        int trackWidth = 0;
        int trackHeight = 0;
        int thumbX = 0;
        int thumbY = 0;
        int thumbWidth = 0;
        int thumbHeight = 0;
    };

    struct DisplayRow {
        unsigned int itemId = 0;
        bool identified = true;
        bool showIcon = false;
        int x = 0;
        int y = 0;
        int width = 0;
        int height = 0;
        bool hovered = false;
        bool selected = false;
        int count = 0;
        std::string label;
    };

    struct DisplayData {
        std::string title;
        std::string emptyText;
        std::string recipeDescription;
        int recipeHeight = 0;
        bool productionConfirmation = false;
        std::vector<DisplayRow> materialSlots;
        DisplayButton closeButton;
        DisplayButton okButton;
        DisplayButton cancelButton;
        DisplayScrollBar scrollBar;
        std::vector<DisplayRow> rows;
    };

    UISkillSelectWnd();
    ~UISkillSelectWnd() override = default;

    void OnDraw() override;
    void OnLBtnDblClk(int x, int y) override;
    void OnLBtnDown(int x, int y) override;
    void OnLBtnUp(int x, int y) override;
    void OnMouseMove(int x, int y) override;
    void OnMouseHover(int x, int y) override;
    void OnWheel(int delta) override;
    void DragAndDrop(int x, int y, const DRAG_INFO* const dragInfo) override;
    void FinishMaterialDrag(int x, int y, unsigned int slot);
    void CancelMaterialDrag();
    void StoreInfo() override;
    bool HandleKeyDown(int virtualKey);
    msgresult_t SendMsg(UIWindow* sender, int msg, msgparam_t wparam, msgparam_t lparam, msgparam_t extra) override;

    void SetWarpDestinations(unsigned short skillId, const std::vector<std::string>& mapNames);
    void SetMakingArrowItems(const std::vector<unsigned int>& itemIds);
    void SetProductionItems(const std::vector<unsigned int>& itemIds, std::string title);
    void SetCookingItems(u16 makeType, const std::vector<unsigned int>& itemIds, std::string title);
    bool IsProductionSelection() const { return m_kind == Kind::Production || m_kind == Kind::ProductionMaterials; }
    bool IsProductionConfirmation() const { return m_kind == Kind::ProductionMaterials; }
    struct WeaponRefineRow {
        u16 inventoryIndex;
        u16 itemId;
        u8 refineLevel;
        std::array<u16, 4> cards;
    };
    void SetWeaponRefineItems(const std::vector<WeaponRefineRow>& items, std::string title);
    void SetRepairItems(const std::vector<std::array<u8, 13>>& rows, std::string title);
    bool IsCraftingSelection() const { return IsProductionSelection() || m_kind == Kind::Cooking || m_kind == Kind::WeaponRefine || m_kind == Kind::Repair; }
    void SetAutoSpellSkills(const std::vector<unsigned int>& skillIds);
    void SetStarPlaceConfirmation(u8 which, std::string prompt);
    bool IsStarPlaceConfirmation(u8 which) const;
    bool IsAutoSpellSelection() const { return m_kind == Kind::AutoSpell; }
    bool IsWarpSelection() const { return m_kind == Kind::Warp; }
    bool SupportsSourceListNavigation() const { return m_kind == Kind::Warp || m_kind == Kind::Production; }
    bool IsMakingArrowSelection() const { return m_kind == Kind::Arrow; }
    bool GetDisplayDataForQt(DisplayData* outData) const;

private:
    enum class Kind {
        None = 0,
        Warp,
        Arrow,
        AutoSpell,
        StarPlace,
        Production,
        ProductionMaterials,
        WeaponRefine,
        Repair,
        Cooking,
    };

    struct Entry {
        std::string label;
        std::string mapName;
        unsigned int itemId = 0;
        int count = 0;
        bool showIcon = false;
    };

    RECT GetCloseButtonRect() const;
    RECT GetListRect() const;
    int GetRecipeHeight() const;
    bool HasProductionMaterialSlots() const;
    RECT GetProductionMaterialRect(size_t slot) const;
    RECT GetRowRect(int visibleRow) const;
    RECT GetScrollTrackRect() const;
    RECT GetScrollThumbRect(int entryCount) const;
    RECT GetOkButtonRect() const;
    RECT GetCancelButtonRect() const;
    int GetMaxViewOffset(int entryCount) const;
    bool IsScrollBarVisible(int entryCount) const;
    void ClampViewOffset(int entryCount);
    void UpdateScrollFromThumbPosition(int globalY, int entryCount);
    void UpdateInteraction(int x, int y);
    int HitTestVisibleRow(int x, int y) const;
    bool HasValidSelection() const;
    void SubmitSelection();
    void CancelSelection();
    void ResetInteraction();
    void OpenProductionConfirmation();
    const shopui::BitmapPixels* GetItemIcon(unsigned int itemId);

    Kind m_kind;
    u16 m_productionItem = 0;
    u16 m_cookingMakeType = 0;
    std::array<u16, 3> m_productionMaterials{};
    std::string m_recipeDescription;
    std::vector<std::array<u8, 13>> m_repairRows;
    std::vector<WeaponRefineRow> m_weaponRefineRows;
    unsigned short m_skillId;
    std::string m_title;
    std::string m_emptyText;
    std::vector<Entry> m_entries;
    bool m_closeHovered;
    bool m_closePressed;
    bool m_okHovered;
    bool m_okPressed;
    bool m_cancelHovered;
    bool m_cancelPressed;
    int m_hoveredIndex;
    int m_selectedIndex;
    int m_viewOffset;
    bool m_isDraggingScrollThumb;
    int m_scrollDragOffsetY;
    std::unordered_map<unsigned int, shopui::BitmapPixels> m_iconCache;
};
