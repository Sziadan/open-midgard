#include "QtPlatformWindow.h"
#include "QtUiRuntime.h"
#include "QtPointerMessages.h"
#include "QtDesktopDialogs.h"
#include "core/ClientLanguage.h"
#include <QHash>
#include <QLocale>
#include <qnamespace.h>

#if RO_ENABLE_QT6_UI

#include "DebugLog.h"
#include "ui/UIWindowMgr.h"
#include "ui/ChatEditorInput.h"
#include "ui/UIAutoMessageWnd.h"
#include "ui/UIAuctionWnd.h"
#include "ui/UIChatRoomEntry.h"
#include "ui/UIChatRoomSettingsWnd.h"
#include "ui/UIWhisperWnd.h"
#include "core/SourceTextCodec.h"
#include "ui/UIGroundSkillTextWnd.h"
#include "ui/UINpcInputWnd.h"

#include <QCloseEvent>
#include <QCoreApplication>
#include <QCursor>
#include <QFocusEvent>
#include <QGuiApplication>
#if !RO_PLATFORM_WINDOWS
#include <QApplication>
#endif
#include <QIcon>
#include <QInputMethod>
#include <QKeyEvent>
#include <QInputMethodEvent>
#include <QInputMethodQueryEvent>
#include <QMouseEvent>
#include <QPointF>
#include <QWheelEvent>
#include <QWindow>

#include <algorithm>
#include <cstdlib>

namespace ro::desktop {
namespace {
std::uint16_t LanguageId(const QLocale& locale)
{
    // Match the source client's primary language and Chinese sublanguage IDs.
    if (locale.language() == QLocale::Chinese)
        return locale.script() == QLocale::TraditionalChineseScript ? 0x404 : 0x804;
    static const QHash<QString, std::uint16_t> ids{
        {"ar",1},{"bg",2},{"cs",5},{"de",7},{"el",8},{"en",9},{"he",13},{"hu",14},
        {"it",16},{"ja",17},{"ko",18},{"pl",21},{"pt",22},{"ro",24},{"ru",25},
        {"hr",26},{"sr",26},{"sk",27},{"th",30},{"tr",31},{"uk",34},{"be",35},
        {"sl",36},{"et",37},{"lv",38},{"lt",39},{"vi",42},{"mk",47}
    };
    return ids.value(locale.name().section('_',0,0), 9);
}
}

void InitializeLanguage() { clientLanguage = LanguageId(QLocale::system()); }

std::uint16_t InputLanguage()
{
#if RO_PLATFORM_WINDOWS
    // A native Windows host can switch keyboard layout before Qt observes it.
    if (const auto layout = GetKeyboardLayout(0))
        return static_cast<std::uint16_t>(reinterpret_cast<std::uintptr_t>(layout));
#endif
    if (qobject_cast<QGuiApplication*>(QCoreApplication::instance())) {
        const auto locale = QGuiApplication::inputMethod()->locale();
        if (locale.language() != QLocale::C) return LanguageId(locale);
    }
    return ro::UserLanguage();
}

} // namespace ro::desktop

namespace {

constexpr unsigned int kWmChar = 0x0102u;
constexpr unsigned int kWmKeyDown = 0x0100u;
constexpr unsigned int kWmSysKeyDown = 0x0104u;
constexpr unsigned int kWmActivate = 0x0006u;
constexpr unsigned int kWmClose = 0x0010u;

constexpr std::uintptr_t kWaInactive = 0u;
constexpr std::uintptr_t kWaActive = 1u;

constexpr int kVkBack = 0x08;
constexpr int kVkTab = 0x09;
constexpr int kVkReturn = 0x0D;
constexpr int kVkShift = 0x10;
constexpr int kVkControl = 0x11;
constexpr int kVkMenu = 0x12;
constexpr int kVkEscape = 0x1B;
constexpr int kVkPrior = 0x21;
constexpr int kVkNext = 0x22;
constexpr int kVkEnd = 0x23;
constexpr int kVkHome = 0x24;
constexpr int kVkLeft = 0x25;
constexpr int kVkUp = 0x26;
constexpr int kVkRight = 0x27;
constexpr int kVkDown = 0x28;
constexpr int kVkInsert = 0x2D;
constexpr int kVkDelete = 0x2E;
constexpr int kVkOemPlus = 0xBB;
constexpr int kVkOemMinus = 0xBD;

std::intptr_t MakeLParam(int x, int y)
{
    const std::uint16_t low = static_cast<std::uint16_t>(static_cast<std::int16_t>(x));
    const std::uint16_t high = static_cast<std::uint16_t>(static_cast<std::int16_t>(y));
    return static_cast<std::intptr_t>((static_cast<std::uint32_t>(high) << 16) | low);
}

std::uintptr_t MakeWheelWParam(int delta, std::uintptr_t keyState)
{
    const std::uint16_t low = static_cast<std::uint16_t>(keyState & 0xFFFFu);
    const std::uint16_t high = static_cast<std::uint16_t>(static_cast<std::int16_t>(delta));
    return static_cast<std::uintptr_t>((static_cast<std::uint32_t>(high) << 16) | low);
}

Qt::KeyboardModifiers ClientModifiers(Qt::KeyboardModifiers modifiers)
{
#if defined(Q_OS_MACOS)
    // Qt maps Command to Control and physical Control to Meta on macOS.
    if (modifiers.testFlag(Qt::MetaModifier)) modifiers |= Qt::ControlModifier;
#endif
    return modifiers;
}

std::uintptr_t BuildMouseKeyState(const QSinglePointEvent* event)
{
    const auto buttons = event->buttons();
    std::uintptr_t state = 0;
    if (buttons.testFlag(Qt::LeftButton)) {
        state |= MK_LBUTTON;
    }
    if (buttons.testFlag(Qt::RightButton)) {
        state |= MK_RBUTTON;
    }
    if (event->modifiers().testFlag(Qt::ShiftModifier)) state |= 0x0004u; // MK_SHIFT
    if (ClientModifiers(event->modifiers()).testFlag(Qt::ControlModifier)) state |= 0x0008u; // MK_CONTROL
    return state;
}

int MapQtKeyToVirtualKey(const QKeyEvent& event)
{
    const int key = event.key();
    if (event.modifiers().testFlag(Qt::KeypadModifier)) {
        if (key >= Qt::Key_0 && key <= Qt::Key_9) return VK_NUMPAD0 + (key - Qt::Key_0);
        switch (key) {
        case Qt::Key_Asterisk: return 0x6A; // VK_MULTIPLY
        case Qt::Key_Plus: return VK_ADD;
        case Qt::Key_Minus: return VK_SUBTRACT;
        case Qt::Key_Comma:
        case Qt::Key_Period: return 0x6E; // VK_DECIMAL
        case Qt::Key_Slash: return 0x6F; // VK_DIVIDE
        default: break;
        }
    }

    // Use physical number-row keys when Shift changes the symbol by layout.
#if defined(__linux__)
    const auto scan = event.nativeScanCode();
    if (event.modifiers().testFlag(Qt::ShiftModifier) && scan >= 10 && scan <= 19)
        return '0' + (scan - 9) % 10;
#elif defined(Q_OS_MACOS)
    if (event.modifiers().testFlag(Qt::ShiftModifier)) {
        // Apple virtual key codes in digit order, independent of keyboard layout.
        constexpr unsigned codes[] = {29, 18, 19, 20, 21, 23, 22, 26, 28, 25};
        for (int digit = 0; digit < 10; ++digit)
            if (event.nativeVirtualKey() == codes[digit]) return '0' + digit;
    }
#endif
    if ((key >= Qt::Key_0 && key <= Qt::Key_9) || (key >= Qt::Key_A && key <= Qt::Key_Z)) {
        return key;
    }

    if (key >= Qt::Key_F1 && key <= Qt::Key_F24) {
        return VK_F1 + (key - Qt::Key_F1);
    }

    switch (key) {
    case Qt::Key_Backspace: return kVkBack;
    case Qt::Key_Space: return ' ';
    case Qt::Key_Backtab:
    case Qt::Key_Tab: return kVkTab;
    case Qt::Key_Return:
    case Qt::Key_Enter: return kVkReturn;
    case Qt::Key_Shift: return kVkShift;
#if defined(Q_OS_MACOS)
    case Qt::Key_Meta:
#endif
    case Qt::Key_Control: return kVkControl;
    case Qt::Key_Alt: return kVkMenu;
    case Qt::Key_Escape: return kVkEscape;
    case Qt::Key_PageUp: return kVkPrior;
    case Qt::Key_PageDown: return kVkNext;
    case Qt::Key_End: return kVkEnd;
    case Qt::Key_Home: return kVkHome;
    case Qt::Key_Left: return kVkLeft;
    case Qt::Key_Up: return kVkUp;
    case Qt::Key_Right: return kVkRight;
    case Qt::Key_Down: return kVkDown;
    case Qt::Key_Insert: return kVkInsert;
    case Qt::Key_Delete: return kVkDelete;
    case Qt::Key_Pause: return 0x13;
    case Qt::Key_CapsLock: return 0x14;
    case Qt::Key_Print: return 0x2C;
    case Qt::Key_NumLock: return 0x90;
    case Qt::Key_ScrollLock: return 0x91;
    // Without a native scan code, use the standard US shifted symbols.
    case Qt::Key_Exclam: return '1';
    case Qt::Key_At: return '2';
    case Qt::Key_NumberSign: return '3';
    case Qt::Key_Dollar: return '4';
    case Qt::Key_Percent: return '5';
    case Qt::Key_AsciiCircum: return '6';
    case Qt::Key_Ampersand: return '7';
    case Qt::Key_Asterisk: return '8';
    case Qt::Key_ParenLeft: return '9';
    case Qt::Key_ParenRight: return '0';
    // Win32 OEM virtual keys are distinct from the characters they type.
    case Qt::Key_Semicolon:
    case Qt::Key_Colon: return 0xBA;
    case Qt::Key_Comma:
    case Qt::Key_Less: return 0xBC;
    case Qt::Key_Period:
    case Qt::Key_Greater: return 0xBE;
    case Qt::Key_Slash:
    case Qt::Key_Question: return 0xBF;
    case Qt::Key_QuoteLeft:
    case Qt::Key_AsciiTilde: return 0xC0;
    case Qt::Key_BracketLeft:
    case Qt::Key_BraceLeft: return 0xDB;
    case Qt::Key_Backslash:
    case Qt::Key_Bar: return 0xDC;
    case Qt::Key_BracketRight:
    case Qt::Key_BraceRight: return 0xDD;
    case Qt::Key_Apostrophe:
    case Qt::Key_QuoteDbl: return 0xDE;
    case Qt::Key_Plus:
    case Qt::Key_Equal: return kVkOemPlus;
    case Qt::Key_Minus:
    case Qt::Key_Underscore: return kVkOemMinus;
    default:
        return 0;
    }
}

UIEditCtrl* FocusedAuctionField()
{
    auto* window = g_windowMgr.m_auctionWnd;
    auto* edit = g_windowMgr.m_editWindow;
    if (!window || !window->m_show || !edit || edit->m_parent != window ||
        !edit->m_show || g_windowMgr.HasGameplayInputModal()) return nullptr;
    return dynamic_cast<UIEditCtrl*>(edit);
}

// The search request carries at most 23 bytes in the selected server encoding.
void EditAuctionField(UIEditCtrl& edit, const QString& text, bool backspace)
{
    if (edit.m_type == 1) {
        if (backspace) edit.OnChar('\b');
        else for (auto c : text) if (c >= u'0' && c <= u'9') edit.OnChar(c.toLatin1());
        return;
    }
    const auto codePage = ro::SelectedSourceTextCodePage();
    std::string bytes = edit.GetText();
    if (backspace) {
        while (!bytes.empty()) {
            bytes.pop_back();
            if (ro::DecodeSourceText(bytes, codePage)) break;
        }
    } else {
        for (auto c : text) if (c.unicode() < 32 || c.unicode() == 127) return;
        const auto encoded = ro::EncodeSourceText(text.toStdString(), codePage);
        if (!encoded || bytes.size() + encoded->size() > static_cast<size_t>(edit.m_maxchar)) return;
        bytes += *encoded;
    }
    edit.SetText(bytes.c_str());
}

class RoQtMainWindow final : public QWindow {
public:
    explicit RoQtMainWindow(RoQtPlatformWindowProc windowProc)
        : m_windowProc(windowProc)
    {
        setSurfaceType(QSurface::VulkanSurface);
        setFlags(Qt::Window);
    }

    Qt::KeyboardModifiers inputModifiers() const { return m_inputModifiers; }

protected:
    void focusInEvent(QFocusEvent* event) override
    {
        m_inputModifiers = ClientModifiers(QGuiApplication::queryKeyboardModifiers());
        QWindow::focusInEvent(event);
        sendMessage(kWmActivate, kWaActive, 0);
    }

    void focusOutEvent(QFocusEvent* event) override
    {
        m_inputModifiers = {};
        if (auto* prompt = g_windowMgr.GetFocusedGroundSkillText()) {
            prompt->CancelComposition();
            prompt->SetImeCandidates({});
            prompt->ClearImeKeystrokes();
        }
        QWindow::focusOutEvent(event);
        sendMessage(WM_CANCELMODE, 0, 0);
        sendMessage(kWmActivate, kWaInactive, 0);
    }

    void closeEvent(QCloseEvent* event) override
    {
        // Keep ownership of the native surface until Vulkan has finished.
        event->ignore();
        if (m_closing) return;
        m_closing = true;
        DbgAlways("[Shutdown] Window close requested\n");
        sendMessage(kWmClose, 0, 0);
        hide();
        DbgAlways("[Shutdown] Window hidden\n");
    }

    void mouseMoveEvent(QMouseEvent* event) override
    {
        const QPointF pos = event->position();
        sendMessage(WM_MOUSEMOVE, BuildMouseKeyState(event), MakeLParam(static_cast<int>(pos.x()), static_cast<int>(pos.y())));
        QWindow::mouseMoveEvent(event);
    }

    void mousePressEvent(QMouseEvent* event) override
    {
        if (event->button() != Qt::LeftButton && event->button() != Qt::RightButton) return;
        const unsigned int msg = event->button() == Qt::RightButton ? WM_RBUTTONDOWN : WM_LBUTTONDOWN;
        const QPointF pos = event->position();
        sendMessage(msg, BuildMouseKeyState(event), MakeLParam(static_cast<int>(pos.x()), static_cast<int>(pos.y())));
        QWindow::mousePressEvent(event);
    }

    void mouseReleaseEvent(QMouseEvent* event) override
    {
        if (event->button() != Qt::LeftButton && event->button() != Qt::RightButton) return;
        const unsigned int msg = event->button() == Qt::RightButton ? WM_RBUTTONUP : WM_LBUTTONUP;
        const QPointF pos = event->position();
        sendMessage(msg, BuildMouseKeyState(event), MakeLParam(static_cast<int>(pos.x()), static_cast<int>(pos.y())));
        QWindow::mouseReleaseEvent(event);
    }

    void mouseDoubleClickEvent(QMouseEvent* event) override
    {
        if (event->button() != Qt::LeftButton) return;
        const QPointF pos = event->position();
        sendMessage(WM_LBUTTONDBLCLK, BuildMouseKeyState(event), MakeLParam(static_cast<int>(pos.x()), static_cast<int>(pos.y())));
        QWindow::mouseDoubleClickEvent(event);
    }

    void wheelEvent(QWheelEvent* event) override
    {
        // Horizontal scrolls and touchpad phase changes have no vertical
        // wheel step. Several native controls would treat zero as "up".
        if (!event->angleDelta().y()) {
            QWindow::wheelEvent(event);
            return;
        }
        const QPointF pos = event->position();
        sendMessage(WM_MOUSEWHEEL,
            MakeWheelWParam(event->angleDelta().y(), BuildMouseKeyState(event)),
            MakeLParam(static_cast<int>(pos.x()), static_cast<int>(pos.y())));
        QWindow::wheelEvent(event);
    }

    bool event(QEvent* event) override
    {
        switch (event->type()) {
        case QEvent::Leave:
            sendMessage(WM_MOUSELEAVE, 0, 0);
            break;
        case QEvent::MouseMove:
        case QEvent::MouseButtonPress:
        case QEvent::MouseButtonRelease:
        case QEvent::MouseButtonDblClick:
        case QEvent::Wheel:
            m_inputModifiers = ClientModifiers(static_cast<const QInputEvent*>(event)->modifiers());
            break;
        case QEvent::KeyPress:
        case QEvent::KeyRelease: {
            const auto* key = static_cast<const QKeyEvent*>(event);
            m_inputModifiers = ClientModifiers(key->modifiers());
            const bool pressed = event->type() == QEvent::KeyPress;
            switch (key->key()) {
            case Qt::Key_Shift: m_inputModifiers.setFlag(Qt::ShiftModifier, pressed); break;
#if defined(Q_OS_MACOS)
            case Qt::Key_Meta:
                m_inputModifiers.setFlag(Qt::ControlModifier, pressed || key->modifiers().testFlag(Qt::ControlModifier));
                break;
#endif
            case Qt::Key_Control:
                m_inputModifiers.setFlag(Qt::ControlModifier, pressed || ClientModifiers(key->modifiers() & ~Qt::ControlModifier).testFlag(Qt::ControlModifier));
                break;
            case Qt::Key_Alt: m_inputModifiers.setFlag(Qt::AltModifier, pressed); break;
            default: break;
            }
            break;
        }
        default:
            break;
        }
        if (auto* prompt = g_windowMgr.GetFocusedGroundSkillText()) {
            if (event->type() == QEvent::InputMethod) {
                prompt->ApplyInputMethod(*static_cast<QInputMethodEvent*>(event));
                QGuiApplication::inputMethod()->update(Qt::ImQueryInput);
                return true;
            }
            if (event->type() == QEvent::InputMethodQuery) {
                prompt->QueryInputMethod(*static_cast<QInputMethodQueryEvent*>(event));
                return true;
            }
        }
        if (auto* input = g_windowMgr.GetFocusedNpcStringInput()) {
            if (event->type() == QEvent::InputMethod) {
                const auto& text = static_cast<QInputMethodEvent*>(event)->commitString();
                for (const QChar unit : text) input->OnUtf16Character(unit.unicode());
                return true;
            }
            if (event->type() == QEvent::InputMethodQuery) {
                static_cast<QInputMethodQueryEvent*>(event)->setValue(Qt::ImEnabled, true);
                return true;
            }
        }
        if (event->type() == QEvent::InputMethod || event->type() == QEvent::InputMethodQuery) {
            if (auto* edit = FocusedAuctionField()) {
                if (event->type() == QEvent::InputMethod)
                    EditAuctionField(*edit, static_cast<QInputMethodEvent*>(event)->commitString(), false);
                else static_cast<QInputMethodQueryEvent*>(event)->setValue(Qt::ImEnabled, true);
                return true;
            }
        }
        if (IsUtf8ChatEditor(g_windowMgr.m_editWindow) && !g_windowMgr.m_modalWindow) {
            if (event->type() == QEvent::InputMethod) {
                for (char byte : static_cast<QInputMethodEvent*>(event)->commitString().toUtf8())
                    g_windowMgr.OnChar(byte);
                return true;
            }
            if (event->type() == QEvent::InputMethodQuery) {
                static_cast<QInputMethodQueryEvent*>(event)->setValue(Qt::ImEnabled, true);
                return true;
            }
        }
        if (g_windowMgr.GetFocusedCompanionNameEdit() && event->type() == QEvent::InputMethod) {
            const auto& commit = static_cast<QInputMethodEvent*>(event)->commitString();
            if (const auto bytes = ro::EncodeSourceText(commit.toStdString(), ro::SelectedSourceTextCodePage()))
                for (const char byte : *bytes) g_windowMgr.OnChar(byte);
            return true;
        }
        if (g_windowMgr.GetFocusedCompanionNameEdit() && event->type() == QEvent::InputMethodQuery) {
            static_cast<QInputMethodQueryEvent*>(event)->setValue(Qt::ImEnabled, true);
            return true;
        }
#if !RO_PLATFORM_WINDOWS
        const auto type = event->type();
        if ((type == QEvent::KeyPress || type == QEvent::KeyRelease
             || type == QEvent::InputMethod || type == QEvent::InputMethodQuery)
            && !g_windowMgr.GetFocusedCompanionNameEdit()
            && !g_windowMgr.GetFocusedNpcStringInput()
            && HandleQtUiPanelEditorEvent(event)) {
            if (type == QEvent::KeyPress || type == QEvent::InputMethod)
                QGuiApplication::inputMethod()->update(Qt::ImQueryInput);
            return true;
        }
#endif
        return QWindow::event(event);
    }

#if defined(_WIN32)
    bool nativeEvent(const QByteArray& type, void* message, qintptr* result) override
    {
        if (type == "windows_generic_MSG") {
            const auto& native = *static_cast<const MSG*>(message);
            if (auto* prompt = g_windowMgr.GetFocusedGroundSkillText()) {
                if (native.message == WM_IME_ENDCOMPOSITION) prompt->SetImeCandidates({});
                if (native.message == WM_IME_NOTIFY
                    && prompt->HandleNativeImeCandidates(native.hwnd, native.wParam, native.lParam)) {
                    if (result) *result = 0;
                    return true;
                }
            }
        }
        return QWindow::nativeEvent(type, message, result);
    }
#endif

    void keyPressEvent(QKeyEvent* event) override
    {
        bool textModifier = m_inputModifiers.testFlag(Qt::GroupSwitchModifier);
#if defined(Q_OS_MACOS)
        // Option can produce printable text. Preserve Alt bindings outside editors.
        if (m_inputModifiers.testFlag(Qt::AltModifier) && !m_inputModifiers.testFlag(Qt::ControlModifier)
            && !event->text().isEmpty() && event->text().front().isPrint()
            && (IsUtf8ChatEditor(g_windowMgr.m_editWindow) || g_windowMgr.GetFocusedCompanionNameEdit()
                || g_windowMgr.GetFocusedGroundSkillText() || g_windowMgr.GetFocusedNpcStringInput()
                || FocusedAuctionField() || dynamic_cast<UIEditCtrl*>(g_windowMgr.m_editWindow)))
            textModifier = true;
#endif
        const int virtualKey = textModifier && !event->text().isEmpty() ? 0 : MapQtKeyToVirtualKey(*event);
        const bool allowText = textModifier || !(m_inputModifiers & (Qt::AltModifier | Qt::ControlModifier));
        if (auto* prompt = g_windowMgr.GetFocusedGroundSkillText()) {
            const bool shift = event->modifiers().testFlag(Qt::ShiftModifier);
            const bool control = ClientModifiers(event->modifiers()).testFlag(Qt::ControlModifier);
            HWND clipboardOwner = nullptr;
#if defined(_WIN32)
            clipboardOwner = reinterpret_cast<HWND>(winId());
#endif
            if (!(event->modifiers() & (Qt::AltModifier | Qt::GroupSwitchModifier))
                && prompt->HandleClipboardKey(virtualKey, shift, control, clipboardOwner)) {
                QGuiApplication::inputMethod()->update(Qt::ImQueryInput);
                event->accept();
                return;
            }
            if (!control || shift) prompt->HandleEditKey(virtualKey,shift);
            if (allowText)
                prompt->CommitText(event->text().toStdU16String());
            QGuiApplication::inputMethod()->update(Qt::ImQueryInput);
            event->accept();
            return;
        }
        if (auto* field = FocusedAuctionField(); field && allowText &&
            (virtualKey == VK_BACK || !event->text().isEmpty())) {
            EditAuctionField(*field, event->text(), virtualKey == VK_BACK);
            event->accept();
            return;
        }
        const auto sendText = [&] {
            for (const unsigned char byte : event->text().toUtf8()) {
                if (byte >= 0x20 && byte != 0x7f) sendMessage(kWmChar, byte, 0);
            }
        };

        // These editors consume keydown for navigation, but edit only on WM_CHAR.
        // Windows delivers that message separately, including for Backspace.
        auto* edit = g_windowMgr.m_editWindow;
        if (allowText && edit && edit->m_show && !g_windowMgr.IsCapturingShortcutKeyBinding()
            && (virtualKey == VK_BACK || (!event->text().isEmpty() && event->text().front().isPrint()))
            && IsUtf8ChatEditor(edit)) {
            if (virtualKey == VK_BACK) sendMessage(kWmChar, '\b', 0);
            else sendText();
            event->accept();
            return;
        }

        if (virtualKey && g_windowMgr.OnQtKeyDown(
                virtualKey,
                m_inputModifiers.testFlag(Qt::AltModifier),
                m_inputModifiers.testFlag(Qt::ControlModifier),
                m_inputModifiers.testFlag(Qt::ShiftModifier))) {
            event->accept();
            return;
        }

        if (auto* input = g_windowMgr.GetFocusedNpcStringInput()) {
            if (virtualKey == VK_RETURN || virtualKey == VK_ESCAPE) {
                input->HandleKeyDown(virtualKey);
            } else if (virtualKey == VK_BACK) {
                input->OnUtf16Character(u'\b');
            } else if (allowText) {
                for (const QChar unit : event->text()) input->OnUtf16Character(unit.unicode());
            }
            event->accept();
            return;
        }

        if (g_windowMgr.GetFocusedCompanionNameEdit()) {
            if (allowText) {
                if (const auto bytes = ro::EncodeSourceText(event->text().toStdString(), ro::SelectedSourceTextCodePage()))
                    for (const char byte : *bytes) g_windowMgr.OnChar(byte);
            }
            event->accept();
            return;
        }

        if (virtualKey) {
            const unsigned int msg = m_inputModifiers.testFlag(Qt::AltModifier) ? kWmSysKeyDown : kWmKeyDown;
            sendMessage(msg, static_cast<std::uintptr_t>(virtualKey), 0);
        }

        // Shortcut chords must not also type into the active edit control.
        if (allowText) sendText();

        QWindow::keyPressEvent(event);
    }

private:
    void sendMessage(unsigned int msg, std::uintptr_t wParam, std::intptr_t lParam)
    {
        if (m_windowProc) {
            m_windowProc(reinterpret_cast<RoNativeWindowHandle>(this), msg, wParam, lParam);
        }
    }

    bool m_closing = false;
    RoQtPlatformWindowProc m_windowProc;
    Qt::KeyboardModifiers m_inputModifiers{};
};

QGuiApplication* EnsureApplication()
{
    if (!QCoreApplication::instance()) {
#if !RO_PLATFORM_WINDOWS
        const char* qtQpaPlatform = std::getenv("QT_QPA_PLATFORM");
        const bool hasExplicitPlatform = qtQpaPlatform && *qtQpaPlatform;
        const bool isWsl = (std::getenv("WSL_DISTRO_NAME") && *std::getenv("WSL_DISTRO_NAME"))
            || (std::getenv("WSL_INTEROP") && *std::getenv("WSL_INTEROP"));
        if (isWsl && !hasExplicitPlatform) {
            qputenv("QT_QPA_PLATFORM", QByteArrayLiteral("xcb"));
            DbgLog("[QtHost] WSL detected; defaulting QT_QPA_PLATFORM=xcb.\n");
        }
#endif
    }

    if (QCoreApplication::instance()) {
        return qobject_cast<QGuiApplication*>(QCoreApplication::instance());
    }

    static int argc = 1;
    static char arg0[] = "open-midgard";
    static char* argv[] = { arg0, nullptr };
#if RO_PLATFORM_WINDOWS
    return new QGuiApplication(argc, argv);
#else
    return new QApplication(argc, argv);
#endif
}

RoQtMainWindow* AsWindow(RoNativeWindowHandle window)
{
    return reinterpret_cast<RoQtMainWindow*>(window);
}

} // namespace

bool RoQtCreateMainWindow(const char* title,
    int width,
    int height,
    bool fullscreen,
    RoQtPlatformWindowProc windowProc,
    RoNativeWindowHandle* outWindow)
{
    if (!outWindow) {
        return false;
    }

    if (!EnsureApplication()) {
        DbgError("[QtHost] Failed to create QGuiApplication.\n");
        return false;
    }

#if RO_PLATFORM_LINUX
    // Wayland uses the desktop ID. X11 also reads the icon from the window.
    QGuiApplication::setDesktopFileName(QStringLiteral("open-midgard"));
    QGuiApplication::setWindowIcon(QIcon(QStringLiteral(":/icons/open-midgard.png")));
#endif
    RoQtMainWindow* window = new RoQtMainWindow(windowProc);
    window->setTitle(QString::fromUtf8(title ? title : "open-midgard"));
    window->resize((std::max)(width, 1), (std::max)(height, 1));
    window->setCursor(Qt::BlankCursor);
    if (fullscreen) {
        window->showFullScreen();
    } else {
        window->show();
    }

    *outWindow = reinterpret_cast<RoNativeWindowHandle>(window);
    return true;
}

void RoQtDestroyMainWindow(RoNativeWindowHandle window)
{
    RoQtMainWindow* mainWindow = AsWindow(window);
    if (!mainWindow) {
        return;
    }

    // close() would dispatch a second quit request during teardown.
    delete mainWindow;
}

void RoQtProcessEvents()
{
    if (!QCoreApplication::instance()) {
        return;
    }

    QCoreApplication::sendPostedEvents(nullptr, 0);
    QCoreApplication::processEvents(QEventLoop::AllEvents, 0);
}

bool RoQtGetClientRect(RoNativeWindowHandle window, RECT* rect)
{
    RoQtMainWindow* mainWindow = AsWindow(window);
    if (!mainWindow || !rect) {
        return false;
    }

    rect->left = 0;
    rect->top = 0;
    rect->right = mainWindow->width();
    rect->bottom = mainWindow->height();
    return true;
}

bool RoQtScreenToClient(RoNativeWindowHandle window, POINT* point)
{
    RoQtMainWindow* mainWindow = AsWindow(window);
    if (!mainWindow || !point) {
        return false;
    }

    const QPoint local = mainWindow->mapFromGlobal(QPoint(point->x, point->y));
    point->x = local.x();
    point->y = local.y();
    return true;
}

bool RoQtGetCursorPos(POINT* point)
{
    if (!point) {
        return false;
    }

    const QPoint pos = QCursor::pos();
    point->x = pos.x();
    point->y = pos.y();
    return true;
}

bool RoQtIsModifierDown(RoNativeWindowHandle window, int virtualKey)
{
    const auto* mainWindow = AsWindow(window);
    if (!mainWindow) return false;
    const auto modifiers = mainWindow->inputModifiers();
    switch (virtualKey) {
    case kVkShift: return modifiers.testFlag(Qt::ShiftModifier);
    case kVkControl: return modifiers.testFlag(Qt::ControlModifier);
    case kVkMenu: return modifiers.testFlag(Qt::AltModifier);
    default: return false;
    }
}

bool RoQtSetWindowTitle(RoNativeWindowHandle window, const char* title)
{
    RoQtMainWindow* mainWindow = AsWindow(window);
    if (!mainWindow) {
        return false;
    }

    mainWindow->setTitle(QString::fromUtf8(title ? title : "open-midgard"));
    return true;
}

bool RoQtShowWindow(RoNativeWindowHandle window)
{
    RoQtMainWindow* mainWindow = AsWindow(window);
    if (!mainWindow) {
        return false;
    }

    mainWindow->show();
    return true;
}

bool RoQtFocusWindow(RoNativeWindowHandle window)
{
    RoQtMainWindow* mainWindow = AsWindow(window);
    if (!mainWindow) {
        return false;
    }

    mainWindow->requestActivate();
    return true;
}

QWindow* RoQtGetQWindow(RoNativeWindowHandle window)
{
    return AsWindow(window);
}

#endif
