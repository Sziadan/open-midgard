#include "core/SettingsIni.h"

void ChatWindowRestoreReplay()
{
    SetCase("chat_cached_height_restore","PK09.21","source-message34-placement-order",
        "cached physical height -> whole-rectangle validation -> SetState bottom anchor");
    g_windowMgr.RemoveAllWindows();
    struct Restore {
        int x=g_windowMgr.m_chatWndX,y=g_windowMgr.m_chatWndY,h=g_windowMgr.m_chatWndHeight,status=g_windowMgr.m_chatWndStatus;
        ~Restore(){g_windowMgr.RemoveAllWindows();g_windowMgr.m_chatWndX=x;g_windowMgr.m_chatWndY=y;
            g_windowMgr.m_chatWndHeight=h;g_windowMgr.m_chatWndStatus=status;}
    } restore;
    g_windowMgr.m_chatWndHeight=123;g_windowMgr.m_chatWndStatus=4;
    g_windowMgr.m_chatWndX=25;g_windowMgr.m_chatWndY=200;
    UINewChatWnd main;
    Require(main.m_x==25 && main.m_y==161 && main.m_h==162 && main.GetExpansionState()==4,
        "cached height was normalized before source placement");
    const auto client=g_windowMgr.GetChatClientRect();
    // Placement fits the old123px height even though162px would overflow.
    main.Resize(main.m_w,123);g_windowMgr.m_chatWndX=17;g_windowMgr.m_chatWndY=client.bottom-123;
    main.SendMsg(nullptr,34,0,0,0);
    Require(main.m_x==17 && main.m_y==client.bottom-162 && main.m_h==162,
        "source placement validated against post-state height");
    // Either invalid coordinate resets BOTH coordinates, rather than clamping.
    main.Resize(main.m_w,123);g_windowMgr.m_chatWndX=-1;g_windowMgr.m_chatWndY=40;
    main.SendMsg(nullptr,34,0,0,0);
    Require(main.m_x==0 && main.m_y==client.bottom-162 && g_windowMgr.m_chatWndX==0
        && g_windowMgr.m_chatWndY==client.bottom-123,"negative coordinate did not reset the whole source placement");
    main.Resize(main.m_w,123);g_windowMgr.m_chatWndX=INT_MAX;g_windowMgr.m_chatWndY=40;
    main.SendMsg(nullptr,34,0,0,0);
    Require(main.m_x==0 && main.m_y==client.bottom-162,"overflowing saved rectangle was not bounded safely");
    // State0 still preserves the bottom established by the physical cache.
    main.Resize(main.m_w,123);g_windowMgr.m_chatWndStatus=0;g_windowMgr.m_chatWndX=20;g_windowMgr.m_chatWndY=100;
    main.SendMsg(nullptr,34,0,0,0);
    Require(main.m_h==42 && main.m_y==181,"compact restore lost the pre-state bottom anchor");
    std::cout<<"{\"case_id\":\"chat_cached_height_restore\",\"cached_height\":123,\"state_height\":162,\"whole_rectangle_fallback\":true,\"outcome\":\"PASS\"}\n";
}

void ChatMapHandoffReplay()
{
    SetCase("chat_map_handoff", "PK09.21", "source-map-change-keeps-chat-windows",
        "game mode exit -> game mode entry -> existing chat owners and histories");
    MapTransitionLifetimeSnapshot saved;
    const CModeMgr manager = g_modeMgr;
    [[maybe_unused]] ReplayModeQuitQueue quitQueue;
    g_windowMgr.RemoveAllWindows();
    g_windowMgr.ClearChatEvents();
    SkillPacketReplayAccess::SetCurrent(nullptr);
    struct Restore {
        std::array<bool, 13> filters = g_session.m_battleMsgOnOffSet;
        ~Restore() { g_session.m_battleMsgOnOffSet = filters; }
    } restore;

    struct GameMode : CGameMode {
        std::function<void()> run;
        int OnRun() override { run(); return 1; }
    };
    UINewChatWnd* main = nullptr;
    UISubChatHisWnd* normal = nullptr;
    UISubChatHisWnd* battle = nullptr;
    UISubChatMiniWnd* mini = nullptr;
    unsigned long long generation = 0;
    int worlds = 0;
    constexpr char notice[] = "Chat history across the map boundary";
    ModeRunServices services;
    services.presentLoading = [](const char*, float) {};
    services.createMode = [&](int type) -> CMode* {
        Require(type == 1 && worlds < 2, "unexpected chat handoff mode");
        auto* mode = new GameMode();
        if (++worlds == 1) {
            mode->run = [&] {
                g_session.m_battleMsgOnOffSet.fill(true);
                g_windowMgr.EnsureChatWindowVisible();
                main = g_windowMgr.m_chatWnd;
                normal = g_windowMgr.m_subChatWndST;
                battle = g_windowMgr.m_subChatWndBT;
                mini = g_windowMgr.m_subChatMiniWnd;
                Require(main && normal && battle && mini, "initial chat owners missing");
                generation = g_windowMgr.GetSourceChatGeneration();
                g_windowMgr.PushSourceChatEvent(notice, 0x00ffff, 6,
                    ro::chat::NoticeRoute::NormalAndCommand, ro::chat::NoticeType::Status, "");
                Require(g_windowMgr.MakeWindow(UIWindowMgr::WID_BASICINFOWND), "old map window missing");
                g_windowMgr.m_captureWindow = battle;
                g_modeMgr.Switch(1, "izlude.rsw");
            };
        } else {
            mode->run = [&] {
                Require(g_windowMgr.m_chatWnd == main && g_windowMgr.m_subChatWndST == normal
                    && g_windowMgr.m_subChatWndBT == battle && g_windowMgr.m_subChatMiniWnd == mini
                    && g_windowMgr.GetSourceChatGeneration() == generation,
                    "map handoff replaced a chat owner");
                Require(!main->m_show && !g_windowMgr.m_basicInfoWnd && !g_windowMgr.m_captureWindow,
                    "map entry retained an unrelated window or pointer capture");
                g_windowMgr.EnsureChatWindowVisible();
                const auto hasNotice = [&](const std::vector<SubChatRow>& rows) {
                    return std::count_if(rows.begin(), rows.end(), [&](const SubChatRow& row) {
                        return row.text == notice;
                    }) == 1;
                };
                Require(main->m_show && hasNotice(main->GetSourceHistory(false))
                    && hasNotice(main->GetSourceHistory(true))
                    && hasNotice(normal->GetRows()) && hasNotice(battle->GetRows()),
                    "map handoff lost or duplicated chat history");
                g_modeMgr.Quit();
            };
        }
        return mode;
    };
    g_modeMgr.Run(1, "prontera.rsw", &services);
    Require(worlds == 2, "chat handoff did not enter both worlds");
    Require(!g_windowMgr.m_chatWnd && !g_windowMgr.m_subChatWndST
        && !g_windowMgr.m_subChatWndBT && !g_windowMgr.m_subChatMiniWnd,
        "terminal game exit retained chat owners");
    ConsumeReplayModeQuit();
    saved.Restore();
    g_modeMgr = manager;
    std::cout << "{\"case_id\":\"chat_map_handoff\",\"outcome\":\"PASS\"}\n";
}

void ChatWindowSettingsProcess(bool write)
{
    SetCase(write?"chat_window_settings_write":"chat_window_settings_read","PK09.21",
        "actual-process-chat-window-preferences","ReadRegistry -> manager cache -> actual owners -> teardown -> shutdown save -> fresh process");
    g_windowMgr.RemoveAllWindows();ReadRegistry();
    if(write){
        g_windowMgr.m_chatWndStickOn=true;g_windowMgr.m_onStSubChat=g_windowMgr.m_onBtSubChat=false;
        // This sentinel must survive ordinary owner changes and teardown.
        SaveSettingsIniInt("UIWindows","ChatWndHeight",999);
        g_windowMgr.EnsureChatWindowVisible();auto* main=g_windowMgr.m_chatWnd;
        main->SetState(4);main->Resize(500,main->m_h);main->Move(30,180);
        UIShortCutWnd shortcuts;
        shortcuts.Move(94,77);
        for(int i=0;i<2;++i) shortcuts.OnLBtnDown(shortcuts.m_x+275,shortcuts.m_y+5);
        Require(shortcuts.GetVisibleRowCount()==3,"shortcut expansion did not reach three rows");
        auto* st=g_windowMgr.m_subChatWndST;auto* bt=g_windowMgr.m_subChatWndBT;
        Require(st && bt,"source restart owners missing");
        st->Resize(333,111);st->Move(25,30);bt->Resize(345,113);bt->Move(285,40);
        main->StickOnOff(false);
        auto* mini=g_windowMgr.m_subChatMiniWnd;
        mini->OnLBtnDown(mini->m_x+1,mini->m_y);
        Require(st->m_show && !bt->m_show,"actual mini toggle did not set persisted flags");
        g_windowMgr.ShowChatWindow(false);
        Require(!main->m_show && !st->m_show && !mini->m_show && !g_windowMgr.m_chatWndShow,
            "source manager hide did not snapshot or hide the chat family");
        g_windowMgr.RemoveAllWindows();
        Require(g_windowMgr.m_chatWndHeight==42 && g_windowMgr.m_chatWndY==300
            && g_windowMgr.m_chatWndStatus==0,"teardown did not retain actual chat cache");
        Require(LoadSettingsIniInt("UIWindows","ChatWndHeight",-1)==999,
            "owner store unexpectedly performed the shutdown geometry write");
        g_windowMgr.SaveChatWindowPreferences();
    } else {
        Require(g_windowMgr.m_chatWndStatus==0,"collapsed chat state lost on restart");
        UIShortCutWnd shortcuts;
        Require(shortcuts.GetVisibleRowCount()==3 && shortcuts.m_h==89 && shortcuts.m_x==94 && shortcuts.m_y==77,
            "shortcut position or row count lost on restart");
        shortcuts.OnLBtnDown(shortcuts.m_x+275,shortcuts.m_y+63);
        UIShortCutWnd twoRows;
        Require(twoRows.GetVisibleRowCount()==2 && twoRows.m_h==60,"shortcut collapse did not persist");
        Require(g_windowMgr.m_chatWndHeight==42 && g_windowMgr.m_chatWndX==30 && g_windowMgr.m_chatWndY==300,
            "fresh process lost source physical placement");
        Require(!g_windowMgr.m_chatWndShow && !g_windowMgr.m_chatWndStickOn && g_windowMgr.m_onStSubChat && !g_windowMgr.m_onBtSubChat,
            "fresh process lost source sticky/mini toggles");
        Require(LoadSettingsIniInt("UIWindows","ChatWndStatus",-1)==0,"shutdown did not write source status record");
        // Inspect physical restore independently from the source sticky toggle.
        g_windowMgr.m_chatWndStickOn=true;g_windowMgr.MakeWindow(UIWindowMgr::WID_BASICINFOWND);
        auto* main=g_windowMgr.m_chatWnd;auto* st=g_windowMgr.m_subChatWndST;auto* bt=g_windowMgr.m_subChatWndBT;
        Require(!main->m_show && !g_windowMgr.m_chatWndShow,"basic UI ignored remembered hidden chat");
        Require(main->m_w==500 && main->m_h==42 && main->m_x==30 && main->m_y==300,
            "fresh process lost the resized chat layout");
        Require(st && bt && st->m_x==25 && st->m_y==30 && st->m_w==333 && st->m_h==111
            && bt->m_x==285 && bt->m_y==40 && bt->m_w==345 && bt->m_h==113,
            "fresh process quantized or lost detached geometry");
        g_windowMgr.EnsureChatWindowVisible();Require(main->m_show && g_windowMgr.m_chatWndShow,
            "explicit show failed to update remembered show state");
        g_windowMgr.DeleteWindow(main);Require(!g_windowMgr.m_chatWndShow,"individual chat deletion retained remembered show");
        g_windowMgr.RemoveAllWindows();
    }
    std::cout<<"{\"case_id\":\"chat_window_settings_"<<(write?"write":"read")<<"\",\"actual_startup\":true,\"status_write_only\":true,\"outcome\":\"PASS\"}\n";
}
