#include "UiMetrics.h"
#include "UIFrameWnd.h"
#include "UIWindowMgr.h"

UIFrameWnd::UIFrameWnd() 
    : m_startGlobalX(0), m_startGlobalY(0), m_orgX(0), m_orgY(0), 
      m_defPushId(0), m_defCancelPushId(0), m_isDragging(0)
{
}

UIFrameWnd::~UIFrameWnd() {
}

msgresult_t UIFrameWnd::SendMsg(UIWindow* sender, int msg, msgparam_t wparam, msgparam_t lparam, msgparam_t extra) {
    return 0;
}

void UIFrameWnd::Move(int x, int y)
{
    UIWindow::Move(x, y);
    g_windowMgr.PublishFrameSnapPeer(this);
}

void UIFrameWnd::OnLBtnDown(int x, int y)
{
    BeginTitleDrag(x, y, uiMetrics::titleHeight);
}

void UIFrameWnd::BeginTitleDrag(int x, int y, int titleHeight)
{
    if (m_show == 0) {
        return;
    }
    if (x < m_x || x >= m_x + m_w || y < m_y || y >= m_y + titleHeight) {
        return;
    }

    m_isDragging = 1;
    m_startGlobalX = x;
    m_startGlobalY = y;
    m_orgX = m_x;
    m_orgY = m_y;
    g_windowMgr.BeginFrameDrag(this);
}

void UIFrameWnd::OnMouseMove(int x, int y)
{
    if (m_isDragging == 0) {
        return;
    }

    g_windowMgr.DragFrameWindow(this, m_orgX + (x - m_startGlobalX), m_orgY + (y - m_startGlobalY));
}

void UIFrameWnd::OnLBtnUp(int x, int y)
{
    (void)x;
    (void)y;

    if (m_isDragging == 0) {
        return;
    }

    m_isDragging = 0;
    g_windowMgr.EndFrameDrag(this);
    StoreInfo();
}
