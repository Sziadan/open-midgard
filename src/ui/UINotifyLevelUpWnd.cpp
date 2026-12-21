#include "UINotifyLevelUpWnd.h"

#include "UIStatusWnd.h"
#include "UINewChatWnd.h"
#include "UiScale.h"
#include "UIShopCommon.h"
#include "UIWindowMgr.h"
#include "core/File.h"
#include "main/WinMain.h"
#include "qtui/QtUiRuntime.h"

#include <algorithm>
#include <cctype>
#include <vector>

namespace {

constexpr int kNotifyButtonId = 126;
constexpr int kBadgeInset = 8;

std::string ToLowerAscii(std::string value)
{
    std::transform(value.begin(), value.end(), value.begin(), [](unsigned char ch) {
        return static_cast<char>(std::tolower(ch));
    });
    return value;
}

std::string NormalizeSlash(std::string value)
{
    std::replace(value.begin(), value.end(), '/', '\\');
    return value;
}

void AddUniqueCandidate(std::vector<std::string>& out, const std::string& raw)
{
    if (raw.empty()) {
        return;
    }

    const std::string normalized = NormalizeSlash(raw);
    const std::string lowered = ToLowerAscii(normalized);
    for (const std::string& existing : out) {
        if (ToLowerAscii(existing) == lowered) {
            return;
        }
    }
    out.push_back(normalized);
}

std::vector<std::string> BuildUiAssetCandidates(const char* fileName)
{
    std::vector<std::string> out;
    if (!fileName || !*fileName) {
        return out;
    }

    static const char* kUiKor =
        "texture\\"
        "\xC0\xAF\xC0\xFA\xC0\xCE\xC5\xCD\xC6\xE4\xC0\xCC\xBD\xBA"
        "\\";

    const char* pathPrefixes[] = {
        "",
        "skin\\default\\",
        "skin\\default\\basic_interface\\",
        "texture\\",
        "texture\\interface\\",
        "texture\\interface\\basic_interface\\",
        "data\\",
        "data\\texture\\",
        "data\\texture\\interface\\",
        "data\\texture\\interface\\basic_interface\\",
        kUiKor,
        "texture\\\xC0\xAF\xC0\xFA\xC0\xCE\xC5\xCD\xC6\xE4\xC0\xCC\xBD\xBA\\basic_interface\\",
        "data\\texture\\\xC0\xAF\xC0\xFA\xC0\xCE\xC5\xCD\xC6\xE4\xC0\xCC\xBD\xBA\\basic_interface\\",
        nullptr
    };

    std::string base = NormalizeSlash(fileName);
    AddUniqueCandidate(out, base);

    std::string filenameOnly = base;
    const size_t slashPos = filenameOnly.find_last_of('\\');
    if (slashPos != std::string::npos && slashPos + 1 < filenameOnly.size()) {
        filenameOnly = filenameOnly.substr(slashPos + 1);
    }

    for (int index = 0; pathPrefixes[index]; ++index) {
        AddUniqueCandidate(out, std::string(pathPrefixes[index]) + filenameOnly);
    }

    return out;
}

std::string ResolveUiAssetPath(const char* fileName)
{
    for (const std::string& candidate : BuildUiAssetCandidates(fileName)) {
        if (g_fileMgr.IsDataExist(candidate.c_str())) {
            return candidate;
        }
    }
    return NormalizeSlash(fileName ? fileName : "");
}


}

UINotifyLevelUpWnd::UINotifyLevelUpWnd()
    : m_controlsCreated(false)
    , m_button(nullptr)
{
    Create(1, 1);
    Move(0, 0);
}

UINotifyLevelUpWnd::~UINotifyLevelUpWnd()
{
    if (m_button && m_button->m_parent != this) {
        delete m_button;
        m_button = nullptr;
    }
}

namespace {
void LayoutNotifyButton(UIBitmapButton* button, int x, int y)
{
    if (!button) {
        return;
    }
    button->Move(x, y);
}
}

void UINotifyLevelUpWnd::SetShow(int show)
{
    UIWindow::SetShow(show);
    if (show != 0) {
        EnsureCreated();
        UpdateAnchor();
    }
}

bool UINotifyLevelUpWnd::IsUpdateNeed()
{
    return m_show != 0 && m_isDirty != 0;
}

void UINotifyLevelUpWnd::OnCreate(int x, int y)
{
    (void)x;
    (void)y;
    if (m_controlsCreated) {
        return;
    }

    m_controlsCreated = true;

    if (IsQtUiRuntimeEnabled()) {
        Resize(106, 42);
        UpdateAnchor();
        return;
    }

    m_button = new UIBitmapButton();
    const std::string offPath = ResolveUiAssetPath("lv_up_off.bmp");
    const std::string onPath = ResolveUiAssetPath("LV_UP_ON.BMP");
    m_button->SetBitmapName(offPath.c_str(), 0);
    m_button->SetBitmapName(offPath.c_str(), 1);
    m_button->SetBitmapName(onPath.c_str(), 2);
    m_button->Create((std::max)(1, m_button->m_bitmapWidth), (std::max)(1, m_button->m_bitmapHeight));
    m_button->m_id = kNotifyButtonId;
    if (!IsQtUiRuntimeEnabled()) {
        AddChild(m_button);
    }

    Resize((std::max)(1, m_button->m_w), (std::max)(1, m_button->m_h));
    UpdateAnchor();
}

void UINotifyLevelUpWnd::OnProcess()
{
    if (m_show == 0) {
        return;
    }

    EnsureCreated();
    UpdateAnchor();
}

void UINotifyLevelUpWnd::OnDraw()
{
    if (m_show == 0 || IsQtUiRuntimeEnabled()) {
        return;
    }

    DrawChildren();
}

bool UINotifyLevelUpWnd::HandleQtMouseDown(int x, int y) const
{
    return m_show != 0
        && x >= m_x
        && y >= m_y
        && x < m_x + m_w
        && y < m_y + m_h;
}

bool UINotifyLevelUpWnd::HandleQtMouseUp(int x, int y)
{
    if (!HandleQtMouseDown(x, y)) {
        return false;
    }

    SendMsg(this, 6, kNotifyButtonId, 0, 0);
    return true;
}

bool UINotifyLevelUpWnd::IsJobLevelNotice() const
{
    return GetTargetWindowId() == UIWindowMgr::WID_NOTIFYJOBLEVELUPWND;
}

msgresult_t UINotifyLevelUpWnd::SendMsg(UIWindow* sender, int msg, msgparam_t wparam, msgparam_t lparam, msgparam_t extra)
{
    if (msg != 6 || wparam != kNotifyButtonId) {
        return UIFrameWnd::SendMsg(sender, msg, wparam, lparam, extra);
    }

    const bool job = IsJobLevelNotice();
    // Opening the target consumes this badge. Only use the target from here.
    auto* target = g_windowMgr.MakeWindow(job ? UIWindowMgr::WID_SKILLLISTWND : UIWindowMgr::WID_STATUSWND);
    if (!target) return 0;
    if (!job && static_cast<UIStatusWnd*>(target)->IsMiniMode()) {
        target->SendMsg(nullptr, 6, 136, 0, 0);
    }
    g_windowMgr.RaiseWindow(target);
    return 0;
}

int UINotifyLevelUpWnd::GetTargetWindowId() const
{
    return UIWindowMgr::WID_NOTIFYLEVELUPWND;
}

void UINotifyLevelUpWnd::EnsureCreated()
{
    if (!m_controlsCreated) {
        OnCreate(0, 0);
    }
}

void UINotifyLevelUpWnd::UpdateAnchor()
{
    const bool qt = IsQtUiRuntimeEnabled();
    RECT clientRect{0, 0, WINDOW_WIDTH, WINDOW_HEIGHT};
    if (g_hMainWnd) GetClientRect(g_hMainWnd, &clientRect);
    const int width = qt ? UiScaleRawToLogicalCoordinate(clientRect.right) : clientRect.right;
    const int height = qt ? UiScaleRawToLogicalCoordinate(clientRect.bottom) : clientRect.bottom;
    const int inset = qt ? kBadgeInset : 0;
    int x = IsJobLevelNotice() ? inset : width - m_w - inset;
    int y = height - m_h - inset;
    // Keep the bottom corner accessible without obscuring the chat input.
    const auto* chat = g_windowMgr.m_chatWnd;
    if (qt && chat && chat->m_show && x < chat->m_x + chat->m_w && x + m_w > chat->m_x
        && y < chat->m_y + chat->m_h && y + m_h > chat->m_y && chat->m_y >= m_h + inset) {
        y = chat->m_y - m_h - inset;
    }

    x = (std::max)(0, x);
    y = (std::max)(0, y);
    if (m_x != x || m_y != y) {
        UIWindow::Move(x, y);
    }
    LayoutNotifyButton(m_button, m_x, m_y);
}

UINotifyJobLevelUpWnd::UINotifyJobLevelUpWnd() = default;

UINotifyJobLevelUpWnd::~UINotifyJobLevelUpWnd() = default;

int UINotifyJobLevelUpWnd::GetTargetWindowId() const
{
    return UIWindowMgr::WID_NOTIFYJOBLEVELUPWND;
}
