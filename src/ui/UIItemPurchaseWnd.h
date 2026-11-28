#pragma once

#include "UIFrameWnd.h"

class UIItemPurchaseWnd : public UIFrameWnd {
public:
    struct FooterLayout {
        int listBottomMargin;
        int totalTop;
        int balanceTop;
    };

    UIItemPurchaseWnd();
    ~UIItemPurchaseWnd() override;

    void SetShow(int show) override;
    bool IsUpdateNeed() override;
    void StoreInfo() override;
    void OnDraw() override;
    void DrawNativeToHdc(HDC hdc);
    void OnLBtnDown(int x, int y) override;
    void OnRBtnDown(int x, int y) override;
    void OnLBtnDblClk(int x, int y) override;
    void OnLBtnUp(int x, int y) override;
    void OnMouseMove(int x, int y) override;
    void DragAndDrop(int x, int y, const DRAG_INFO* const info) override;
    void OnWheel(int delta) override;
    void HandleKeyDown(int virtualKey);
    int GetViewOffset() const;
    int GetHoverRow() const;
    int GetVisibleRowCountForQt() const;
    int GetHoverButton() const;
    int GetPressedButton() const;
    bool GetButtonRectForQt(int buttonId, RECT* outRect) const;
    FooterLayout GetFooterLayout() const;

private:
    enum ButtonId {
        ButtonNone = -1,
        ButtonAdd = 0,
        ButtonRemove = 1,
        ButtonConfirm = 2,
        ButtonCancel = 3,
    };

    RECT GetListRect() const;
    int GetVisibleRowCount() const;
    int GetMaxViewOffset() const;
    int HitTestDealRow(int x, int y) const;
    RECT GetButtonRect(ButtonId buttonId) const;
    ButtonId HitTestButton(int x, int y) const;
    void ActivateButton(ButtonId buttonId);
    unsigned long long BuildDisplayStateToken() const;

    void ArmRowDrag(int rowIndex, int x, int y);
    void UpdateRowDrag(int x, int y);

    int m_viewOffset;
    int m_hoverRow;
    bool m_dragArmed;
    int m_dragStartX;
    int m_dragStartY;
    int m_dragRow;
    ButtonId m_hoverButton;
    ButtonId m_pressedButton;
    unsigned long long m_lastDrawStateToken;
    bool m_hasDrawStateToken;
};
