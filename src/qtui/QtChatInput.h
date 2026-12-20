#pragma once
#include "QtUiRuntime.h"
#include <QChar>
#include <QMetaObject>
#include <QPointer>
class QEvent;
class QQuickWindow;
class QQuickItem;

// Bridges chat and interactive Qt gameplay panels into the offscreen scene.
// Legacy windows retain their native routing outside those panel bounds.
class QtChatInput {
public:
    QtChatInput() = default;
    ~QtChatInput();
    QtChatInput(const QtChatInput&) = delete;
    QtChatInput& operator=(const QtChatInput&) = delete;
    void setScene(QQuickWindow* window,QQuickItem* root);
    bool handlePanelEditorEvent(QEvent* event);
    bool pointerCaptured() const {return m_pointerWindow != nullptr;}
    bool handleScroll(RoNativeWindowHandle window, RoWindowMessage message, RoWindowWParam wParam,
        RoWindowLParam lParam, const char* viewportName);
    bool handle(RoNativeWindowHandle nativeWindow, RoWindowMessage message, RoWindowWParam wParam,
        RoWindowLParam lParam, bool enabled, bool guildEnabled = false, bool chatPointerEnabled = true,
        bool cutinPointerEnabled = false, bool panelPointerEnabled = true);
private:
    enum class ImeSession { Idle, Active, Abandoned };
    void abandonTextInput();
    void clearPointerGrab(bool releaseNative);
    QQuickWindow* m_window=nullptr;
    QQuickItem* m_root=nullptr;
    // Stable overlay roots only. Commerce delegates can change on any update.
    QPointer<QQuickItem> m_commerceLayer, m_guildPanel, m_cutin;
    QPointer<QQuickItem> m_editors[2], m_fields[2], m_chatPanel;
    QMetaObject::Connection m_focusChanged;
    RoNativeWindowHandle m_pointerWindow=nullptr;
    bool m_scrollCaptured = false;
    bool m_cutinPointerCaptured = false;
    bool m_composing=false;
    ImeSession m_imeSession=ImeSession::Idle;
    QChar m_highSurrogate;
};
