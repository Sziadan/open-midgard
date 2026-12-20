#include "QtChatInput.h"
#include "QtPointerMessages.h"
#include <QGuiApplication>
#include <QCoreApplication>
#include <QInputMethodEvent>
#include <QInputMethodQueryEvent>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QQuickItem>
#include <QQuickWindow>
#include <QTextCharFormat>
#include <QWheelEvent>
#include <array>
#include <algorithm>

#if RO_PLATFORM_WINDOWS
#include <windows.h>
#include <imm.h>

namespace {
Qt::KeyboardModifiers Modifiers() {
    Qt::KeyboardModifiers result=Qt::NoModifier;
    if(GetKeyState(VK_SHIFT)&0x8000)result|=Qt::ShiftModifier;
    if(GetKeyState(VK_CONTROL)&0x8000)result|=Qt::ControlModifier;
    if(GetKeyState(VK_MENU)&0x8000)result|=Qt::AltModifier;
    // AltGr produces Ctrl+Alt on Windows but its WM_CHAR text is still input.
    return result;
}
int Key(unsigned key) {
    switch(key) {
    case VK_LEFT:return Qt::Key_Left;case VK_RIGHT:return Qt::Key_Right;
    case VK_UP:return Qt::Key_Up;case VK_DOWN:return Qt::Key_Down;
    case VK_HOME:return Qt::Key_Home;case VK_END:return Qt::Key_End;
    case VK_PRIOR:return Qt::Key_PageUp;case VK_NEXT:return Qt::Key_PageDown;
    case VK_BACK:return Qt::Key_Backspace;case VK_DELETE:return Qt::Key_Delete;
    case VK_INSERT:return Qt::Key_Insert;case VK_TAB:return Qt::Key_Tab;
    case VK_RETURN:return Qt::Key_Return;case VK_ESCAPE:return Qt::Key_Escape;
    default:return key;
    }
}
QString Composition(HIMC context,DWORD kind) {
    const LONG bytes=ImmGetCompositionStringW(context,kind,nullptr,0);
    if(bytes<=0 || bytes>65536 || bytes%2)return {};
    QString text(bytes/2,Qt::Uninitialized);
    ImmGetCompositionStringW(context,kind,text.data(),bytes);
    return text;
}
}
#else
namespace {
Qt::KeyboardModifiers Modifiers() { return QGuiApplication::keyboardModifiers(); }
}
#endif

namespace {
QPointF MessagePoint(RoWindowLParam value)
{
    return {qreal(static_cast<short>(value & 0xffff)), qreal(static_cast<short>((value >> 16) & 0xffff))};
}

bool WheelToClient(RoNativeWindowHandle window, QPointF& point)
{
#if RO_PLATFORM_WINDOWS
    POINT client{static_cast<LONG>(point.x()), static_cast<LONG>(point.y())};
    if (!ScreenToClient(window, &client)) return false;
    point = QPointF(client.x, client.y);
#else
    // QtPlatformWindow already supplies window-local wheel positions.
    (void)window;
    (void)point;
#endif
    return true;
}
}

QtChatInput::~QtChatInput()
{
    QObject::disconnect(m_focusChanged);
}

void QtChatInput::setScene(QQuickWindow* window,QQuickItem* root)
{
    clearPointerGrab(true);
    QObject::disconnect(m_focusChanged);
    m_window = window;
    m_root = root;
    m_commerceLayer = root ? root->findChild<QQuickItem*>("commerceInputLayer") : nullptr;
    m_guildPanel = root ? root->findChild<QQuickItem*>("guildWindowPanel") : nullptr;
    m_cutin = root ? root->findChild<QQuickItem*>("cutinWindow") : nullptr;
    m_chatPanel.clear();
    for (auto& item : m_editors) item.clear();
    for (auto& item : m_fields) item.clear();
    m_imeSession = ImeSession::Idle;
    abandonTextInput();
    if (window) {
        m_focusChanged = QObject::connect(window,&QQuickWindow::activeFocusItemChanged,
            [this] { abandonTextInput(); });
    }
}

void QtChatInput::abandonTextInput()
{
    m_highSurrogate = {};
    m_composing = false;
    if (m_imeSession == ImeSession::Active) m_imeSession = ImeSession::Abandoned;
}

void QtChatInput::clearPointerGrab(bool releaseNative)
{
    const auto window = m_pointerWindow;
    if (!window) return;
    m_pointerWindow = nullptr;
    m_scrollCaptured = false;
    m_cutinPointerCaptured = false;
    if (auto* item = m_window->mouseGrabberItem()) item->ungrabMouse();
#if RO_PLATFORM_WINDOWS
    if (releaseNative && GetCapture() == window) ReleaseCapture();
#else
    (void)releaseNative;
#endif
}

// The platform QWindow receives keyboard input, while the actual editor lives
// in the offscreen Quick scene. Keep the original text, modifiers and IME data.
bool QtChatInput::handlePanelEditorEvent(QEvent* event)
{
    auto* editor = m_window ? m_window->activeFocusItem() : nullptr;
    if (!editor || !editor->isVisible() || !editor->isEnabled()) return false;
    const bool chat = editor->objectName() == QStringLiteral("chatMessageEditor")
        || editor->objectName() == QStringLiteral("chatWhisperEditor");
    if (!chat) {
        auto* panel = editor;
        while (panel && !panel->property("nativeInteractive").toBool())
            panel = panel->parentItem();
        if (!panel) return false;
    }
    const bool editing = editor->flags().testFlag(QQuickItem::ItemAcceptsInputMethod)
        && !editor->property("readOnly").toBool();
    // A focused panel can close itself even when no field is being edited.
    // Leave all other non-editor shortcuts to the game.
    if (!editing) {
        if (event->type() != QEvent::KeyPress
            || static_cast<QKeyEvent*>(event)->key() != Qt::Key_Escape) return false;
        event->ignore();
        QCoreApplication::sendEvent(m_window, event);
        return event->isAccepted();
    }

    switch (event->type()) {
    case QEvent::KeyPress:
    case QEvent::KeyRelease: {
        const auto mods = static_cast<QKeyEvent*>(event)->modifiers();
        // Keep Alt shortcuts available, without losing AltGr text.
        if ((mods & Qt::AltModifier) && !(mods & (Qt::ControlModifier | Qt::GroupSwitchModifier)))
            return false;
        QCoreApplication::sendEvent(m_window, event);
        // Even an ignored edit key must not also trigger a gameplay action.
        event->accept();
        return true;
    }
    case QEvent::InputMethod:
        QCoreApplication::sendEvent(editor, event);
        return true;
    case QEvent::InputMethodQuery: {
        auto* query = static_cast<QInputMethodQueryEvent*>(event);
        QCoreApplication::sendEvent(editor, query);
        for (auto property : {Qt::ImCursorRectangle, Qt::ImAnchorRectangle, Qt::ImInputItemClipRectangle}) {
            if (query->value(property).isValid())
                query->setValue(property, editor->mapRectToScene(query->value(property).toRectF()));
        }
        return true;
    }
    default:
        return false;
    }
}

// Only the wheel and the visible rail belong to Qt here. Native item windows
// still own their title, preview, sockets, close button and right-clicks.
bool QtChatInput::handleScroll(RoNativeWindowHandle window, RoWindowMessage msg, RoWindowWParam wParam,
    RoWindowLParam lParam, const char* viewportName)
{
    if (!m_window || !m_root) return false;
    const bool down = msg == WM_LBUTTONDOWN || msg == WM_LBUTTONDBLCLK;
    auto point = MessagePoint(lParam);
    if (!m_scrollCaptured) {
        if (pointerCaptured() || !viewportName || (!down && msg != WM_MOUSEWHEEL)) return false;
        auto* viewport = m_root->findChild<QQuickItem*>(QString::fromLatin1(viewportName));
        if (!viewport || !viewport->isVisible() || !viewport->isEnabled()) return false;
        if (msg == WM_MOUSEWHEEL) {
            if (!WheelToClient(window, point)) return false;
            const auto local = viewport->mapFromScene(point);
            if (!viewport->contains(local)) return false;
            const QVariant delta = static_cast<short>((wParam >> 16) & 0xffff);
            return QMetaObject::invokeMethod(viewport, "scrollWheel", Q_ARG(QVariant, delta));
        }
        auto* rail = viewport->findChild<QQuickItem*>(viewport->objectName() + "ScrollBar");
        if (!rail || !rail->isVisible() || !rail->contains(rail->mapFromScene(point)))
            return false;
#if RO_PLATFORM_WINDOWS
        SetCapture(window);
#endif
        m_pointerWindow = window;
        m_scrollCaptured = true;
    } else if (msg != WM_MOUSEMOVE && msg != WM_LBUTTONUP) {
        return false;
    }
    const auto type = down ? QEvent::MouseButtonPress : msg == WM_LBUTTONUP
        ? QEvent::MouseButtonRelease : QEvent::MouseMove;
    QMouseEvent event(type, point, point, msg == WM_MOUSEMOVE ? Qt::NoButton : Qt::LeftButton,
        msg == WM_LBUTTONUP ? Qt::NoButton : Qt::LeftButton, Modifiers());
    QCoreApplication::sendEvent(m_window, &event);
    if (msg == WM_LBUTTONUP) clearPointerGrab(true);
    return true;
}

bool QtChatInput::handle(RoNativeWindowHandle nativeWindow, RoWindowMessage msg, RoWindowWParam wParam,
    RoWindowLParam lParam, bool enabled, bool guildEnabled, bool chatPointerEnabled, bool cutinPointerEnabled, bool panelPointerEnabled)
{
#if !RO_PLATFORM_WINDOWS
    // Editor keys and composition arrive directly through handlePanelEditorEvent.
    if (msg != WM_CANCELMODE && msg != WM_CAPTURECHANGED
        && (msg < WM_MOUSEMOVE || msg > WM_MOUSEWHEEL)) return false;
#endif
    if(!m_window || !m_root)return false;
    if (msg == WM_CAPTURECHANGED || msg == WM_CANCELMODE) {
        clearPointerGrab(msg == WM_CANCELMODE);
        return false;
    }
    // History/scrollbar input is owned by UINewChatWnd. Only the whisper and
    // message editors are Qt text surfaces; stealing chatHistoryPane clicks or
    // wheels would block source scrollbar arrows, paging, drag and wheel.
    const std::array<const char*,2> editors={"chatWhisperEditor","chatMessageEditor"};
    const auto isCutin = [](const QQuickItem* item) { return item->property("cutinPointerInput").toBool(); };
    auto inGuild=[&](QQuickItem* item){for(auto* parent=item;parent;parent=parent->parentItem())if(parent->isVisible() && parent->property("nativeInteractive").toBool())return true;return false;};
    const auto panelAt = [&](const QPointF& point, bool includeCutin) {
        QQuickItem* best = nullptr;
        double bestZ = -1e30;
        const auto consider = [&](QQuickItem* item) {
            if (!item->isVisible()) return;
            if (!(isCutin(item) ? includeCutin : guildEnabled && item->property("nativeInteractive").toBool())
                || !item->contains(item->mapFromScene(point))) return;
            double z = 0;
            for (auto* parent = item; parent; parent = parent->parentItem()) z += parent->z();
            if (z >= bestZ) {
                bestZ = z;
                best = item;
            }
        };
        const auto visit = [&](auto&& self, QQuickItem* item) -> void {
            if (!item->isVisible()) return;
            consider(item);
            for (auto* child : item->childItems()) self(self, child);
        };
        if (m_commerceLayer && m_guildPanel && m_cutin) {
            // Preserve overlay order for equal z. Read live children, visibility,
            // transforms and z on each hit, without walking skill cards or tiles.
            if (guildEnabled) {
                for (auto* item : m_commerceLayer->childItems()) consider(item);
                if (panelPointerEnabled && m_guildPanel->parentItem()) {
                    // Only top-level siblings can be managed panels. Never scan their tiles.
                    for (auto* item : m_guildPanel->parentItem()->childItems()) consider(item);
                }
            }
            if (includeCutin) visit(visit, m_cutin.data());
        } else if (guildEnabled || includeCutin) {
            // Standalone scenes may place interactive regions at any depth.
            visit(visit, m_root);
        }
        return best;
    };
    const auto lookup = [&](QPointer<QQuickItem>& item, const char* name) {
        if (!item) item = m_root->findChild<QQuickItem*>(name);
        return item.data();
    };
    auto editor=[&](int index) {return lookup(m_editors[index], editors[index]);};
#if RO_PLATFORM_WINDOWS
    auto focused=[&]() -> QQuickItem* {
        if(guildEnabled && inGuild(m_window->activeFocusItem()))return m_window->activeFocusItem();
        if(enabled)for(int i=0;i<2;++i)if(auto* item=editor(i);item && item->isVisible() && item->hasActiveFocus())return item;
        return nullptr;
    };
    if (msg == WM_KILLFOCUS) {
        if (focused()) {
            QInputMethodEvent event;
            QCoreApplication::sendEvent(m_window,&event);
        }
        abandonTextInput();
        return false;
    }
    if (m_imeSession == ImeSession::Abandoned) {
        // The native IME is attached to the HWND, so queued messages may
        // outlive the Qt editor that owned the composition.
        if (msg == WM_IME_COMPOSITION) return true;
        if (msg == WM_IME_ENDCOMPOSITION) {
            m_imeSession = ImeSession::Idle;
            return true;
        }
    }
#endif
    const auto point = MessagePoint(lParam);
    auto* panel = panelAt(point, cutinPointerEnabled);
    const bool cutinHit = panel && isCutin(panel);
    if (!enabled && !guildEnabled && !cutinHit && !(cutinPointerEnabled && m_cutinPointerCaptured)) {
        for(int i=0;i<2;++i)if(auto* item=editor(i))item->setFocus(false);
        clearPointerGrab(true);
        abandonTextInput();
        return false;
    }
    const std::array<const char*,2> regions={"chatWhisperField","chatMessageField"};
    int hit=-1;
    if(enabled && chatPointerEnabled)for(int i=0;i<2;++i)if(auto* item=lookup(m_fields[i], regions[i]);item && item->isVisible() && item->contains(item->mapFromScene(point)))hit=i;
    if(panel)hit=2;
    if(msg==WM_LBUTTONDOWN || msg==WM_LBUTTONDBLCLK || msg==WM_LBUTTONUP || msg==WM_MOUSEMOVE || msg==WM_RBUTTONDOWN || msg==WM_RBUTTONUP) {
        const bool down=msg==WM_LBUTTONDOWN || msg==WM_LBUTTONDBLCLK || msg==WM_RBUTTONDOWN;
        if(down && hit<0) {
            if(inGuild(m_window->activeFocusItem()))m_window->activeFocusItem()->setFocus(false);
            // Header/tab/history/scrollbar/resize gestures keep the current editor focused.
            // Clicks outside the chat panel relinquish keyboard focus.
            auto* panel=lookup(m_chatPanel, "chatWindowPanel");
            if(!panel)panel=m_root;
            if(chatPointerEnabled && panel->isVisible() && panel->contains(panel->mapFromScene(point)))return false;
            for(int i=0;i<2;++i)if(auto* item=editor(i))item->setFocus(false);
            m_highSurrogate={};return false;
        }
        if(hit<0 && !pointerCaptured())return false;
        const bool secondPressDelivered = msg == WM_LBUTTONDBLCLK && pointerCaptured();
        if(down && !secondPressDelivered) {
            if(hit==2) {
                if (!cutinHit) panel->forceActiveFocus();
            }
            else if(auto* item=editor(hit))item->forceActiveFocus();
#if RO_PLATFORM_WINDOWS
            SetCapture(nativeWindow);
#endif
            m_pointerWindow = nativeWindow;
            m_cutinPointerCaptured = cutinHit;
        }
        const auto type=msg==WM_MOUSEMOVE?QEvent::MouseMove:(msg==WM_LBUTTONUP||msg==WM_RBUTTONUP)?QEvent::MouseButtonRelease:msg==WM_LBUTTONDBLCLK?QEvent::MouseButtonDblClick:QEvent::MouseButtonPress;
        const auto button=msg==WM_MOUSEMOVE?Qt::NoButton:(msg==WM_RBUTTONDOWN||msg==WM_RBUTTONUP)?Qt::RightButton:Qt::LeftButton;
        Qt::MouseButtons buttons=Qt::NoButton;if(wParam&MK_LBUTTON)buttons|=Qt::LeftButton;if(wParam&MK_RBUTTON)buttons|=Qt::RightButton;
        if (type == QEvent::MouseButtonDblClick && !secondPressDelivered) {
            // Win32 replaces the second press with a double-click. Qt sends both.
            QMouseEvent press(QEvent::MouseButtonPress, point, point, button, buttons, Modifiers());
            QCoreApplication::sendEvent(m_window, &press);
        }
        QMouseEvent event(type,point,point,button,buttons,Modifiers());
        QCoreApplication::sendEvent(m_window,&event);
        if(msg==WM_LBUTTONUP||msg==WM_RBUTTONUP) clearPointerGrab(true);
        return true;
    }
    if(msg==WM_MOUSEWHEEL) {
        // Resolve the top panel in client coordinates before dispatching.
        // Bag tiles, empty slots and the outside scrollbar share one viewport.
        auto clientPoint = point;
        if (!WheelToClient(nativeWindow, clientPoint)) return false;
        auto* target = guildEnabled ? panelAt(clientPoint, false) : nullptr;
        if (!target) return false;
        if (target->objectName() == QStringLiteral("commerce_inventory")
            || target->objectName() == QStringLiteral("commerce_cart")) {
            const QVariant delta = static_cast<short>((wParam >> 16) & 0xffff);
            return QMetaObject::invokeMethod(target, "scrollWheel", Q_ARG(QVariant, delta));
        }
        QWheelEvent event(clientPoint,point,{},QPoint(0,static_cast<short>((wParam>>16)&0xFFFF)),Qt::NoButton,Modifiers(),Qt::NoScrollPhase,false);
        QCoreApplication::sendEvent(m_window,&event);return true;
    }
#if RO_PLATFORM_WINDOWS
    auto* focus=focused();
    if (!focus) {
        abandonTextInput();
        return false;
    }
    auto commit=[&](const QString& text) {QInputMethodEvent event;event.setCommitString(text);QCoreApplication::sendEvent(m_window,&event);};
    if(msg==WM_KEYDOWN || msg==WM_SYSKEYDOWN || msg==WM_KEYUP || msg==WM_SYSKEYUP) {
        // Keep Alt+G and the other native gameplay shortcuts available while
        // a guild editor has focus. Ctrl+Alt (AltGr) still belongs to text input.
        if((Modifiers()&Qt::AltModifier) && !(Modifiers()&Qt::ControlModifier))return false;
        if(wParam==VK_PROCESSKEY)return false;
        if(m_composing)return true;
        const auto type=msg==WM_KEYUP || msg==WM_SYSKEYUP?QEvent::KeyRelease:QEvent::KeyPress;
        const int key=wParam==VK_TAB && (Modifiers()&Qt::ShiftModifier)?Qt::Key_Backtab:Key(wParam);
        QKeyEvent event(type,key,Modifiers(),{},(lParam&(1u<<30))!=0);
        QCoreApplication::sendEvent(m_window,&event);return true;
    }
    if(msg==WM_CHAR || msg==WM_UNICHAR) {
        if(msg==WM_UNICHAR) {
            if(wParam==UNICODE_NOCHAR)return true;
            const char32_t code=static_cast<char32_t>(wParam);if(code>=32 && code<=0x10FFFF)commit(QString::fromUcs4(&code,1));return true;
        }
        const QChar character(static_cast<ushort>(wParam));
        if(character.unicode()<32)return true;
        if(character.isHighSurrogate()) {m_highSurrogate=character;return true;}
        QString text;
        if(character.isLowSurrogate()) {if(m_highSurrogate.isNull())return true;text+=m_highSurrogate;}
        m_highSurrogate={};text+=character;commit(text);return true;
    }
    if(msg==WM_IME_SETCONTEXT) {
        DefWindowProcW(nativeWindow,msg,wParam,lParam&~ISC_SHOWUICOMPOSITIONWINDOW);return true;
    }
    if (msg == WM_IME_ENDCOMPOSITION) {
        if (m_imeSession == ImeSession::Idle) return true;
        m_highSurrogate = {};
        m_imeSession = ImeSession::Idle;
        m_composing = false;
        QInputMethodEvent event;
        QCoreApplication::sendEvent(m_window,&event);
        return true;
    }
    if(msg==WM_IME_STARTCOMPOSITION || msg==WM_IME_COMPOSITION) {
        m_highSurrogate={};
        HIMC context=ImmGetContext(nativeWindow);if(!context)return false;
        if(msg==WM_IME_COMPOSITION && (lParam&GCS_RESULTSTR)) {commit(Composition(context,GCS_RESULTSTR));m_composing=false;}
        if(msg==WM_IME_STARTCOMPOSITION || (lParam&GCS_COMPSTR)) {
            m_imeSession = ImeSession::Active;
            const QString preedit=Composition(context,GCS_COMPSTR);
            QList<QInputMethodEvent::Attribute> attributes;
            QTextCharFormat format;format.setUnderlineStyle(QTextCharFormat::SingleUnderline);
            attributes.append({QInputMethodEvent::TextFormat,0,static_cast<int>(preedit.size()),format});
            const LONG cursor=ImmGetCompositionStringW(context,GCS_CURSORPOS,nullptr,0);
            attributes.append({QInputMethodEvent::Cursor,std::clamp<int>(cursor,0,preedit.size()),1,{}});
            QInputMethodEvent event(preedit,attributes);
            QCoreApplication::sendEvent(m_window,&event);
            m_composing = m_imeSession == ImeSession::Active && !preedit.isEmpty();
        }
        QInputMethodQueryEvent query(Qt::ImCursorRectangle);QCoreApplication::sendEvent(focus,&query);
        const QRectF caret=focus->mapRectToScene(query.value(Qt::ImCursorRectangle).toRectF());
        CANDIDATEFORM candidate{};candidate.dwStyle=CFS_EXCLUDE;
        candidate.ptCurrentPos={static_cast<LONG>(caret.left()),static_cast<LONG>(caret.bottom())};
        candidate.rcArea={static_cast<LONG>(caret.left()),static_cast<LONG>(caret.top()),static_cast<LONG>(caret.right()+1),static_cast<LONG>(caret.bottom()+1)};
        ImmSetCandidateWindow(context,&candidate);
        COMPOSITIONFORM composition{};composition.dwStyle=CFS_POINT;composition.ptCurrentPos=candidate.ptCurrentPos;
        ImmSetCompositionWindow(context,&composition);
        ImmReleaseContext(nativeWindow,context);return true;
    }
#endif
    return false;
}
