// Synthetic state for every remaining production UI family. Rendering uses shipped QML.
QStringList PopulateUnifiedFixture(QtUiState& state,const QString& scenario)
{
    const auto rect=[](int x,int y,int w,int h){return QVariantMap{{"x",x},{"y",y},{"width",w},{"height",h}};};
    const auto window=[&](int x,int y,int w,int h){auto v=rect(x,y,w,h);v["visible"]=true;v["layer"]=1;return v;};
    const auto text=[](int x,int y,const QString& value){return QVariantMap{{"x",x},{"y",y},{"text",value}};};
    state.setShortCutVisible(false);state.setBasicInfoVisible(false);state.setStatusVisible(false);state.setOptionVisible(false);state.setAnchors({});
    QVariantMap ui;
    if(scenario=="unified-friends" || scenario=="unified-party") {
        const bool friends=scenario=="unified-friends";
        state.setFriendPartyVisible(true);state.setFriendPartyGeometry(12,12,320,288);
        auto close=window(310,15,14,12);close["label"]="X";
        auto friendTab=rect(22,36,72,22);friendTab["active"]=friends;friendTab["label"]="Friend";
        auto partyTab=rect(100,36,72,22);partyTab["active"]=!friends;partyTab["label"]="Party";
        auto gear=window(292,261,26,26);gear["visible"]=friends;
        QVariantList rows,buttons;
        for(int i=0;i<(friends?9:7);++i){
            auto row=rect(23,78+19*i,285,19);
            row["name"]=i==0?"OpenMidgard":QString("Adventurer %1").arg(i);
            row["status"]=friends?(i%2?"Online":"Offline"):(i?"Member":"Leader");
            row["detail"]=friends?(i%2?"Available":"Unavailable"):"Prontera";
            row["color"]=i%2?0x439264:0x537da2;row["selected"]=i==0;
            rows.push_back(row);
        }
        auto action=window(friends?194:66,friends?261:227,friends?92:100,friends?26:22);
        action["label"]=friends?"Delete":"Configure";buttons.push_back(action);
        if(!friends){action["x"]=178;action["label"]="Disband";buttons.push_back(action);}
        state.setFriendPartyData({{"title","Friend / Party"},{"currentTab",friends?0:1},
            {"systemButtons",QVariantList{close}},{"tabs",QVariantList{friendTab,partyTab}},
            {"rows",rows},{"actionButtons",buttons},{"sourceOptions",gear},
            {"scrollTrackY",79},{"scrollTrackHeight",friends?170:136},{"scrollBarVisible",true},
            {"scrollThumbY",83},{"scrollThumbHeight",50},{"summaryTitle",friends?"Friends":"Party Name"},
            {"summaryValue",friends?"18 registered":"Knights of Prontera  |  12 members"},
            {"summarySecondaryValue",friends?"":"EXP Even Share  |  Items Party Share  |  Type Individual"}});
        return {"friendPartyPanel","friendPartySummary"};
    }
    if(scenario=="unified-social") {
        auto room=window(16,16,360,180);
        room["title"]="A compact chat room";room["history"]=rect(4,20,230,130);room["members"]=rect(240,20,116,130);
        room["edit"]=rect(4,154,352,20);room["input"]="A message to the room";room["close"]=rect(344,3,12,12);room["resizer"]=rect(346,166,14,14);
        room["rows"]=QVariantList{QVariantMap{{"text","Welcome to the room"},{"color","#25313c"}},QVariantMap{{"text","Names and messages use plain text"},{"color","#537da2"}}};
        room["memberRows"]=QVariantList{QVariantMap{{"name","Sziadan"},{"selected",true},{"color","#25313c"}},QVariantMap{{"name","A longer friend name"},{"color","#25313c"}}};
        auto whisper=window(400,16,300,160);whisper["title"]="A friend";whisper["history"]=rect(4,20,292,110);whisper["edit"]=rect(4,136,292,20);
        whisper["input"]="Whisper draft";whisper["rows"]=room["rows"];whisper["close"]=rect(284,3,12,12);whisper["resizer"]=rect(286,146,14,14);
        for(const auto& key:{"scrollTrack","scrollThumb","scrollUp","scrollDown"})whisper[key]=QVariantMap{};
        whisper["scrollVisible"]=false;
        auto automatic=window(16,220,280,48);automatic["prompt"]="Automatic reply";automatic["input"]="Away for a moment";
        automatic["selected"]=false;auto ok=rect(225,22,44,20);ok["label"]="OK";automatic["button"]=ok;
        ui={{"room",room},{"whisperWindows",QVariantList{whisper}},{"autoMessage",automatic}};
        state.setChatWindowVisible(true);state.setChatWindowGeometry(16,310,680,204);
        state.setChatWindowLines(QVariantList{QVariantMap{{"text","Party: Ready when you are."},{"color","#ffffff"}},QVariantMap{{"text","System: Shared controls and consistent text."},{"color","#b8d3ed"}}});
        ui["tabs"]=QVariantList{QVariantMap{{"id",1},{"label","All"},{"active",true},{"x",5},{"y",3},{"width",88},{"height",23}},
            QVariantMap{{"id",2},{"label","Party"},{"active",false},{"x",96},{"y",3},{"width",88},{"height",23}}};
        ui["expanded"]=true;ui["focused"]=true;ui["fontPixelSize"]=12;
        ui["sourceRects"]=QVariantMap{{"header",rect(0,0,680,26)},{"history",rect(5,26,672,136)},
            {"whisper",rect(6,168,132,30)},{"message",rect(178,168,463,30)},
            {"whisperComboButton",rect(141,168,30,30)},{"destinationComboButton",rect(644,168,30,30)},
            {"gear",rect(655,3,20,20)},{"stick",rect(632,3,20,20)},{"battleOption",rect(189,3,20,20)}};
        state.setChatWindowUi(ui);return {"sourceChatRoomWindow","sourceWhisperWindow0","sourceAutoMessage","chatWindowPanel"};
    }
    if(scenario=="unified-pets") {
        auto pet=window(16,16,280,160);
        pet["texts"]=QVariantList{text(8,2,"Pet Information"),text(100,24,"Poring"),text(165,48,"< Command >"),text(100,78,"Hunger: Satisfied"),text(100,100,"Intimacy: Loyal"),text(100,124,"Level 12")};
        auto close=rect(266,3,11,11);close["id"]=135;close["label"]="X";
        auto rename=rect(230,22,40,20);rename["id"]=118;rename["label"]="Rename";
        auto arrow=rect(257,44,13,18);arrow["id"]=202;arrow["label"]="";
        pet["buttons"]=QVariantList{close,rename,arrow};pet["commandBoxVisible"]=true;pet["portrait"]=QVariantMap{{"width",72},{"height",130},{"artwork","image://openmidgard/equippreview"}};
        auto menu=window(176,80,150,96);menu["layer"]=5;menu["selection"]=1;menu["rows"]=QStringList{"Feed","Performance","Remove accessory","Return to egg"};pet["menu"]=menu;
        auto eggs=window(550,16,260,210);eggs["title"]="Pet eggs";eggs["buttons"]=QVariantList{};
        QVariantList rows;for(int i=0;i<4;++i)rows.push_back(QVariantMap{{"index",i},{"y",28+32*i},{"selected",i==1},{"imageWidth",24},{"imageHeight",24},{"artwork","image://openmidgard/item/9001"},{"text",i==0?"Poring Egg":"A named pet egg"}});
        eggs["rows"]=rows;
        auto status=window(16,240,280,210);status["texts"]=QVariantList{text(8,2,"Homunculus"),text(100,28,"Lif"),text(100,52,"Level 42"),text(100,104,"Hunger 68 / 100")};
        auto statusText=status["texts"].toList();for(auto& t:statusText){auto v=t.toMap();v["width"]=160;t=v;}status["texts"]=statusText;
        status["gauges"]=QVariantList{QVariantMap{{"x",100},{"y",78},{"width",160},{"height",8},{"filledWidth",125}},QVariantMap{{"x",100},{"y",92},{"width",160},{"height",8},{"filledWidth",90}}};
        status["buttons"]=QVariantList{};status["nameEdit"]=QVariantMap{};
        auto skills=window(330,240,280,210);skills["title"]="Companion skills";skills["rows"]=QVariantList{QVariantMap{{"y",28},{"skillId",8001},{"name","Healing Hands"},{"level",5},{"useLevel",3},{"levelSelectable",true},{"selected",true},{"canUpgrade",false},{"spCost",20},{"upgradeVisible",false}}};
        auto skillRows=skills["rows"].toList();auto skill=skillRows[0].toMap();skill["upgradeX"]=240;skill["upgradeY"]=28;skill["upgradeSize"]=14;skillRows[0]=skill;skills["rows"]=skillRows;
        skills["scroll"]=QVariantMap{};skills["scrollHeight"]=0;skills["footer"]="Skill points: 2";
        ui={{"petInfo",pet},{"petEgg",eggs},{"companionStatus",QVariantList{status}},{"companionSkillLists",QVariantList{skills}}};
        state.setChatWindowUi(ui);return {"sourcePetInfo","sourcePetCommandMenu","sourcePetEggList","companionStatusPanel","companionSkillsPanel"};
    }
    if(scenario=="unified-journal") {
        auto journal=window(16,16,540,300);journal["title"]="A longer quest title for the detail pane";journal["tab"]=0;journal["footer"]=266;journal["objectivesTop"]=170;
        journal["description"]="Travel to the forest and speak with the guide. Quest descriptions wrap within the detail pane and keep the objectives readable.";
        journal["expiry"]="Expires 2026-12-31 18:00";journal["action"]="Deactivate";journal["previous"]=true;journal["next"]=true;
        journal["rows"]=QVariantList{QVariantMap{{"title","A journey begins"},{"active",true},{"selected",true}},QVariantMap{{"title","A very long quest name which should elide cleanly"},{"active",true}}};
        journal["objectives"]=QStringList{"Poring: 3 / 10","Speak with the forest guide"};
        auto instance=window(590,16,200,150);instance["title"]="Memorial Dungeon";instance["status"]="Dungeon in Progress";instance["details"]=QStringList{"Dungeon mission time limit:","00:24:38"};
        auto commands=window(590,188,250,200);
        commands["title"]="Command List";
        auto rail=rect(0,17,20,132);rail["state"]=0;commands["tab"]=rail;
        const QStringList captions{"/battlemode","/notrade","/noctrl","/showname","/window","/aura"};
        QVariantList commandRows;
        for(int i=0;i<captions.size();++i) {
            auto row=rect(25+105*(i%2),17+20*(i/2),105,20);
            row["caption"]=captions[i];row["index"]=i;row["textOffset"]=25;
            row["selected"]=i==0;row["hasIndicator"]=true;row["on"]=i==1;
            commandRows.push_back(row);
        }
        commands["rows"]=commandRows;
        ui={{"questJournal",journal},{"instance",instance},{"commandList",commands}};
        state.setChatWindowUi(ui);return {"questJournalWindow","memorialDungeonWindow","sourceCommandList"};
    }
    if(scenario.startsWith("unified-guild")) {
        const QStringList tabs{"overview","members","positions","skills","relations","expulsions"};int tab=tabs.indexOf(scenario.section('-',2));if(tab<0)tab=0;
        auto guild=window(16,16,720,470);guild["tab"]=tab;guild["name"]="Forest Guardians";guild["master"]="Sziadan";guild["level"]=12;guild["online"]=3;guild["capacity"]=16;guild["averageLevel"]=72;guild["isMaster"]=true;guild["menuFlags"]=15;
        guild["joined"]=true;guild["loaded"]=true;guild["menuFlags"]=255;guild["guildId"]=1;
        guild["members"]=QVariantList{QVariantMap{{"character",1},{"name","A guild member"},{"job","High Priest"},{"level",90},{"online",true},{"position",0},{"exp",12345}}};
        guild["positions"]=QVariantList{QVariantMap{{"id",0},{"name","Guild master"},{"mode",17},{"invite",true},{"expel",true},{"tax",5}}};
        guild["skills"]=QVariantList{};guild["relations"]=QVariantList{};guild["expulsions"]=QVariantList{};
        auto members=guild["members"].toList();auto member=members[0].toMap();member["rank"]="Guild master";members[0]=member;
        member["character"]=2;member["position"]=1;member["rank"]="Adventurer";member["name"]="Another member";
        members.push_back(member);
        for(int i=3;i<=24;++i){
            member["character"]=i;member["name"]=QString("Adventurer %1").arg(i);members.push_back(member);
        }
        guild["canChangeMemberRank"]=true;guild["members"]=members;
        guild["skills"]=QVariantList{QVariantMap{{"id",10000},{"name","Official Guild Approval"},{"level",1},{"upgrade",true}}};guild["skillPoints"]=2;
        guild["relations"]=QVariantList{QVariantMap{{"name","Allied adventurers"},{"id",2},{"guildId",2},{"hostile",false}}};
        guild["bans"]=QVariantList{QVariantMap{{"name","A former member"},{"reason","Inactive"}}};
        state.setGuildWindow(guild);return {"guildWindowPanel"};
    }
    if(scenario=="unified-storage") {
        state.setStorageVisible(true);
        state.setStorageGeometry(16,16,320,264);
        QVariantList tabs,rows,items;
        for(int i=0;i<3;++i){
            auto tab=rect(16,33+27*i,32,27);
            tab["label"]=QStringList{"Use","Eqp","Etc"}[i];tab["active"]=i==0;tab["visible"]=true;
            tabs.push_back(tab);
        }
        const QStringList names{"Red Potion","Orange Potion","Yellow Potion","White Potion","Blue Potion","Green Potion","A very long item name for narrow storage windows","Royal Jelly"};
        for(int i=0;i<names.size();++i){
            auto row=rect(52,51+i*26,264,26);
            row["itemId"]=501+i;row["label"]=names[i];row["occupied"]=true;row["count"]=i*1381+1;row["hovered"]=i==1;
            rows.push_back(row);
            items.push_back(QVariantMap{{"index",i+2},{"id",501+i},{"count",i+1},{"name",names[i]},{"identified",true},{"equipped",false}});
        }
        auto close=rect(321,19,12,11);close["label"]="X";close["visible"]=true;
        auto mini=rect(303,19,12,11);mini["label"]="_";mini["visible"]=true;
        state.setStorageData({{"title","Kafra Storage"},{"systemButtons",QVariantList{mini,close}},{"slots",rows},{"tabs",tabs},{"currentItemCount",188},{"maxItemCount",600}});
        state.setCommerceData({{"inventory",window(356,16,280,202)},{"inventoryItems",items},{"inventoryCount",8},{"inventoryTab",0}});
        state.setItemInfoVisible(true);
        state.setItemInfoGeometry(356,236,280,122);
        state.setItemInfoData({{"name","Orange Potion"},{"itemId",502},{"identified",true},
            {"nameRect",rect(90,10,172,16)},{"descriptionRect",rect(91,31,182,80)},{"previewRect",rect(10,11,75,100)},
            {"closeButton",rect(619,241,13,13)},{"description",QString("A potion made from orange herbs. Restores a small amount of HP.\n").repeated(5)}});
        return {"commerce_inventory","itemInfoWindow"};
    }
    if(scenario=="unified-transactions" || scenario=="unified-quantity") {
        QVariantMap data;
        const QVariantMap item{{"id",501},{"index",2},{"count",32767},{"price",1000000000},
            {"name","Enchanted Adventurer's Circlet of the Northern Mountains [1]"},{"identified",true}};
        if(scenario=="unified-quantity") {
            data["quantityTransfer"]=QVariantMap{{"item",item},{"to","storage"}};
            state.setCommerceData(data);
            return {"commerceQuantityDialog","commerceAvailableQuantity"};
        }
        data["vending"]=window(16,16,360,400);
        data["vendingSlots"]=8;
        data["draft"]=QVariantList{item};
        data["equipment"]=window(16,430,310,176);
        data["equipmentOwner"]="The Wandering Adventurer";
        data["equipmentItems"]=QVariantList{item};
        data["trade"]=window(402,16,500,370);
        data["tradeActive"]=true;
        data["partner"]="The Wandering Adventurer";
        data["remoteLocked"]=true;
        data["tradePartnerLevel"]=300;
        data["tradePartnerCode"]="HSRUS";
        data["remoteOffer"]=QVariantList{item};
        state.setCommerceData(data);
        return {"commerce_vending","commerce_equipment","commerce_trade","commerceTradeHeading_remote"};
    }
    if(scenario=="unified-party-setup") {
        QVariantMap setup{{"title","Party Setup"},{"nameFieldX",128},{"nameFieldY",44},
            {"nameFieldWidth",178},{"nameFieldHeight",22},{"showNameEdit",true},{"nameValue","Knights of Prontera"}};
        QVariantList labels,choices;
        const QStringList headers{"Experience distribution","Item distribution","Item sharing"};
        const QStringList options{"Each Take","Even Share","Each Take","Party Share","Individual","Shared"};
        for(int i=0;i<3;++i) {
            auto heading=rect(32,84+i*44,180,18);
            heading["header"]=true;heading["text"]=headers[i];labels.append(heading);
            for(int j=0;j<2;++j) {
                auto choice=rect(46+j*138,102+i*44,120,18);
                choice["label"]=options[2*i+j];choice["selected"]=j==i%2;choices.append(choice);
            }
        }
        auto name=rect(32,46,90,18);name["text"]="Party name";name["header"]=true;labels.append(name);
        auto ok=window(232,220,84,24);ok["label"]="OK";
        setup["labels"]=labels;setup["choices"]=choices;setup["buttons"]=QVariantList{ok};
        state.setPartySetupGeometry(16,16,332,236);
        state.setPartySetupData(setup);state.setPartySetupVisible(true);
        return {"partySetupPanel"};
    }
    if(scenario=="unified-commerce") {
        QVariantMap data;
        auto inventory=window(16,16,300,260);data["inventory"]=inventory;data["inventoryItems"]=QVariantList{};
        data["cart"]=window(340,16,300,260);data["cartItems"]=QVariantList{};
        data["trade"]=window(16,310,460,310);data["tradeItems"]=QVariantList{};data["remoteTradeItems"]=QVariantList{};data["tradeActive"]=true;
        data["mail"]=window(500,310,400,310);data["mailAttachmentNeedsReset"]=false;
        QVariantList items;for(int i=0;i<60;++i)items.push_back(QVariantMap{{"index",i+2},{"id",501+i},{"count",i+1},{"name",i==0?"A very long item name for a compact inventory tooltip":"Potion"},{"identified",true},{"equipped",false},{"nameColor","#25313c"}});
        data["inventoryItems"]=items;data["inventoryCount"]=60;data["inventoryTab"]=0;data["cartItems"]=items;data["cartCount"]=60;
        state.setCommerceData(data);return {"commerce_inventory","commerce_cart","commerce_trade","commerce_mail"};
    }
    if(scenario=="unified-commerce-services") {
        QVariantMap data;
        data["shop"]=window(16,16,400,300);data["mailInbox"]=window(450,16,450,600);
        QVariantList items;for(int i=0;i<12;++i)items.push_back(QVariantMap{{"index",i+2},{"id",501+i},{"count",20},{"price",100+i*50},{"name","A longer potion name"},{"identified",true},{"nameColor","#25313c"}});
        data["shopItems"]=items;data["shopKind"]="buy";
        QVariantList messages;for(int i=0;i<12;++i)messages.push_back(QVariantMap{{"id",i+1},{"title","Supplies for the next adventure"},{"sender","A friend"},{"read",i>0}});
        data["mailMessages"]=messages;data["mailSelected"]=1;
        data["mailDetail"]=QVariantMap{{"title","Supplies for the next adventure"},{"sender","A friend"},{"body",QString("A long letter wraps inside its detail pane.\n").repeated(30)},{"zeny",1000},{"amount",2},{"item","Potion"}};
        state.setCommerceData(data);return {"commerce_shop","commerce_mailInbox"};
    }
    if(scenario.startsWith("unified-front-select")) {
        const bool empty=scenario.endsWith("-empty");
        state.setCharSelectVisible(true);state.setCharSelectPanelGeometry(16,16,576,342);
        QVariantList characterSlots;for(int i=0;i<3;++i)characterSlots.push_back(QVariantMap{{"x",72+i*163},{"y",56},{"width",163},{"height",166},{"selected",i==(empty?2:1)},{"occupied",i<2},{"name",i?"Sziadan":"Ayla"}});state.setCharSelectSlots(characterSlots);
        QVariantList fields;const QStringList values{"Sziadan","High Priest","99","123456","8609","426","20","30","40","80","60","15"};
        for(int i=0;i<values.size();++i)fields.push_back(QVariantMap{{"x",16+(i<6?69:213)},{"y",222+(i%6)*16},{"width",140},{"height",14},{"text",values[i]}});
        state.setCharSelectSelectedDetails(QVariantMap{{"fields",empty?QVariantList{}:fields},{"characterCount",5}});
        state.setCharSelectPageState(1,3);
        QVariantList arrows;
        for(int id:{-1,1}){auto v=rect(16+(id<0?19:531),120,26,30);v["id"]=id;v["visible"]=true;arrows.push_back(v);}
        state.setCharSelectPageButtons(arrows);
        QVariantList buttons;
        for(int i=0;i<4;++i){
            auto v=rect(16+QList<int>{5,314,404,484}[i],334,QList<int>{80,85,80,90}[i],24);
            v["id"]=QList<int>{145,218,empty?137:118,119}[i];v["label"]=QStringList{"Delete","Charge","OK","Cancel"}[i];
            v["visible"]=!empty || i!=0;buttons.push_back(v);
        }
        state.setCharSelectActionButtons(buttons);
        return {"characterSelectPanel"};
    }
    if(scenario.startsWith("unified-front-create")) {
        const bool limits=scenario.endsWith("-limits");
        const QVariantList stats=limits ? QVariantList{9,1,7,1,3,9} : QVariantList{5,5,5,5,5,5};
        state.setMakeCharVisible(true);state.setMakeCharPanelGeometry(16,16,576,342);
        state.setMakeCharData(limits?"A long adventurer name":"New adventurer",true,stats,limits?25:1,limits?8:0);
        QVariantList fields,buttons;
        const QStringList labels{"STR","AGI","VIT","INT","DEX","LUK"};
        for(int i=0;i<6;++i)fields.push_back(QVariantMap{{"label",labels[i]},{"value",stats[i]}});
        state.setMakeCharStatFields(fields);
        for(const auto& b:makeCharLayout::buttons){
            auto v=rect(16+b.x,16+b.y,b.width,b.height);
            v["id"]=b.id;v["label"]=b.label;buttons.push_back(v);
        }
        state.setMakeCharButtons(buttons);
        return {"makeCharacterPanel"};
    }
    return {};
}
