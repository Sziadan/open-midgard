#include "../../src/qtui/QtUiState.h"
#include "../../src/ui/BasicInfoLayout.h"
#include "../../src/ui/StatusLayout.h"
#include "../../src/ui/LoginLayout.h"
#include "../../src/ui/MakeCharLayout.h"
#include "../../src/qtui/EquipmentLayoutForQt.h"
#include "../../src/qtui/SkillTreeGeometry.h"
#include <QGuiApplication>
#include <QQuickView>
#include <QQuickItem>
#include <QQmlContext>
#include <QQmlComponent>
#include "../../src/ui/UiMetrics.h"
#include "../../src/ui/SkillTreeModel.h"
#include <QFile>
#include <QJsonDocument>
#include <QJsonArray>
#include <QJsonObject>
#include <QQuickImageProvider>
#include <QPainter>
#include <QTimer>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QImage>
#include <QDir>
#include <QDebug>
#include <memory>
#include <cstdio>
#include <QFontDatabase>
static int qmlErrors = 0;

#include "TextAudit.h"
QQuickItem* FindVisualItem(QQuickItem* item,const QString& name) {
    if(item->objectName()==name)return item;
    for(auto* child:item->childItems())if(auto* found=FindVisualItem(child,name))return found;
    return nullptr;
}
#include "UnifiedFixtures.inc"
int main(int argc, char** argv) {
    qputenv("QT_QUICK_BACKEND", "software");
    qputenv("QT_QPA_PLATFORM", "offscreen");
    qInstallMessageHandler([](QtMsgType type, const QMessageLogContext&, const QString& message) {
        if (type != QtInfoMsg && (message.contains("TypeError") || message.contains("ReferenceError") || message.contains("Error:") || message.contains("Binding loop") || message.contains("Unable to assign"))) ++qmlErrors;
        FILE* log = fopen("build-qt-preview/preview.log", "a");
        if(log) { const auto utf=message.toUtf8(); fwrite(utf.constData(),1,utf.size(),log); fputc('\n',log); fclose(log); }
    });
    qputenv("QT_QPA_FONTDIR", "C:/Windows/Fonts");
    QGuiApplication app(argc,argv);
    QFontDatabase::addApplicationFont("C:/Windows/Fonts/segoeui.ttf");
    QFontDatabase::addApplicationFont("C:/Windows/Fonts/seguisb.ttf");
    QFontDatabase::addApplicationFont("C:/Windows/Fonts/segoeuib.ttf");
    const double scale=argc>1?QString(argv[1]).toDouble():1;
    const bool unifiedCase=argc>2&&QString(argv[2]).startsWith("unified-");
    const bool controlsCase=argc>2&&QString(argv[2]).startsWith("controls");
    const bool gatedTree=argc>2&&QString(argv[2])=="tree-gated";
    const bool statusCase=argc>2&&QString(argv[2]).startsWith("status");
    const bool equipCase=argc>2&&QString(argv[2]).startsWith("equipment");
    const bool loginCase=argc>2&&QString(argv[2]).startsWith("login");
    const bool loadingCase=argc>2&&QString(argv[2]).startsWith("loading");
    const bool authCase=loginCase||loadingCase;
    const bool equipCompact=equipCase&&QString(argv[2]).startsWith("equipment-compact");
    const bool equipExtreme=equipCase&&QString(argv[2])=="equipment-extreme";
    const bool equipEmpty=equipCase&&QString(argv[2]).endsWith("empty");
    const bool statusDisabled=argc>2&&QString(argv[2])=="status-disabled";
    const bool extreme=argc>2&&(QString(argv[2])=="extreme"||QString(argv[2])=="status-extreme");
    const bool mini=argc>2&&(QString(argv[2])=="mini"||QString(argv[2])=="status-mini"||(equipCase&&QString(argv[2]).endsWith("mini")));
    const bool small=argc>3&&QString(argv[3])=="small";
    const bool large=argc>3&&QString(argv[3])=="large";
    const int basicX=small?0:24, basicY=small?0:24;
    const bool treeCase=argc>2&&QString(argv[2]).startsWith("tree");
    QtUiState state;
    state.setUiScale(scale);
    state.setBasicInfoVisible(true);
    state.setBasicInfoMini(mini);
    state.setBasicInfoGeometry(basicX,basicY,basicInfoLayout::width,mini?basicInfoLayout::miniHeight:basicInfoLayout::height);
    QVariantMap basic{{"name",extreme?"A very long character name to check truncation":"Sziadan"},{"jobName",extreme?"Transcendent High Priest with a long title":"Assassin"},
        {"hp",extreme?1:8609},{"maxHp",extreme?99999999:8609},{"sp",extreme?0:426},{"maxSp",extreme?99999999:426},
        {"level",99},{"jobLevel",50},{"expPercent",extreme?0:72},{"jobExpPercent",extreme?100:38},
        {"weight",extreme?999999:1200},{"maxWeight",extreme?999999:5000},
        {"weightText",extreme?"Weight: 999999 / 999999":"Weight: 1200 / 5000"},
        {"moneyText",extreme?"Zeny: 2,147,483,647":"Zeny: 40,800"},
        {"miniHeaderText","Base Lv. 99 / Assassin / 72%"},{"miniStatusText","HP 8609 / 8609   SP 426 / 426"}};
    QVariantList buttons;
    const QStringList icons{"status","option","items","equip","skill","map","comm","friend","quest"};
    for(int i=0;i<icons.size();++i) { const auto rect=basicInfoLayout::menuButton(i);
    if(rect.x<0||rect.y<17||rect.x+rect.width>basicInfoLayout::width||rect.y+rect.height>basicInfoLayout::height)return 4;
    buttons.append(QVariantMap{{"x",basicX+rect.x},{"y",basicY+rect.y},{"width",rect.width},{"height",rect.height},{"visible",true},{"icon",icons[i]},{"label",""},{"hovered",i==0},{"pressed",false}}); }
    for(int i=0;i<icons.size();++i)for(int j=i+1;j<icons.size();++j) {
        const auto a=basicInfoLayout::menuButton(i), b=basicInfoLayout::menuButton(j);
        if(a.x < b.x+b.width && a.x+a.width > b.x && a.y < b.y+b.height && a.y+a.height > b.y)return 6;
    }
    basic["menuButtons"]=buttons;
    basic["systemButtons"]=QVariantList{QVariantMap{{"x",basicX+(mini?3:306)},{"y",basicY+3},{"width",11},{"height",11},{"visible",true},{"label",mini?"B":"_"},{"hovered",false},{"pressed",false}}};
    state.setBasicInfoData(basic);
    state.setOptionVisible(true);state.setOptionGeometry(368,24,308,422);
    QVariantMap option{{"title","Options"},{"collapsed",false},{"activeTab",3},{"keybindingBar",1},{"contentX",378},{"contentY",85},{"contentWidth",288},{"contentHeight",349}};
    QVariantList tabs,bindings;
    const QStringList tabNames{"Game","Graphics","Audio","Keybinding"};
    for(int i=0;i<4;++i)tabs.append(QVariantMap{{"x",378+72*i},{"y",63},{"width",70},{"height",23},{"label",tabNames[i]},{"active",i==3}});
    option["systemButtons"]=QVariantList{QVariantMap{{"x",651},{"y",30},{"width",19},{"height",20},{"label","X"},{"visible",true}}};
    option["tabs"]=tabs;
    for(int i=0;i<9;++i)bindings.append(QVariantMap{{"x",390+(i%3)*89},{"y",175+(i/3)*56},{"width",85},{"height",48},{"column",i},{"label",""},{"value",QString("Ctrl+%1").arg(i+1)},{"capturing",i==4}});
    option["keybindings"]=bindings;
    state.setOptionData(option);
    state.setShortCutVisible(true);state.setShortCutGeometry(24,432,295,89);state.setShortCutRows(3);
    QVariantList shortcuts;
    for(int i=0;i<27;++i)shortcuts.append(QVariantMap{{"row",i/9},{"column",i%9},{"occupied",false},{"isSkill",false},{"hover",i==4},{"count",0}});
    state.setShortCutSlots(shortcuts);
    const int statusX=statusCase?12:24, statusY=statusCase?16:232;
    state.setStatusVisible(true);state.setStatusMini(mini);
    state.setStatusGeometry(statusX,statusY,statusLayout::width,mini?statusLayout::miniHeight:statusLayout::height);
    QVariantList stats;
    const QStringList statNames{"STR","AGI","VIT","INT","DEX","LUK"};
    for(int i=0;i<6;++i)stats.append(QVariantMap{{"label",statNames[i]},
        {"base",extreme?9999:30+i*10},{"bonus",extreme?(i==2?-999:999):2+i*3},
        {"rowY",statusLayout::rowY(i)},{"canIncrease",!statusDisabled&&i<4},{"cost",i<4?2+i:0},
        {"increaseX",statusX+statusLayout::increaseX},{"increaseY",statusY+statusLayout::rowY(i)+1},
        {"increaseWidth",statusLayout::increaseSize},{"increaseHeight",statusLayout::increaseSize}});
    state.setStatusData(QVariantMap{{"title","Status"},{"stats",stats},
        {"attackText",extreme?"999999 + 999999":"224 + 30"},{"matkText",extreme?"999999~999999":"302~480"},
        {"hit",165},{"critical",8},{"itemDefText",extreme?"999999 + 999999":"13 + 2"},
        {"itemMdefText","0 + 94"},{"fleeText","102 + 9"},{"aspdText","147"},{"statusPoint",statusDisabled?0:172},
        {"miniPointsText",statusDisabled?"Points 0":"Points 172"},
        {"systemButtons",QVariantList{
            QVariantMap{{"x",statusX+statusLayout::width-28},{"y",statusY+3},{"width",12},{"height",11},{"visible",true},{"label",mini?"B":"_"}},
            QVariantMap{{"x",statusX+statusLayout::width-14},{"y",statusY+3},{"width",12},{"height",11},{"visible",true},{"label","X"}}}}});
    state.setAnchors(QVariantList{QVariantMap{{"x",24*scale},{"y",390*scale},{"text","Inventory - Alt+E"},{"kind","uiTooltip"},{"background","#f0363b42"},{"foreground","#ffffff"},{"showBubble",true}}});
    if(small) {
        state.setOptionVisible(false);state.setStatusVisible(false);state.setShortCutVisible(false);state.setAnchors({});
    }
    if(statusCase){state.setBasicInfoVisible(false);state.setOptionVisible(false);state.setShortCutVisible(false);state.setAnchors({});}
    equipmentLayout::Layout equipLayout;
    if(equipCase) {
        state.setBasicInfoVisible(false);state.setOptionVisible(false);state.setShortCutVisible(false);state.setStatusVisible(false);state.setAnchors({});
        const QStringList names{"+7 Apple of Archer", "Gangster Scarf", "+7 Immune Muffler [1]", "Clip of Muscle [1]",
            "Elven Ears", "+8 Pantie of Ares [1]", "+7 Cranial Buckler [1]", "+7 Green Boots [1]",
            "Glove of Dexterity [1]", "+10 Quadruple Bloody Composite Bow [4]", "Silver Arrow"};
        std::array<int,11> heights{};
        for(int i=0;i<11;++i) heights[i]=equipmentLayout::NameHeightForQt(equipExtreme
            ?QString("+10 Quadruple Very Long Prefix %1 of Extremely Long Card Suffix [4]").arg(names[i]):names[i]);
        equipLayout=equipmentLayout::Build(heights,equipCompact);
        const int x=12,y=12;
        state.setEquipVisible(true);state.setEquipMini(mini);
        state.setEquipGeometry(x,y,equipLayout.width,mini?equipmentLayout::miniHeight:equipLayout.height);
        QVariantList equipmentSlots;
        for(int i=0;i<11;++i) {
            const auto icon=equipLayout.icons[i],card=equipLayout.cards[i],name=equipLayout.names[i];
            equipmentSlots.append(QVariantMap{{"x",x+icon.x},{"y",y+icon.y},{"width",icon.width},{"height",icon.height},
                {"cardX",x+card.x},{"cardY",y+card.y},{"cardWidth",card.width},{"cardHeight",card.height},
                {"nameX",x+name.x},{"nameY",y+name.y},{"nameWidth",name.width},{"nameHeight",name.height},
                {"slotName",equipmentLayout::labels[i]},{"occupied",!equipEmpty&&(equipExtreme||(i!=1&&i!=4&&i!=8))},{"hovered",equipExtreme&&i==9},{"itemId",1750+i},
                {"label",equipExtreme?QString("+10 Quadruple Very Long Prefix %1 of Extremely Long Card Suffix [4]").arg(names[i]):names[i]}});
        }
        const auto titleButton=[&](int position,int id,QString label,QString icon={}) {
            const auto r=equipmentLayout::TitleButton(equipLayout.width,mini||equipCompact,position);
            return QVariantMap{{"id",id},{"x",x+r.x},{"y",y+r.y},{"width",r.width},{"height",r.height},
                {"visible",!mini||position!=2},{"label",label},{"icon",icon}};
        };
        state.setEquipData(QVariantMap{{"title","Equipment"},{"publicGear",equipEmpty},{"compact",equipCompact},{"slots",equipmentSlots},{"previewRevision","1"},
            {"previewX",equipLayout.preview.x},{"previewY",equipLayout.preview.y},{"previewWidth",equipLayout.preview.width},{"previewHeight",equipLayout.preview.height},
            {"systemButtons",QVariantList{
                titleButton(1,mini?134:136,mini?"B":"_"),titleButton(0,135,"X"),
                titleButton(2,145,"C",equipCompact?"details":"compact"),
                QVariantMap{{"id",146},{"x",x+equipLayout.visibility.x},{"y",y+equipLayout.visibility.y},
                    {"width",equipLayout.visibility.width},{"height",equipLayout.visibility.height},
                    {"visible",!mini},{"label",equipEmpty?"Public gear":"Private gear"}},
                QVariantMap{{"id",138},{"x",x+equipLayout.removeOption.x},{"y",y+equipLayout.removeOption.y},
                    {"width",equipLayout.removeOption.width},{"height",equipLayout.removeOption.height},
                    {"visible",!mini&&!equipEmpty},{"label",equipExtreme?"Remove cart":"Release Falcon"}}}}});
    }
    if (treeCase) {
        state.setBasicInfoVisible(false);state.setOptionVisible(false);state.setStatusVisible(false);state.setShortCutVisible(false);state.setAnchors({});
        QFile catalog("src/qtui/data/skill_tree_catalog.json"); if(!catalog.open(QIODevice::ReadOnly))return 8;
        const auto root=QJsonDocument::fromJson(catalog.readAll()).object();
        std::vector<skilltree::Skill> definitions;
        for(const auto& j:root["jobs"].toArray()) {
            std::vector<skilltree::Skill> jobDefinitions;
            for(const auto& entry:j.toObject()["skills"].toArray()) {
                auto n=entry.toObject();skilltree::Skill sk;
                sk.id=n["id"].toInt();sk.cap=n["cap"].toInt();sk.name=n["name"].toString().toStdString();sk.symbol=n["symbol"].toString().toStdString();
                sk.baseLevel=n["baseLevel"].toInt();sk.jobLevel=n["jobLevel"].toInt();sk.quest=n["quest"].toBool();sk.passive=n["passive"].toBool();
                sk.grantedOnly=n["grantedOnly"].toBool();sk.accessGroup=n["accessGroup"].toInt(-1);
                for(const auto& r:n["requires"].toArray())sk.requires.push_back({r.toObject()["id"].toInt(),r.toObject()["level"].toInt()});
                jobDefinitions.push_back(sk);
            }
            jobDefinitions=skilltree::VisibleSkills(jobDefinitions,{});
            skilltree::Model layoutModel;if(!layoutModel.Load(jobDefinitions))return 9;
            for(int viewportWidth:{264,400,764}) {
                const auto layout=skilltree::Layout(layoutModel,viewportWidth);
                for(const auto& [id,p]:layout) {
                    if(p.x<0||p.x+skilltree::Geometry::width+skilltree::Geometry::margin>viewportWidth)return 10;
                    for(const auto& req:layoutModel.skills.at(id).requires)if(layout.at(req.id).y>=p.y)return 11;
                    for(const auto& [other,q]:layout)if(id!=other
                        &&p.x<q.x+skilltree::Geometry::width&&q.x<p.x+skilltree::Geometry::width
                        &&p.y<q.y+skilltree::Geometry::height&&q.y<p.y+skilltree::Geometry::height)return 12;
                }
            }
            if(j.toObject()["id"].toInt()==(gatedTree?8:4))definitions=std::move(jobDefinitions);
        }
        skilltree::Model model;if(!model.Load(definitions))return 9;
        skilltree::Snapshot snap;snap.points=5;snap.baseLevel=30;snap.jobLevel=30;
        if(gatedTree){snap.enforceServerGroups=true;snap.availableGroups={0,4};snap.levels[1]=9;}
        model.Sync(snap);
        if(!gatedTree){model.Stage(30);model.Stage(30);}
        const auto positions=skilltree::Layout(model);const auto requirements=model.Requirements(30);
        QVariantList nodes,edges;int contentWidth=0,contentHeight=0;
        for(const auto& [id,sk]:model.skills) {
            const auto pos=positions.at(id);
            nodes.append(QVariantMap{{"id",id},{"name",QString::fromStdString(sk.name)},{"symbol",QString::fromStdString(sk.symbol)},
                {"x",pos.x},{"y",pos.y},{"learned",model.Learned(id)},{"level",model.Projected(id)},{"selected",model.Selected(id)},
                {"jobBlocked",!model.GroupAvailable(id)},{"pending",model.Pending(id)>0},{"locked",!model.Unlocked(id)},{"available",model.Unlocked(id)&&model.Projected(id)<sk.cap&&!sk.quest},
                {"hovered",id==30},{"prerequisite",requirements.count(id)!=0},{"required",requirements.count(id)?requirements.at(id):0},{"passive",sk.passive},{"cap",sk.cap}});
            contentWidth=std::max(contentWidth,pos.x+skilltree::Geometry::width+skilltree::Geometry::margin);contentHeight=std::max(contentHeight,pos.y+skilltree::Geometry::height+skilltree::Geometry::margin);
            for(const auto& req:sk.requires) {
                const auto pp=positions.at(req.id);
                edges.append(QVariantMap{{"x1",pp.x+skilltree::Geometry::width/2},{"y1",pp.y+skilltree::Geometry::height},{"x2",pos.x+skilltree::Geometry::width/2},{"y2",pos.y},
                    {"detour",pos.y-pp.y>skilltree::Geometry::height+skilltree::Geometry::rowGap},
                    {"highlight",(id==30||requirements.count(id))&&requirements.count(req.id)},{"met",model.Projected(req.id)>=req.level},{"level",req.level}});
            }
        }
        state.setSkillListVisible(true);state.setSkillListGeometry(24,24,std::max(480,contentWidth+16),580);
        state.setSkillListData(QVariantMap{{"geometry",SkillTreeGeometryForQt()},{"treeMode",true},{"title",gatedTree?"Skill Tree - Priest":"Skill Tree - Acolyte"},{"points",model.Remaining()},{"pending",static_cast<int>(model.draft.size())},
            {"nodes",nodes},{"edges",edges},{"contentWidth",contentWidth},{"contentHeight",contentHeight},{"scrollX",0},{"scrollY",0},
            {"canApply",!gatedTree},{"canReset",!gatedTree},{"applying",false},{"collapsed",false},
            {"status",gatedTree?"Apply earlier-job points to unlock Priest skills":"Planned Heal Lv. 2 for Decrease Agility"},
            {"tooltip",gatedTree?"Magnificat | Not available from server yet. Apply earlier-job points first.":"Decrease Agility | Heal 2 / 3 required | Increase Agility 0 / 1 required"}});
    }
    const int authWidth=small?640:1280, authHeight=small?480:720;
    const bool serverPicker=loginCase && !small;
    const auto loginPreviewLayout=loginLayout::Place(qRound(authWidth/scale),qRound(authHeight/scale),serverPicker?108:0);
    if(authCase) {
        state.setBasicInfoVisible(false);state.setStatusVisible(false);state.setOptionVisible(false);state.setShortCutVisible(false);
        state.setAnchors(QVariantList{});state.setModeName("Login");
        state.setLoginPanelVisible(loginCase);
        if(serverPicker) {
            state.setServerSelectVisible(true);
            state.setServerPanelGeometry(loginPreviewLayout.x+40,loginPreviewLayout.y-106,280,96);
            state.setServerPanelData({{"title","Select Server"},{"characterServers",false}});
            state.setServerEntryText({"KakiaRO2 Server","KakiaRO Server"},{"Selected","None"});
            state.setServerSelectedIndex(0);
        }
        state.setLoginPanelGeometry(loginPreviewLayout.x,loginPreviewLayout.y,loginPreviewLayout.width,loginPreviewLayout.height);
        auto rect=[](const loginLayout::Rect& r){return QVariantMap{{"x",r.x},{"y",r.y},{"width",r.width},{"height",r.height}};};
        state.setLoginPanelLabels(QVariantMap{{"title","OpenMidgard"},{"saveLabel","Remember account ID"},
            {"compact",loginPreviewLayout.compact},{"account",rect(loginPreviewLayout.account)},
            {"password",rect(loginPreviewLayout.password)},{"remember",rect(loginPreviewLayout.remember)}});
        const bool passwordFocus=QString(argv[2])=="login-password";
        state.setLoginPanelData(QString(argv[2])=="login-long"?"A_very_long_account_name":"Sziadan",passwordFocus?"************":"",passwordFocus,passwordFocus);
        QVariantList loginButtons;
        for(const auto& b:loginPreviewLayout.buttons)loginButtons.append(QVariantMap{{"id",b.id},{"x",loginPreviewLayout.x+b.rect.x},{"y",loginPreviewLayout.y+b.rect.y},
            {"width",b.rect.width},{"height",b.rect.height},{"label",b.label}});
        state.setLoginButtons(loginButtons);
        state.setLoadingVisible(loadingCase);
        state.setLoadingProgress(QString(argv[2])=="loading-zero"?0:QString(argv[2])=="loading-full"?1.5:0.62);
        state.setLoadingMessage(QString(argv[2])=="loading-long"
            ?"Preparing map geometry, textures and character resources for a very long map name that must stay inside the loading card."
            :"Preparing the world and nearby characters...");
    }
    if(controlsCase) {
        state.setBasicInfoVisible(false);state.setStatusVisible(false);state.setOptionVisible(false);state.setAnchors({});
        QVariantList checks;
        for(int i=0;i<3;++i)checks.push_back(QVariantMap{{"x",8},{"y",28+i*22},{"width",260},{"height",16},
            {"label",i==0?"Show whisper windows":i==1?"Friends only":"Automatic greeting"},{"checked",i!=1}});
        QVariantMap friendOptions{{"visible",true},{"x",16},{"y",16},{"width",280},{"height",110},{"layer",1},
            {"caption","Friend options"},{"checks",checks},{"close",QVariantMap{{"x",263},{"y",3},{"width",13},{"height",12}}}};
        QVariantList tipRows;
        for(int i=0;i<6;++i)tipRows.push_back(QVariantMap{{"spans",QVariantList{QVariantMap{{"text",i==0?"Use right-click to see available actions.":i==1?"Keep your companions close.":"Compact controls, consistent styling."},{"color","#25313c"},{"fontFamily","Segoe UI"}}}}});
        QVariantMap tip{{"visible",true},{"x",16},{"y",144},{"width",280},{"height",180},{"title","Tip of the day"},
            {"rows",tipRows},{"buttons",QVariantList{QVariantMap{{"id",1},{"x",263},{"y",3},{"width",13},{"height",12},{"label","X"}}}},
            {"check",QVariantMap{{"x",8},{"y",158},{"width",260},{"height",16},{"checked",true},{"label","Show tips at startup"}}}};
        tip["scroll"]=QVariantMap{{"visible",true},{"track",QVariantMap{{"x",248},{"y",0},{"width",12},{"height",125}}},
            {"thumb",QVariantMap{{"x",248},{"y",14},{"width",12},{"height",38}}},
            {"up",QVariantMap{{"x",248},{"y",0},{"width",12},{"height",12}}},
            {"down",QVariantMap{{"x",248},{"y",113},{"width",12},{"height",12}}}};
        const bool mercenary=QString(argv[2])=="controls-mercenary";
        QVariantList companionRows{QVariantMap{{"text",mercenary?"Mercenary Information":"Homunculus Information"}}};
        if(!mercenary)companionRows.push_back(QVariantMap{{"text","Feed Homunculus"}});
        companionRows.push_back(QVariantMap{{"text","Stand By"}});
        QVariantMap menu{{"visible",true},{"x",330},{"y",16},{"width",240},
            {"height",int(companionRows.size())*uiMetrics::menuRowHeight+2*uiMetrics::menuPadding},
            {"padding",uiMetrics::menuPadding},{"rowHeight",uiMetrics::menuRowHeight},{"hover",1},{"rows",companionRows}};
        state.setChatWindowUi(QVariantMap{{"friendOptions",friendOptions},{"tip",tip},{"roomMenu",menu}});
        QVariantList actions;
        const QStringList labels{"View equipment","Request trade","Invite to party","Invite to guild","Whisper","Add friend","Send mail","Allow whispers"};
        for(int i=0;i<labels.size();++i)actions.push_back(QVariantMap{{"id",i},{"label",labels[i]},{"enabled",i!=3}});
        if(QString(argv[2])=="controls-long")for(int i=10;i<17;++i)actions.push_back(QVariantMap{{"id",i},{"label","A longer localized action label for the selected player"},{"enabled",true}});
        state.setCommerceData(QVariantMap{{"playerMenu",QVariantMap{{"visible",true},{"x",330},{"y",116},{"width",300},{"height",240},{"name",QString(argv[2])=="controls-long"?"A very long player name which must stay within the popup caption":"Player context menu"},{"actions",actions}}}});
    }
    const QStringList unifiedExpected=unifiedCase?PopulateUnifiedFixture(state,QString(argv[2])):QStringList{};
    QQuickView view;
    view.setColor(QColor("#b9c5cd"));view.resize(small?640:large?1920:qRound(710*scale),small?480:large?1080:qRound(550*scale));
    if(treeCase)view.resize(qRound(828*scale),qRound(628*scale));
    if(statusCase)view.resize(qRound(456*scale),qRound((mini?50:284)*scale));
    if(equipCase)view.resize(qRound((equipLayout.width+24)*scale),qRound((mini?42:equipLayout.height+24)*scale));
    if(authCase)view.resize(authWidth,authHeight);
    if(controlsCase && !small)view.resize(qRound(710*scale),qRound(380*scale));
    if(unifiedCase)view.resize(qRound(940*scale),qRound(660*scale));
    if(unifiedCase && (QString(argv[2])=="unified-friends" || QString(argv[2])=="unified-party"))
        view.resize(qRound(344*scale),qRound(312*scale));
    if(unifiedCase && QString(argv[2])=="unified-party-setup")
        view.resize(qRound(364*scale),qRound(268*scale));
    if(unifiedCase && QString(argv[2])=="unified-quantity")
        view.resize(qRound(352*scale),qRound(192*scale));
    view.setResizeMode(QQuickView::SizeRootObjectToView);
    view.rootContext()->setContextProperty("uiState", &state);
    if(treeCase||equipCase||authCase||unifiedCase) {
        class Icons : public QQuickImageProvider {
        public: Icons():QQuickImageProvider(QQuickImageProvider::Image){}
            QImage requestImage(const QString& id,QSize* size,const QSize&)override {
                if(id.startsWith("wallpaper")) {
                    QImage image(1280,720,QImage::Format_ARGB32);
                    QPainter p(&image);QLinearGradient gradient(0,0,1280,720);
                    gradient.setColorAt(0,QColor("#b3c6cd"));gradient.setColorAt(1,QColor("#647f8d"));
                    p.fillRect(image.rect(),gradient);if(size)*size=image.size();return image;
                }
                if(id.startsWith("charselectpanel") || id.startsWith("makecharpanel")) {
                    QImage image(576,342,QImage::Format_ARGB32_Premultiplied);image.fill(Qt::transparent);
                    QPainter p(&image);p.setBrush(QColor("#58768a"));p.setPen(Qt::NoPen);
                    if(id.startsWith("makechar")) {
                        p.drawEllipse(80,125,30,30);p.drawRoundedRect(77,157,36,56,5,5);
                    } else for(int i=0;i<2;++i){int x=110+i*163;p.drawEllipse(x,65,28,28);p.drawRoundedRect(x-4,97,36,55,5,5);}
                    if(size)*size=image.size();return image;
                }
                if(id.startsWith("equippreview")) {
                    QImage image(72,154,QImage::Format_ARGB32);image.fill(Qt::transparent);
                    QPainter p(&image);p.setPen(QColor("#47596a"));
                    p.setBrush(QColor("#725970"));p.drawEllipse(22,6,28,24);
                    p.setBrush(QColor("#e3b8a0"));p.drawEllipse(25,15,22,24);
                    p.setBrush(QColor("#58768a"));p.drawRoundedRect(17,43,38,59,6,6);
                    p.setBrush(QColor("#8d6d56"));p.drawRect(10,58,10,39);p.drawRect(52,58,10,39);
                    p.setBrush(QColor("#47596a"));p.drawRect(22,100,11,36);p.drawRect(40,100,11,36);
                    p.setBrush(QColor("#73563e"));p.drawRect(17,134,17,12);p.drawRect(39,134,17,12);
                    if(size)*size=image.size();return image;
                }
                QImage image(32,32,QImage::Format_ARGB32);image.fill(id.contains("grey=1")?QColor("#adb4ba"):QColor("#7b9dca"));
                QPainter p(&image);p.setPen(Qt::white);p.drawText(image.rect(),Qt::AlignCenter,id.section('/',1).section('?',0,0));
                if(size)*size=image.size();return image;
            }
        };
        view.engine()->addImageProvider("openmidgard",new Icons);
    }
    view.setSource(QUrl::fromLocalFile(QDir::current().absoluteFilePath("src/qtui/qml/GameOverlay.qml")));
    if(view.status()==QQuickView::Error)return 2;
    QQmlComponent themeComponent(view.engine(), QUrl::fromLocalFile(QDir::current().absoluteFilePath("src/qtui/qml/RoTheme.qml")));
    std::unique_ptr<QObject> themeObject(themeComponent.create());
    if (!themeObject || (themeObject->property("titleHeight").toInt() != uiMetrics::titleHeight
        || themeObject->property("menuRowHeight").toInt() != uiMetrics::menuRowHeight
        || themeObject->property("menuPadding").toInt() != uiMetrics::menuPadding)) return 7;
    view.show();

    QTimer::singleShot(600,[&]{
        if(qEnvironmentVariableIsSet("RO_AUDIT_TEXT")) AuditText(view.rootObject());
        if(unifiedCase)for(const auto& name:unifiedExpected){
            auto* item=FindVisualItem(view.rootObject(),name);
            if(!item||!item->isVisible()){qCritical()<<"Unified fixture missing production window"<<name;app.exit(26);return;}
            const auto r=item->mapRectToScene(item->boundingRect());
            if(r.left()<0||r.top()<0||r.right()>view.width()+0.1||r.bottom()>view.height()+0.1){qCritical()<<"Unified fixture window escapes viewport"<<name<<r;app.exit(27);return;}
        }
        if(unifiedCase && QString(argv[2])=="unified-transactions") {
            auto* name=FindVisualItem(view.rootObject(),"commerceListingName_2");
            auto* amount=FindVisualItem(view.rootObject(),"commerceListingAmount_2");
            if(!name || !amount || name->property("truncated").toBool() || name->y()+name->height()>amount->y()) {
                qCritical()<<"Vending name truncated or overlapping quantity";app.exit(28);return;
            }
        }
        if(unifiedCase && QString(argv[2])=="unified-quantity") {
            auto* count=FindVisualItem(view.rootObject(),"commerceAvailableQuantity");
            if(!count || !count->property("text").toString().contains("32767") || count->property("truncated").toBool()) {
                qCritical()<<"Transfer quantity hidden";app.exit(28);return;
            }
        }
        if(unifiedCase && QString(argv[2]).startsWith("unified-front-select")) {
            const bool empty=QString(argv[2]).endsWith("-empty");
            const auto* primary=FindVisualItem(view.rootObject(),empty?"characterAction137":"characterAction118");
            if(!primary || !primary->isVisible() || primary->property("label").toString()!=(empty?"Create":"Select")){
                qCritical()<<"Wrong action for character slot";app.exit(35);return;
            }
            for(int id:{-1,1}){
                const auto* arrow=FindVisualItem(view.rootObject(),QString("characterPage%1").arg(id));
                const QRectF target((16+(id<0?19:531))*scale,120*scale,26*scale,30*scale);
                if(!arrow || !arrow->isVisible() || arrow->mapRectToScene(arrow->boundingRect())!=target){
                    qCritical()<<"Character navigation geometry mismatch";app.exit(36);return;
                }
            }
        }
        if(unifiedCase && QString(argv[2]).startsWith("unified-front-create")) {
            for(const auto& b:makeCharLayout::buttons) {
                auto* item=FindVisualItem(view.rootObject(),QString("creationButton%1").arg(b.id));
                const auto expected=QRectF((16+b.x)*scale,(16+b.y)*scale,b.width*scale,b.height*scale);
                const bool capped=b.id>=139 && b.id<=144 && state.makeCharStats()[b.id-139].toInt()==9;
                if(!item || !item->isVisible() || item->isEnabled()==capped
                   || item->mapRectToScene(item->boundingRect())!=expected) {
                    qCritical()<<"Creation button state or geometry differs"<<b.id;app.exit(30);return;
                }
            }
            for(int i=0;i<6;++i) {
                auto* value=FindVisualItem(view.rootObject(),QString("creationValue%1").arg(i));
                if(!value || !value->isVisible() || value->property("text").toInt()!=state.makeCharStats()[i].toInt()) {
                    qCritical()<<"Starting stat mismatch"<<i;app.exit(31);return;
                }
            }
        }
        if(QString(argv[2])=="unified-storage") {
            state.setItemInfoVisible(false);
            auto* tile=FindVisualItem(view.rootObject(),"commerceTile_inventory_3");
            auto* tip=FindVisualItem(view.rootObject(),"commerceItemTooltip");
            auto* label=FindVisualItem(view.rootObject(),"commerceItemTooltipText");
            if(!tile || !tip || !label){qCritical()<<"Missing inventory tooltip fixture";app.exit(32);return;}
            const auto pos=tile->mapToScene(tile->boundingRect().center());
            auto mouse=[&](QEvent::Type type,QPointF point,Qt::MouseButton button,Qt::MouseButtons buttons){
                QMouseEvent event(type,point,point,button,buttons,Qt::NoModifier);
                QCoreApplication::sendEvent(&view,&event);
                app.processEvents();
            };
            mouse(QEvent::MouseMove,pos,Qt::NoButton,Qt::NoButton);
            const auto bounds=tip->mapRectToScene(tip->boundingRect());
            const auto font=label->property("font").value<QFont>();
            const auto connection=QObject::connect(&state,&QtUiState::commerceActionRequested,&view,
                [&](const QString& action,const QVariantMap& args){
                    if(action=="describe" && args.value("index").toInt()==3)state.setItemInfoVisible(true);
                });
            mouse(QEvent::MouseButtonPress,pos,Qt::RightButton,Qt::RightButton);
            mouse(QEvent::MouseButtonRelease,pos,Qt::RightButton,Qt::NoButton);
            QObject::disconnect(connection);
            if(!state.itemInfoVisible() || !tip->isVisible() || label->property("text").toString()!="Orange Potion"
                || tip->mapRectToScene(tip->boundingRect())!=bounds || label->property("font").value<QFont>()!=font){
                qCritical()<<"Opening item details changed inventory hover";app.exit(33);return;
            }
            mouse(QEvent::MouseMove,QPointF(1,1),Qt::NoButton,Qt::NoButton);
            if(tip->isVisible()){qCritical()<<"Tooltip persisted after exit";app.exit(34);return;}
        }
        const QMap<QString,QString> scrollCases{
            {"unified-commerce","commerceMailForm"},{"unified-commerce-services","commerceMailMessages"},
            {"unified-guild-members","guildScroll"},{"unified-storage","itemInfoDescriptionViewport"}};
        const auto name=scrollCases.value(QString(argv[2]));
        if(!name.isEmpty()) {
            auto* viewport=FindVisualItem(view.rootObject(),name);
            auto* rail=FindVisualItem(view.rootObject(),name+"ScrollBar");
            if(!viewport||!rail||!rail->isVisible()){qCritical()<<"Missing overflowing shared scroll rail"<<name;app.exit(28);return;}
            const auto click=rail->mapToScene(QPointF(rail->width()/2,rail->height()-2));
            QMouseEvent down(QEvent::MouseButtonPress,click,click,Qt::LeftButton,Qt::LeftButton,Qt::NoModifier);
            QCoreApplication::sendEvent(&view,&down);
            QMouseEvent up(QEvent::MouseButtonRelease,click,click,Qt::LeftButton,Qt::NoButton,Qt::NoModifier);
            QCoreApplication::sendEvent(&view,&up);
            app.processEvents();
            const auto y=viewport->property("contentY").toReal();
            const auto maximum=viewport->property("contentHeight").toReal()-viewport->height();
            if(y<=0||y>maximum+0.1){qCritical()<<"Shared rail did not scroll within bounds"<<y<<maximum;app.exit(29);return;}
            viewport->setProperty("contentY",0);
        }
        if(controlsCase) {
            for(const auto& name:{"sourceFriendOptions","sourceTip","sourceRoomMenu","commerce_playerMenu"}) {
                auto* item=FindVisualItem(view.rootObject(),name);
                if(!item||!item->isVisible()){qCritical()<<"Missing control fixture"<<name;app.exit(22);return;}
            }
            auto* menu=FindVisualItem(view.rootObject(),"commerce_playerMenu");
            const auto bounds=menu->mapRectToScene(menu->boundingRect());
            if(bounds.left()<0||bounds.top()<0||bounds.right()>view.width()+0.1||bounds.bottom()>view.height()+0.1) {
                qCritical()<<"Player popup escapes scaled viewport"<<bounds;app.exit(23);return;
            }
            const auto* row=FindVisualItem(view.rootObject(),"commerceContext0");
            if(!row||row->height()!=uiMetrics::menuRowHeight||row->property("selected").toBool()) {
                qCritical()<<"Menu row metrics or initial selection differ";app.exit(24);return;
            }
            if(QString(argv[2])=="controls-long") {
                auto* caption=FindVisualItem(view.rootObject(),"commerceContextCaption");
                if(!caption||!caption->property("truncated").toBool()){qCritical()<<"Long target caption did not elide";app.exit(30);return;}
                QString action;int actionId=-1;
                const auto connection=QObject::connect(&state,&QtUiState::commerceActionRequested,&view,
                    [&](const QString& name,const QVariantMap& args){action=name;actionId=args.value("id",-1).toInt();});
                menu->forceActiveFocus();
                const auto actions=menu->property("actions").toList();
                for(const auto& item:actions)if(item.toMap().value("enabled").toBool()) {
                    QKeyEvent event(QEvent::KeyPress,Qt::Key_Down,Qt::NoModifier);
                    QCoreApplication::sendEvent(&view,&event);
                }
                app.processEvents();
                const auto* last=FindVisualItem(view.rootObject(),"commerceContext16");
                const auto bounds=last->mapRectToScene(last->boundingRect());
                const auto panelBounds=menu->mapRectToScene(menu->boundingRect());
                const bool reachable=last->property("selected").toBool() && panelBounds.contains(bounds);
                QKeyEvent enter(QEvent::KeyPress,Qt::Key_Return,Qt::NoModifier);
                QCoreApplication::sendEvent(&view,&enter);
                const bool dispatched=action=="context" && actionId==16;
                QKeyEvent escape(QEvent::KeyPress,Qt::Key_Escape,Qt::NoModifier);
                QCoreApplication::sendEvent(&view,&escape);
                const bool escaped=action=="contextClose";
                action.clear();
                const auto lastSelected=menu->property("selected");
                menu->setProperty("selected",0);app.processEvents();
                auto* disabled=FindVisualItem(view.rootObject(),"commerceContext3");
                const auto disabledPoint=disabled->mapToScene(QPointF(disabled->width()/2,disabled->height()/2));
                QMouseEvent disabledPress(QEvent::MouseButtonPress,disabledPoint,disabledPoint,Qt::LeftButton,Qt::LeftButton,Qt::NoModifier);
                QCoreApplication::sendEvent(&view,&disabledPress);
                QMouseEvent disabledRelease(QEvent::MouseButtonRelease,disabledPoint,disabledPoint,Qt::LeftButton,Qt::NoButton,Qt::NoModifier);
                QCoreApplication::sendEvent(&view,&disabledRelease);
                const bool disabledIgnored=action.isEmpty();
                menu->setProperty("selected",lastSelected);app.processEvents();
                QMouseEvent outside(QEvent::MouseButtonPress,QPointF(1,1),QPointF(1,1),Qt::LeftButton,Qt::LeftButton,Qt::NoModifier);
                QCoreApplication::sendEvent(&view,&outside);
                const bool dismissed=action=="contextClose";
                QMouseEvent release(QEvent::MouseButtonRelease,QPointF(1,1),QPointF(1,1),Qt::LeftButton,Qt::NoButton,Qt::NoModifier);
                QCoreApplication::sendEvent(&view,&release);
                QObject::disconnect(connection);
                if(!reachable||!dispatched||!escaped||!disabledIgnored||!dismissed) {
                    qCritical()<<"Long menu keyboard selection, scroll, or dismissal failed";app.exit(25);return;
                }
            }
        }
        if(authCase) {
            const auto contains=[](QQuickItem* outer,QQuickItem* inner) {
                const auto p=inner->mapToItem(outer,QPointF(0,0));
                return p.x()>=-0.1&&p.y()>=-0.1&&p.x()+inner->width()<=outer->width()+0.1&&p.y()+inner->height()<=outer->height()+0.1;
            };
            auto* panel=FindVisualItem(view.rootObject(),loginCase?"loginPanel":"loadingPanel");
            if(!panel){app.exit(17);return;}
            const auto pos=panel->mapToScene(QPointF(0,0));
            if(pos.x()<0||pos.y()<0||pos.x()+panel->width()*scale>view.width()+0.1||pos.y()+panel->height()*scale>view.height()+0.1){
                qCritical()<<"Authentication/loading panel outside viewport";app.exit(18);return;
            }
            if(loginCase) {
                std::vector<std::pair<QString,loginLayout::Rect>> controls{{"loginAccount",loginPreviewLayout.account},
                    {"loginPassword",loginPreviewLayout.password},{"loginRemember",loginPreviewLayout.remember}};
                for(const auto& b:loginPreviewLayout.buttons)controls.push_back({QString("loginButton%1").arg(b.id),b.rect});
                for(const auto& control:controls) {
                    auto* item=FindVisualItem(view.rootObject(),control.first);
                    if(!item||!contains(panel,item)){qCritical()<<"Login control out of bounds"<<control.first;app.exit(19);return;}
                    const auto p=item->mapToItem(panel,QPointF(0,0));const auto& r=control.second;
                    if(std::abs(p.x()-r.x)>0.1||std::abs(p.y()-r.y)>0.1||item->width()!=r.width||item->height()!=r.height){
                        qCritical()<<"Login native/QML hit rectangle mismatch"<<control.first;app.exit(20);return;
                    }
                }
            } else {
                auto* track=FindVisualItem(view.rootObject(),"loadingTrack");auto* fill=FindVisualItem(view.rootObject(),"loadingFill");
                auto* message=FindVisualItem(view.rootObject(),"loadingMessage");
                if(!track||!fill||!message||!contains(panel,track)||!contains(track,fill)||!contains(panel,message)){
                    qCritical()<<"Loading content escapes card or track";app.exit(21);return;
                }
            }
        }
        if (statusCase && !mini) {
            // Inspect the actual QML items against the native click rectangles.
            for (int i=0;i<6;++i) {
                auto* button=FindVisualItem(view.rootObject(),QString("statusIncrease%1").arg(i));
                if (!button) { app.exit(12); return; }
                const QPointF position=button->mapToScene(QPointF(0,0));
                if (std::abs(position.x()-(statusX+statusLayout::increaseX)*scale)>0.1
                    ||std::abs(position.y()-(statusY+statusLayout::rowY(i)+1)*scale)>0.1
                    ||button->width()!=statusLayout::increaseSize||button->height()!=statusLayout::increaseSize) {
                    qCritical()<<"Status button differs from native hit rectangle"<<i<<position;
                    app.exit(13);return;
                }
            }
            for (int i=0;i<8;++i) {
                auto* value=FindVisualItem(view.rootObject(),QString("statusCombatValue%1").arg(i));
                if (!value||value->property("truncated").toBool()
                    ||value->property("paintedWidth").toDouble()>value->width()+0.5) {
                    qCritical()<<"Status combat value clipped"<<i;
                    app.exit(14);return;
                }
            }
        }
        if(equipCase&&!mini) {
            auto* privacy=FindVisualItem(view.rootObject(),"equipmentVisibility");
            auto* action=FindVisualItem(view.rootObject(),"equipmentRemoveOption");
            auto* stage=FindVisualItem(view.rootObject(),"equipmentPreview");
            if(!privacy||!privacy->isVisible()||!action||action->isVisible()==equipEmpty||!stage
                ||stage->y()+stage->height()>(equipEmpty?privacy:action)->y()
                ||privacy->y()!=equipLayout.visibility.y||privacy->width()!=equipLayout.visibility.width) {
                qCritical()<<"Equipment preview or action placement mismatch";app.exit(16);return;
            }
            for(int i=0;i<11;++i) {
                auto* name=FindVisualItem(view.rootObject(),QString("equipmentName%1").arg(i));
                auto* card=FindVisualItem(view.rootObject(),QString("equipmentCard%1").arg(i));
                if(!name||!card||(!equipCompact&&(name->property("paintedHeight").toDouble()>name->height()+0.5
                    ||name->property("paintedWidth").toDouble()>name->width()+0.5))
                    ||(equipCompact&&name->isVisible())) {
                    qCritical()<<"Equipment full name clipped"<<i;app.exit(15);return;
                }
                auto* icon=FindVisualItem(view.rootObject(),QString("equipmentIcon%1").arg(i));
                const auto expected=equipLayout.cards[i];
                const auto bounds=equipLayout.icons[i];
                if(!icon||icon->x()!=bounds.x-expected.x||icon->y()!=bounds.y-expected.y
                    ||icon->width()!=bounds.width||icon->height()!=bounds.height
                    ||!card->boundingRect().contains(icon->mapRectToItem(card,icon->boundingRect()))) {
                    qCritical()<<"Equipment icon outside slot or misaligned"<<i;app.exit(16);return;
                }
                const auto pos=card->mapToScene(QPointF(0,0));
                if(std::abs(pos.x()-(12+expected.x)*scale)>0.1||std::abs(pos.y()-(12+expected.y)*scale)>0.1
                    ||card->width()!=expected.width||card->height()!=expected.height) {
                    qCritical()<<"Equipment card differs from native hit rectangle"<<i;app.exit(16);return;
                }
            }
        }
        QDir().mkpath("build-qt-preview/renders");
        const QString out=QString("build-qt-preview/renders/gui-%1-%2%3.png").arg(scale).arg((statusCase||equipCase||authCase||controlsCase||unifiedCase)?QString(argv[2]):gatedTree?"tree-gated":treeCase?"tree":small?"small":large?"large":mini?"mini":extreme?"extreme":"normal").arg((authCase||controlsCase)&&small?"-small":"");
        QImage image=view.grabWindow();
        if(image.isNull()||!image.save(out)){qCritical()<<"Unable to render";app.exit(3);return;}
        qInfo()<<"Saved"<<out;app.exit(qmlErrors ? 5 : 0);
    });
    return app.exec();
}
