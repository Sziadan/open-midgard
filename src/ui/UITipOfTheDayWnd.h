#pragma once
#include "UIFriendOptionWnd.h"
#include "core/ChatScrollBar.h"

struct TipTextSpan {
    std::string text;
    u32 color = 0;
    int blankAdvance = 0;
    int codePage = 0;

    const char* FontFamily() const { return codePage == 874 ? "Tahoma" : "Segoe UI"; }
};
using TipTextRow=std::vector<TipTextSpan>;

struct TipFramePiece {
    RECT bounds;
    const shopui::BitmapPixels* bitmap = nullptr;
    const std::string* uri = nullptr;
};

class UITipTextViewer : public UIWindow {
public:
    UITipTextViewer();
    void SetLines(const std::string& heading, const std::vector<std::string>& lines, int codePage = 0);
    const std::vector<std::string>& GetItems() const {return m_items;}
    const std::vector<TipTextRow>& GetRows() const {return m_rows;}
    int GetOffset() const {return m_offset;}
    ro::chat::ScrollBar GetScrollBar() const;
    void CancelPointerCapture();
    void OnDraw() override;
    void OnLBtnDown(int x,int y) override;
    void OnLBtnUp(int,int) override {m_scrollPressed=false;}
    void OnMouseMove(int x,int y) override;
    void OnWheel(int delta) override;
    msgresult_t SendMsg(UIWindow*,int,msgparam_t,msgparam_t,msgparam_t) override;
private:
    int Scroll(int delta);
    std::vector<std::string> m_items;
    std::vector<TipTextRow> m_rows;
    int m_offset=0;
    bool m_scrollPressed=false;
    ro::chat::ScrollDrag m_drag;
};

class UITipOfTheDayWnd : public UIFrameWnd {
public:
    UITipOfTheDayWnd();
    void RefreshSkin(const std::string& skin);
    UITipTextViewer* GetViewer() const {return m_viewer;}
    UIFriendOptionCheckBox* GetStartupCheckBox() const {return m_startup;}
    const std::array<UIFriendOptionButton*,3>& GetButtons() const {return m_buttons;}
    const std::string& GetTitle() const { return m_title; }
    u32 GetFrameColor() const { return m_frameColor; }
    bool HasFrameArtwork() const;
    std::vector<TipFramePiece> GetFramePieces() const;
    int GetTipIndex() const {return m_index;}
    void OnLBtnDown(int x,int y) override;
    void OnKeyDown(int key) override;
    bool CanReceiveKeyInput() const override {return true;}
    void Move(int x,int y) override;
    void CancelPointerCapture();
    void OnDraw() override;
    msgresult_t SendMsg(UIWindow*,int,msgparam_t,msgparam_t,msgparam_t) override;
private:
    void ShowCurrentTip();
    void RefreshFrameSkin(const std::string& skin);
    UITipTextViewer* m_viewer;
    UIFriendOptionCheckBox* m_startup;
    std::array<UIFriendOptionButton*,3> m_buttons{};
    std::array<shopui::BitmapPixels, 9> m_frame;
    std::array<std::string, 9> m_frameUris;
    std::string m_title;
    u32 m_frameColor = 0xe8e8e8;
    int m_index=0;
};
