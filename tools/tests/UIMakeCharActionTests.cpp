#include "../../src/ui/MakeCharLayout.h"
#include <cassert>
#include <cstdint>
#include <string>
#include <vector>

using msgparam_t = std::intptr_t;
using msgresult_t = std::intptr_t;
struct RECT { int left{}, top{}, right{}, bottom{}; };
void* g_hMainWnd = reinterpret_cast<void*>(1);
bool GetClientRect(void*, RECT* rect) { *rect = {}; return true; }
struct UIWindow {};
struct UIEditCtrl {
    bool m_hasFocus = false;
    void Invalidate() {}
    const char* GetText() const { return "RuneA"; }
};
struct CLoginMode {
    enum {
        LoginMsg_SetMakingCharName = 10015,
        LoginMsg_SetCharParam = 10017,
        LoginMsg_CreateCharacter = 10037,
        LoginMsg_ReturnToCharSelect = 10038,
    };
};
struct ModeMgr {
    struct Call { int id; msgparam_t value; std::vector<int> fields; std::string text; };
    std::vector<Call> calls;
    msgresult_t SendMsg(int id, msgparam_t value, msgparam_t, msgparam_t) {
        Call call{id, value, {}, {}};
        if (id == CLoginMode::LoginMsg_SetCharParam) {
            const int* const data = reinterpret_cast<const int*>(value);
            call.fields.assign(data, data + 8);
        } else if (id == CLoginMode::LoginMsg_SetMakingCharName) {
            call.text = reinterpret_cast<const char*>(value);
        }
        calls.push_back(std::move(call));
        return 1;
    }
} g_modeMgr;
struct UIWindowMgr { void* m_editWindow = nullptr; } g_windowMgr;
void PlayUiButtonSound() {}

constexpr int kMakeCharNameLeft = 62;
constexpr int kMakeCharNameTop = 244;
constexpr int kMakeCharNameWidth = 100;
constexpr int kMakeCharNameHeight = 18;
struct UIMakeCharWnd {
    struct QtButtonDisplay { int id = 0; int x = 0; int y = 0; int width = 0; int height = 0; bool pressed = false; const char* label = nullptr; };
    int m_x = 100;
    int m_y = 20;
    int m_w = 576;
    int m_h = 342;
    int m_show = 1;
    int m_pressedQtButtonIndex = -1;
    int m_stats[6]{1, 2, 3, 4, 5, 6};
    int m_hairColor = 18;
    int m_hairIdx = 42;
    UIEditCtrl edit;
    UIEditCtrl* m_nameEditCtrl = &edit;

    void OnCreate(int, int) {}
    void Invalidate() {}
    void RebuildPreview() {}
    int GetQtButtonCount() const { return makeCharLayout::buttonCount; }
    bool HandleQtMouseDown(int, int);
    bool HandleQtMouseUp(int, int);
    bool GetQtButtonDisplayForQt(int, QtButtonDisplay*) const;
    bool HitQtButton(int, int, int*) const;
    void SetQtPressedButtonIndex(int);
    msgresult_t SendMsg(UIWindow*, int, msgparam_t, msgparam_t, msgparam_t);
};

#include "UIMakeCharActionBodies.inc"

int main()
{
    UIMakeCharWnd window;
    const auto& ok = makeCharLayout::buttons[9];
    const int okX = window.m_x + ok.x + ok.width / 2;
    const int okY = window.m_y + ok.y + ok.height / 2;
    assert(window.HandleQtMouseDown(okX, okY));
    assert(window.HandleQtMouseUp(okX, okY));
    assert(g_modeMgr.calls.size() == 3);
    assert(g_modeMgr.calls[0].id == CLoginMode::LoginMsg_SetCharParam);
    assert(g_modeMgr.calls[0].fields == std::vector<int>({1, 2, 3, 4, 5, 6, 18, 42}));
    assert(g_modeMgr.calls[1].id == CLoginMode::LoginMsg_SetMakingCharName);
    assert(g_modeMgr.calls[1].text == "RuneA");
    assert(g_modeMgr.calls[2].id == CLoginMode::LoginMsg_CreateCharacter);

    g_modeMgr = {};
    const auto& cancel = makeCharLayout::buttons[10];
    const int cancelX = window.m_x + cancel.x + cancel.width / 2;
    const int cancelY = window.m_y + cancel.y + cancel.height / 2;
    assert(window.HandleQtMouseDown(cancelX, cancelY));
    assert(window.HandleQtMouseUp(cancelX, cancelY));
    assert(g_modeMgr.calls.size() == 1);
    assert(g_modeMgr.calls[0].id == CLoginMode::LoginMsg_ReturnToCharSelect);

    g_modeMgr = {};
    assert(window.HandleQtMouseDown(okX, okY));
    assert(window.HandleQtMouseUp(window.m_x + 300, window.m_y + 300));
    assert(g_modeMgr.calls.empty());

    const auto click = [&](int id) {
        for (const auto& b : makeCharLayout::buttons) {
            if (b.id != id) continue;
            const int x = window.m_x + b.x + b.width / 2;
            const int y = window.m_y + b.y + b.height / 2;
            assert(window.HandleQtMouseDown(x, y));
            assert(window.HandleQtMouseUp(x, y));
            return;
        }
        assert(false);
    };
    constexpr int opposite[] = {3, 5, 4, 0, 2, 1};
    for (int i = 0; i < 6; ++i) {
        for (int& value : window.m_stats) value = 5;
        for (int step = 1; step <= 5; ++step) {
            click(139 + i);
            const int delta = step < 5 ? step : 4;
            for (int j = 0; j < 6; ++j)
                assert(window.m_stats[j] == (j == i ? 5 + delta : j == opposite[i] ? 5 - delta : 5));
        }
    }
    window.m_hairIdx = 1;
    window.m_hairColor = 8;
    click(161); assert(window.m_hairIdx == 25);
    click(160); assert(window.m_hairIdx == 1);
    click(213); assert(window.m_hairColor == 0);
    assert(g_modeMgr.calls.empty());
}
