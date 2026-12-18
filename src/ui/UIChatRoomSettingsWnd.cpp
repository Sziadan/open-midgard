#include "UIChatRoomSettingsWnd.h"
#include "PopupLayout.h"
#include "UiSkin.h"
#include "UIWindowMgr.h"
#include "UILoginWnd.h"
#include "main/WinMain.h"
#include "qtui/QtUiRuntime.h"
#include "UiScale.h"
#include <algorithm>
#include "ChatText.h"
#include "core/Globals.h"
#include "core/MannerFilter.h"
#include "core/UiMessageStrings.h"
#include "gamemode/GameMode.h"
#include "gamemode/Mode.h"
#if RO_ENABLE_QT6_UI
#include <QFont>
#include <QFontMetrics>
#include <QGuiApplication>
#include <QImage>
#include <QPainter>
#endif

namespace {
RECT LoginClientRect()
{
    RECT client{0, 0, WINDOW_WIDTH, WINDOW_HEIGHT};
    if (g_hMainWnd) GetClientRect(g_hMainWnd, &client);
    if (IsQtUiRuntimeEnabled()) {
        client.right = UiScaleRawToLogicalCoordinate(client.right);
        client.bottom = UiScaleRawToLogicalCoordinate(client.bottom);
    }
    return client;
}

constexpr int people[]={2,3,5,10,15,20};
bool In(RECT r,int x,int y){return x>=r.left && x<r.right && y>=r.top && y<r.bottom;}
RECT Global(RECT r,const UIWindow& w){r.left+=w.m_x;r.right+=w.m_x;r.top+=w.m_y;r.bottom+=w.m_y;return r;}
void Text(HDC dc,RECT r,const std::string& text,bool wrap=false,u32 rgb=0)
{
    if(r.right<=r.left || r.bottom<=r.top)return;
#if RO_ENABLE_QT6_UI
    QImage image(r.right-r.left,r.bottom-r.top,QImage::Format_ARGB32_Premultiplied);image.fill(Qt::transparent);
    QPainter painter(&image);QFont font("Segoe UI");font.setPixelSize(12);painter.setFont(font);painter.setPen(QColor::fromRgb(rgb));
    painter.drawText(image.rect(),Qt::AlignLeft|Qt::AlignTop|(wrap?Qt::TextWordWrap:Qt::TextSingleLine),QString::fromUtf8(text.c_str()));painter.end();
    AlphaBlendArgbToHdc(dc,r.left,r.top,image.width(),image.height(),reinterpret_cast<const unsigned int*>(image.constBits()),image.width(),image.height());
#else
    shopui::DrawUtf8WindowTextRect(dc,r,text,RGB((rgb>>16)&255,(rgb>>8)&255,rgb&255),DT_LEFT|DT_TOP|DT_NOPREFIX|(wrap?DT_WORDBREAK:DT_SINGLELINE));
#endif
}
RoomSettingsButton Button(const std::string& skin,int id,int x,int y,const char* a,const char* b,const char* c)
{
    RoomSettingsButton result;result.id=id;result.x=x;result.y=y;const char* names[]={a,b,c};
    for(int i=0;i<3;++i){result.bitmaps[i]=LoadUiSkinBitmap(skin,names[i]);result.uris[i]=ChatRoomBitmapUri(result.bitmaps[i]);}
    return result;
}
void PaintButton(HDC dc,const UIWindow& owner,const RoomSettingsButton& button,int state)
{
    const auto bounds=Global(button.Bounds(),owner);const auto& image=button.bitmaps[state];
    if(image.IsValid())shopui::DrawBitmapPixelsTransparent(dc,image,{bounds.left,bounds.top,bounds.left+image.width,bounds.top+image.height});
    else {
        const int shade=state==2?180:210;shopui::FillRectColor(dc,bounds,RGB(shade,shade,shade));
        const char* label=button.id==118 || button.id==121?"OK":button.id==119 || button.id==122?"Cancel":button.id==135?"x":"v";
        Text(dc,bounds,label);
    }
}
}

RECT RoomSettingsButton::Bounds() const
{
    int width=0,height=0;for(const auto& bitmap:bitmaps)if(bitmap.IsValid()){
        width=(std::max)(width,bitmap.width);height=(std::max)(height,bitmap.height);
    }
    if(!width)width=id==135 || id==162 || id==163?12:42;
    if(!height)height=id==135?12:id==162 || id==163?16:20;
    return {x,y,x+width,y+height};
}
UIChatRoomSettingsWnd::UIChatRoomSettingsWnd(bool change):m_change(change)
{
    m_id=change?30:27;Create(320,180);const auto client=g_windowMgr.GetChatClientRect();
    Move(std::clamp<int>((client.right-640)/2+185, 0, std::max<int>(0, client.right-m_w)),
         std::clamp<int>(300*client.bottom/480, 0, std::max<int>(0, client.bottom-m_h)));
    ro::UiMessageStrings table;table.Load();m_caption=table.Get(change?126:125,change?"Room settings":"Create room");
    m_suffix=table.Get(131," people");
    const auto first = m_suffix.find_first_not_of(" \t");
    if (first != std::string::npos) {
        const auto suffix = m_suffix.substr(first, m_suffix.find_last_not_of(" \t.") - first + 1);
        if (_stricmp(suffix.c_str(), "ppl") == 0 || _stricmp(suffix.c_str(), "people") == 0)
            m_suffix = " people";
    }
    m_classLabel=table.Get(130,"Chat room");
    m_publicLabel=table.Get(201,"Public");m_privateLabel=table.Get(200,"Private");
    RefreshSkin(ReadSelectedUiSkin());
}
void UIChatRoomSettingsWnd::RefreshSkin(const std::string& skin)
{
    m_titlebar=LoadUiSkinBitmap(skin,"basic_interface\\titlebar_fix.bmp");m_background=LoadUiSkinBitmap(skin,"basic_interface\\chatwin0_bg.bmp");
    m_titlebarUri=ChatRoomBitmapUri(m_titlebar);m_backgroundUri=ChatRoomBitmapUri(m_background);
    m_buttons={Button(skin,118,212,148,"btn_ok.bmp","btn_ok_a.bmp","btn_ok_b.bmp"),
        Button(skin,119,262,148,"btn_cancel.bmp","btn_cancel_a.bmp","btn_cancel_b.bmp"),
        Button(skin,135,302,3,"basic_interface\\sys_close_off.bmp","basic_interface\\sys_close_on.bmp","basic_interface\\sys_close_on.bmp"),
        Button(skin,162,156,58,"basic_interface\\txtbox_btn_a.bmp","basic_interface\\txtbox_btn_b.bmp","basic_interface\\txtbox_btn_c.bmp"),
        Button(skin,163,292,58,"basic_interface\\txtbox_btn_a.bmp","basic_interface\\txtbox_btn_b.bmp","basic_interface\\txtbox_btn_c.bmp")};
    Invalidate();
}
const RoomSettingsButton* UIChatRoomSettingsWnd::GetButton(int id) const
{
    for(const auto& button:m_buttons)if(button.id==id)return &button;return nullptr;
}
std::string UIChatRoomSettingsWnd::GetPeopleLabel(int index) const
{
    index=index<0?m_displayPeople:index;
    return index>=0 && index<6?std::to_string(people[index])+m_suffix:std::string();
}
void UIChatRoomSettingsWnd::ChoosePeople(int index)
{
    if(index<0 || index>=6)return;m_people=people[index];m_displayPeople=index;DismissPopup();Invalidate();
}
void UIChatRoomSettingsWnd::SetTitleText(const std::string& text){m_title=ro::chat::CleanInput(text,36,36);m_pendingUtf8.clear();m_selectTitle=false;Invalidate();}
void UIChatRoomSettingsWnd::SetPasswordText(const std::string& text){m_password=ro::chat::CleanInput(text,8,8);m_pendingUtf8.clear();Invalidate();}
void UIChatRoomSettingsWnd::SetPrivate(bool privacy){m_private=privacy;Invalidate();}
void UIChatRoomSettingsWnd::SetInfo(const ro::chat::RoomInfo& info)
{
    m_people=info.maxNumPeople;m_displayPeople=5; // Source prefill displays the last label, independently of the loaded maximum.
    SetTitleText(std::string(info.title.c_str()));SetPasswordText(std::string(info.pass.c_str()));m_private=info.roomType==0;
    m_passwordFocused=false;m_selectTitle=true;g_windowMgr.m_editWindow=this;Invalidate();
}
RECT UIChatRoomSettingsWnd::GetPopupBounds() const
{
    if (m_popup < 0) return {};
    const RECT field = Global(GetComboBounds(m_popup ? 163 : 162), *this);
    const int width = field.right - field.left, height = m_popup ? 16 : 48;
    const auto pt = popupLayout::place(field, width, height, g_windowMgr.GetChatClientRect());
    return {pt.x - m_x, pt.y - m_y, pt.x - m_x + width, pt.y - m_y + height};
}
RECT UIChatRoomSettingsWnd::GetComboBounds(int id) const
{
    return id == 162 ? RECT{76,54,172,78} : RECT{212,54,308,78};
}
int UIChatRoomSettingsWnd::ComboAt(int localX, int localY) const
{
    if (In(GetComboBounds(162), localX, localY)) return 162;
    if (In(GetComboBounds(163), localX, localY)) return 163;
    return 0;
}
bool UIChatRoomSettingsWnd::SubmitInput()
{
    int error=-1;auto& filter=ro::GetMannerFilter();
    if(m_title.empty())error=13;
    else {filter.EnsureLoaded();if(filter.IsBadUtf8Sentence(m_title))error=14;
        else if(g_serviceType==ServiceAmerica && std::any_of(m_title.begin(),m_title.end(),[](unsigned char c){return c>=0x80;}))error=190;
        else if(m_private && m_password.size()<4)error=m_password.empty()?15:16;}
    if(error>=0){g_windowMgr.ShowRoomValidationMessage(error);return false;}
    ro::chat::RoomInfo info{m_title,m_password,m_private?0:1,0,m_people,0xffffffffu};
    const bool sent=g_modeMgr.SendMsg(m_change?49:48,reinterpret_cast<msgparam_t>(&info),0,0)!=0;
    g_windowMgr.DeleteWindow(this);return sent;
}
void UIChatRoomSettingsWnd::Activate(int id)
{
    if(id==118){SubmitInput();return;}
    if(id==119 || id==135){g_windowMgr.DeleteWindow(this);return;}
    if (id == 162 || id == 163) {
        g_windowMgr.CloseSourceCombo();
        g_windowMgr.m_editWindow = this;
        m_popup = id == 162 ? 0 : 1;
        m_popupFirst = 0;
        m_popupSelection = 0;
        Invalidate();
    }
}

bool UIChatRoomSettingsWnd::IsPopupAtPoint(int x, int y) const
{
    return m_popup >= 0 && In(GetPopupBounds(), x - m_x, y - m_y);
}

void UIChatRoomSettingsWnd::DismissPopup()
{
    if (m_popup < 0) {
        return;
    }
    m_popup = -1;
    m_popupFirst = 0;
    m_popupSelection = -1;
    m_popupPressed = -1;
    Invalidate();
}

void UIChatRoomSettingsWnd::SetShow(int show)
{
    UIWindow::SetShow(show);
    if (!show) {
        DismissPopup();
    }
}

void UIChatRoomSettingsWnd::MovePopupSelection(int delta)
{
    const int last = m_popup == 0 ? 5 : 0;
    m_popupSelection = std::clamp(m_popupSelection + delta, 0, last);
    m_popupFirst = std::clamp(m_popupFirst, (std::max)(0, m_popupSelection - 2), m_popupSelection);
    Invalidate();
}
void UIChatRoomSettingsWnd::CancelPointerCapture()
{
    m_pressed=0;m_popupPressed=-1;m_dragging=false;
    if(g_windowMgr.m_captureWindow==this)g_windowMgr.m_captureWindow=nullptr;Invalidate();
}
void UIChatRoomSettingsWnd::OnLBtnDown(int x,int y)
{
    g_windowMgr.m_editWindow=this;const int localX=x-m_x,localY=y-m_y;
    if(IsPopupAtPoint(x,y)){m_popupPressed=m_popupFirst+(localY-GetPopupBounds().top)/16;m_popupSelection=m_popupPressed;Invalidate();return;}
    if (const int combo = ComboAt(localX, localY)) {
        if (m_popup == (combo == 162 ? 0 : 1)) {
            DismissPopup();
            return;
        }
        DismissPopup();
        m_pressed = combo;
        Invalidate();
        return;
    }
    DismissPopup();
    for(const auto& button:m_buttons)if(In(button.Bounds(),localX,localY)){m_pressed=button.id;Invalidate();return;}
    const bool password = In(GetPasswordBounds(),localX,localY);
    if(password || In(GetTitleBounds(),localX,localY)){
        if(m_passwordFocused != password)m_pendingUtf8.clear();
        m_passwordFocused=password;
        if(!password)m_selectTitle=false;
        Invalidate();
        return;
    }
    if(In(GetPrivacyBounds(),localX,localY)){SetPrivate(localX>=GetPrivacySplit());return;}
    m_dragging=true;m_startX=x;m_startY=y;m_oldX=m_x;m_oldY=m_y;
}
void UIChatRoomSettingsWnd::OnLBtnUp(int x,int y)
{
    const int pressed=m_pressed,row=m_popupPressed;const int popup=m_popup;
    const int localX=x-m_x,localY=y-m_y;
    const auto* button=GetButton(pressed);
    const bool activate=button && (In(button->Bounds(),localX,localY) || ComboAt(localX,localY)==pressed);
    const bool choose=row>=0 && popup>=0 && In(GetPopupBounds(),x-m_x,y-m_y) && row==m_popupFirst+(y-m_y-GetPopupBounds().top)/16;
    CancelPointerCapture();
    if(choose){SendMsg(nullptr,39,row,0,0);return;}
    if(activate)Activate(pressed);
}
void UIChatRoomSettingsWnd::OnMouseHover(int x,int y)
{
    if (m_popup >= 0) {
        const int row = IsPopupAtPoint(x, y) ? m_popupFirst + (y - m_y - GetPopupBounds().top) / 16 : -1;
        if (row != m_popupSelection) {
            m_popupSelection = row;
            Invalidate();
        }
    }
    const int localX=x-m_x,localY=y-m_y;
    int hover=ComboAt(localX,localY);
    if(!hover)for(const auto& button:m_buttons)if(In(button.Bounds(),localX,localY)){hover=button.id;break;}
    if(hover!=m_hover){m_hover=hover;Invalidate();}
}
void UIChatRoomSettingsWnd::OnMouseMove(int x,int y){if(m_dragging)Move(m_oldX+x-m_startX,m_oldY+y-m_startY);OnMouseHover(x,y);}
void UIChatRoomSettingsWnd::OnWheel(int delta){if(m_popup==0){m_popupFirst=std::clamp(m_popupFirst+(delta<0?1:-1),0,3);Invalidate();}}
void UIChatRoomSettingsWnd::OnChar(char c)
{
    const auto byte=static_cast<unsigned char>(c);auto& input=m_passwordFocused?m_password:m_title;
    const auto append=[&](const std::string& value){if(!m_passwordFocused && m_selectTitle){input.clear();m_selectTitle=false;}
        input=ro::chat::CleanInput(input+value,m_passwordFocused?8:36,m_passwordFocused?8:36);};
    if(byte<0x80){m_pendingUtf8.clear();if(c=='\r' || c=='\n')return;
        if(c=='\b'){if(!m_passwordFocused && m_selectTitle){input.clear();m_selectTitle=false;}else ro::chat::EraseLastCharacter(input);}
        else if(byte>=32)append(std::string(1,c));}
    else if(byte>=0xc2 && byte<=0xf4)m_pendingUtf8.assign(1,c);
    else if(byte>=0x80 && byte<=0xbf && !m_pendingUtf8.empty()){
        m_pendingUtf8+=c;const auto first=static_cast<unsigned char>(m_pendingUtf8[0]);const std::size_t count=first<0xe0?2:first<0xf0?3:4;
        if(m_pendingUtf8.size()==count){append(m_pendingUtf8);m_pendingUtf8.clear();}
    }else m_pendingUtf8.clear();Invalidate();
}
void UIChatRoomSettingsWnd::OnKeyDown(int key)
{
    if (m_popup >= 0) {
        switch (key) {
        case VK_UP: SendMsg(nullptr, 18, 0, 0, 0); return;
        case VK_DOWN: SendMsg(nullptr, 19, 0, 0, 0); return;
        case VK_RETURN: SendMsg(nullptr, 39, m_popupSelection, 0, 0); return;
        case VK_ESCAPE: DismissPopup(); return;
        }
    }
    if(key==VK_RETURN){SubmitInput();return;}
    if(key==VK_TAB){m_passwordFocused=!m_passwordFocused;m_pendingUtf8.clear();Invalidate();}
    // Source default cancel117 has no matching room-make/change branch.
}
msgresult_t UIChatRoomSettingsWnd::SendMsg(UIWindow*,int msg,msgparam_t value,msgparam_t,msgparam_t)
{
    if(msg==34 && value){SetInfo(*reinterpret_cast<const ro::chat::RoomInfo*>(value));return 0;}
    if(msg==6){Activate(static_cast<int>(value));return 0;}
    if (m_popup >= 0) {
        if (msg == 18 || msg == 19) {
            MovePopupSelection(msg == 18 ? -1 : 1);
        } else if (msg == 39) {
            if (m_popup == 0) {
                ChoosePeople(static_cast<int>(value));
            }
            DismissPopup();
        }
    }
    return 0;
}
void UIChatRoomSettingsWnd::OnDraw()
{
    auto dc=AcquireDrawTarget();if(!dc)return;const int saved=SaveDC(dc);IntersectClipRect(dc,m_x,m_y,m_x+m_w,m_y+m_h);
    shopui::FillRectColor(dc,{m_x,m_y,m_x+m_w,m_y+m_h},RGB(232,232,232));
    Text(dc,Global({12,29,74,49},*this),"Title");
    Text(dc,Global({12,58,74,78},*this),"Limit");
    Text(dc,Global({180,58,211,78},*this),"Type");
    Text(dc,Global({12,87,74,107},*this),"Access");
    Text(dc,Global({12,116,74,136},*this),"Password");
    if(m_titlebar.IsValid())shopui::DrawBitmapPixelsTransparent(dc,m_titlebar,{m_x,m_y,m_x+m_titlebar.width,m_y+m_titlebar.height});
    Text(dc,Global({9,4,284,19},*this),m_caption,false,0xffffff);Text(dc,Global({8,3,283,18},*this),m_caption);
    const auto field = [&](RECT r, const std::string& value) {
        shopui::FillRectColor(dc,Global(r,*this),RGB(242,242,242));
        r.left+=5;r.top+=4;
        Text(dc,Global(r,*this),value);
    };
    field(GetTitleBounds(),m_title);
    field(GetPasswordBounds(),std::string(m_password.size(),'*'));
    field(GetComboBounds(162),GetPeopleLabel());
    field(GetComboBounds(163),m_classLabel);
    Text(dc,Global({80,87,190,107},*this),std::string(m_private?"o ":"* ")+m_publicLabel);
    Text(dc,Global({196,87,307,107},*this),std::string(m_private?"* ":"o ")+m_privateLabel);
    for(const auto& button:m_buttons)PaintButton(dc,*this,button,m_pressed==button.id?2:m_hover==button.id?1:0);
    if (m_popup >= 0) {
        const auto popup = Global(GetPopupBounds(), *this);
        shopui::FillRectColor(dc, popup, RGB(255, 255, 255));
        for (int row = 0; row < (m_popup ? 1 : 3); ++row) {
            const int index = m_popupFirst + row;
            RECT bounds{popup.left, popup.top + 16 * row, popup.right, popup.top + 16 * (row + 1)};
            if (index == m_popupSelection) {
                shopui::FillRectColor(dc, bounds, RGB(50, 200, 200));
            }
            bounds.left += 2;
            Text(dc, bounds, m_popup ? m_classLabel : GetPeopleLabel(index));
        }
    }
    RestoreDC(dc,saved);ReleaseDrawTarget(dc);
}

UIChatRoomMessageBox::UIChatRoomMessageBox(std::string text,int messageId):m_text(std::move(text)),m_messageId(messageId),m_previousEdit(g_windowMgr.m_editWindow)
{
    Create(280,120);const auto client=g_windowMgr.GetChatClientRect();Move((client.right-640)/2+185,(client.bottom-480)/2+180);
    m_ok=Button(ReadSelectedUiSkin(),118,189,96,"btn_ok.bmp","btn_ok_a.bmp","btn_ok_b.bmp");
}
void UIChatRoomMessageBox::ConfigureConfirmation(UIWindow* owner,std::function<void(bool)> completion)
{
    m_sourceOwner=owner;m_completion=std::move(completion);
    const auto skin=ReadSelectedUiSkin();
    m_ok=Button(skin,121,150,96,"btn_ok.bmp","btn_ok_a.bmp","btn_ok_b.bmp");
    m_cancel=Button(skin,122,215,96,"btn_cancel.bmp","btn_cancel_a.bmp","btn_cancel_b.bmp");
}
void UIChatRoomMessageBox::ConfigureLoginError()
{
    const auto client = LoginClientRect();
    if (client.right <= 0 || client.bottom <= 0) return;
    m_loginClientWidth = client.right;
    m_loginClientHeight = client.bottom;
    const int width = (std::min)(380, (std::max)(120, m_loginClientWidth - 16));
    int textHeight = 100;
#if RO_ENABLE_QT6_UI
    if (qobject_cast<QGuiApplication*>(QCoreApplication::instance())) {
        QFont font("Segoe UI");
        font.setPixelSize(12);
        textHeight = QFontMetrics(font).boundingRect(0, 0, width - 48, 0,
            Qt::TextWrapAnywhere | Qt::TextWordWrap, QString::fromStdString(m_text)).height();
    }
#endif
    const RECT button = m_ok.Bounds();
    const int footer = button.bottom - button.top + 20;
    const int available = (std::max)(32, m_loginClientHeight - 16 - 28 - footer);
    m_bodyHeight = (std::min)(available, (std::max)(60, textHeight + 24));
    m_maxScroll = (std::max)(0, textHeight + 24 - m_bodyHeight);
    m_scrollOffset = (std::min)(m_scrollOffset, m_maxScroll);
    m_ok.x = (width - (button.right - button.left)) / 2;
    m_ok.y = 28 + m_bodyHeight + 10;
    Resize(width, 28 + m_bodyHeight + footer);
    Move((m_loginClientWidth - m_w) / 2, (m_loginClientHeight - m_h) / 2);
}

void UIChatRoomMessageBox::OnProcess()
{
    UIWindow::OnProcess();
    if (!m_loginClientWidth) return;
    const auto client = LoginClientRect();
    if (client.right != m_loginClientWidth || client.bottom != m_loginClientHeight)
        ConfigureLoginError();
}

void UIChatRoomMessageBox::OnWheel(int delta)
{
    if (!m_maxScroll || !delta) return;
    m_scrollOffset = (std::clamp)(m_scrollOffset + (delta > 0 ? -36 : 36), 0, m_maxScroll);
    Invalidate();
}

void UIChatRoomMessageBox::SetMessageBodyHeight(int height)
{
    const int delta = height - m_bodyHeight;
    m_bodyHeight = height;
    m_ok.y += delta;
    m_cancel.y += delta;
    Resize(m_w, m_h + delta);
}
void UIChatRoomMessageBox::Dismiss(bool accepted)
{
    auto completion=std::move(m_completion);
    Close();
    if(completion)completion(accepted);
}
void UIChatRoomMessageBox::Close()
{
    const auto previous = m_previousEdit;
    const bool loginError = m_loginClientWidth != 0;
    g_windowMgr.DeleteWindow(this);
    // Qt login edits are owned by UILoginWnd outside the native child list.
    if (loginError && g_windowMgr.m_loginWnd)
        g_windowMgr.m_loginWnd->RestoreFieldFocus();
    else if (g_windowMgr.ContainsWindow(previous))
        g_windowMgr.m_editWindow = previous;
}
void UIChatRoomMessageBox::CancelPointerCapture(){m_pressed=m_cancelPressed=m_dragging=false;if(g_windowMgr.m_captureWindow==this)g_windowMgr.m_captureWindow=nullptr;Invalidate();}
void UIChatRoomMessageBox::OnLBtnDown(int x,int y)
{
    if(In(m_ok.Bounds(),x-m_x,y-m_y)){m_pressed=true;Invalidate();return;}
    if(HasCancel() && In(m_cancel.Bounds(),x-m_x,y-m_y)){m_cancelPressed=true;Invalidate();return;}
    if(In({10,22,m_w-10,22+m_bodyHeight},x-m_x,y-m_y))return;
    m_dragging=true;m_startX=x;m_startY=y;m_oldX=m_x;m_oldY=m_y;
}
void UIChatRoomMessageBox::OnLBtnUp(int x,int y){const bool ok=m_pressed && In(m_ok.Bounds(),x-m_x,y-m_y),cancel=m_cancelPressed && In(m_cancel.Bounds(),x-m_x,y-m_y);CancelPointerCapture();if(ok || cancel)Dismiss(ok);}
void UIChatRoomMessageBox::OnMouseMove(int x,int y){if(m_dragging)Move(m_oldX+x-m_startX,m_oldY+y-m_startY);}
void UIChatRoomMessageBox::OnKeyDown(int key){if(key==VK_RETURN || key==VK_ESCAPE)Dismiss(key==VK_RETURN || !HasCancel());}
void UIChatRoomMessageBox::OnDraw()
{
    auto dc=AcquireDrawTarget();if(!dc)return;shopui::FillRectColor(dc,{m_x,m_y,m_x+m_w,m_y+m_h},RGB(232,232,232));
    shopui::FillRectColor(dc,Global({10,22,m_w-10,22+m_bodyHeight},*this),RGB(242,242,242));Text(dc,Global({10,22,m_w-10,22+m_bodyHeight},*this),m_text,true);
    PaintButton(dc,*this,m_ok,m_pressed?2:0);if(HasCancel())PaintButton(dc,*this,m_cancel,m_cancelPressed?2:0);ReleaseDrawTarget(dc);
}
