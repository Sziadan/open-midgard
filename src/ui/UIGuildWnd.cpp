#include "UIGuildWnd.h"
#include "UISourceCombo.h"
#include "UIWindowMgr.h"
#include "network/Connection.h"
#include "session/Session.h"

UIGuildWnd::UIGuildWnd(){Create(720,470);m_id=UIWindowMgr::WID_GUILDWND;int x=40,y=65;LoadUiWindowPlacement("GuildWnd",&x,&y);g_windowMgr.ClampWindowToClient(&x,&y,m_w,m_h);Move(x,y);m_show=0;}
UIGuildWnd::~UIGuildWnd(){CloseGuildCombo();}
void UIGuildWnd::SetShow(int show)
{
    const bool opening=show && !m_show;
    if (!show) {
        CloseGuildCombo();
        rankEdits.Clear();
    }
    UIWindow::SetShow(show);
    if(opening)Refresh();
}
void UIGuildWnd::OnKeyDown(int key){if(key==VK_ESCAPE)SetShow(0);}
void UIGuildWnd::StoreInfo(){SaveUiWindowPlacement("GuildWnd",m_x,m_y);}
void UIGuildWnd::Refresh(){SendRefreshRequests();}
void UIGuildWnd::OpenMemberRank(u32 character, int x, int y, int width, int height)
{
    const auto& guild = g_session.m_localGuild;
    const auto& info = g_session.m_guildWindow;
    if (!m_show || tab != 1 || !ro::guild::MemberRankEdits::CanEdit(info, guild.guildId, guild.isMaster)) return;
    const auto member = std::find_if(info.members.begin(), info.members.end(),
        [character](const auto& row) { return row.character == character; });
    if (member == info.members.end() || !member->position || member->name == info.master) return;

    std::vector<std::string> labels;
    std::vector<u32> positions;
    for (const auto& [id, position] : info.positions) {
        if (id >= ro::guild::kMaxPositions) continue;
        positions.push_back(id);
        labels.push_back(position.name);
    }
    if (positions.empty()) return;

    g_windowMgr.CloseSourceCombo();
    const auto select = [this, character, owner = guild.guildId, account = member->account, positions = std::move(positions)]
        (int row, const std::string&) {
        const auto& guild = g_session.m_localGuild;
        const auto& info = g_session.m_guildWindow;
        if (guild.guildId != owner || std::none_of(info.members.begin(), info.members.end(), [&](const auto& member) {
            return member.account == account && member.character == character;
        })) return;
        rankEdits.Stage(info, owner, guild.isMaster, character, positions[row]);
    };
    m_rankCombo = new UISourceCombo(*this, m_rankCombo, width, std::move(labels), 0, select);
    m_rankCombo->AnchorTo([this, x, y, width, height] {
        return RECT{m_x + x, m_y + y - height, m_x + x + width, m_y + y};
    });
    g_windowMgr.m_children.push_back(m_rankCombo);
    Invalidate();
}
void UIGuildWnd::OpenEmblemChooser(int x, int y, std::vector<std::string> labels, std::function<void(int)> select)
{
    if (!m_show || tab != 0 || labels.empty()) return;
    g_windowMgr.CloseSourceCombo();
    m_emblemCombo = new UISourceCombo(*this, m_emblemCombo, 160, std::move(labels), 0,
        [select = std::move(select)](int row, const std::string&) { select(row); }, nullptr, 10);
    m_emblemCombo->AnchorTo([this, x, y] {
        return RECT{m_x + x, m_y + y - 64, m_x + x + 64, m_y + y};
    });
    g_windowMgr.m_children.push_back(m_emblemCombo);
    Invalidate();
}
void UIGuildWnd::CloseGuildCombo()
{
    if (auto* combo = GetGuildCombo()) g_windowMgr.DeleteWindow(combo);
}
void UIGuildWnd::RequestMenuFlags()
{
    const char permissions[2]={0x4d,0x01};CRagConnection::instance()->SendPacket(permissions,2);
}
void UIGuildWnd::SendRefreshRequests(){
    RequestMenuFlags();
    if(!g_session.m_localGuild.guildId)return;
    for(unsigned char type=0;type<=4;++type){const char request[6]={0x4f,0x01,static_cast<char>(type),0,0,0};CRagConnection::instance()->SendPacket(request,6);}
}
