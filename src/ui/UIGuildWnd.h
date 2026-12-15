#pragma once
#include "UIFrameWnd.h"
#include "core/GuildRankEdits.h"
#include <functional>
class UISourceCombo;
class UIGuildWnd:public UIFrameWnd {
public:
    UIGuildWnd();
    ~UIGuildWnd() override;
    void SetShow(int show) override;
    void OnKeyDown(int key) override;
    void StoreInfo() override;
    void Refresh();
    void OpenMemberRank(u32 character, int x, int y, int width, int height);
    void OpenEmblemChooser(int x, int y, std::vector<std::string> labels, std::function<void(int)> select);
    void CloseGuildCombo();
    UISourceCombo* GetGuildCombo() const { return m_rankCombo ? m_rankCombo : m_emblemCombo; }
    UISourceCombo* GetRankCombo() const { return m_rankCombo; }
    UISourceCombo* GetEmblemCombo() const { return m_emblemCombo; }
    ro::guild::MemberRankEdits rankEdits;
    static void RequestMenuFlags();
    static void SendRefreshRequests();
    int tab=0;
private:
    UISourceCombo* m_rankCombo = nullptr;
    UISourceCombo* m_emblemCombo = nullptr;
};
