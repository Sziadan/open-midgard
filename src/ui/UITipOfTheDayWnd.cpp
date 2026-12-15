#include "UITipOfTheDayWnd.h"
#include "UiSkin.h"
#include "ChatScrollBarUi.h"
#include "NpcDialogColoredText.h"
#include "UIWindowMgr.h"
#include "core/Globals.h"
#include "core/SourceLanguageCharset.h"
#include "core/SourceTextCodec.h"
#include "core/TipOfTheDay.h"
#include "core/UiMessageStrings.h"
#include <algorithm>
#include <climits>
#include <cstdlib>
#include <cstring>
#include <string_view>
#if RO_ENABLE_QT6_UI
#include <QFont>
#include <QFontMetrics>
#include <QImage>
#include <QPainter>
#endif

namespace {
int TipCarriageReturnAdvance()
{
#if RO_PLATFORM_WINDOWS
    static const int advance = [] {
        HDC dc = GetDC(nullptr);
        if (!dc) return 0;
#if RO_ENABLE_QT6_UI
        HFONT font = CreateFontW(-12, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
            OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, DEFAULT_QUALITY, DEFAULT_PITCH, L"Segoe UI");
#else
        HFONT font = shopui::GetUiFont();
#endif
        SIZE size{};
        if (font) {
            HGDIOBJ oldFont = SelectObject(dc, font);
            if (oldFont && oldFont != HGDI_ERROR) {
                GetTextExtentPoint32W(dc, L"\r", 1, &size);
                SelectObject(dc, oldFont);
            }
#if RO_ENABLE_QT6_UI
            DeleteObject(font);
#endif
        }
        ReleaseDC(nullptr, dc);
        return static_cast<int>(size.cx);
    }();
    return advance;
#else
    return 0;
#endif
}

int Hex(char c){return c>='0' && c<='9'?c-'0':c>='a' && c<='f'?c-'a'+10:c>='A' && c<='F'?c-'A'+10:-1;}
bool ColorMark(const std::string& text,std::size_t at,u32* color=nullptr)
{
    if(at+7>text.size() || text[at]!='^')return false;u32 value=0;
    for(std::size_t i=1;i<7;++i){const int digit=Hex(text[at+i]);if(digit<0)return false;value=value*16+digit;}
    if(color)*color=value;return true;
}
std::size_t Next(const std::string& text, std::size_t at, int codePage)
{
    if(codePage==65001){auto next=at+1;while(next<text.size() && (static_cast<u8>(text[next])&0xc0)==0x80)++next;return next;}
#if RO_PLATFORM_WINDOWS
    const auto* next = CharNextExA(static_cast<WORD>(codePage), text.c_str()+at, 0);
    return std::clamp(static_cast<std::size_t>(next-text.c_str()), at+1, text.size());
#else
    return at+1;
#endif
}
bool CharsetMark(std::string_view text, std::size_t at)
{
    return g_multiLang && at + 2 < text.size() && text[at] == '|'
        && Hex(text[at+1]) >= 0 && Hex(text[at+2]) >= 0;
}
std::size_t FirstCharsetMark(std::string_view text)
{
    for (std::size_t at = text.find('|'); at != std::string_view::npos; at = text.find('|', at+1)) {
        if (CharsetMark(text, at)) return at;
    }
    return std::string_view::npos;
}
int MarkerCodePage(std::string_view text, std::size_t at)
{
    return ro::chat::SourceCodePageForCharset(Hex(text[at+1]) * 16 + Hex(text[at+2]));
}
std::string Utf8(std::string_view raw, int codePage)
{
    if (codePage == 65001) return std::string(raw);
    if (const auto decoded = ro::DecodeSourceText(raw, codePage)) return *decoded;
#if RO_PLATFORM_WINDOWS
    if(!raw.empty() && raw.size() <= INT_MAX){
        const UINT page=codePage>0?static_cast<UINT>(codePage):CP_ACP;
        const int n=MultiByteToWideChar(page,0,raw.data(),static_cast<int>(raw.size()),nullptr,0);
        if(n>0){std::wstring wide(n,L'\0');MultiByteToWideChar(page,0,raw.data(),static_cast<int>(raw.size()),wide.data(),n);
            const int size=WideCharToMultiByte(CP_UTF8,0,wide.data(),n,nullptr,0,nullptr,nullptr);
            std::string out(size,'\0');WideCharToMultiByte(CP_UTF8,0,wide.data(),n,out.data(),size,nullptr,nullptr);return out;}
    }
#endif
    return std::string(raw);
}
void DrawRow(HDC dc,RECT rect,const TipTextRow& row)
{
    if(rect.right<=rect.left || rect.bottom<=rect.top)return;
#if RO_ENABLE_QT6_UI
    QImage image(rect.right-rect.left,rect.bottom-rect.top,QImage::Format_ARGB32_Premultiplied);image.fill(Qt::transparent);
    QPainter painter(&image);
    int x = 0;
    for (const auto& span : row) {
        if (!span.text.empty()) {
            QFont font(QString::fromLatin1(span.FontFamily()));
            font.setPixelSize(12);
            painter.setFont(font);
            painter.setPen(QColor::fromRgb(span.color));
            const auto text = QString::fromUtf8(span.text.c_str());
            painter.drawText(QRect(x, 0, image.width()-x, image.height()), Qt::AlignLeft|Qt::AlignTop|Qt::TextSingleLine, text);
            x += QFontMetrics(font).horizontalAdvance(text);
        }
        x += span.blankAdvance;
        if (x >= image.width()) break;
    }
    painter.end();AlphaBlendArgbToHdc(dc,rect.left,rect.top,image.width(),image.height(),reinterpret_cast<const unsigned int*>(image.constBits()),image.width(),image.height());
#elif RO_PLATFORM_WINDOWS
    const int saved = SaveDC(dc);
    if (!saved) return;
    SelectObject(dc, shopui::GetUiFont());
    SetBkMode(dc, TRANSPARENT);
    int x = rect.left;
    for (const auto& span : row) {
        if (!span.text.empty()) {
            const int bytes = static_cast<int>(span.text.size());
            const int count = MultiByteToWideChar(CP_UTF8, 0, span.text.data(), bytes, nullptr, 0);
            if (count > 0) {
                std::wstring text(count, L'\0');
                MultiByteToWideChar(CP_UTF8, 0, span.text.data(), bytes, text.data(), count);
                SetTextColor(dc, RGB((span.color>>16)&255, (span.color>>8)&255, span.color&255));
                ExtTextOutW(dc, x, rect.top, ETO_CLIPPED, &rect, text.data(), count, nullptr);
                SIZE size{};
                GetTextExtentPoint32W(dc, text.data(), count, &size);
                x += size.cx;
            }
        }
        x += span.blankAdvance;
        if (x >= rect.right) break;
    }
    RestoreDC(dc, saved);
#endif
}
}

UITipTextViewer::UITipTextViewer(){Create(260,125);}
void UITipTextViewer::SetLines(const std::string& heading, const std::vector<std::string>& lines, int codePage)
{
    m_items.clear();m_rows.clear();m_offset=0;m_scrollPressed=false;u32 color=0;
    const auto appendLine = [&](const std::string& line, int sourcePage) {
        const std::string text(line.c_str());
        auto items = SplitSourceColoredRows(text, 38, false, sourcePage);
        const auto firstMark = FirstCharsetMark(text);
        if (firstMark != std::string_view::npos) {
            for (std::size_t i = 1; i < items.size(); ++i) {
                const std::size_t at = ColorMark(items[i], 0) ? 7 : 0;
                items[i].insert(at, text, firstMark, 3);
            }
        }
        for (auto& item : items) {
            const auto marker = FirstCharsetMark(item);
            const int defaultPage = marker == std::string_view::npos ? sourcePage : MarkerCodePage(item, marker);
            int page = defaultPage;
            TipTextRow row;
            std::size_t start = 0;
            const auto appendText = [&](std::size_t end) {
                if (end > start) row.push_back({Utf8(std::string_view(item).substr(start, end-start), page), color, 0, page});
            };
            for (std::size_t i = 0; i < item.size();) {
                u32 next;
                if (ColorMark(item, i, &next)) {
                    appendText(i);
                    color = next;
                    // TextOutWithDecoration reapplies the row's first tag to each color run.
                    page = defaultPage;
                    i += 7;
                    start = i;
                } else if (CharsetMark(item, i)) {
                    appendText(i);
                    page = MarkerCodePage(item, i);
                    i += 3;
                    start = i;
                } else if (item[i] == '\r') {
                    // The original TextOutW draws one baseline and advances past CR without ink.
                    appendText(i);
                    row.push_back({{}, color, TipCarriageReturnAdvance()});
                    start = ++i;
                } else {
                    i = Next(item, i, page);
                }
            }
            appendText(item.size());
            m_items.push_back(std::move(item));
            m_rows.push_back(std::move(row));
        }
    };
    appendLine(heading, g_codePage);
    for (const auto& line : lines) appendLine(line, codePage ? codePage : g_codePage);
    Invalidate();
}
ro::chat::ScrollBar UITipTextViewer::GetScrollBar() const
{
    ro::chat::ScrollBar bar;bar.axis=m_h;bar.page=m_h/18;bar.total=static_cast<int>((std::min)(m_items.size(),static_cast<std::size_t>(INT_MAX)));
    bar.maximum=(std::max)(0,bar.total-bar.page);bar.position=m_offset;return bar;
}
int UITipTextViewer::Scroll(int delta)
{
    // UIListBox44C650: ADD32, signed lower clamp, unsigned upper comparison.
    // Direct messages can move a short list even while its bar is hidden.
    const int old=m_offset;const u32 bits=static_cast<u32>(old)+static_cast<u32>(delta);
    s32 value;std::memcpy(&value,&bits,sizeof(value));m_offset=(std::max)(0,static_cast<int>(value));
    const u32 available=static_cast<u32>(m_items.size())-static_cast<u32>(m_h/18);
    if(static_cast<u32>(m_offset)>available){s32 upper;std::memcpy(&upper,&available,sizeof(upper));m_offset=upper;}
    Invalidate();return m_offset-old;
}
void UITipTextViewer::CancelPointerCapture(){m_scrollPressed=false;}
void UITipTextViewer::OnLBtnDown(int x,int y)
{
    const auto bar=GetScrollBar();const auto hit=bar.Hit(x-m_x-(m_w-13),y-m_y);
    if(hit==ro::chat::ScrollHit::Thumb){m_scrollPressed=true;m_drag.Begin(y);}
    else Scroll(bar.Step(hit));
}
void UITipTextViewer::OnMouseMove(int,int y){if(m_scrollPressed){const int old=m_offset;Scroll(m_drag.Request(y,GetScrollBar()));m_drag.Applied(old,m_offset);}}
void UITipTextViewer::OnWheel(int delta){if(GetScrollBar().maximum>0)Scroll(delta>=0?-3:3);}
msgresult_t UITipTextViewer::SendMsg(UIWindow*,int msg,msgparam_t value,msgparam_t,msgparam_t)
{
    if(msg==7)return Scroll(static_cast<int>(value));
    if(msg==9)return Scroll(1-m_h/18);if(msg==10)return Scroll(m_h/18-1);
    if(msg==18 || msg==19){if(GetScrollBar().maximum>0)Scroll(msg==18?-1:1);return 0;}return 0;
}
void UITipTextViewer::OnDraw()
{
    auto dc=AcquireDrawTarget();if(!dc)return;const int saved=SaveDC(dc);IntersectClipRect(dc,m_x,m_y,m_x+m_w,m_y+m_h);
    shopui::FillRectColor(dc,{m_x,m_y,m_x+m_w,m_y+m_h},RGB(255,255,255));const auto bar=GetScrollBar();
    for(int i=0;i<bar.page && i+m_offset<static_cast<int>(m_rows.size());++i)DrawRow(dc,{m_x+3,m_y+4+18*i,m_x+m_w-(bar.maximum>0?13:0),m_y+4+18*i+14},m_rows[i+m_offset]);
    if(bar.maximum>0){const RECT rail{m_x+m_w-13,m_y,m_x+m_w,m_y+m_h};ro::chat::DrawScrollBar(dc,rail,ro::chat::ScrollLayout(rail,bar).thumb,13);}
    RestoreDC(dc,saved);ReleaseDrawTarget(dc);
}

UITipOfTheDayWnd::UITipOfTheDayWnd()
{
    m_id=38;m_defPushId=180;m_defCancelPushId=117;Create(280,180);ro::UiMessageStrings table;table.Load();
    const auto skin=ReadSelectedUiSkin();
    m_title = Utf8(table.Get(174, "Tip of the Day"), g_codePage);
    RefreshFrameSkin(skin);
    const char* bases[]={"btn_back","btn_next","btn_close"};const char* labels[]={"Back","Next","Close"};const int ids[]={180,152,135};
    for(int i=0;i<3;++i){const auto base=std::string(bases[i]);m_buttons[i]=new UIFriendOptionButton(ids[i],(base+".bmp").c_str(),(base+"_a.bmp").c_str(),(base+"_b.bmp").c_str(),42,20,skin);
        m_buttons[i]->m_text=labels[i];m_buttons[i]->Move(144+45*i,156);AddChild(m_buttons[i]);}
    m_viewer=new UITipTextViewer();m_viewer->Move(10,22);AddChild(m_viewer);
    m_startup=new UIFriendOptionCheckBox(Utf8(table.Get(176,""),g_codePage),g_showTipsAtStartup!=0,144-10-8,skin);m_startup->Move(10,164);AddChild(m_startup);
    const auto count=g_tipOfTheDay.GetNumTip();if(count){m_index=static_cast<int>(static_cast<std::size_t>(std::rand())%count);ShowCurrentTip();}
}
void UITipOfTheDayWnd::RefreshSkin(const std::string& skin)
{
    for (auto* button : m_buttons) button->RefreshSkin(skin);
    m_startup->RefreshSkin(skin);
    RefreshFrameSkin(skin);
    Invalidate();
}

void UITipOfTheDayWnd::RefreshFrameSkin(const std::string& skin)
{
    const char* names[] = {"titlebar_left.bmp", "titlebar_right.bmp", "titlebar_mid.bmp",
        "itemwin_left.bmp", "itemwin_right.bmp", "btnbar_left2.bmp", "btnbar_right2.bmp",
        "btnbar_mid2.bmp", "itemwin_mid.bmp"};
    for (std::size_t i = 0; i < m_frame.size(); ++i) {
        const auto path = std::string("basic_interface\\") + names[i];
        m_frame[i] = LoadUiSkinBitmap(skin, path.c_str());
        m_frameUris[i] = ChatRoomBitmapUri(m_frame[i]);
    }

    const auto chip = LoadUiSkinBitmap(skin, "colorchip.bmp", false);
    m_frameColor = chip.IsValid() && chip.width > 2 && chip.height > 2
        ? chip.pixels[2 * chip.width + 2] & 0x00ffffffu : 0xe8e8e8u;
}

bool UITipOfTheDayWnd::HasFrameArtwork() const
{
    return std::all_of(m_frame.begin(), m_frame.end(), [](const auto& bitmap) { return bitmap.IsValid(); });
}

std::vector<TipFramePiece> UITipOfTheDayWnd::GetFramePieces() const
{
    std::vector<TipFramePiece> pieces;
    const auto add = [&](std::size_t index, int x, int y) {
        const auto& bitmap = m_frame[index];
        if (bitmap.IsValid()) {
            pieces.push_back({{x, y, x + bitmap.width, y + bitmap.height}, &bitmap, &m_frameUris[index]});
        }
    };
    const auto fill = [&](int x, int y, int width, int height) {
        pieces.push_back({{x, y, x + width, y + height}});
    };

    // Ref UITipOfTheDayWnd::OnDraw tiles each border and fills the item-frame interior from the skin chip.
    add(0, 0, 0);
    add(1, m_w - m_frame[1].width, 0);
    for (int x = 12; x < m_w - 12; x += 12) add(2, x, 0);
    for (int y = 17; y < m_h - 21; y += 8) add(3, 0, y);
    for (int y = 17; y < m_h - 21; y += 8) add(4, m_w - m_frame[4].width, y);
    const int bodyHeight = m_h - 38;
    const int fullTileHeight = bodyHeight / 32 * 32;
    fill(20, 17, (m_w - 60) % 32, bodyHeight);
    fill(20, 17 + fullTileHeight, m_w - 24, bodyHeight - fullTileHeight);

    add(5, 0, m_h - m_frame[5].height);
    add(6, m_w - m_frame[6].width, m_h - m_frame[6].height);
    for (int x = 21; x < m_w - 21; x += 21) add(7, x, m_h - m_frame[7].height);
    for (int y = 17; y < 17 + fullTileHeight; y += 32) add(8, 40, y);
    fill(72, 17, (m_w - 40) / 32 * 32 - 32, fullTileHeight);
    return pieces;
}

void UITipOfTheDayWnd::ShowCurrentTip()
{
    const auto& tip = g_tipOfTheDay.GetEntry(m_index);
    SendMsg(nullptr, 29, reinterpret_cast<msgparam_t>(&tip.lines), tip.codePage, 0);
}
void UITipOfTheDayWnd::Move(int x,int y){const int dx=x-m_x,dy=y-m_y;UIWindow::Move(x,y);for(auto* child:m_children)child->Move(child->m_x+dx,child->m_y+dy);}
void UITipOfTheDayWnd::OnLBtnDown(int x,int y)
{
    // Source455EA0 starts a frame drag on any parent hit. The manager already
    // gives children priority and passes normalized global coordinates.
    if(!m_show)return;m_isDragging=1;m_startGlobalX=x;m_startGlobalY=y;m_orgX=m_x;m_orgY=m_y;
}
void UITipOfTheDayWnd::CancelPointerCapture()
{
    m_isDragging=0;m_viewer->CancelPointerCapture();for(auto* button:m_buttons)button->CancelPointerCapture();
    for(auto* w=g_windowMgr.m_captureWindow;w;w=w->m_parent)if(w==this){g_windowMgr.m_captureWindow=nullptr;break;}
}
msgresult_t UITipOfTheDayWnd::SendMsg(UIWindow*,int msg,msgparam_t value,msgparam_t detail,msgparam_t)
{
    if(msg==0 || msg==1)return SendMsg(nullptr,6,msg==0?m_defPushId:m_defCancelPushId,0,0);
    if(msg==29 && value){
        ro::UiMessageStrings table;
        table.Load();
        const auto& tip=*reinterpret_cast<const CTipOfTheDay::Tip*>(value);
        m_viewer->SetLines(table.Get(175, ""), tip, static_cast<int>(detail));
        return 0;
    }
    if(msg==6){
        if(value==135){g_windowMgr.DeleteWindow(this);return 0;}
        if(value==147){SaveSourceTipOptions(static_cast<int>(detail));return 0;}
        if(value==152 || value==180){const auto count=g_tipOfTheDay.GetNumTip();if(!count)return 0;
            if(value==152)m_index=static_cast<std::size_t>(m_index+1)>=count?0:m_index+1;else m_index=m_index>0?m_index-1:static_cast<int>(count-1);
            ShowCurrentTip();}
    }
    return 0;
}
void UITipOfTheDayWnd::OnKeyDown(int key){if(key==VK_RETURN)SendMsg(nullptr,0,0,0,0);else if(key==VK_ESCAPE)SendMsg(nullptr,1,0,0,0);}
void UITipOfTheDayWnd::OnDraw()
{
    auto dc=AcquireDrawTarget();if(!dc)return;const int saved=SaveDC(dc);IntersectClipRect(dc,m_x,m_y,m_x+m_w,m_y+m_h);
    const COLORREF background = RGB((m_frameColor >> 16) & 255, (m_frameColor >> 8) & 255, m_frameColor & 255);
    if (!HasFrameArtwork()) {
        shopui::FillRectColor(dc, {m_x, m_y, m_x + m_w, m_y + m_h}, background);
        shopui::FillRectColor(dc, {m_x, m_y, m_x + m_w, m_y + 17}, RGB(130, 140, 150));
    }
    for (const auto& piece : GetFramePieces()) {
        RECT rect = piece.bounds;
        OffsetRect(&rect, m_x, m_y);
        if (piece.bitmap) shopui::DrawBitmapPixelsTransparent(dc, *piece.bitmap, rect);
        else shopui::FillRectColor(dc, rect, background);
    }
    DrawRow(dc, {m_x + 9, m_y + 4, m_x + m_w, m_y + 18}, {{m_title, m_frameColor, 0, g_codePage}});
    DrawRow(dc, {m_x + 8, m_y + 3, m_x + m_w, m_y + 17}, {{m_title, 0, 0, g_codePage}});
    DrawChildrenToHdc(dc);
    RestoreDC(dc,saved);ReleaseDrawTarget(dc);
}
