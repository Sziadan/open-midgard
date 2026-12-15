#include "UIQuestWnd.h"
#include "UiMetrics.h"

#include "UIShopCommon.h"
#include "UIWindowMgr.h"
#include "core/SettingsIni.h"
#include "core/Globals.h"
#include "core/SourceTextCodec.h"
#include "gamemode/GameMode.h"
#include "gamemode/Mode.h"
#include "session/Session.h"

#include <algorithm>
#include <ctime>

namespace {
constexpr int kWidth = 540;
constexpr int kHeight = 300;
constexpr int kCollapsedHeight = 17;
constexpr int kTitleHeight = uiMetrics::titleHeight;
constexpr int kListWidth = 205;
constexpr int kFirstRow = 34;
constexpr int kRowHeight = 22;
constexpr int kWidthStep = 32;
constexpr int kMinWidth = 444;
constexpr int kMaxWidth = 636;
constexpr int kMinHeight = 234;
constexpr int kMaxHeight = 388;
constexpr int kResizeGrip = 14;
constexpr int kDetails = 219;
constexpr int kClose = -1;
constexpr int kPrevious = -2;
constexpr int kNext = -3;
constexpr int kActivity = -4;
constexpr int kToggleSize = -5;
constexpr int kFirstTab = -6;
constexpr int kResize = -9;
constexpr int kTabWidth = kListWidth / 3;
constexpr const char* kTabLabels[] = {"Active", "Inactive", "All"};
constexpr char kPlacementSection[] = "QuestWndInfo";

SIZE ExpandedSize(int width, int height, int availableWidth, int availableHeight)
{
    const int maxWidth = std::clamp(availableWidth, kMinWidth, kMaxWidth);
    const int maxHeight = std::clamp(availableHeight, kMinHeight, kMaxHeight);
    return {kMinWidth + (std::clamp(width, kMinWidth, maxWidth) - kMinWidth) / kWidthStep * kWidthStep,
        kMinHeight + (std::clamp(height, kMinHeight, maxHeight) - kMinHeight) / kRowHeight * kRowHeight};
}

std::string QuestText(const std::string& text)
{
    return ro::DecodeSourceText(text, ro::SelectedSourceTextCodePage()).value_or(text);
}

std::string QuestExpiry(u32 seconds, u64 now)
{
    if (!seconds) return {};
    const auto timestamp = static_cast<std::time_t>(seconds);
    const auto* local = std::localtime(&timestamp);
    char buffer[64]{};
    if (!local || !std::strftime(buffer, sizeof(buffer), "%Y-%m-%d %H:%M", local)) return {};
    return std::string(seconds <= now ? "Expired " : "Expires ") + buffer;
}
}

UIQuestWnd::UIQuestWnd(int windowId) : m_expandedHeight(kHeight)
{
    m_id = windowId;
    Create(kWidth, kHeight);
    m_catalog.Load();
}

void UIQuestWnd::RestorePlacement()
{
    m_tab = static_cast<Tab>(std::clamp(LoadSettingsIniInt(kPlacementSection, "Tab", 0), 0, 2));
    const auto viewport = g_windowMgr.GetChatClientRect();
    const auto expanded = ExpandedSize(LoadSettingsIniInt(kPlacementSection, "Width", kWidth),
        LoadSettingsIniInt(kPlacementSection, "ExpandedHeight", kHeight),
        viewport.right - viewport.left, viewport.bottom - viewport.top);
    m_expandedHeight = expanded.cy;
    const bool collapsed = LoadSettingsIniInt(kPlacementSection, "Height", kHeight) == kCollapsedHeight;
    Resize(expanded.cx, collapsed ? kCollapsedHeight : m_expandedHeight);
    const int maxX = (std::max)(0, static_cast<int>(viewport.right) - m_w);
    const int maxY = (std::max)(0, static_cast<int>(viewport.bottom) - m_h);
    const int x = std::clamp(LoadSettingsIniInt(kPlacementSection, "X", 0), 0, maxX);
    const int y = std::clamp(LoadSettingsIniInt(kPlacementSection, "Y", 120), 0, maxY);
    g_windowMgr.PlaceRestoredFrame(*this, x, y);
}

void UIQuestWnd::StoreInfo()
{
    SaveSettingsIniIntValues(kPlacementSection,
        {{"X", m_x}, {"Y", m_y}, {"Width", m_w}, {"Height", m_h}, {"ExpandedHeight", m_expandedHeight},
            {"Tab", static_cast<int>(m_tab)}});
}

bool UIQuestWnd::IsCollapsed() const
{
    return m_h == kCollapsedHeight;
}

int UIQuestWnd::FooterTop() const
{
    return m_expandedHeight - 32;
}

std::size_t UIQuestWnd::PageSize() const
{
    return (FooterTop() - kFirstRow) / kRowHeight;
}

void UIQuestWnd::FitExpandedFrame()
{
    const auto viewport = g_windowMgr.GetChatClientRect();
    const int maxX = (std::max)(0, static_cast<int>(viewport.right) - m_w);
    const int maxY = (std::max)(0, static_cast<int>(viewport.bottom) - m_h);
    const int x = std::clamp(m_x, 0, maxX);
    const int y = std::clamp(m_y, 0, maxY);
    if (x != m_x || y != m_y) {
        Move(x, y);
        g_windowMgr.EndFrameDrag(this);
    }
}

std::vector<u32> UIQuestWnd::QuestIds() const
{
    std::vector<u32> ids;
    for (const auto& [id, state] : g_session.m_questJournal.states) {
        const auto stateTab = state == ro::quest::State::Active ? Tab::Active : Tab::Inactive;
        if (m_tab == Tab::All || m_tab == stateTab) {
            ids.push_back(id);
        }
    }
    return ids;
}

std::size_t UIQuestWnd::PageOffset(std::size_t size) const
{
    const auto pageSize = PageSize();
    return size ? (std::min)(m_offset, size - 1) / pageSize * pageSize : 0;
}

u32 UIQuestWnd::SelectedId(const std::vector<u32>& ids) const
{
    if (ids.empty()) return 0;
    const auto offset = PageOffset(ids.size());
    const auto first = ids.begin() + offset;
    const auto end = first + (std::min)(PageSize(), ids.size() - offset);
    return std::find(first, end, m_selectedId) != end ? m_selectedId : *first;
}

u32 UIQuestWnd::RowId(const std::vector<u32>& ids, int row) const
{
    const auto index = PageOffset(ids.size()) + row - 1;
    return index < ids.size() ? ids[index] : 0;
}

std::string UIQuestWnd::Title(u32 id) const
{
    const auto* entry = m_catalog.Find(id);
    return entry && !entry->title.empty() ? QuestText(entry->title) : "Quest " + std::to_string(id);
}

UIQuestWnd::Display UIQuestWnd::GetDisplay() const
{
    return GetDisplay(static_cast<u64>(std::time(nullptr)));
}

UIQuestWnd::Display UIQuestWnd::GetDisplay(u64 now) const
{
    const auto& journal = g_session.m_questJournal;
    const auto ids = QuestIds();
    const auto offset = PageOffset(ids.size());
    const u32 selected = SelectedId(ids);
    Display display;
    display.tab = static_cast<int>(m_tab);
    display.footer = FooterTop();
    display.objectivesTop = (std::min)(190, display.footer - 60);
    const auto end = (std::min)(ids.size(), offset + PageSize());
    display.previous = offset > 0;
    display.next = end < ids.size();
    for (std::size_t index = offset; index < end; ++index) {
        const auto id = ids[index];
        display.rows.push_back({id, Title(id), journal.states.at(id) == ro::quest::State::Active, id == selected});
    }
    if (!selected) {
        display.title = "No quests";
        return display;
    }
    display.title = Title(selected);
    display.action = journal.states.at(selected) == ro::quest::State::Active ? "Deactivate" : "Activate";
    if (const auto* entry = m_catalog.Find(selected)) {
        display.description = QuestText(entry->summary);
        if (!entry->objective.empty()) {
            if (!display.description.empty()) display.description += "\n";
            display.description += QuestText(entry->objective);
        }
    }
    if (const auto it = journal.missions.find(selected); it != journal.missions.end()) {
        const auto& mission = it->second;
        display.expiry = QuestExpiry(mission.expiresAt, now);
        for (u16 i = 0; i < mission.objectiveCount; ++i) {
            const auto& objective = mission.objectives[i];
            std::string row = objective.name.empty() ? "Objective " + std::to_string(i + 1) : QuestText(objective.name);
            row += "  " + std::to_string(objective.currentCount);
            if (objective.requiredCount) row += " / " + std::to_string(*objective.requiredCount);
            display.objectives.push_back(std::move(row));
        }
    }
    return display;
}

bool UIQuestWnd::IsUpdateNeed()
{
    return m_show != 0;
}

void UIQuestWnd::OnDraw()
{
    HDC dc = AcquireDrawTarget();
    if (!dc) return;
    const auto fill = [&](RECT bounds, COLORREF color) {
        OffsetRect(&bounds, m_x, m_y);
        shopui::FillRectColor(dc, bounds, color);
    };
    const auto draw = [&](const std::string& text, RECT bounds, UINT flags) {
        OffsetRect(&bounds, m_x, m_y);
        shopui::DrawWindowTextRect(dc, bounds, text, RGB(28, 35, 46), flags | DT_NOPREFIX);
    };
    constexpr UINT single = DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS;
    const int titleHeight = (std::min)(m_h, kTitleHeight);
    fill({0, 0, m_w, m_h}, RGB(255, 255, 255));
    fill({0, 0, m_w, titleHeight}, RGB(222, 230, 241));
    draw("Quest Journal", {8, 0, m_w - 40, titleHeight}, single);
    draw(IsCollapsed() ? "+" : "-", {m_w - 36, 0, m_w - 18, titleHeight}, single | DT_CENTER);
    draw("x", {m_w - 18, 0, m_w, titleHeight}, single | DT_CENTER);
    if (IsCollapsed()) {
        ReleaseDrawTarget(dc);
        return;
    }
    const auto display = GetDisplay();
    fill({0, kTitleHeight, kListWidth, m_h}, RGB(243, 246, 250));
    for (int index = 0; index < 3; ++index) {
        const RECT bounds{index * kTabWidth, kTitleHeight, (index + 1) * kTabWidth, kFirstRow};
        if (display.tab == index) fill(bounds, RGB(215, 230, 245));
        draw(kTabLabels[index], bounds, single | DT_CENTER);
    }
    int y = kFirstRow;
    for (const auto& row : display.rows) {
        if (row.selected) fill({4, y, kListWidth - 4, y + kRowHeight}, RGB(215, 230, 245));
        const std::string text = row.active ? row.title : row.title + " (Inactive)";
        draw(text, {9, y, kListWidth - 8, y + kRowHeight}, single);
        y += kRowHeight;
    }
    const int footerEnd = m_h - 6;
    draw(display.previous ? "Previous" : "", {8, display.footer, 86, footerEnd}, single);
    draw(display.next ? "Next" : "", {110, display.footer, kListWidth - 8, footerEnd}, single);
    draw(display.title, {kDetails, 24, m_w - 8, 47}, single);
    draw(display.expiry, {kDetails, 47, m_w - 8, 67}, single);
    draw(display.description, {kDetails, 72, m_w - 10, display.objectivesTop - 5},
        DT_WORDBREAK | DT_END_ELLIPSIS);
    y = display.objectivesTop;
    for (const auto& objective : display.objectives) {
        draw(objective, {kDetails, y, m_w - 8, y + 20}, single);
        y += 20;
    }
    if (!display.action.empty()) {
        fill({kDetails, display.footer, kDetails + 100, footerEnd}, RGB(222, 230, 241));
        draw(display.action, {kDetails, display.footer, kDetails + 100, footerEnd}, single | DT_CENTER);
    }
    for (int length = 3; length <= 9; length += 3) {
        fill({m_w - length - 3, m_h - 13 + length, m_w - 3, m_h - 12 + length}, RGB(111, 127, 144));
    }
    ReleaseDrawTarget(dc);
}

int UIQuestWnd::Hit(int x, int y) const
{
    x -= m_x;
    y -= m_y;
    if (x < 0 || x >= m_w || y < 0 || y >= m_h) return 0;
    if (y < kTitleHeight && x >= m_w - 36) {
        return x >= m_w - 18 ? kClose : kToggleSize;
    }
    if (IsCollapsed()) return 0;
    if (x >= m_w - kResizeGrip && y >= m_h - kResizeGrip) {
        return kResize;
    }
    if (y >= kTitleHeight && y < kFirstRow && x < 3 * kTabWidth) {
        return kFirstTab - x / kTabWidth;
    }
    if (x < kListWidth && y >= kFirstRow && y < kFirstRow + static_cast<int>(PageSize()) * kRowHeight)
        return (y - kFirstRow) / kRowHeight + 1;
    if (y < FooterTop() || y >= m_h - 6) return 0;
    if (x >= 8 && x < 86) return kPrevious;
    if (x >= 110 && x < kListWidth - 8) return kNext;
    if (x >= kDetails && x < kDetails + 100) return kActivity;
    return 0;
}

void UIQuestWnd::OnLBtnDown(int x, int y)
{
    m_pressed = Hit(x, y);
    m_pressedId = 0;
    if (m_pressed == kResize) {
        m_resizing = true;
        m_resizeStart = {x, y};
        m_resizeSize = {m_w, m_h};
        if (g_hMainWnd) SetCapture(g_hMainWnd);
        return;
    }
    if (m_pressed == kActivity || m_pressed > 0) {
        const auto ids = QuestIds();
        m_pressedId = m_pressed == kActivity ? SelectedId(ids) : RowId(ids, m_pressed);
        if (m_pressed == kActivity && m_pressedId) {
            m_requestedActive = g_session.m_questJournal.states.at(m_pressedId) == ro::quest::State::Inactive;
        }
    }
    if (!m_pressed) UIFrameWnd::OnLBtnDown(x, y);
}

void UIQuestWnd::OnLBtnUp(int x, int y)
{
    if (m_resizing) {
        OnMouseMove(x, y);
        CancelPointerCapture();
        return;
    }
    const int pressed = m_pressed;
    m_pressed = 0;
    UIFrameWnd::OnLBtnUp(x, y);
    if (pressed != Hit(x, y)) return;
    if (pressed == kClose) {
        g_windowMgr.PostQuit(this);
        return;
    }
    if (pressed == kToggleSize) {
        const int previousHeight = m_h;
        Resize(m_w, IsCollapsed() ? m_expandedHeight : kCollapsedHeight);
        g_windowMgr.MoveSnapNeighborsAfterHeightChange(this, previousHeight);
        if (!IsCollapsed()) FitExpandedFrame();
        StoreInfo();
        return;
    }
    if (pressed <= kFirstTab) {
        const auto tab = static_cast<Tab>(kFirstTab - pressed);
        if (tab != m_tab) {
            m_tab = tab;
            m_offset = 0;
            m_selectedId = 0;
            StoreInfo();
        }
        return;
    }
    if (pressed == kPrevious) OnWheel(1);
    if (pressed == kNext) OnWheel(-1);
    if (m_pressedId && (pressed == kActivity || pressed > 0)) {
        const auto ids = QuestIds();
        if (pressed > 0 && m_pressedId == RowId(ids, pressed)) {
            m_selectedId = m_pressedId;
        }
        if (pressed == kActivity && m_pressedId == SelectedId(ids)) {
            g_modeMgr.SendMsg(CGameMode::GameMsg_RequestQuestActive, m_pressedId, m_requestedActive, 0);
        }
    }
}

void UIQuestWnd::OnMouseMove(int x, int y)
{
    if (!m_resizing) {
        UIFrameWnd::OnMouseMove(x, y);
        return;
    }
    const auto viewport = g_windowMgr.GetChatClientRect();
    const int width = m_resizeSize.cx + (x - m_resizeStart.x) / kWidthStep * kWidthStep;
    const int height = m_resizeSize.cy + (y - m_resizeStart.y) / kRowHeight * kRowHeight;
    const auto size = ExpandedSize(width, height, viewport.right - m_x, viewport.bottom - m_y);
    m_expandedHeight = size.cy;
    Resize(size.cx, size.cy);
}

void UIQuestWnd::CancelPointerCapture()
{
    if (!m_resizing) return;
    m_resizing = false;
    m_pressed = 0;
    if (g_windowMgr.m_captureWindow == this) g_windowMgr.m_captureWindow = nullptr;
    if (g_hMainWnd && GetCapture() == g_hMainWnd) ReleaseCapture();
    if (m_h != m_resizeSize.cy) {
        g_windowMgr.MoveSnapNeighborsAfterHeightChange(this, m_resizeSize.cy);
    } else if (m_w != m_resizeSize.cx) {
        g_windowMgr.EndFrameDrag(this);
    }
    FitExpandedFrame();
    StoreInfo();
}

void UIQuestWnd::OnWheel(int delta)
{
    if (IsCollapsed()) return;
    const auto size = QuestIds().size();
    const auto offset = PageOffset(size);
    const auto pageSize = PageSize();
    if (delta > 0 && offset >= pageSize) m_offset = offset - pageSize;
    else if (delta < 0 && offset + pageSize < size) m_offset = offset + pageSize;
    else return;
    m_selectedId = 0;
}
