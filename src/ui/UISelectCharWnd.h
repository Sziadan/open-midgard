#pragma once

#include "UIFrameWnd.h"
#include "UIShopCommon.h"
#include "render/DC.h"

#include <array>
#include <mutex>
#include <string>
#include "platform/WindowsCompat.h"

class UIBitmapButton;
class QImage;

class UISelectCharWnd : public UIFrameWnd {
public:
    bool UsesHandCursor(int x, int y) const override;
    struct VisibleSlotDisplay {
        bool occupied = false;
        bool deletionQueued = false;
        bool selected = false;
        int slotNumber = -1;
        int x = 0;
        int y = 0;
        int width = 0;
        int height = 0;
        std::string name;
        std::string job;
        int level = 0;
    };

    struct SelectedCharacterDisplay {
        bool valid = false;
        std::string name;
        std::string job;
        int level = 0;
        unsigned int exp = 0;
        int hp = 0;
        int sp = 0;
        int str = 0;
        int agi = 0;
        int vit = 0;
        int intStat = 0;
        int dex = 0;
        int luk = 0;
    };

    struct QtButtonDisplay {
        int id = 0;
        int x = 0;
        int y = 0;
        int width = 0;
        int height = 0;
        std::string label;
        bool visible = true;
    };

    struct QtDetailFieldDisplay {
        int x = 0;
        int y = 0;
        int width = 0;
        int height = 0;
        std::string text;
    };

    UISelectCharWnd();
    ~UISelectCharWnd() override;

    struct PreviewState {
        bool valid = false;
        int ownerX = 0;
        int ownerY = 0;
        int x = 0;
        int y = 0;
        int baseAction = 0;
        int curAction = 0;
        int curMotion = 0;
        int bodyPalette = 0;
        int headPalette = 0;
        int accessoryBottom = 0;
        int accessoryMid = 0;
        int accessoryTop = 0;
        std::string actName[5];
        std::string sprName[5];
        std::string imfName;
        std::string bodyPaletteName;
        std::string headPaletteName;
    };

    void OnCreate(int cx, int cy) override;
    void OnDraw() override;
    void OnProcess() override;
    void OnLBtnUp(int x, int y) override;
    msgresult_t SendMsg(UIWindow* sender, int msg, msgparam_t wparam, msgparam_t lparam, msgparam_t extra) override;
    void OnKeyDown(int virtualKey) override;
    void EnsureQtLayout();
    bool GetQtBackgroundBitmap(const unsigned int** pixels, int* width, int* height);
    bool GetQtSelectedSlotBitmap(const unsigned int** pixels, int* width, int* height);
#if RO_ENABLE_QT6_UI
    void DrawQtPreviews(QImage* image);
#endif
    bool HandleQtMouseDown(int x, int y);
    bool HandleQtDoubleClick(int x, int y);
    bool HandleQtMouseUp(int x, int y);
    int GetSelectedSlotNumber() const { return m_selectedSlot; }
    void SetInitialSelection(int slotNumber);
    int GetCurrentPage() const { return m_page; }
    int GetCurrentPageCount() const;
    int GetCharacterCount() const;
    bool GetVisibleSlotDisplay(int visibleIndex, VisibleSlotDisplay* out) const;
    bool GetSelectedCharacterDisplay(SelectedCharacterDisplay* out) const;
    int GetQtActionButtonCount() const;
    bool GetQtActionButtonDisplayForQt(int index, QtButtonDisplay* out) const;
    int GetQtPageButtonCount() const;
    bool GetQtPageButtonDisplayForQt(int index, QtButtonDisplay* out) const;
    bool GetQtPageButtonBitmap(int index, const unsigned int** pixels, int* width, int* height) const;
    int GetQtSelectedDetailFieldCount() const;
    bool GetQtSelectedDetailFieldDisplayForQt(int index, QtDetailFieldDisplay* out) const;

private:
    const char* GetScheduledDeletionText(u32 gid) const;
    bool m_hasInitialSelection = false;
    CHARACTER_INFO* GetCharacters() const;
    int GetPageCount() const;
    int GetSlotCount() const;
    int FindCharacterIndexForSlot(int slotNumber) const;
    int GetVisibleSlotStart() const;
    void ClampSelection();
    void SaveSelectionToSettings() const;
    void LoadSelectionFromSettings();
    void MoveSelection(int delta);
    void ChangePage(int delta);
    void SetSelectedSlot(int slotNumber);
    void ActivateSelectedSlot();
    void ActivateCreate();
    void ActivateDelete();
    void BeginSlotMove();
    void ConfirmSlotMove();
    u32 m_moveSourceGid = 0;
    int m_moveSourceSlot = -1;
    void EnsureResourceCache();
    void EnsureButtons();
    void UpdateActionButtons();
    void ClearAssets();
    void ReleaseComposeSurface();
    bool EnsureComposeSurface(int width, int height);
    void RebuildVisiblePreviews();
    void BuildPreviewForSlot(int visibleIndex, const CHARACTER_INFO& info);
    void DrawPreview(HDC hdc, const PreviewState& preview) const;
    int HitSlot(int x, int y) const;
    bool HitPrevPageButton(int x, int y) const;
    bool HitNextPageButton(int x, int y) const;

    bool m_controlsCreated;
    bool m_assetsProbed;
    shopui::BitmapPixels m_backgroundBmp;
    std::string m_backgroundPath;
    shopui::BitmapPixels m_slotBmp;
    shopui::BitmapPixels m_slotSelectedBmp;
    shopui::BitmapPixels m_pagePrevBmp;
    shopui::BitmapPixels m_pageNextBmp;
    ArgbDibSurface m_composeSurface;
    UIBitmapButton* m_okButton;
    UIBitmapButton* m_cancelButton;
    UIBitmapButton* m_makeButton;
    UIBitmapButton* m_deleteButton;
    UIBitmapButton* m_chargeButton;
    int m_selectedSlot;
    int m_page;
    std::array<PreviewState, 3> m_visiblePreviews;
    mutable std::mutex m_previewMutex;
    DWORD m_lastAnimTick;
    int m_animAction;
};
