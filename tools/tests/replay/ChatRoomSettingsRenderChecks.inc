#include <tuple>
#include "ui/UIChatRoomSettingsWnd.h"
#include "ui/UIPlayerContextMenuWnd.h"
#include "core/MannerFilter.h"

void CheckChatRoomSettingsUi(QGuiApplication& app,QQuickView& view,QtUiState* state,
    CGameMode& mode,QtUiStateAdapter& adapter,const QString& output)
{
    g_windowMgr.RemoveAllWindows();
    struct Restore {
        int scale=GetConfiguredUiScalePercent(),folder=g_readFolderFirst;
        std::filesystem::path cwd=std::filesystem::current_path();
        ro::MannerFilter filter=ro::GetMannerFilter();ro::commerce::State commerce=ro::commerce::state;
        ~Restore(){g_windowMgr.RemoveAllWindows();SetRuntimeUiScalePercent(scale);g_readFolderFirst=folder;
            std::filesystem::current_path(cwd);ro::GetMannerFilter()=std::move(filter);ro::commerce::state=std::move(commerce);}
    } restore;
    const auto assets=std::filesystem::path(output.toStdString())/"entry-assets";
    std::filesystem::current_path(assets);g_readFolderFirst=1;SetRuntimeUiScalePercent(100);ro::commerce::state={};
    ro::GetMannerFilter().Clear();ro::GetMannerFilter().AppendEncodedFile("BAD\r\n",65001);
    const std::string invitation = " wishes to adopt you. Do you accept?";
    const std::string warning = "When you become a child, you will be unable to become a Transcendent Class character, all stats will be limited to a maximum of 80, and Max HP/SP will be reduced. Are you sure that you want to be adopted?";
    {
        std::ofstream f("msgstringtable.txt", std::ios::binary);
        for (int i = 0; i <= 888; ++i) {
            f << (i == 14 ? "" : i == 125 ? "Make a Room" : i == 130 ? "Chat room" : i == 131 ? " Ppl" : i == 200 ? "Private" : i == 201 ? "Public" : i == 794 ? invitation : i == 888 ? warning : "Settings label") << "#\r\n";
        }
    }
    const auto pointer=[&](UINT message,int x,int y){WindowProc(g_hMainWnd,message,message==WM_LBUTTONUP?0:MK_LBUTTON,
        MAKELPARAM(UiScaleLogicalToRawCoordinate(x),UiScaleLogicalToRawCoordinate(y)));};
    const auto tap=[&](int x,int y){pointer(WM_LBUTTONDOWN,x,y);pointer(WM_LBUTTONUP,x,y);};
    int framesSaved=0;
    const auto capture=[&](const QString& name){
        state->setUiScale(GetConfiguredUiScaleFactor());adapter.syncChat();Frames(app,view);
        auto* form=g_windowMgr.m_chatRoomMakeWnd?g_windowMgr.m_chatRoomMakeWnd:g_windowMgr.m_chatRoomChangeWnd;
        Require(form,"settings render lost managed owner");
        auto* item=Find(view.rootObject(),form->IsChange()?"sourceRoomChange":"sourceRoomMake");
        Require(item && item->isVisible(),"actual QML settings owner missing");
        const auto pos=item->mapToScene(QPointF(0,0));
        Require(qRound(pos.x())==UiScaleLogicalToRawCoordinate(form->m_x) && qRound(pos.y())==UiScaleLogicalToRawCoordinate(form->m_y),"settings QML source placement/scale diverged");
        const auto settings=state->chatWindowUi().value("roomSettings").toList();
        Require(settings.size()==1 && !settings[0].toMap().contains("password")
            && settings[0].toMap().value("masked").toString()==QString(static_cast<int>(form->GetPasswordText().size()),QChar('*')),"settings projection exposed password or lost mask");
        const bool editing=g_windowMgr.m_editWindow==form && !g_windowMgr.m_modalWindow && form->GetPopupKind()<0;
        auto* titleCaret=Find(view.rootObject(),item->objectName()+"TitleEditCaret");
        auto* passwordCaret=Find(view.rootObject(),item->objectName()+"PasswordEditCaret");
        Require(titleCaret && passwordCaret && titleCaret->isVisible()==(editing && !form->IsPasswordFocused())
            && passwordCaret->isVisible()==(editing && form->IsPasswordFocused()),"room caret diverged from native keyboard focus");
        Require(form->GetPasswordBounds().top>form->GetPrivacyBounds().bottom,"room password overlaps privacy control");
        ArgbDibSurface dib;Require(dib.EnsureSize(view.width(),view.height()),"settings native DIB failed");
        std::fill_n(dib.GetPixels(),view.width()*view.height(),0xff181b20u);form->DrawToHdc(dib.GetDC());
        if(g_windowMgr.m_roomMessageBox)g_windowMgr.m_roomMessageBox->DrawToHdc(dib.GetDC());
        auto native=QImage(reinterpret_cast<uchar*>(dib.GetPixels()),view.width(),view.height(),view.width()*4,QImage::Format_RGB32).copy();
        if(GetConfiguredUiScalePercent()!=100)native=native.scaled(qRound(native.width()*GetConfiguredUiScaleFactor()),qRound(native.height()*GetConfiguredUiScaleFactor()),Qt::IgnoreAspectRatio,Qt::FastTransformation).copy(0,0,view.width(),view.height());
        const auto qt=view.grabWindow().convertToFormat(QImage::Format_RGB32);
        if(!g_windowMgr.m_roomMessageBox){const int x=UiScaleLogicalToRawCoordinate(form->m_x+form->GetButton(118)->x+5),y=UiScaleLogicalToRawCoordinate(form->m_y+form->GetButton(118)->y+5);
            const QColor expected=form->GetPressedButton()==118?QColor("#806040"):QColor("#c0a080");
            const QColor qtExpected=form->GetPressedButton()==118?QColor("#c0dfff"):QColor("#f7fbff");
            Require(native.pixelColor(x,y)==expected && qt.pixelColor(x,y)==qtExpected,"settings native artwork or Qt button fill differs");}
        if(auto* message=g_windowMgr.m_roomMessageBox){auto* box=Find(view.rootObject(),"sourceRoomValidation");
            Require(box && box->isVisible() && box->z()>3000,"validation did not project above commerce dialogs");
            const auto point=box->mapToScene(QPointF(0,0));Require(qRound(point.x())==UiScaleLogicalToRawCoordinate(message->m_x)
                && qRound(point.y())==UiScaleLogicalToRawCoordinate(message->m_y),"modal source placement/scale differs");
            const int x=UiScaleLogicalToRawCoordinate(message->m_x+194),y=UiScaleLogicalToRawCoordinate(message->m_y+101);
            Require(native.pixelColor(x,y)==QColor("#c0a080") && qt.pixelColor(x,y)==QColor("#f7fbff"),"validation button pixels missing above settings");}
        Require(native.save(output+"/"+name+".native.png") && qt.save(output+"/"+name+".qml.png"),"save settings frame failed");
        const auto formRect=item->mapRectToScene(item->boundingRect()).toAlignedRect();
        Require(qt.rect().contains(formRect),"room form extends outside client");
        if(name=="chat-settings-password" || name=="chat-settings-combo" || name=="chat-settings-title")
            Require(qt.copy(formRect).save(output+"/"+name+".form.png"),"save cropped room form failed");
        ++framesSaved;
        if (name == "chat-settings-combo-key") {
            const RECT popup = form->GetPopupBounds();
            const QRect row(form->m_x + popup.left,
                form->m_y + popup.top + 16 * (form->GetPopupSelection() - form->GetPopupFirst()),
                popup.right - popup.left, 16);
            const int nativePixels = Pixels(native, row, qRgb(50, 200, 200));
            const int qtPixels = Pixels(qt, row, qRgb(204, 230, 255));
            Require(nativePixels > row.width() * 8 && qtPixels > row.width() * 8,
                ("native and Qt selected room row highlight coverage differs: "
                    + std::to_string(nativePixels) + " / " + std::to_string(qtPixels)).c_str());
        }
    };
    Require(g_windowMgr.OnQtKeyDown('C',true,false,false),"actual Alt+C was not consumed");auto* make=g_windowMgr.m_chatRoomMakeWnd;
    Require(make,"Alt+C did not create settings owner");
    const auto title=make->GetTitleBounds(),password=make->GetPasswordBounds(),limit=make->GetComboBounds(162);
    tap(make->m_x+title.left+8,make->m_y+title.top+8);
    Require(!make->IsPasswordFocused() && make->GetPeopleLabel()=="20 people" && make->GetPeopleLabel(0)=="2 people",
        "room title focus or people labels incorrect");
    capture("chat-settings-title");
    for(char c:std::string("Literal <title>"))WindowProc(g_hMainWnd,WM_CHAR,c,0);
    pointer(WM_LBUTTONDOWN,make->m_x+make->GetPrivacySplit()+8,make->m_y+make->GetPrivacyBounds().top+8);
    Require(make->IsPrivate(),"source radio did not dispatch on mouse down");pointer(WM_LBUTTONUP,-20,-20);
    tap(make->m_x+password.left+8,make->m_y+password.top+8);for(char c:std::string("secret123"))WindowProc(g_hMainWnd,WM_CHAR,c,0);
    Require(make->GetPasswordText()=="secret12","settings max8/native focused input failed");
    g_windowMgr.OnKeyDown(VK_LEFT);
    capture("chat-settings-password");
    auto* maskCaret = Find(view.rootObject(), "sourceRoomMakePasswordEditCaret");
    Require(maskCaret && maskCaret->property("position").toInt() == 7, "password caret ignored Left");
    g_windowMgr.OnKeyDown(VK_DELETE);
    g_windowMgr.OnChar('2');
    Require(make->GetPasswordText() == "secret12", "password Delete or insertion missed the caret");
    make->OnKeyDown(VK_TAB);
    Require(!make->IsPasswordFocused(),"Tab did not return to the title");
    make->SetTitleText("A\xc3\xa9" "B");
    g_windowMgr.OnKeyDown(VK_LEFT);
    capture("chat-settings-tab");
    auto* titleCaret = Find(view.rootObject(), "sourceRoomMakeTitleEditCaret");
    Require(titleCaret && titleCaret->property("position").toInt() == 2, "room caret used a byte index");
    g_windowMgr.OnChar('\b');
    Require(make->GetTitleText() == "AB", "room Backspace split a character");
    make->SetTitleText("Literal <title>");
    tap(make->m_x+limit.left+8,make->m_y+limit.top+8);Require(make->GetPopupKind()==0,"people combo did not open on release");
    make->OnWheel(-120);make->OnWheel(-120);make->OnWheel(-120);capture("chat-settings-combo");
    const auto popupBounds=make->GetPopupBounds();
    tap(make->m_x+popupBounds.left+8,make->m_y+popupBounds.bottom-8);Require(make->GetPeople()==20 && make->GetPopupKind()<0,"people popup final choice failed");
    const auto priorSkill = mode.m_skillUseInfo;
    mode.m_skillUseInfo.useType = 0;
    tap(make->m_x + limit.left+8, make->m_y + limit.top+8);
    Require(make->GetPopupSelection() == 0 && make->GetPopupFirst() == 0,
        "source capacity combo must open at the first row");
    for (int row = 0; row < 4; ++row) {
        WindowProc(g_hMainWnd, WM_KEYDOWN, VK_DOWN, 0);
    }
    Require(make->GetPopupSelection() == 4 && make->GetPopupFirst() == 2 && make->GetPeople() == 20,
        "native Down must scroll the uncommitted capacity selection");
    g_windowMgr.ProcessSourceCommandWindowKey(87);
    Require(make->GetPopupSelection() == 3, "Merchant must reach the current room combo");
    Require(g_windowMgr.OnQtKeyDown(VK_UP, false, false, false) && make->GetPopupSelection() == 2,
        "Qt Up must move the same room combo selection");
    capture("chat-settings-combo-key");
    WindowProc(g_hMainWnd, WM_KEYDOWN, VK_ESCAPE, 0);
    Require(make->GetPopupKind() < 0 && make->GetPeople() == 20 && g_windowMgr.m_chatRoomMakeWnd == make,
        "Escape must dismiss the combo without committing or closing the room form");

    make->SendMsg(nullptr, 6, 163, 0, 0);
    Require(make->GetPopupKind() == 1 && make->GetPopupSelection() == 0,
        "class combo must open on its general chat-room row");
    WindowProc(g_hMainWnd, WM_KEYDOWN, VK_UP, 0);
    WindowProc(g_hMainWnd, WM_KEYDOWN, VK_RETURN, 0);
    Require(make->GetPopupKind() < 0 && make->GetPeople() == 20 && g_windowMgr.m_chatRoomMakeWnd == make,
        "class combo confirmation must close only the popup");

    make->SendMsg(nullptr, 6, 162, 0, 0);
    WindowProc(g_hMainWnd, WM_KEYDOWN, VK_DOWN, 0);
    WindowProc(g_hMainWnd, WM_KEYDOWN, VK_RETURN, 0);
    Require(make->GetPopupKind() < 0 && make->GetPeople() == 3,
        "capacity combo confirmation must commit its highlight without submitting the form");
    make->SendMsg(nullptr, 6, 162, 0, 0);
    g_windowMgr.OnLBtnDown(make->m_x - 2, make->m_y + 24);
    g_windowMgr.OnLBtnUp(make->m_x - 2, make->m_y + 24);
    Require(make->GetPopupKind() < 0 && make->GetPeople() == 3,
        "outside pointer down must dismiss the popup without committing it");
    make->ChoosePeople(5);
    mode.m_skillUseInfo = priorSkill;
    pointer(WM_LBUTTONDOWN,make->m_x+make->GetButton(118)->x+5,make->m_y+make->GetButton(118)->y+5);Require(GetCapture()==g_hMainWnd,"settings button lacks actual capture");capture("chat-settings-pressed");
    pointer(WM_LBUTTONUP,-20,-20);Require(g_windowMgr.m_chatRoomMakeWnd==make && !GetCapture(),"outside release submitted settings or retained capture");
    adapter.syncChat();
    Frames(app,view);
    QPointer<QQuickItem> roomForm = Find(view.rootObject(),"sourceRoomMake");
    Require(roomForm && roomForm->isVisible(),"missing Make a Room before dragging");
    std::vector<std::pair<QPointer<QQuickItem>, QPointF>> arrows;
    const auto collectArrows = [&](auto&& self, QQuickItem* node) -> void {
        if (!node->isVisible()) return;
        if (node->property("shape").toString()=="down")
            arrows.emplace_back(node,node->mapToItem(roomForm,QPointF()));
        for (auto* child : node->childItems()) self(self,child);
    };
    collectArrows(collectArrows,roomForm);
    Require(arrows.size()==2,"missing room dropdown arrows before dragging");
    const int x=make->m_x,y=make->m_y;
    pointer(WM_LBUTTONDOWN,x+3,y+115);
    for (int step=1;step<=5;++step) {
        pointer(WM_MOUSEMOVE,x+3+4*step,y+115+2*step);
        adapter.syncChat();
        Require(roomForm && roomForm==Find(view.rootObject(),"sourceRoomMake")
            && roomForm->x()==make->m_x && roomForm->y()==make->m_y,
            "room form replaced or left behind during drag");
        for (const auto& [arrow,local] : arrows)
            Require(arrow && arrow->isVisible() && arrow->mapToItem(roomForm,QPointF())==local,
                "room dropdown arrow replaced or displaced during drag");
    }
    pointer(WM_LBUTTONUP,-20,-20);
    Require(make->m_x==x+20 && make->m_y==y+10 && !GetCapture(),"settings frame drag/outside release failed");
    pointer(WM_LBUTTONDOWN,make->m_x+3,make->m_y+115);WindowProc(g_hMainWnd,WM_CANCELMODE,0,0);
    Require(!g_windowMgr.m_captureWindow && !GetCapture(),"settings cancellation retained capture");
    make->SetTitleText("BAD");WindowProc(g_hMainWnd,WM_KEYDOWN,VK_RETURN,0);
    Require(g_windowMgr.m_roomMessageBox && g_windowMgr.m_roomMessageBox->GetText().empty(),"known-empty modal label missing");capture("chat-settings-validation-empty");
    WindowProc(g_hMainWnd,WM_CHAR,'z',0);Require(make->GetTitleText()=="BAD","modal leaked text into settings");
    WindowProc(g_hMainWnd,WM_KEYDOWN,VK_ESCAPE,0);Require(g_windowMgr.m_editWindow==make,"modal did not restore settings focus");
    g_windowMgr.DeleteWindow(make);g_windowMgr.MakeWindow(UIWindowMgr::WID_CHATROOMWND);
    mode.m_lastChatroomInfo={"Prior","abcd",0,3,2,0x11223344};g_windowMgr.m_chatRoomWnd->AddMember(g_session.GetPlayerName(),0);g_windowMgr.m_chatRoomWnd->OpenMemberMenu(0,0);
    const auto settingsAction=g_windowMgr.m_chatRoomMenuWnd->GetItemRect(1);
    tap(settingsAction.left+2,settingsAction.top+2);
    Require(!g_windowMgr.m_chatRoomMenuWnd,"settings action left its popup above the editor");
    auto* change=g_windowMgr.m_chatRoomChangeWnd;Require(change && change->GetPeople()==2 && change->GetPeopleLabel().find("20")==0,"actual settings prefill quirks changed");
    WindowProc(g_hMainWnd,WM_CHAR,'N',0);Require(change->GetTitleText()=="N","native selected title was not replaced");
    WindowProc(g_hMainWnd, WM_CHAR, 0x00e9, 0);
    Require(change->GetTitleText() == u8"Né", "Windows character input did not preserve the accented title");
    g_windowMgr.RepositionManagedWindowsForUiScale(GetConfiguredUiScalePercent(),125);
    SetRuntimeUiScalePercent(125);capture("chat-settings-change-125");
    change->SetTitleText("");WindowProc(g_hMainWnd,WM_KEYDOWN,VK_RETURN,0);capture("chat-settings-validation-125");
    g_windowMgr.DeleteWindow(change);WindowProc(g_hMainWnd,WM_KEYDOWN,VK_RETURN,0);
    Require(!g_windowMgr.m_editWindow && !g_windowMgr.m_modalWindow,"modal restored destroyed settings editor");
    g_windowMgr.RemoveAllWindows();adapter.syncChat();Frames(app,view);
    Require(state->chatWindowUi().value("roomSettings").toList().empty() && !Find(view.rootObject(),"sourceRoomValidation")->isVisible(),"settings QML teardown retained owners");
    QFile result(output+"/chat-settings-results.json");Require(result.open(QIODevice::WriteOnly),"settings result open failed");
    result.write(QJsonDocument(QJsonObject{{"native_qml_frames",framesSaved},{"focus_carets",true},{"radio_down",true},{"combo",true},{"masked_native_input",true},
        {"capture_cancel_release",true},{"known_empty_modal",true},{"prefill",true},{"scale_125",true},{"deleted_editor",true},{"outcome","PASS"}}).toJson());

    SetRuntimeUiScalePercent(100);
    QImage cancelBitmap(40, 20, QImage::Format_RGB32);
    cancelBitmap.fill(QColor("#a0c080"));
    Require(cancelBitmap.save(QString::fromStdString((assets / "btn_cancel.bmp").string())),
        "adoption cancel fixture missing");
    const auto captureConsent = [&](int id, const std::string& expected, const QString& name) {
        // The preceding settings case used 125%; restore the Qt projection too.
        state->setUiScale(GetConfiguredUiScaleFactor());
        auto* dialog = g_windowMgr.m_roomMessageBox;
        Require(dialog && dialog == g_windowMgr.m_modalWindow && dialog->HasCancel()
            && dialog->GetMessageId() == id && dialog->GetText() == expected,
            "adoption prompt did not retain its full localized text");
        state->setUiScale(GetConfiguredUiScaleFactor());
        adapter.syncChat();
        Frames(app, view);
        auto* box = Find(view.rootObject(), "sourceRoomValidation");
        auto* label = Find(view.rootObject(), "sourceRoomValidationText");
        Require(box && box->isVisible() && label && label->isVisible()
            && label->property("text").toString() == QString::fromStdString(expected)
            && label->property("contentHeight").toReal() <= label->height(),
            "Qt adoption prompt lost or clipped its text");
        const auto& ok = dialog->GetButton();
        const auto& cancel = dialog->GetCancelButton();
        Require(22 + dialog->GetMessageBodyHeight() <= std::min(ok.y, cancel.y),
            "adoption buttons overlap the message body");
        ArgbDibSurface dib;
        Require(dib.EnsureSize(view.width(), view.height()), "adoption native DIB failed");
        std::fill_n(dib.GetPixels(), view.width() * view.height(), 0xff181b20u);
        QFont font("Segoe UI");
        font.setPixelSize(12);
        Require(QFontMetrics(font).boundingRect(QRect(0, 0, 260, 1000), Qt::TextWordWrap,
            QString::fromStdString(expected)).height() <= dialog->GetMessageBodyHeight(),
            "native adoption prompt clips its text");
        dialog->DrawToHdc(dib.GetDC());
        const auto native = QImage(reinterpret_cast<uchar*>(dib.GetPixels()), view.width(), view.height(),
            view.width() * 4, QImage::Format_RGB32).copy();
        const auto qt = view.grabWindow().convertToFormat(QImage::Format_RGB32);
        Require(native.pixelColor(dialog->m_x + ok.x + 5, dialog->m_y + ok.y + 5) == QColor("#c0a080")
            && native.pixelColor(dialog->m_x + cancel.x + 5, dialog->m_y + cancel.y + 5) == QColor("#a0c080"),
            "adoption confirmation buttons did not render");
        for(const auto& item:std::array<std::tuple<const char*,int,int>,2>{{
                {"sourceRoomValidationAccept",ok.x,ok.y},{"sourceRoomValidationCancel",cancel.x,cancel.y}}}) {
            auto* control=Find(view.rootObject(),std::get<0>(item));
            Require(control && control->isVisible(),"adoption confirmation Qt control missing");
            const auto data=control->property("button").toMap();
            const auto position=control->mapToScene(QPointF(0,0));
            Require(control->property("color").value<QColor>()==QColor(data.value("pressed").toBool()?"#c0dfff":"#f7fbff")
                && qRound(position.x())==dialog->m_x+std::get<1>(item) && qRound(position.y())==dialog->m_y+std::get<2>(item),
                "adoption confirmation Qt styling or native hit bounds differ");
        }
        Require(native.save(output + "/" + name + ".native.png")
            && qt.save(output + "/" + name + ".qml.png"), "could not save adoption frames");
    };
    mode.ReceiveAdoptionInvitation(100, 200, "Parent");
    captureConsent(794, "Parent" + invitation, "adoption-invitation");
    auto* dialog = g_windowMgr.m_roomMessageBox;
    tap(dialog->m_x + dialog->GetButton().x + 5, dialog->m_y + dialog->GetButton().y + 5);
    captureConsent(888, warning, "adoption-consequences");
    mode.ClearAdoptionInvitation();
    mode.UpdateAdoptionInvitation();
    adapter.syncChat();
    Frames(app, view);
    Require(!g_windowMgr.m_roomMessageBox && !g_windowMgr.m_modalWindow
        && !Find(view.rootObject(), "sourceRoomValidation")->isVisible(),
        "adoption teardown retained the warning");
}

void CheckAdoptionParentMenu(QGuiApplication& app, QQuickView& view, QtUiState* state,
    CGameMode& mode, const QString& output)
{
    auto* world = mode.m_world;
    Require(world, "adoption parent menu fixture needs a world");
    CGameActor candidate;
    candidate.m_gid = 0xabc001;
    candidate.m_isPc = 1;
    candidate.m_job = 0;
    world->RegisterActor(&candidate);
    CHARACTER_INFO parent{};
    parent.level = 70;
    parent.job = 7;
    g_session.SetSelectedCharacterAppearance(parent);
    PLAYER_SKILL_INFO recall{};
    recall.SKID = 336;
    recall.m_isValid = 1;
    recall.level = 1;
    g_session.SetSkillItem(recall);
    FRIEND_INFO member{};
    member.isValid = 1;
    member.AID = candidate.m_gid;
    member.characterName = "Candidate";
    g_session.m_partyList = {member};
    SetRuntimeUiScalePercent(100);
    state->setUiScale(1.0);
    const auto capture = [&](bool eligible, const QString& name) {
        Require(mode.OpenPlayerContextMenu(candidate.m_gid, "Candidate", 60, 60),
            "could not open the production player menu");
        auto* menu = g_windowMgr.m_playerContextMenuWnd;
        const auto& entries = menu->GetEntries();
        const auto count = std::count_if(entries.begin(), entries.end(), [](const auto& entry) {
            return entry.actionId == CGameMode::PlayerContext_RequestAdoption;
        });
        Require(count == (eligible ? 1 : 0), "native adoption menu eligibility differs");
        PopulateCommerceUi(state, mode, false);
        Frames(app, view);
        auto* panel = Find(view.rootObject(), "commerce_playerMenu");
        auto* row = Find(view.rootObject(), "commerceContext10");
        Require(panel && panel->isVisible() && (row && row->isVisible()) == eligible,
            "Qt adoption menu eligibility differs");

        ArgbDibSurface dib;
        Require(dib.EnsureSize(view.width(), view.height()), "adoption menu native DIB failed");
        std::fill_n(dib.GetPixels(), view.width() * view.height(), 0xff181b20u);
        menu->DrawMenu(dib.GetDC());
        const auto native = QImage(reinterpret_cast<uchar*>(dib.GetPixels()), view.width(), view.height(),
            view.width() * 4, QImage::Format_RGB32).copy();
        const auto qt = view.grabWindow().convertToFormat(QImage::Format_RGB32);
        if (eligible) {
            Require(entries.back().label.find("Candidate") != std::string::npos
                && row->property("label").toString() == QString::fromStdString(entries.back().label),
                "adoption action label lost the candidate name");
            const auto qtBounds = row->mapRectToScene(QRectF(0, 0, row->width(), row->height())).toAlignedRect();
            const auto panelBounds = panel->mapRectToScene(QRectF(0, 0, panel->width(), panel->height())).toAlignedRect();
            Require(qt.rect().contains(qtBounds) && panelBounds.contains(qtBounds),
                "Qt adoption row extends outside its visible menu");
            // The final native row is surrounded by 24 pixels of bottom padding.
            const QRect nativeRow(menu->m_x + 12, menu->m_y + menu->m_h - 54, 220, 30);
            int textPixels = 0;
            for (int y = nativeRow.top(); y <= nativeRow.bottom(); ++y) {
                for (int x = nativeRow.left(); x <= nativeRow.right(); ++x) {
                    if (native.pixelColor(x, y).value() < 80) ++textPixels;
                }
            }
            Require(textPixels > 40, "native adoption row has no rendered text");
        }
        Require(native.save(output + "/" + name + ".native.png")
            && qt.save(output + "/" + name + ".qml.png"), "could not save adoption parent menu frames");
        g_windowMgr.ClosePlayerContextMenu();
    };
    capture(true, "adoption-parent-eligible");
    candidate.m_job = 4023;
    capture(false, "adoption-parent-ineligible");
    world->UnregisterActor(&candidate);
    PopulateCommerceUi(state, mode, false);
}
