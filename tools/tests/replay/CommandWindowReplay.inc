    {
        Require(!g_windowMgr.m_commandListWnd && !mode.GetHelpBalloon(),"command replay requires fresh command/help owners");
        struct RestoreCommandWindow {
            std::vector<UIWindow*> original{g_windowMgr.m_children.begin(),g_windowMgr.m_children.end()};
            decltype(g_session.m_cmdOnOffSet) flags=g_session.m_cmdOnOffSet;
            decltype(g_session.m_friendList) friends=g_session.m_friendList;
            decltype(g_session.m_partyList) party=g_session.m_partyList;
            bool master=g_session.m_amIPartyMaster,multi=g_multiLang;int code=g_codePage;
            int miss=g_session.m_bMakeMissEffect,names=g_session.m_isShowNameTypeOld;ServiceType service=g_serviceType;
            ~RestoreCommandWindow(){const std::vector<UIWindow*> windows(g_windowMgr.m_children.begin(),g_windowMgr.m_children.end());
                for(auto* window:windows)if(std::find(original.begin(),original.end(),window)==original.end())g_windowMgr.DeleteWindow(window);
                g_session.m_cmdOnOffSet=std::move(flags);g_session.m_friendList=std::move(friends);g_session.m_partyList=std::move(party);
                g_session.m_amIPartyMaster=master;g_session.m_bMakeMissEffect=miss;g_session.m_isShowNameTypeOld=names;
                g_multiLang=multi;g_codePage=code;g_serviceType=service;}
        } restoreCommandWindow;
        g_serviceType=ServiceAmerica;g_codePage=65001;g_session.m_cmdOnOffSet={{1,134},{0,134}};
        auto* window=dynamic_cast<UICommandListWnd*>(g_windowMgr.MakeWindow(UIWindowMgr::WID_COMMANDLISTWND));
        Require(window && window->m_w==250 && window->m_h==200 && window->GetOffset()==0 && window->GetCurrentItem()==-1,
            "command factory/controller initial disposition changed");
        Require(g_windowMgr.MakeWindow(112)==window && window->m_children.size()==4,"command factory duplicated owner/controls");
        auto children=window->m_children.begin();Require(*children++==window->GetTab() && *children++==window->GetScrollControl()
            && *children++==window->GetButtons()[0] && *children==window->GetButtons()[1],"command source child priority changed");
        Require(window->GetCurItem(124,17)==0 && window->GetCurItem(125,17)==1 && window->GetCurItem(250,17)==2
            && window->GetCurItem(-1,17)==-1 && window->GetCurItem(50,16)==-1 && window->GetCurItem(50,177)==-1,
            "command common source hit bands/width alias changed");
        auto rows=window->GetVisibleRows();Require(rows.size()==16 && rows[0].x==25 && rows[1].x==130 && rows[0].textOffset==25
            && rows[0].hasIndicator && rows[0].on,"command toggle rows/first matching status join changed");
        window->OnMouseHover(window->m_x+50,window->m_y+22);
        Require(g_windowMgr.UsesHandCursorAt(window->m_x+50,window->m_y+22),
            "command row lost hand cursor during frame refresh");
        Require(window->GetCurrentItem()==0 && mode.GetCursorAction()==2 && mode.GetHelpBalloon()
            && mode.GetHelpBalloon()->GetLines().front()=="HELP-787","command hover did not reach real mode help owner");
        g_windowMgr.OnMouseMove(window->m_x+150,window->m_y+22);Require(window->GetCurrentItem()==1,"moving within the same command owner did not update row hover");
        g_windowMgr.OnMouseMove(window->m_x+50,window->m_y+22);
        {
            struct RestoreMessageFile {~RestoreMessageFile(){std::error_code ec;std::filesystem::rename("msgstringtable.hover-save","msgstringtable.txt",ec);}} restoreMessageFile;
            std::filesystem::rename("msgstringtable.txt","msgstringtable.hover-save");
            const u32 previous=mode.GetHelpBalloonTick();auto* previousBalloon=mode.GetHelpBalloon();Sleep(20);
            g_windowMgr.ProcessSourceHoverFrame(window->m_x+50,window->m_y+22);
            Require(mode.GetHelpBalloon()==previousBalloon && mode.GetHelpBalloonTick()!=previous
                && mode.GetHelpBalloon()->GetLines().front()=="HELP-787","stationary hover failed to refresh/reuse the source owner or reread stable cached resources");
        }
        g_windowMgr.OnLBtnDown(window->m_x+5,window->m_y+17+45);g_windowMgr.OnLBtnUp(window->m_x+5,window->m_y+17+45);
        Require(window->GetTab()->m_state==1 && window->GetCurrentItem()==0 && window->GetOffset()==0,"tab child changed preserved selection/offset");
        rows=window->GetVisibleRows();Require(rows[0].textOffset==15,"action caption offset changed");
        window->OnLBtnDown(window->m_x+150,window->m_y+62);Require(peer.ReceiveExact(2)==std::vector<u8>({0xc1,0}),"actual command WHO row did not reach source recipient34");
        g_session.m_friendList.clear();g_windowMgr.ClearChatEvents();window->OnLBtnDown(window->m_x+150,window->m_y+22);
        Require(!g_windowMgr.GetChatEvents().empty() && g_windowMgr.GetChatEvents().back().text=="[ To Friends ] : (Hi) *^_^*","command Hi150 empty typed parameters/default greeting changed");
        Require(window->SendMsg(nullptr,7,4,0,0)==4,"command common scroll maximum changed");
        const auto actionHoleCount=g_windowMgr.GetChatEvents().size();
        window->OnLBtnDown(window->m_x+50,window->m_y+157);
        Require(window->GetCurrentItem()==22 && g_windowMgr.GetChatEvents().size()==actionHoleCount,"action-table22 out-of-range disposition changed source common selection");
        Require(SelectSocket(peer.peer.value,true,false,std::chrono::milliseconds(20))==0,"action hole activated a padded command");
        window->GetTab()->OnLBtnDown(window->m_x+5,window->m_y+17+90);
        Require(window->GetTab()->m_state==2 && window->GetOffset()==4 && window->GetScrollBar().total==12
            && window->GetVisibleRows().size()==9,"window tab changed source23-count scroll state");
        const auto count=g_windowMgr.m_children.size();window->OnLBtnDown(window->m_x+150,window->m_y+97);
        Require(window->GetCurrentItem()==17 && g_windowMgr.m_children.size()==count,"undefined selected-table access disposition changed common index or activated a fake row");
        window->OnWheel(0);Require(window->GetOffset()==1 && window->SendMsg(nullptr,9,0,0,0)==-1,"command wheel zero/page-up semantics changed");
        Require(window->SendMsg(nullptr,10,0,0,0)==4,"command page-down actual movement changed");window->m_isDirty=0;
        Require(window->SendMsg(nullptr,10,0,0,0)==0 && window->m_isDirty,"clamped changed raw scroll lost invalidation");
        Require(window->SendMsg(nullptr,7,INT_MAX,0,0)==-4 && window->GetOffset()==0,"command ADD32 overflow did not signed-clamp");
        const auto hoverType=[&](int type){window->GetTab()->SendMsg(nullptr,13,0,0,0);int index=-1;
            for(std::size_t i=0;i<std::size(ro::chat::SourceCommandToggles);++i)if(ro::chat::SourceCommandToggles[i].value==type)index=static_cast<int>(i);
            Require(index>=0,"hover fixture type absent");const int offset=(std::max)(0,index/2-7);
            window->SendMsg(nullptr,7,offset-window->GetOffset(),0,0);window->OnMouseHover(window->m_x+(index%2?150:50),window->m_y+22+20*(index/2-offset));};
        g_session.m_bMakeMissEffect=1;hoverType(53);Require(mode.GetHelpBalloon()->GetLines().front()=="T317","MISS true hover help changed");
        g_session.m_bMakeMissEffect=0;hoverType(53);Require(mode.GetHelpBalloon()->GetLines().front()=="T318","MISS false hover help changed");
        g_session.m_isShowNameTypeOld=1;hoverType(107);Require(mode.GetHelpBalloon()->GetLines().front()=="T722","SHOW NAME true hover help changed");
        g_session.m_isShowNameTypeOld=0;hoverType(107);Require(mode.GetHelpBalloon()->GetLines().front()=="T723","SHOW NAME false hover help changed");
        hoverType(137);Require(mode.GetHelpBalloon()->GetLines().front()=="/set2 : /set1 + /q3","America SET2 literal hover changed");
        g_serviceType=ServiceKorea;hoverType(137);Require(mode.GetHelpBalloon()->GetLines().front()=="HELP-735","non-America SET2 MsgStr changed");
        window->GetTab()->SendMsg(nullptr,13,1,0,0);window->SendMsg(nullptr,7,-window->GetOffset(),0,0);const auto oldHelp=mode.GetHelpBalloon()->GetLines();
        window->OnMouseHover(window->m_x+50,window->m_y+22);Require(mode.GetHelpBalloon()->GetLines()==oldHelp,"TAEKWON no-help unexpectedly replaced balloon");
        window->GetTab()->SendMsg(nullptr,13,2,0,0);window->OnMouseHover(window->m_x+50,window->m_y+22);
        Require(mode.GetHelpBalloon()->GetLines().front()=="Alt + C","window shortcut hover spacing changed");
        {
            const auto previousSkills = g_session.GetSkillItems();
            const auto previousPending = mode.m_skillUseInfo;
            struct RestoreMerchant {
                std::function<void()> restore;
                ~RestoreMerchant() { restore(); }
            } restoreMerchant{[&] {
                g_session.ClearSkillItems();
                for (const auto& skill : previousSkills) {
                    g_session.SetSkillItem(skill);
                }
                mode.m_skillUseInfo = previousPending;
            }};
            auto* menu = static_cast<UINpcMenuWnd*>(g_windowMgr.MakeWindow(UIWindowMgr::WID_NPCMENUWND));
            Require(menu, "Merchant replay needs an NPC choice owner");
            menu->SetMenu(42, {"First", "Second"});
            menu->HandleKeyDown(VK_DOWN);
            Require(menu->GetSelectedIndex() == 1, "Merchant replay needs a non-first choice");
            const auto windowRows = window->GetVisibleRows();
            const auto merchant = std::find_if(windowRows.begin(), windowRows.end(),
                [](const auto& row) { return row.value == 87; });
            Require(merchant != windowRows.end(), "Merchant replay needs the visible Merchant row");
            const auto clickMerchant = [&] {
                window->OnLBtnDown(window->m_x + merchant->x + 5, window->m_y + merchant->y + 5);
                Require(window->GetCurrentItem() == merchant->index, "Merchant replay missed its window-tab row");
            };

            PLAYER_SKILL_INFO skill{};
            skill.SKID = 30;
            skill.level = 4;
            skill.m_isValid = 1;
            g_session.SetSkillItem(skill);
            g_skillMgr.EnsureLoaded();
            Require(g_skillMgr.IsLevelUseSkill(skill.SKID), "Merchant replay needs a level-use skill");
            mode.m_skillUseInfo.id = skill.SKID;
            mode.m_skillUseInfo.useType = 2;
            mode.m_skillUseInfo.level = 3;
            clickMerchant();
            Require(mode.m_skillUseInfo.level == 4 && menu->GetSelectedIndex() == 1,
                "Merchant must increase the pending skill before considering the NPC choice");
            clickMerchant();
            Require(mode.m_skillUseInfo.level == 4 && menu->GetSelectedIndex() == 1,
                "Merchant must cap the learned level and keep the mode's priority");

            mode.m_skillUseInfo.level = 1;
            g_windowMgr.OnKeyDown(VK_UP);
            Require(mode.m_skillUseInfo.level == 2 && menu->GetSelectedIndex() == 1,
                "Native Up must give the pending skill priority over NPC choices");
            Require(g_windowMgr.OnQtKeyDown(VK_UP, false, false, false)
                && mode.m_skillUseInfo.level == 3 && menu->GetSelectedIndex() == 1,
                "Qt Up must take the same skill route exactly once");
            g_windowMgr.OnKeyDown(VK_DOWN);
            Require(mode.m_skillUseInfo.level == 2 && menu->GetSelectedIndex() == 1,
                "Native Down must decrease the pending skill before the NPC choice");
            Require(g_windowMgr.OnQtKeyDown(VK_DOWN, false, false, false)
                && mode.m_skillUseInfo.level == 1 && menu->GetSelectedIndex() == 1,
                "Qt Down must decrease the pending skill exactly once");
            g_windowMgr.OnKeyDown(VK_DOWN);
            Require(mode.m_skillUseInfo.level == 1 && menu->GetSelectedIndex() == 1,
                "Down must clamp the pending level at one without moving the NPC choice");

            g_windowMgr.OnKeyDown('W');
            Require(mode.m_skillUseInfo.level == 2 && menu->GetSelectedIndex() == 1,
                "plain native W did not take the pending-skill Up route");
            Require(g_windowMgr.OnQtKeyDown('X', false, false, false)
                && mode.m_skillUseInfo.level == 1 && menu->GetSelectedIndex() == 1,
                "plain Qt X did not take the pending-skill Down route");
            g_windowMgr.OnQtKeyDown('W', false, true, false);
            g_windowMgr.OnQtKeyDown('W', false, false, true);
            Require(mode.m_skillUseInfo.level == 1, "modified W was incorrectly treated as an arrow alias");
            {
                UIEditCtrl editor;
                auto* previousEditor = g_windowMgr.m_editWindow;
                g_windowMgr.m_editWindow = &editor;
                g_windowMgr.OnKeyDown('W');
                g_windowMgr.OnQtKeyDown('W', false, false, false);
                g_windowMgr.m_editWindow = previousEditor;
                Require(mode.m_skillUseInfo.level == 1, "W moved a pending skill while an editor owned focus");
            }

            mode.m_skillUseInfo.useType = 0;
            clickMerchant();
            Require(menu->GetSelectedIndex() == 0, "Merchant must move the NPC choice up");
            clickMerchant();
            Require(menu->GetSelectedIndex() == 0, "Merchant must clamp the first NPC choice");
            g_windowMgr.OnKeyDown(VK_UP);
            Require(menu->GetSelectedIndex() == 0, "Native Up must clamp the first NPC choice");
            g_windowMgr.OnKeyDown(VK_DOWN);
            Require(menu->GetSelectedIndex() == 1, "Native Down must move to the next NPC choice");
            Require(g_windowMgr.OnQtKeyDown(VK_DOWN, false, false, false) && menu->GetSelectedIndex() == 1,
                "Qt Down must clamp the last NPC choice");
            g_windowMgr.OnKeyDown(VK_UP);
            menu->HandleKeyDown(VK_DOWN);
            Require(g_windowMgr.OnQtKeyDown(VK_UP, false, false, false) && menu->GetSelectedIndex() == 0,
                "Qt Up must move the NPC choice when the skill route is idle");
            g_windowMgr.OnKeyDown('X');
            Require(menu->GetSelectedIndex() == 1, "native X did not reach the NPC choice");
            Require(g_windowMgr.OnQtKeyDown('W', false, false, false) && menu->GetSelectedIndex() == 0,
                "Qt W did not reach the NPC choice");
            g_windowMgr.DeleteWindow(menu);

            auto* say = static_cast<UISayDialogWnd*>(g_windowMgr.MakeWindow(UIWindowMgr::WID_SAYDIALOGWND));
            Require(say, "Merchant replay needs a say-dialog owner");
            say->Resize(360, 82); // Three 14-pixel viewer rows.
            say->AppendText(42, "^112233First\r\nSecond\r\nThird\r\nFourth");
            Require(say->GetVisibleText() == "^112233First\r\n^112233Second\r\n^112233Third",
                "Say viewer must show its first page and carry row colors");
            g_windowMgr.OnKeyDown(VK_DOWN);
            Require(say->GetVisibleText() == "^112233Second\r\n^112233Third\r\n^112233Fourth",
                "Say viewer Down must advance one row");
            say->AppendText(42, "Fifth");
            Require(say->GetVisibleText().find("Second") != std::string::npos,
                "Say viewer append must preserve the first visible row");
            clickMerchant();
            Require(say->GetVisibleText().find("First") != std::string::npos,
                "Merchant Up must scroll the say viewer");
            say->OnWheel(-120);
            Require(g_windowMgr.OnQtKeyDown(VK_UP, false, false, false)
                && say->GetVisibleText().find("First") != std::string::npos,
                "Qt Up must scroll the same say viewer offset");
            say->ClearText();
            say->AppendText(42, std::string(36, 'X'));
            Require(say->GetVisibleText() == std::string(35, 'X') + "\r\nX",
                "Say viewer clear must reset its offset and color and split by source byte width");
            Require(say->GetScrollBar().maximum == 0, "A short say page must hide its rail");
            say->AppendText(42, "One\r\nTwo\r\nThree\r\nFour\r\nFive\r\nSix\r\nSeven");
            const RECT rail = say->GetScrollRect();
            const int scrollX = rail.left + 1;
            auto bar = say->GetScrollBar();
            Require(bar.maximum == 6 && bar.position == 0, "Long say page must expose its row range");
            const auto clickRail = [&](int y) {
                say->OnLBtnDown(scrollX, y);
                say->OnLBtnUp(scrollX, y);
            };
            clickRail(rail.bottom - 1);
            Require(say->GetScrollBar().position == 1, "Say scrollbar down arrow must advance one row");
            clickRail(rail.bottom - 14);
            Require(say->GetScrollBar().position == 3, "Say scrollbar track must advance one page less one row");

            const auto pressThumb = [&] {
                const auto current = say->GetScrollBar();
                say->OnLBtnDown(scrollX, rail.top + current.ThumbStart() + 1);
                Require(g_windowMgr.m_captureWindow == say, "Say thumb must own pointer capture");
            };
            pressThumb();
            g_windowMgr.OnMouseMove(rail.right + 40, rail.bottom + 80);
            Require(say->GetScrollBar().position == 6, "Captured say thumb must clamp outside its window");
            g_windowMgr.OnLBtnUp(rail.right + 40, rail.bottom + 80);
            Require(!g_windowMgr.m_captureWindow, "Outside release must retire say thumb capture");
            pressThumb();
            say->SetShow(0);
            Require(!g_windowMgr.m_captureWindow, "Hiding the say viewer must cancel thumb capture");
            say->ClearText();
            say->AppendText(42, "Unknown ^nItemID^2147483647!");
            Require(say->GetDisplayText() == "Unknown \r\n \r\n!",
                "Missing item metadata must occupy one blank source row");
            say->ClearText();
            say->AppendText(42, "Zero ^nItemID^F!\r\nMalformed ^nItemID^?");
            Require(say->GetDisplayText() == "Zero \r\n!\r\nMalformed ^nItemID^?",
                "Decimal zero must skip the item row and a marker without hex digits must stay literal");
            const bool priorMultiLang = g_multiLang;
            const int priorCodePage = g_codePage;
            g_multiLang = true;
            g_codePage = 1252;
            say->ClearText();
            say->AppendText(42, "^112233|cc" + std::string(33, '\xCF'));
            std::string firstRow = "^112233";
            for (int i = 0; i < 32; ++i) {
                firstRow += "\xD0\x9F"; // U+041F, decoded from CP1251.
            }
            Require(say->GetVisibleText() == firstRow + "\r\n^112233\xD0\x9F",
                "Say viewer must count the charset marker in the byte limit and carry its code page to the next row");
            say->ClearText();
            say->AppendText(42, std::string(34, 'A') + "|cc\xCF");
            Require(say->GetVisibleText() == std::string(34, 'A') + "|\r\ncc\xD0\x9F",
                "Say viewer must use source byte boundaries when a marker crosses the wrap point");
            g_multiLang = false;
            say->ClearText();
            say->AppendText(42, "Keep |cc literal");
            Require(say->GetVisibleText() == "Keep |cc literal",
                "Disabled multilingual mode must keep the marker literal");
            g_multiLang = priorMultiLang;
            g_codePage = priorCodePage;
            g_windowMgr.DeleteWindow(say);
        }
        // Keep the requested anchor clear of screen clamping and saved window positions.
        const int originalX = window->m_x, originalY = window->m_y;
        window->Move(50, 60);
        auto* close=window->GetButtons()[1];g_windowMgr.ProcessSourceHoverFrame(close->m_x+1,close->m_y+1);
        Require(mode.GetHelpBalloon()->GetLines().front()=="Alt+Y" && mode.GetHelpBalloon()->m_x==close->m_x
            && mode.GetHelpBalloon()->m_y==close->m_y-20,"source button tooltip anchor/text changed");
        window->Move(originalX, originalY);
        auto* basic=g_windowMgr.m_basicInfoWnd;if(!basic)basic=static_cast<UIBasicInfoWnd*>(g_windowMgr.MakeWindow(UIWindowMgr::WID_BASICINFOWND));
        Require(basic,"command recipient basic-info fixture absent");
        const std::array<int, 5> ownerKeys{'A', 'O', 'E', 'Q', 'S'};
        g_windowMgr.m_basicInfoWnd = nullptr;
        const bool bypassedOwner = std::any_of(ownerKeys.begin(), ownerKeys.end(), [](int key) {
            return g_windowMgr.OnQtKeyDown(key, true, false, false);
        });
        g_windowMgr.m_basicInfoWnd = basic;
        Require(!bypassedOwner, "Alt shortcut bypassed the selected Basic Info owner");
        Require(g_windowMgr.OnQtKeyDown('E', true, false, false) && g_windowMgr.m_itemWnd,
            "Alt+E did not open inventory through Basic Info");
        Require(g_windowMgr.ProcessSourceCommandWindowKey('E') && !g_windowMgr.m_itemWnd,
            "command-list E used a different inventory recipient than Alt+E");
        const bool originalMiniMode = basic->IsMiniMode();
        Require(g_windowMgr.OnQtKeyDown('V', true, false, false) && basic->IsMiniMode() != originalMiniMode,
            "Alt+V did not toggle the selected basic-info recipient");
        Require(g_windowMgr.OnQtKeyDown('V', false, true, false) && basic->IsMiniMode() == originalMiniMode,
            "Ctrl+V did not toggle the selected basic-info recipient back");
        Require(g_windowMgr.ProcessSourceCommandWindowKey('V') && basic->IsMiniMode() != originalMiniMode,
            "command-list V recipient did not share the basic-info toggle");
        Require(g_windowMgr.ProcessSourceCommandWindowKey('V') && basic->IsMiniMode() == originalMiniMode,
            "command-list V recipient did not restore the original size");
        const std::array<std::pair<int, int>, 4> resizeShortcuts{{
            {'A', UIWindowMgr::WID_STATUSWND}, {'O', UIWindowMgr::WID_OPTIONWND},
            {'E', UIWindowMgr::WID_ITEMWND}, {'Q', UIWindowMgr::WID_EQUIPWND}
        }};
        g_windowMgr.EnsureChatWindowVisible();
        Require(g_windowMgr.m_chatWnd, "window resize replay requires a chat editor");
        for (const auto& [key, windowId] : resizeShortcuts) {
            auto* recipient = g_windowMgr.MakeWindow(windowId);
            Require(recipient && recipient->m_show, "window resize shortcut recipient did not open");
            const int originalHeight = recipient->m_h;
            g_windowMgr.m_chatWnd->FocusQtInput(2);
            const bool interceptedEdit = g_windowMgr.OnQtKeyDown(key, false, true, false);
            g_windowMgr.m_chatWnd->ClearInputFocus();
            Require(!interceptedEdit && recipient->m_h == originalHeight,
                "window resize shortcut took input from the chat editor");
            Require(g_windowMgr.OnQtKeyDown(key, false, true, false) && recipient->m_h != originalHeight,
                "Ctrl shortcut did not resize its existing window");
            Require(g_windowMgr.OnQtKeyDown(key, false, true, false) && recipient->m_h == originalHeight,
                "second Ctrl shortcut did not restore its window size");
            g_windowMgr.DeleteWindow(recipient);
        }
        for(int key:{67,73,90,72,77,76})Require(!g_windowMgr.ProcessSourceCommandWindowKey(key),"selected default window key acquired an action");
        FRIEND_INFO member{};member.isValid=true;member.characterName="CommandParty";g_session.m_partyList={member};g_session.m_amIPartyMaster=false;
        Require(g_windowMgr.ProcessSourceCommandWindowKey(80) && g_windowMgr.m_partyOptionWnd && !g_windowMgr.m_partyOptionWnd->CanEditSettings(),"party command did not open source configure/authority state");
        UIPartyOptionWnd::DisplayData partyData;g_windowMgr.m_partyOptionWnd->GetDisplayDataForQt(&partyData);
        Require(std::all_of(partyData.choices.begin(),partyData.choices.end(),[](const auto& choice){return !choice.enabled;}),"non-master party choices stayed enabled");
        const auto deniedChoice=partyData.choices.front();g_windowMgr.ClearChatEvents();
        g_windowMgr.m_partyOptionWnd->OnLBtnDown(deniedChoice.x+1,deniedChoice.y+1);g_windowMgr.m_partyOptionWnd->OnLBtnUp(deniedChoice.x+1,deniedChoice.y+1);
        Require(!g_windowMgr.GetChatEvents().empty() && g_windowMgr.GetChatEvents().back().text=="ONLY PARTY MASTER","non-master radio did not retain source294 feedback");
        g_windowMgr.m_partyOptionWnd->OnKeyDown(VK_RETURN);Require(!g_windowMgr.m_partyOptionWnd,"non-master confirm did not retire source party owner");
        Require(SelectSocket(peer.peer.value,true,false,std::chrono::milliseconds(20))==0,"non-master party route emitted an option packet");
        Require(g_windowMgr.ProcessSourceCommandWindowKey(80) && g_windowMgr.m_partyOptionWnd,"party settings did not reopen after source confirm");
        g_session.m_partyList.clear();Require(g_windowMgr.ProcessSourceCommandWindowKey(80) && !g_windowMgr.m_partyOptionWnd,"party deletion must precede current party-size guard");
        const auto clickCommandIndex = [&](int index) {
            const int offset = (std::max)(0, index / 2 - window->GetVisibleRowCount() + 1);
            window->SendMsg(nullptr, 7, offset - window->GetOffset(), 0, 0);
            window->OnLBtnDown(window->m_x + (index % 2 ? 150 : 50), window->m_y + 22 + 20 * (index / 2 - offset));
            Require(window->GetCurrentItem() == index, "command route audit selected a different index");
        };
        {
            struct CommandModeProbe final : CGameMode {
                std::vector<std::pair<int, int>> messages;
                bool greetingHasEmptyParameters = false;
                msgresult_t SendMsg(int message, msgparam_t value, msgparam_t parameter, msgparam_t) override {
                    messages.emplace_back(message, value);
                    if (message == 47 && value == 150 && parameter) {
                        const auto& values = *reinterpret_cast<const std::array<std::string, 3>*>(parameter);
                        greetingHasEmptyParameters = std::all_of(values.begin(), values.end(),
                            [](const auto& text) { return text.empty(); });
                    }
                    return 1;
                }
            } probe;
            struct RestoreMode {
                CMode* owner = SkillPacketReplayAccess::Current();
                int type = SkillPacketReplayAccess::CurrentType();
                ~RestoreMode() { SkillPacketReplayAccess::Restore(owner, type); }
            } restoreMode;
            SkillPacketReplayAccess::SetCurrent(&probe);
            const auto checkDispatch = [&](int tab, const auto& table) {
                window->GetTab()->SendMsg(nullptr, 13, tab, 0, 0);
                for (std::size_t index = 0; index < std::size(table); ++index) {
                    probe.messages.clear();
                    clickCommandIndex(static_cast<int>(index));
                    Require(probe.messages.size() == 1 && probe.messages.front() == std::pair{47, table[index].value},
                        "command toggle/action row did not deliver its reviewed mode value exactly once");
                }
            };
            checkDispatch(0, ro::chat::SourceCommandToggles);
            checkDispatch(1, ro::chat::SourceCommandActions);
            Require(probe.greetingHasEmptyParameters, "greeting row lost its three empty parameters");
        }
        {
            struct BasicInfoProbe final : UIBasicInfoWnd {
                std::vector<std::pair<int, int>> messages;
                msgresult_t SendMsg(UIWindow*, int message, msgparam_t value, msgparam_t, msgparam_t) override {
                    messages.emplace_back(message, value);
                    return 1;
                }
            } probe;
            struct RestoreBasicInfo {
                UIBasicInfoWnd* owner = g_windowMgr.m_basicInfoWnd;
                ~RestoreBasicInfo() { g_windowMgr.m_basicInfoWnd = owner; }
            } restoreBasicInfo;
            g_windowMgr.m_basicInfoWnd = &probe;
            constexpr int keys[]{67, 65, 68, 79, 69, 87, 83, 81, 86, 71, 80, 73, 90, 72, 77, 76, 74};
            constexpr int basicButtons[]{0, 126, 0, 127, 128, 0, 130, 129, 136, 0, 0, 0, 0, 0, 0, 0, 0};
            window->GetTab()->SendMsg(nullptr, 13, 2, 0, 0);
            for (const auto service : {ServiceAmerica, ServiceBrazil}) {
                g_serviceType = service;
                g_codePage = service == ServiceBrazil ? 1252 : 65001;
                for (int index = 0; index < static_cast<int>(std::size(keys)); ++index) {
                    const int key = keys[index];
                    if (key == 87 || key == 71 || key == 80 || key == 74) continue;
                    probe.messages.clear();
                    const auto windows = g_windowMgr.m_children.size();
                    const auto notices = g_windowMgr.GetChatEvents().size();
                    clickCommandIndex(index);
                    const int expected = basicButtons[index];
                    Require(expected ? (probe.messages.size() == 1 && probe.messages.front() == std::pair{6, expected})
                        : probe.messages.empty(), "regional window row delivered an unexpected Basic Info message");
                    Require(g_windowMgr.m_children.size() == windows && g_windowMgr.GetChatEvents().size() == notices,
                        "regional window row bypassed its Basic Info route or activated a selected no-op");
                }
            }
            Require(SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(20)) == 0,
                "regional window audit emitted an unexpected map packet");
        }
        {
            struct RestoreRegionalContext {
                CGameMode& mode;
                decltype(mode.m_skillUseInfo) pending = mode.m_skillUseInfo;
                decltype(g_session.m_guildWindow.id) guildId = g_session.m_guildWindow.id;
                decltype(g_session.m_localGuild.guildId) localGuildId = g_session.m_localGuild.guildId;
                int petJob = g_session.m_petStatus.job;
                ~RestoreRegionalContext() {
                    mode.m_skillUseInfo = pending;
                    g_session.m_guildWindow.id = guildId;
                    g_session.m_localGuild.guildId = localGuildId;
                    g_session.m_petStatus.job = petJob;
                }
            } restoreRegionalContext{mode};
            Require(!g_windowMgr.m_guildWnd && !g_windowMgr.m_partyOptionWnd && !g_windowMgr.m_petInfoWnd
                && !g_windowMgr.m_npcMenuWnd, "regional window audit requires fresh recipient windows");
            mode.m_skillUseInfo = {};
            for (const auto service : {ServiceAmerica, ServiceBrazil}) {
                g_serviceType = service;
                g_codePage = service == ServiceBrazil ? 1252 : 65001;
                auto* menu = static_cast<UINpcMenuWnd*>(g_windowMgr.MakeWindow(UIWindowMgr::WID_NPCMENUWND));
                Require(menu != nullptr, "regional Merchant row requires an NPC choice owner");
                menu->SetMenu(42, {"First", "Second"});
                menu->HandleKeyDown(VK_DOWN);
                const auto* cart = g_windowMgr.m_selectCartWnd;
                clickCommandIndex(5);
                Require(menu->GetSelectedIndex() == 0 && g_windowMgr.m_selectCartWnd == cart,
                    "regional Merchant row did not reach the source Up route");
                g_windowMgr.DeleteWindow(menu);

                g_session.m_guildWindow.id = 0;
                g_session.m_localGuild.guildId = 1;
                clickCommandIndex(9);
                Require(g_windowMgr.m_guildWnd, "regional guild row did not open its owner");
                std::vector<u8> guildRequests{0x4d, 0x01};
                for (u8 tab = 0; tab <= 4; ++tab) {
                    guildRequests.insert(guildRequests.end(), {0x4f, 0x01, tab, 0, 0, 0});
                }
                Require(peer.ReceiveExact(guildRequests.size()) == guildRequests,
                    "regional guild row did not send the owner refresh sequence");
                clickCommandIndex(9);
                Require(!g_windowMgr.m_guildWnd, "regional guild row did not close its owner");

                g_session.m_partyList = {member};
                clickCommandIndex(10);
                Require(g_windowMgr.m_partyOptionWnd, "regional party row did not open settings");
                g_session.m_partyList.clear();
                clickCommandIndex(10);
                Require(!g_windowMgr.m_partyOptionWnd, "regional party row did not close settings");

                g_session.m_petStatus.job = 1002;
                clickCommandIndex(16);
                Require(g_windowMgr.m_petInfoWnd, "regional pet row did not open its owner");
                clickCommandIndex(16);
                Require(!g_windowMgr.m_petInfoWnd, "regional pet row did not close its owner");
            }
            Require(SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(20)) == 0,
                "regional window activation left an unexpected map request");
        }
        window->SendMsg(nullptr,6,134,0,0);window->OnKeyDown(VK_RETURN);window->OnKeyDown(VK_ESCAPE);
        Require(g_windowMgr.m_commandListWnd==window,"base/default key IDs gained command close behavior");
        g_windowMgr.m_captureWindow=window->GetScrollControl();window->SendMsg(nullptr,6,135,0,0);
        Require(!g_windowMgr.m_commandListWnd && !g_windowMgr.m_captureWindow && mode.GetHelpBalloon(),"command close/capture/help ownership changed");
        g_windowMgr.DeleteWindow(mode.GetHelpBalloon());Require(!mode.GetHelpBalloon(),"external help deletion left stale mode pointer");
        struct TickMode : CMode {void Tick(u32 value){m_helpBalloonTick=value;}} helpMode;
        helpMode.MakeHelpBalloon("word_word",-500,INT_MAX,0x123456);auto* balloon=helpMode.GetHelpBalloon();const u32 tick=helpMode.GetHelpBalloonTick();
        Require(balloon && balloon->GetLines().front()=="word word" && balloon->GetFontColor()==0x563412 && balloon->m_x==-3
            && !balloon->ShouldDoHitTest(),"source balloon sanitize/color/clamp/hit behavior changed");
        helpMode.ProcessHelpBalloon(tick+99);Require(helpMode.GetHelpBalloon()==balloon,"help expired before100 ticks");
        helpMode.ProcessHelpBalloon(tick+100);Require(!helpMode.GetHelpBalloon() && std::find(g_windowMgr.m_children.begin(),g_windowMgr.m_children.end(),balloon)!=g_windowMgr.m_children.end(),"help PostQuit must clear owner before deferred deletion");
        helpMode.MakeHelpBalloon("replacement",0,0,0xffffff);auto* replacement=helpMode.GetHelpBalloon();Require(replacement!=balloon,"queued balloon was reused prematurely");
        g_windowMgr.OnProcess();Require(helpMode.GetHelpBalloon()==replacement && g_windowMgr.m_children.back()==replacement,"old deferred help deletion affected replacement/top layer");
        replacement->SetText(("|00"+std::string(40,'A')).c_str(),35);g_multiLang=true;replacement->SetText(("|00"+std::string(40,'A')).c_str(),35);
        Require(replacement->GetLines().size()==2 && replacement->GetLines()[0].size()==35 && replacement->GetLines()[1]=="|00"+std::string(8,'A'),"balloon byte threshold/charset carry changed");
        const auto saved=replacement->GetLines();replacement->SetText("",35);Require(replacement->GetLines()==saved,"empty SetText cleared source retained text");
        g_codePage=949;Require(UITransBalloonText::ReplaceUnderbars("\x81\x5f_")==std::string("\x81\x5f ",3),"underbar conversion split a source code-page character");
        replacement->SetText((std::string(34,'A')+"\x81\x41Z").c_str(),35);Require(replacement->GetLines().front().size()==36,"balloon split a multibyte character at35 bytes");
        helpMode.Tick(0xfffffff0u);helpMode.ProcessHelpBalloon(0xfffffff0u);Require(!helpMode.GetHelpBalloon(),"help unsigned deadline wrap was changed to elapsed-time subtraction");g_windowMgr.OnProcess();
    }
