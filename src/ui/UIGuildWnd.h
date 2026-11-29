#pragma once
#include "UIFrameWnd.h"
#include "core/GuildRankEdits.h"
class UISourceCombo;
class UIGuildWnd:public UIFrameWnd {
public:
    UIGuildWnd();
    ~UIGuildWnd() override;
    void SetShow(int show) override;
    void OnKeyDown(int key) override;
    void StoreInfo() override;
    void Refresh();
    void OpenMemberRank(u32 character, int x, int y);
    void CloseMemberRank();
    UISourceCombo* GetRankCombo() const { return m_rankCombo; }
    ro::guild::MemberRankEdits rankEdits;
    static void SendRefreshRequests();
    int tab=0;
private:
    UISourceCombo* m_rankCombo = nullptr;
};
