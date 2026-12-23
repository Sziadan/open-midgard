#include <cmath>
#include <chrono>
#include <thread>
#include "world/World.h"
#include "world/GroundProjection.h"
#include "render/SceneBatch.h"
#include "world/GameActor.h"
#include "world/Corpse.h"
#include "world/Gr2Monster.h"
#include "core/Timer.h"
#include "world/RagEffect.h"
#include "world/ModernSkillEffects.h"
#include "world/MsgEffect.h"
#include "item/Item.h"
#include "skill/Skill.h"
#include "skill/SkillInfoz.h"
#include "ui/QtSkillTree.h"
#include "world/Emotion.h"
#include "world/OverheadEffect.h"
#include "res/ActRes.h"
#include "res/Sprite.h"
#include "session/Session.h"
#include "gamemode/GameMode.h"
#include "gamemode/GameModePacket.h"
#include "gamemode/Mode.h"
#include "gamemode/Commerce.h"
#include "network/Connection.h"
#include "gamemode/View.h"
#include "network/MapSendProfile.h"
#include "pathfinder/PathFinder.h"
#include "qtui/QtUiRuntime.h"
#include "ui/UIWindowMgr.h"
#include "ui/UINewChatWnd.h"
#include "ui/UIGuildWnd.h"
#include "ui/UIMessengerGroupWnd.h"
#include "ui/UIItemWnd.h"
#include "ui/UIEquipWnd.h"
#include "ui/UINpcInputWnd.h"
#include "ui/UIStorageWnd.h"
#include "ui/UIPlayerContextMenuWnd.h"
#include "ui/UiScale.h"
#include "main/WinMain.h"
#include "render/Renderer.h"
#include "render3d/RenderDevice.h"
#include "res/Res.h"
#include "res/WorldRes.h"
#include "res/GndRes.h"
#include <cstdlib>
#include <algorithm>
#include <array>
#include <memory>
#include <functional>
#include <fstream>
#include <iterator>
#include "Types.h"
#include "DebugLog.h"
#include <windows.h>
#include <zlib.h>
#if !RO_PLATFORM_WINDOWS
#include "qtui/QtPointerMessages.h"
#include "qtui/QtPlatformWindow.h"
#include <QKeyEvent>
namespace {
constexpr UINT WM_CHAR = 0x102, WM_KEYDOWN = 0x100;
constexpr LPARAM MAKELPARAM(int x, int y) { return (x & 0xffff) | ((y & 0xffffu) << 16); }
constexpr WPARAM MAKEWPARAM(int x, int y) { return MAKELPARAM(x, y); }
void SendMessageW(HWND window, UINT msg, WPARAM w, LPARAM l) { WindowProc(window, msg, w, l); }
}
#endif
#if RO_ENABLE_QT6_UI
#include "ui/UISkillListWnd.h"
#include "qtui/QtUiStateAdapter.h"
#include "qtui/QtUiStatusIconCatalog.h"
#include "qtui/QtUiState.h"
#include "render3d/RenderBackend.h"
#include <QImage>
#include <QBuffer>
#include <QGuiApplication>
#include <QQuickWindow>
#include <QQuickItem>
#endif

// Optional offline fixtures for measuring state synchronization with the
// same chat, camera and overlay target as the empty-window control.
static void OpenOverlayBenchmarkWindow(const std::string& scene)
{
    UIWindow* window = nullptr;
    if (scene == "job-buff-aliases") {
        for (int type = 363; type <= 367; ++type)
            g_session.SetActiveStatusIcon(type, true, 120000, type == 367 ? 0 : 0x44 + type - 363);
        for (int type : {1159, 1560, 1665, 1666, 1667, 1668, 1669, 1670, 1671})
            g_session.SetActiveStatusIcon(type, true, 120000);
    } else if (scene == "job-buffs") {
        for (int type : {10, 316, 340, 472, 1053, 1174, 1193, 1198, 1345, 1560, 1667})
            g_session.SetActiveStatusIcon(type, true, 120000);
    } else if (scene == "archbishop-buffs") {
        for (int type : {330, 331, 332, 336, 340, 350, 472, 716})
            g_session.SetActiveStatusIcon(type, true, 120000);
    } else if (scene == "buffs") {
        // Timed icons keep changing even with no mouse or camera movement.
        for (int type : {8, 13, 32, 33, 34, 35, 36, 50, 51, 52, 53, 90})
            g_session.SetActiveStatusIcon(type, true, 30000);
    } else if (scene == "equipment") {
        window = g_windowMgr.MakeWindow(UIWindowMgr::WID_EQUIPWND);
    } else if (scene == "inventory") {
        window = g_windowMgr.MakeWindow(UIWindowMgr::WID_ITEMWND);
    } else if (scene == "guild" || scene == "overview") {
        auto& guild = g_session.m_localGuild;
        guild.guildId = 7;
        guild.name = "Preview Guild";
        guild.isMaster = true;
        auto& info = g_session.m_guildWindow;
        info.id = guild.guildId;
        info.loaded = true;
        info.capacity = 56;
        info.online = 28;
        info.master = "Member 0";
        for (u32 i = 0; i < ro::guild::kMaxPositions; ++i)
            info.positions[i] = {i, 1, i, "Rank " + std::to_string(i), true};
        for (u32 i = 0; i < info.capacity; ++i)
            info.members.push_back({100 + i, 200 + i, i * 500, i % ro::guild::kMaxPositions,
                8, 90, i % 2 == 0, "Member " + std::to_string(i)});
        window = g_windowMgr.MakeWindow(UIWindowMgr::WID_GUILDWND);
        if (window) g_windowMgr.m_guildWnd->tab = scene == "guild" ? 1 : 0;
    } else if (scene == "friends" || scene == "party") {
        const bool party = scene == "party";
        if (party) g_session.m_partyName = "Preview Party";
        for (u32 i = 0; i < (party ? 12u : 40u); ++i) {
            FRIEND_INFO member{};
            member.isValid = 1;
            member.AID = 100 + i;
            member.GID = 200 + i;
            member.characterName = "Adventurer " + std::to_string(i);
            member.mapName = "prontera.gat";
            member.state = i % 2;
            if (party) g_session.AddMemberToParty(member);
            else g_session.AddFriendToList(member);
        }
        window = g_windowMgr.MakeWindow(UIWindowMgr::WID_MESSENGERGROUPWND);
        UIMessengerGroupWnd::QtButtonDisplay tab{};
        if (window && g_windowMgr.m_messengerGroupWnd->GetQtTabDisplayForQt(party ? 1 : 0, &tab))
            window->OnLBtnUp(tab.x + tab.width / 2, tab.y + tab.height / 2);
#if RO_ENABLE_QT6_UI
    } else if (scene == "skills") {
        CHARACTER_INFO character{};
        character.job = 4009; // High Priest
        character.level = 95;
        character.joblevel = 65;
        g_session.SetSelectedCharacterAppearance(character);
        window = g_windowMgr.MakeWindow(UIWindowMgr::WID_SKILLLISTWND);
#endif
    } else if (scene == "basic") {
        window = g_windowMgr.MakeWindow(UIWindowMgr::WID_BASICINFOWND);
    } else if (scene == "status") {
        window = g_windowMgr.MakeWindow(UIWindowMgr::WID_STATUSWND);
    }
    if (window) {
        window->Move(40, 35);
        window->SetShow(1);
    }
}

// Corpse proof uses the same production queue/device/swapchain capture as the
// other opt-in previews, with staged read-only SPR/ACT files and no game mode.
static void RunCorpseRenderPreview()
{
    auto* act=g_resMgr.GetAs<CActRes>("data\\sprite\\ork_warrior.act");
    auto* spr=g_resMgr.GetAs<CSprRes>("data\\sprite\\ork_warrior.spr");
    if(!act||!spr) { DbgLog("[CorpsePreview] missing staged original resources\n");return; }
    if (std::getenv("RO_HEAL_PREVIEW_CORPSE_TRANSFORM")) {
        for (auto& clip:act->actions[32].motions[11].sprClips) {
            clip.flags^=1;clip.angle+=45;clip.zoomX*=1.5f;clip.zoomY*=0.75f;
        }
    }
    const u32 age=std::getenv("RO_HEAL_PREVIEW_CORPSE_AGE")
        ?static_cast<u32>(std::strtoul(std::getenv("RO_HEAL_PREVIEW_CORPSE_AGE"),nullptr,10)):0;
    auto corpse=std::make_unique<CCorpse>(vector3d{},act,spr,32,11,0);
    const bool alive=corpse->ProcessAt(corpse->m_stateStartTick+age)!=0;
    const int alpha=corpse->m_u28.m_sprColor.u.s.a;
    const int action=corpse->m_curAction,motion=corpse->m_curMotion;
    if(alive)g_world.m_gameObjectList.push_back(corpse.release());
    matrix view{};
    view.m[0][0]=1;view.m[1][1]=0.70710678f;view.m[2][1]=-0.70710678f;
    view.m[1][2]=0.70710678f;view.m[2][2]=0.70710678f;view.m[3][2]=500;view.m[3][3]=1;
    g_renderer.m_nClearColor=0xFF202020;
    g_renderer.ClearBackground();g_renderer.Clear(0);
    // Fixed oracle camera for reproducible PE geometry and native pixels.
    g_renderer.m_hpc=1750;g_renderer.m_vpc=1750;
    g_renderer.m_xoffset=320;g_renderer.m_yoffset=240;
    g_renderer.m_screenXFactor=1;g_renderer.m_screenYFactor=1;
    g_world.RenderGameObjects(view);
    DbgLog("[CorpsePreview] age=%u alive=%d alpha=%d action=%d motion=%d depthFaces=%u alphaFaces=%u\n",
        age,alive,alpha,action,motion,static_cast<unsigned>(g_renderer.m_rpAlphaDepthList.size()),
        static_cast<unsigned>(g_renderer.m_rpAlphaList.size()));
    const RPFace* first=!g_renderer.m_rpAlphaDepthList.empty()?g_renderer.m_rpAlphaDepthList.front().second:
        (!g_renderer.m_rpAlphaList.empty()?g_renderer.m_rpAlphaList.front().second:nullptr);
    if(first)for(int vertex=0;vertex<4;++vertex) {
        const auto& v=first->verts[vertex];
        DbgLog("[CorpseVertex] i=%d x=%.9g y=%.9g oow=%.9g z=%.9g rgba=%08x\n",
            vertex,v.x,v.y,v.oow,v.z,v.color);
    }
    g_renderer.DrawScene();GetRenderDevice().Present(false);
    g_world.ClearFixedObjects();
}

static void RunMapCellRenderPreview(std::string_view scene)
{
    if (scene != "baseline" && scene != "blocked" && scene != "restored" && scene != "no-hover") {
        DbgLog("[MapCellPreview] unknown scene\n");
        return;
    }

    const char* mapName = std::getenv("RO_HEAL_PREVIEW_MAP");
    if (!mapName || !*mapName) mapName = "prontera";
    const std::string mapPath = std::string("data\\") + mapName + ".rsw";
    auto* map = g_resMgr.GetAs<C3dWorldRes>(mapPath.c_str());
    if (!map) {
        DbgLog("[MapCellPreview] missing map RSW\n");
        return;
    }
    auto* attr = g_resMgr.GetAs<C3dAttr>(("data\\" + map->m_attrFile).c_str());
    auto* ground = g_resMgr.GetAs<CGndRes>(("data\\" + map->m_gndFile).c_str());
    CWorld world;
    world.SetMapTerrain(attr);
    if (!attr || !ground || !world.BuildGroundFromGnd(*ground, map->m_lightDir, map->m_diffuseCol,
            map->m_ambientCol, map->m_waterLevel, map->m_waterType, map->m_waterAnimSpeed,
            map->m_wavePitch, map->m_waveSpeed, map->m_waveHeight)) {
        DbgLog("[MapCellPreview] missing map GAT or GND\n");
        return;
    }

    g_session.m_playerPosX = 156;
    g_session.m_playerPosY = 184;
    if (const char* cell = std::getenv("RO_MAP_CELL_POSITION"))
        std::sscanf(cell, "%d,%d", &g_session.m_playerPosX, &g_session.m_playerPosY);
    float angle = 0, tilt = -55, distance = 300;
    if (const char* camera = std::getenv("RO_MAP_CELL_CAMERA"))
        std::sscanf(camera, "%f,%f,%f", &angle, &tilt, &distance);
    CView view;
    view.SetWorld(&world);
    view.SetInitialCamera(angle, tilt, distance);
    view.OnCalcViewInfo();
    const int screenX = g_renderer.m_width / 2;
    const int screenY = g_renderer.m_height / 2;
    int x = 0;
    int y = 0;
    if (!view.ScreenToHoveredAttrCell(screenX, screenY, &x, &y) || !world.IsMapCellWalkable(x, y)) {
        DbgLog("[MapCellPreview] no walkable cell at camera center x=%d y=%d\n", x, y);
        return;
    }
    const int baseType = world.GetMapCellType(x, y);
    CPathFinder pathFinder;
    pathFinder.SetMap(&world);
    CPathInfo path;
    constexpr std::array<std::pair<int, int>, 4> neighbors{{{1, 0}, {-1, 0}, {0, 1}, {0, -1}}};
    const auto neighbor = std::find_if(neighbors.begin(), neighbors.end(), [&](const auto& offset) {
        return world.IsMapCellWalkable(x + offset.first, y + offset.second);
    });
    if (neighbor == neighbors.end()) {
        DbgLog("[MapCellPreview] no walkable neighbor at %d,%d\n", x, y);
        return;
    }
    const auto canReach = [&] {
        return pathFinder.FindPath(0, x + neighbor->first, y + neighbor->second, 8, 8, x, y, 150, &path);
    };

    CGameMode mode;
    mode.m_world = &world;
    std::snprintf(mode.m_rswName, sizeof(mode.m_rswName), "%s.rsw", mapName);
    CGameModePacketRouter router;
    RegisterDefaultGameModePacketHandlers(router);
    const auto applyType = [&](int type) {
        std::array<u8, 24> frame{0x92, 0x01, static_cast<u8>(x), static_cast<u8>(x >> 8),
            static_cast<u8>(y), static_cast<u8>(y >> 8), static_cast<u8>(type), 0};
        const std::string name = std::string(mapName) + ".gat";
        if (name.size() > frame.size() - 8) return false;
        std::copy(name.begin(), name.end(), frame.begin() + 8);
        PacketView packet{};
        int consumed = 0;
        return TryReadPacket(frame.data(), static_cast<int>(frame.size()), packet, consumed)
            && consumed == static_cast<int>(frame.size()) && router.Dispatch(mode, packet)
            && world.GetMapCellType(x, y) == type;
    };
    if (!canReach()
        || ((scene == "blocked" || scene == "restored") && (!applyType(5) || canReach()))
        || (scene == "restored" && (!applyType(baseType) || !canReach()))
        || attr->GetCell(x, y)->flag != baseType) {
        DbgLog("[MapCellPreview] cell routing or path assertion failed\n");
        return;
    }
    if (scene != "no-hover") {
        view.UpdateHoverCellFromScreen(screenX, screenY);
    }
    // Without a player actor GroundRange uses GND coordinates, whereas
    // the camera above targets GAT cells (two per ground tile).
    g_session.m_playerPosX = x / 2;
    g_session.m_playerPosY = y / 2;

    // Place an actor after camera setup so hover and no-hover captures align.
    CPlayer player;
    CPc other;
    if (const char* actor = std::getenv("RO_MAP_CELL_ACTOR")) {
        const std::string_view kind(actor);
        CPc& sprite = kind == "self" ? static_cast<CPc&>(player) : other;
        sprite.m_gid = 17;
        sprite.m_isPc = kind == "self" || kind == "player";
        if (sprite.m_isPc) sprite.m_job = 8;
        else if (kind == "npc") sprite.m_job = 112;
        else if (kind == "monster") sprite.m_job = 1023;
        else if (kind == "pet") {
            sprite.m_job = 1002;
            sprite.m_objectType = 7;
            sprite.m_headType = 100;
            g_session.m_petStatus.actorId = sprite.m_gid;
        } else if (kind == "homunculus") {
            sprite.m_job = 6001;
            g_session.m_homunGID = sprite.m_gid;
        } else if (kind == "mercenary") {
            sprite.m_job = 6017;
            g_session.m_merGID = sprite.m_gid;
        } else if (kind == "gr2") {
            WaitForGr2Monsters();
            sprite.m_job = 1286;
        } else return;
        sprite.m_head = sprite.m_sex = 1;
        sprite.m_isVisible = sprite.m_isVisibleBody = 1;
        sprite.m_pos.x = (x - attr->m_width * 0.5f + 1.0f) * attr->m_zoom;
        sprite.m_pos.z = (y - attr->m_height * 0.5f - 0.5f) * attr->m_zoom;
        sprite.m_pos.y = attr->GetHeight(sprite.m_pos.x, sprite.m_pos.z);
        if (kind == "self") world.m_player = &player;
        else world.RegisterActor(&other);
    }

    DbgLog("[MapCellPreview] scene=%s x=%d y=%d base=%d effective=%d reachable=%d\n",
        scene.data(), x, y, baseType, world.GetMapCellType(x, y), canReach());
    g_renderer.m_nClearColor = 0xFF202020;
    g_renderer.ClearBackground();
    g_renderer.Clear(0);
    view.OnRender();
    g_renderer.DrawScene();
    GetRenderDevice().Present(false);
    world.UnregisterActor(&other);
    world.m_player = nullptr;
}

struct PacketPreviewMode final : CGameMode {
    std::function<void(CGameMode&)> render;
    void OnInit(const char*) override {}
    void OnExit() override {}
    int OnRun() override {
        render(*this);
        g_modeMgr.Quit();
        return 1;
    }
};

// Render a real skill result or status without logging into a server.
static void PreviewSkillEffect(CPlayer& player, matrix& camera, int id)
{
    ModeRunServices services;
    services.createMode = [&](int) -> CMode* {
        auto* preview = new PacketPreviewMode();
        preview->render = [&](CGameMode& mode) {
            CView view;
            mode.m_world = &g_world;
            mode.m_view = &view;
            g_session.m_aid = player.m_gid;
            g_session.m_isEffectOn = true;
            CGameModePacketRouter router;
            RegisterDefaultGameModePacketHandlers(router);
            const auto send = [&](auto bytes) {
                PacketView packet{};
                int read = 0;
                return TryReadPacket(bytes.data(),static_cast<int>(bytes.size()),packet,read)
                    && read == static_cast<int>(bytes.size()) && router.Dispatch(mode,packet);
            };
            // A projectile sent to the caster is already inside its arrival radius.
            CPc remote;
            const bool ranged = id == 2210 || id == 2230 || id == 2259 || id == 2464 || id == 2480;
            if (ranged) {
                remote.m_gid = 2;
                remote.m_pos = player.m_pos;
                remote.m_pos.x += 32;
                g_world.RegisterActor(&remote);
                mode.m_runtimeActors[remote.m_gid] = &remote;
            }
            auto icon = [&](bool active) {
                if (id >= 363 && id <= 367)
                    return send(std::array<u8,25>{0x3f,4,u8(id),u8(id>>8),1,0,0,0,u8(active),
                        0x10,0x27,0,0,u8(0x44 + (id-363)%4)});
                return send(std::array<u8,9>{0x96,1,u8(id),u8(id>>8),1,0,0,0,u8(active)});
            };
            const auto count = [&] {
                return std::count_if(player.m_effectList.begin(),player.m_effectList.end(),
                    [](const CRagEffect* e) { return e && e->GetEffectType() >= modern_skill::JudexCastFloor; });
            };
            bool ok = true;
            const bool statusLoop = id == 645 || id == 756 || id == 760 || id == 917 || id == 1041
                || (id >= 1150 && id <= 1395);
            if (id == 3019 && std::getenv("RO_PREVIEW_CHARMS")) {
                ok = send(std::array<u8,10>{0xcf,8,1,0,0,0,3,0,4,0})
                    && send(std::array<u8,10>{0xcf,8,1,0,0,0,0,0,0,0})
                    && send(std::array<u8,15>{0x1a,1,u8(id),u8(id>>8),1,0,1,0,0,0,1,0,0,0,1})
                    && count() == 2 && !player.m_spiritCharms.count;
            } else if (id == 2464 || id == 2480) {
                ok = send(std::array<u8,15>{0x1a,1,u8(id),u8(id>>8),1,0,2,0,0,0,1,0,0,0,1});
                auto& origin = id == 2464 ? player.m_effectList : remote.m_effectList;
                ok = ok && std::any_of(origin.begin(),origin.end(),[&](const auto* e) {
                    return e && e->GetEffectType() == 216 && e->TargetPosition().x == player.m_pos.x
                        && e->TargetPosition().z == player.m_pos.z;
                });
            } else if (std::getenv("RO_PREVIEW_PAIRED_SKILL")) {
                const auto announce = [&] {
                    return send(std::array<u8,15>{0x1a,1,u8(id),u8(id>>8),1,0,1,0,0,0,1,0,0,0,1});
                };
                const auto damage = [&] {
                    return send(std::array<u8,33>{0xde,1,u8(id),u8(id>>8),1,0,0,0,1,0,0,0,
                        0,0,0,0,200,0,0,0,200,0,0,0,5,0,0,0,1,0,1,0,6});
                };
                ok = announce();
                const auto layers = count();
                const auto hits = player.m_willBeAttackedList.size();
                ok = ok && layers > 0 && damage() && count() == layers
                    && announce() && damage() && count() == 2*layers
                    && player.m_willBeAttackedList.size() == hits+2;
            } else if (id == 2210 || id == 2212) {
                const auto damage = [&](u8 hits, u8 amount) {
                    return send(std::array<u8,33>{0xde,1,u8(id),u8(id>>8),1,0,0,0,
                        u8(ranged ? 2 : 1),0,0,0,0,0,0,0,200,0,0,0,200,0,0,0,
                        amount,0,0,0,5,0,hits,0,6});
                };
                if (id == 2210) {
                    ok = damage(1,1) && remote.m_willBeAttackedList.size() == 1;
                    if (ok) {
                        auto& hit = remote.m_willBeAttackedList.front();
                        ok = hit.effectId2 == 216;
                        hit.time = timeGetTime();
                        remote.ProcessWillBeAttacked();
                        ok = ok && std::any_of(remote.m_effectList.begin(),remote.m_effectList.end(),
                            [&](const auto* e) { return e && e->GetEffectType() == 216
                                && e->TargetPosition().x == player.m_pos.x; });
                    }
                } else {
                    ok = send(std::array<u8,15>{0x1a,1,u8(id),u8(id>>8),5,0,1,0,0,0,1,0,0,0,1})
                        && count() == 2 && damage(1,1) && count() == 2;
                    std::this_thread::sleep_for(std::chrono::milliseconds(300));
                    ok = ok && damage(3,0) && count() == 2 && player.m_willBeAttackedList.size() >= 2;
                }
            } else if (const char* field = std::getenv("RO_PREVIEW_FIELD_JOB")) {
                const int job = std::atoi(field);
                const auto op = ro::net::GetActiveMapReceiveProfile().skillUnitSetBasic;
                const auto place = [&](u8 visible) {
                    return send(std::array<u8,16>{u8(op),u8(op>>8),2,0,0,0,3,0,0,0,0,0,0,0,u8(job),visible});
                };
                const auto remove = [&] {
                    if (!send(std::array<u8,6>{0x20,1,2,0,0,0})) return false;
                    g_world.UpdateGameObjects();
                    return g_world.m_skillList.empty() && g_world.m_gameObjectList.empty();
                };
                const auto visible = u8(job > 255 ? 0x81 : 1);
                const auto* visual = modern_skill::unitVisual(job);
                ok = visual && visual->skill == id;
                if (job <= 255) {
                    ok = ok && place(0) && !g_world.m_skillList.empty();
                    if (ok) {
                        auto* hidden = g_world.m_skillList.front();
                        hidden->OnProcess();
                        ok = !hidden->m_isVisibleBody && hidden->m_effectList.empty() && remove();
                    }
                }
                ok = ok && place(visible) && g_world.m_skillList.size() == 1;
                if (ok) {
                    auto* unit = g_world.m_skillList.front();
                    modern_skill::tickField(*unit,0);
                    const auto active = unit->m_effectList.size();
                    ok = place(visible) && g_world.m_skillList.size() == 1 && g_world.m_skillList.front() == unit;
                    if (ok) {
                        modern_skill::tickField(*unit,0);
                        ok = unit->m_isVisibleBody && active == unit->m_effectList.size() && remove();
                    }
                }
                ok = ok && place(visible) && g_world.m_skillList.size() == 1;
                if (ok) {
                    auto* unit = g_world.m_skillList.front();
                    unit->m_pos = player.m_pos;
                    unit->m_fieldLevel = 3;
                    unit->OnProcess();
                }
            } else if (std::getenv("RO_PREVIEW_SERVER_UNIT")) {
                const auto op = ro::net::GetActiveMapReceiveProfile().skillUnitSetBasic;
                auto place = [&](int job, u8 visible) {
                    return send(std::array<u8,16>{u8(op),u8(op>>8),2,0,0,0,1,0,0,0,0,0,0,0,u8(job),visible});
                };
                const auto remove = [&] {
                    return send(std::array<u8,6>{0x20,1,2,0,0,0}) && g_world.m_skillList.empty();
                };
                ok = place(5,1) && place(261,0x80) && place(203,0x81) && g_world.m_skillList.empty();
                for (int job : {202,207,208,214,215,217,218,219,230,231,261,266,267,269,270,271,272,273,275,276,277,278,279,280,281,282,283,284,293}) {
                    const auto visible = u8(job > 255 ? 0x81 : 1);
                    ok = ok && place(job,visible) && place(job,visible) && g_world.m_skillList.size() == 1;
                    if (!ok) break;
                    auto* unit = g_world.m_skillList.front();
                    ok = unit->m_job == job && unit->m_isVisibleBody && modern_skill::unitVisual(job)
                        && ((job != 214 && job != 215 && job != 217) || unit->m_3dactor);
                    ok = ok && remove() && place(job,visible) && remove();
                    if (!ok) DbgAlways("[UnitPreview] failed job=%d\n",job);
                }
                ok = ok && place(207,1) && g_world.m_skillList.size() == 1;
                if (ok) g_world.m_skillList.front()->m_pos = player.m_pos;
            } else if (id == 2216) {
                const auto op = ro::net::GetActiveMapReceiveProfile().skillUnitSetBasic;
                ok = send(std::array<u8,16>{u8(op),u8(op>>8),2,0,0,0,1,0,0,0,0,0,0,0,203,1});
                if (ok && !g_world.m_skillList.empty()) {
                    auto* unit = g_world.m_skillList.back();
                    unit->m_pos = player.m_pos;
                    g_isSkipFrame = 1;
                    unit->OnProcess();
                    ok = unit->m_LoopEffect && unit->m_LoopEffect->GetEffectType() == 142;
                } else ok = false;
            } else if (id == 2201) {
                player.SetAttrState(8,0,0,true);
            } else if (id == 12204 || id == 12206) {
                const int spell = id - 10000;
                ok = send(std::array<u8,24>{0x3e,1,1,0,0,0,1,0,0,0,0,0,0,0,
                    u8(spell),u8(spell>>8),6,0,0,0,0xdc,5,0,0});
                if (id == 12204) {
                    ok = ok && player.m_jackFrostDue.has_value();
                    const auto due = player.m_jackFrostDue.value_or(0);
                    modern_skill::finishCast(player,due);
                    ok = ok && !player.m_jackFrostDue && count() == 1;
                }
            } else if (statusLoop) {
                const bool paired = id == 1173 || id == 1176 || id == 1201 || id == 1377 || (id >= 1230 && id <= 1233);
                const int layers = paired ? 2 : 1;
                ok = icon(true) && count() == layers && icon(true) && count() == layers;
            } else if (id >= 1667 && id <= 1670) ok = icon(true) && icon(true) && count() == 2;
            else if (id < 1000) ok = icon(true) && icon(true) && count() <= 1;
            else if (std::getenv("RO_PREVIEW_GROUND_PACKET")) {
                int x = 0, y = 0;
                mode.GetServerCoor(player.m_pos.x, player.m_pos.z, x, y);
                ok = send(std::array<u8,18>{0x17,1,u8(id),u8(id>>8),1,0,0,0,
                    1,0,u8(x),u8(x>>8),u8(y),u8(y>>8),0,0,0,0});
            } else if (id == 2038 || id == 2040 || std::getenv("RO_PREVIEW_DAMAGE_PACKET")) {
                ok = send(std::array<u8,33>{0xde,1,u8(id),u8(id>>8),1,0,0,0,1,0,0,0,
                    0,0,0,0,200,0,0,0,200,0,0,0,0xa7,16,0,0,u8(id == 2215 ? 254 : id == 2220 ? 255 : 10),
                    u8(id == 2215 || id == 2220 ? 255 : 0),3,0,8});
                if (id == 2220) ok = ok && !count();
            } else if (id == 12038) {
                ok = send(std::array<u8,24>{0x3e,1,1,0,0,0,1,0,0,0,0,0,0,0,
                    0xf6,7,6,0,0,0,0xdc,5,0,0});
            } else {
                const int level = id == 5404 ? 1 : 2822;
                ok = send(std::array<u8,15>{0x1a,1,u8(id),u8(id>>8),u8(level),u8(level>>8),
                    u8(ranged ? remote.m_gid : 1),0,0,0,1,0,0,0,1});
            }
            if (const char* delay = std::getenv("RO_PREVIEW_SAMPLE_MS"))
                std::this_thread::sleep_for(std::chrono::milliseconds(std::clamp(std::atoi(delay), 0, 5000)));
            else if (id == 12038 || count()) std::this_thread::sleep_for(std::chrono::milliseconds(300));
            g_isSkipFrame = 1;
            for (int i=0;i<8;++i) g_world.UpdateGameObjects();
            g_world.RenderGameObjects(camera);
            if (id == 2044 && std::getenv("RO_PREVIEW_FIELD_JOB")) {
                // Check the tree independently. The procedural ring is visible
                // even if the STR has expired after its first 101 frames.
                ok = ok && g_world.m_skillList.size() == 1
                    && g_world.m_skillList.front()->m_effectList.size() == 1
                    && g_world.m_skillList.front()->m_effectList.front()->GetEffectType() == modern_skill::ArchiveFirst+14;
            }
            const int live = int(count());
            const int total = int(player.m_effectList.size());
            if (id < 1000 || statusLoop) ok = icon(false) && !count() && ok;
            if (id == 2201) {
                player.SetAttrState(0,0,0,true);
                ok = ok && player.m_effectList.empty();
            }
            if (id == 12038 || id == 12206) {
                modern_skill::cancel(player);
                ok = ok && !count();
            }
            DbgAlways("[ArchPreview] skill=%d ok=%d modern=%d total=%d\n",id,int(ok),live,total);
            if (ranged) {
                remote.DetachEffects();
                mode.m_runtimeActors.erase(remote.m_gid);
                g_world.UnregisterActor(&remote);
            }
            player.DetachEffects();
            mode.m_view = nullptr;
            mode.m_world = nullptr;
        };
        return preview;
    };
    services.presentLoading = [](const char*, float) {};
    g_modeMgr.Run(1,"skill-preview.rsw",&services);
}

static bool SendPreviewStatus(CGameModePacketRouter& router, CGameMode& mode, u8 aid, bool enable, u16 status, bool timed = false)
{
    std::array<u8,25> frame{0x3f,0x04,u8(status),u8(status >> 8),aid,0,0,0,1,0x0f,0x27};
    // 9999 is the legacy indefinite marker. Test a real 10 s countdown
    // for the additional job statuses, retaining the existing aura fixture.
    if (timed) frame[9] = 0x10;
    if (timed && status >= 363 && status <= 367) frame[13] = 0x46;
    if (!enable) {
        frame[0]=0x96;
        frame[1]=0x01;
        frame[8]=0;
    }
    PacketView packet{};
    int consumed=0;
    const int length=enable ? 25 : 9;
    return TryReadPacket(frame.data(),length,packet,consumed)
        && consumed==length && router.Dispatch(mode,packet);
}

static void RunStatusIdPreview()
{
    ModeRunServices services;
    services.createMode = [](int) -> CMode* {
        auto* preview = new PacketPreviewMode();
        preview->render = [](CGameMode& mode) {
            CWorld world;
            CPlayer player;
            player.m_gid = g_session.m_aid = 1;
            g_session.m_gid = 2;
            g_session.m_isEffectOn = true;
            mode.m_world = &world;
            world.m_player = &player;
            CGameModePacketRouter router;
            RegisterDefaultGameModePacketHandlers(router);
            const auto sendStatus = [&](u8 aid, bool enable, u16 status, bool timed = false) {
                return SendPreviewStatus(router, mode, aid, enable, status, timed);
            };
            // The remote player's account happens to equal our character ID.
            CPc remote;
            remote.m_gid = g_session.m_gid;
            world.RegisterActor(&remote);
            mode.m_runtimeActors[remote.m_gid] = &remote;
            const auto changeJob = [&](u8 aid, u16 job) {
                std::array<u8,11> frame{0xd7,1,aid,0,0,0,0,static_cast<u8>(job),static_cast<u8>(job>>8)};
                PacketView packet{};
                int consumed = 0;
                return TryReadPacket(frame.data(), static_cast<int>(frame.size()), packet, consumed)
                    && consumed == static_cast<int>(frame.size()) && router.Dispatch(mode, packet);
            };
            const auto check = [&] {
                for (int id : {2042,2045,2047,2048,2237,2247}) {
                    const auto* row = skillinfoz::Find(id);
                    if (!row || row->name.empty()) continue;
                    mode.SendMsg(99,id,reinterpret_cast<msgparam_t>(&player),10);
                    if (player.GetChatBubbleText().empty()) return false;
                    DbgAlways("[SkillBubble] id=%d text='%s'\n",id,player.GetChatBubbleText().c_str());
                }
                for (int id : {2215,2218,2219,2220,2221}) {
                    const auto* parent = g_skillMgr.GetSkillMetadata(id == 2215 ? 2214 : 2217);
                    if (!parent || parent->displayName.empty()) continue;
                    mode.SendMsg(99,id,reinterpret_cast<msgparam_t>(&player),10);
                    if (player.GetChatBubbleText() != parent->displayName + " !!") return false;
                    DbgAlways("[SkillBubble] id=%d text='%s'\n",id,player.GetChatBubbleText().c_str());
                }
                struct Requirement { u8 cause, quantity; const char* text; u16 skill = 2204; };
                constexpr Requirement requirements[] = {
                    {7,1,"Red Gemstone required."}, {8,1,"Blue Gemstone required."},
                    {14,0,"Ancilla required.",2044}, {13,0,"Holy Water required.",2044},
                    {71,1,"Yellow Gemstone required."}, {71,3,"Yellow Gemstone x3 required."},
                    {11,0,"This skill cannot be used on that target.",2201},
                    {19,0,"All elemental sphere slots are full.",2222},
                    {20,0,"Release requires an elemental sphere.",2230},
                    {23,0,"Use Rolling Cutter before Cross Ripper Slasher.",2037}
                };
                for (auto [cause,quantity,expected,skill] : requirements) {
                    player.m_jackFrostDue = 123;
                    std::array<u8,10> frame{0x10,1,u8(skill),u8(skill>>8),quantity,0,u8(cause==71 ? 0xcb : 0),u8(cause==71 ? 2 : 0),0,cause};
                    PacketView packet{};
                    int read = 0;
                    const auto& events = g_windowMgr.GetChatEvents();
                    const auto before = events.size();
                    if (!TryReadPacket(frame.data(),10,packet,read) || !router.Dispatch(mode,packet)
                        || player.m_jackFrostDue || events.size() != before+1 || events.back().source.type != ro::chat::NoticeType::FailedSkill
                        || events.back().source.route != ro::chat::NoticeRoute::Normal
                        || events.back().text != expected) return false;
                }
                if (!changeJob(1,4254) || !changeJob(2,7) || remote.m_job != 7
                    || player.m_job != 4254 || g_session.m_playerJob != 4254) return false;
                PLAYER_SKILL_INFO devil{};
                devil.SKID = 441;
                devil.level = 3;
                g_session.SetSkillItem(devil);
                const auto count = [&](int id) {
                    return std::count_if(player.m_effectList.begin(), player.m_effectList.end(),
                        [id](const CRagEffect* e) { return e && e->GetEffectType() == id; });
                };
                if (!sendStatus(2,true,152) || g_session.IsStatusIconActive(152) || count(477)
                    || !sendStatus(1,true,152) || !g_session.IsStatusIconActive(152)
                    || !sendStatus(1,true,152) || count(477) != 1 || count(487) != 1
                    || !sendStatus(2,false,152) || count(477) != 1
                    || !sendStatus(1,false,152) || count(477) || count(487)
                    || g_session.IsStatusIconActive(152)) return false;
#if RO_ENABLE_QT6_UI
                int checked = 0;
                for (const auto& icon : qtui::kStatusIconCatalog) {
                    if (!icon.archiveSymbol) continue;
                    const u16 id = static_cast<u16>(icon.statusType);
                    const auto before = g_session.GetActiveStatusIcons().size();
                    if (!sendStatus(2,true,id) || g_session.IsStatusIconActive(id)
                        || !sendStatus(1,true,id) || !sendStatus(1,true,id,true)
                        || !g_session.IsStatusIconActive(id)
                        || g_session.GetActiveStatusIcons().size() != before+1
                        || !g_session.GetActiveStatusIcons().back().hasTimer
                        || (id >= 363 && id <= 367 && g_session.GetActiveStatusIcons().back().value1 != 0x46)
                        || !sendStatus(2,false,id) || !g_session.IsStatusIconActive(id)
                        || !sendStatus(1,false,id) || g_session.IsStatusIconActive(id)) {
                        DbgAlways("[StatusIdPreview] failed type=%u\n",unsigned(id));
                        return false;
                    }
                    ++checked;
                }
                DbgAlways("[StatusIdPreview] job status packets checked=%d\n",checked);
#endif
                return true;
            };
            DbgLog("[StatusIdPreview] passed=%d\n", check() ? 1 : 0);
            mode.m_runtimeActors.clear();
            world.UnregisterActor(&remote);
            world.m_player = nullptr;
            mode.m_world = nullptr;
        };
        return preview;
    };
    services.presentLoading = [](const char*, float) {};
    g_modeMgr.Run(1, "status-preview.rsw", &services);
}

static void RunSiegeEmblemRenderPreview(std::string_view scene)
{
    const bool graffiti = scene == "graffiti" || scene == "missing-graffiti";
    if (scene != "visible" && scene != "ordinary" && scene != "hidden" && scene != "wrong-version" && !graffiti) {
        DbgLog("[SiegeEmblemPreview] unknown scene\n");
        return;
    }
    ModeRunServices services;
    services.createMode = [&](int) -> CMode* {
        auto* mode = new PacketPreviewMode();
        mode->render = [&](CGameMode& active) {
            constexpr u32 gid = 0x01123402;
            CWorld world;
            CPlayer player;
            player.m_gid = gid;
            g_session.m_gid = gid;
            world.m_ground = new C3dGround();
            world.m_player = &player;
            active.m_world = &world;
            active.m_runtimeActors[gid] = &player;
            CGameModePacketRouter router;
            RegisterDefaultGameModePacketHandlers(router);
            const auto dispatch = [&](const auto& frame) {
                PacketView packet{};
                int consumed = 0;
                return TryReadPacket(frame.data(), static_cast<int>(frame.size()), packet, consumed)
                    && consumed == static_cast<int>(frame.size()) && router.Dispatch(active, packet);
            };
            const auto paint = [&] {
                if (scene != "ordinary" && !dispatch(std::array<u8, 4>{0x99, 1, 3, 0})) {
                    return false;
                }
                std::array<u8, 53> spawn{0x79, 0, 2, 0x34, 0x12, 1, 150};
                spawn[14] = 7;
                spawn[16] = 1;
                spawn[34] = scene == "missing-graffiti" ? 13 : 12;
                spawn[38] = graffiti ? 0 : 4;
                spawn[51] = 30;
                if (!dispatch(spawn) || player.m_hasSiegeEmblem != (scene != "ordinary")) {
                    return false;
                }
                if (scene == "hidden"
                    && (!dispatch(std::array<u8, 13>{0x19, 1, 2, 0x34, 0x12, 1, 0, 0, 0, 0, 4, 0, 0})
                        || player.m_hasSiegeEmblem)) {
                    return false;
                }

                // A 12-by-12 red square on a keyed 24-by-24 bitmap.
                std::array<u8, 54 + 24 * 24 * 3> bitmap{};
                const auto put = [](auto& bytes, size_t offset, u32 value, size_t count) {
                    for (size_t i = 0; i < count; ++i) {
                        bytes[offset + i] = static_cast<u8>(value >> (8 * i));
                    }
                };
                bitmap[0] = 'B';
                bitmap[1] = 'M';
                put(bitmap, 2, static_cast<u32>(bitmap.size()), 4);
                put(bitmap, 10, 54, 4);
                put(bitmap, 14, 40, 4);
                put(bitmap, 18, 24, 4);
                put(bitmap, 22, 24, 4);
                put(bitmap, 26, 1, 2);
                put(bitmap, 28, 24, 2);
                for (int y = 0; y < 24; ++y) {
                    for (int x = 0; x < 24; ++x) {
                        const bool red = x >= 6 && x < 18 && y >= 6 && y < 18;
                        const auto offset = 54 + (y * 24 + x) * 3;
                        bitmap[offset] = red ? 0 : 255;
                        bitmap[offset + 2] = 255;
                    }
                }
                uLongf length = compressBound(static_cast<uLong>(bitmap.size()));
                std::vector<u8> emblem(12 + length);
                if (compress2(emblem.data() + 12, &length, bitmap.data(),
                        static_cast<uLong>(bitmap.size()), Z_BEST_SPEED) != Z_OK) {
                    return false;
                }
                emblem.resize(12 + length);
                put(emblem, 0, 0x0152, 2);
                put(emblem, 2, static_cast<u32>(emblem.size()), 2);
                put(emblem, 4, 12, 4);
                put(emblem, 8, scene == "wrong-version" ? 5 : 4, 4);
                if (!graffiti && (!dispatch(emblem) || active.m_guildEmblems.count(12) != 1)) {
                    return false;
                }

                player.m_pos = {};
                CView view;
                view.SetWorld(&world);
                view.SetInitialCamera(0, 45, 300);
                view.OnCalcViewInfo();
                g_renderer.m_nClearColor = 0xFF202020;
                g_renderer.ClearBackground();
                g_renderer.Clear(0);
                view.OnRender();
                g_renderer.DrawScene();
                GetRenderDevice().Present(false);
                DbgLog("[SiegeEmblemPreview] scene=%s siege=%d eligible=%d\n",
                    scene.data(), world.m_isSiegeMode, player.m_hasSiegeEmblem);
                return true;
            };
            if (!paint()) {
                DbgLog("[SiegeEmblemPreview] packet setup failed\n");
            }
            active.m_runtimeActors.clear();
            active.m_world = nullptr;
        };
        return mode;
    };
    services.presentLoading = [](const char*, float) {};
    g_modeMgr.Run(1, "siege-emblem-preview.rsw", &services);
}

static void RunNpcClassChangeRenderPreview(std::string_view scene)
{
    WaitForGr2Monsters();
    CWorld world;
    CGameMode mode;
    mode.m_world = &world;
    auto addActor = [&](u32 gid, int job, float x) {
        auto* actor = new CPc();
        actor->m_gid = gid;
        actor->m_job = job;
        actor->m_isVisible = 1;
        actor->m_isVisibleBody = 1;
        actor->m_pos.x = x;
        actor->m_xSize = 12;
        actor->m_ySize = 8;
        mode.m_runtimeActors.emplace(gid, actor);
        world.RegisterActor(actor);
        return actor;
    };
    constexpr u32 gid = 17;
    constexpr u32 peerGid = 18;
    CPc* actor = addActor(gid, 1002, 0.0f);
    CGameModePacketRouter router;
    RegisterDefaultGameModePacketHandlers(router);
    const auto dispatch = [&](const auto& bytes) {
        PacketView packet{};
        int consumed = 0;
        return TryReadPacket(bytes.data(), static_cast<int>(bytes.size()), packet, consumed)
            && consumed == static_cast<int>(bytes.size()) && router.Dispatch(mode, packet);
    };
    const auto change = [&](int job) {
        return dispatch(std::array<u8, 11>{0xb0, 1,
            static_cast<u8>(gid), static_cast<u8>(gid >> 8),
            static_cast<u8>(gid >> 16), static_cast<u8>(gid >> 24), 0,
            static_cast<u8>(job), static_cast<u8>(job >> 8), 0, 0})
            && world.GetGameActorByAID(gid) == actor && actor->m_job == job;
    };
    const auto report = [](const char* step, bool ok) {
        DbgLog("[NpcClassChangePreview] %s=%d\n", step, ok ? 1 : 0);
        return ok;
    };

    matrix view{};
    constexpr float diagonal = 0.70710678f;
    view.m[0][0] = view.m[3][3] = 1.0f;
    view.m[1][1] = view.m[1][2] = view.m[2][2] = diagonal;
    view.m[2][1] = -diagonal;
    view.m[3][2] = 500.0f;
    g_renderer.m_hpc = g_renderer.m_vpc = 1750;
    g_renderer.m_xoffset = 320;
    g_renderer.m_yoffset = 240;
    g_renderer.m_screenXFactor = g_renderer.m_screenYFactor = 1;
    const auto render = [&] {
        g_renderer.m_nClearColor = 0xFF202020;
        g_renderer.ClearBackground();
        g_renderer.Clear(0);
        world.RenderActors(view, 0);
        g_renderer.DrawScene();
        GetRenderDevice().Present(false);
    };
    const auto canPick = [&] {
        CGameActor* hovered = nullptr;
        world.FindHoveredActorScreen(view, 0, 0, 0, &hovered, nullptr, nullptr, false);
        const auto* entry = world.FindBillboardFrameEntryByGid(gid);
        return entry && world.FindHoveredActorScreen(view, 0,
            static_cast<int>((entry->left + entry->right) * 0.5f),
            static_cast<int>((entry->top + entry->bottom) * 0.5f),
            &hovered, nullptr, nullptr, false) && hovered == actor;
    };
    const bool pcBladeStop = scene == "blade-pc-pose";
    if (pcBladeStop || scene == "blade-baseline" || scene == "blade-stop" || scene == "blade-restored") {
        g_renderer.m_eyeRight = {1.0f, 0.0f, 0.0f};
        g_renderer.m_eyeUp = {0.0f, diagonal, -diagonal};
        g_renderer.m_eyeForward = {0.0f, diagonal, diagonal};
        g_renderer.m_hpc = g_renderer.m_vpc = 3500;
        if (pcBladeStop) {
            actor->m_job = 15;
            actor->m_isPc = 1;
            actor->m_head = 1;
        }
        actor->SetArgb(-1, 200, 210, 220);
        std::array<u8, 18> showEfst{0x8a, 0x02, gid, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0x20};
        bool routed = scene == "blade-baseline" || dispatch(showEfst);
        if (scene == "blade-restored") {
            showEfst[14] = 0;
            routed = routed && dispatch(showEfst);
        }
        const bool active = scene == "blade-stop" || pcBladeStop;
        const bool correct = actor->IsMotionFrozen() == (active && !pcBladeStop)
            && (actor->GetRenderTint() & 0x00ffffffu) == (active ? 0x00404040u : 0x00c8d2dcu);
        // Draw the same NPC motion in every capture so only the tint can differ.
        if (!pcBladeStop) actor->m_isMotionFreezed = 1;
        render();
        const bool rendered = routed && correct && canPick() && actor->m_billboardTexture;
        if (pcBladeStop) {
            report("blade-stop-pc-pose", rendered
                && actor->m_cachedBillboardBodyAction == 96 + actor->Get8Dir(actor->m_roty)
                && actor->m_cachedBillboardHeadMotion == 4);
        } else {
            report("blade-stop-render", rendered);
        }
        mode.OnExit();
        return;
    }
    RECT bounds{};
    const auto run = [&] {
        render();
        const CActRes* poringAct = actor->m_cachedNonPcActRes;
        if (!report("initial-sprite", canPick() && actor->m_billboardTexture && poringAct)) return false;
        if (!report("sprite-cache-cleared", change(1023) && !actor->m_billboardTexture
            && !world.FindBillboardFrameEntryByGid(gid))) return false;
        render();
        if (!report("replacement-sprite", canPick() && actor->m_billboardTexture
            && actor->m_cachedNonPcActRes && actor->m_cachedNonPcActRes != poringAct)) return false;
        if (!change(32767)) return false;
        render();
        if (!report("missing-sprite", !canPick() && !actor->m_billboardTexture)) return false;
        if (!change(111) || !change(111)) return false;
        render();
        if (!report("hidden-hotspot", canPick() && !actor->m_billboardTexture
            && actor->m_xSize == 12 && actor->m_ySize == 8)) return false;
        if (!change(1285)) return false;
        addActor(peerGid, 1285, 80.0f);
        render();
        if (!report("first-gr2", canPick() && GetGr2MonsterBounds(gid, &bounds)
            && GetGr2MonsterBounds(peerGid, &bounds))) return false;
        if (!report("same-gr2", change(1285) && GetGr2MonsterBounds(gid, &bounds))) return false;
        if (!report("old-gr2-cleared", change(1286) && !GetGr2MonsterBounds(gid, &bounds)
            && !canPick() && GetGr2MonsterBounds(peerGid, &bounds))) return false;
        render();
        if (!report("replacement-gr2", canPick() && GetGr2MonsterBounds(gid, &bounds)
            && GetGr2MonsterBounds(peerGid, &bounds))) return false;
        if (!change(1324)) return false;
        render();
        if (!report("missing-gr2", !canPick() && !GetGr2MonsterBounds(gid, &bounds)
            && GetGr2MonsterBounds(peerGid, &bounds))) return false;
        if (!change(1286)) return false;
        render();
        if (!GetGr2MonsterBounds(gid, &bounds)) return false;
        if (!report("gr2-to-sprite-cleared", change(1002) && !GetGr2MonsterBounds(gid, &bounds))) return false;
        render();
        if (!report("restored-sprite", canPick() && actor->m_billboardTexture
            && actor->m_cachedNonPcActRes == poringAct)) return false;
        if (!change(1286)) return false;
        render();
        if (!GetGr2MonsterBounds(gid, &bounds)) return false;
        return report("despawn", dispatch(std::array<u8, 7>{0x80, 0,
            static_cast<u8>(gid), static_cast<u8>(gid >> 8),
            static_cast<u8>(gid >> 16), static_cast<u8>(gid >> 24), 0})
            && !world.GetGameActorByAID(gid) && !canPick() && GetGr2MonsterBounds(peerGid, &bounds));
    };
    const bool passed = run();
    mode.OnExit();
    report("map-exit", !GetGr2MonsterBounds(gid, &bounds) && !GetGr2MonsterBounds(peerGid, &bounds)
        && world.m_actorList.empty() && mode.m_deferredActorDeletes.empty());
    report("sequence", passed);
}

// Opt-in native render fixture. Uses installed assets and the selected graphics
// backend, without entering a game mode, logging in, or saving settings.
void RunHealRenderPreview()
{
    if (std::getenv("RO_HEAL_PREVIEW_SKILL_METADATA")) {
        g_skillMgr.EnsureLoaded();
#if RO_ENABLE_QT6_UI
        QtSkillTree::CheckArchiveTrees();
        if (std::getenv("RO_CHECK_SKILL_MEDIA")) modern_skill::checkMedia();
        if (std::getenv("RO_CHECK_JOB_STATUS_ICONS")) qtui::CheckJobStatusIcons();
#endif
        for (int id : {73, 2001, 2022, 2499, 2515, 2517, 2518, 5288, 5294}) {
            const auto* skill = g_skillMgr.GetSkillMetadata(id);
            DbgAlways("[SkillPreview] id=%d name='%s' lines=%zu\n", id,
                skill ? skill->displayName.c_str() : "", skill ? skill->descriptionLines.size() : size_t{0});
        }
    }
    if (std::getenv("RO_HEAL_PREVIEW_STATUS_IDS")) {
        RunStatusIdPreview();
        return;
    }
    if (const char* scene = std::getenv("RO_NPC_CLASS_CHANGE_PREVIEW")) {
        RunNpcClassChangeRenderPreview(scene);
        return;
    }
    if (const char* scene = std::getenv("RO_SIEGE_EMBLEM_PREVIEW")) {
        RunSiegeEmblemRenderPreview(scene);
        return;
    }
    if (const char* scene = std::getenv("RO_MAP_CELL_PREVIEW")) {
        RunMapCellRenderPreview(scene);
        return;
    }
    if (std::getenv("RO_HEAL_PREVIEW_CORPSE")) { RunCorpseRenderPreview();return; }
    if (std::getenv("RO_HEAL_PREVIEW_MONSTER")) WaitForGr2Monsters();
    const char* previewMap=std::getenv("RO_HEAL_PREVIEW_MAP");
    const bool room=std::getenv("RO_HEAL_PREVIEW_ROOM")!=nullptr || previewMap;
    const bool avatar=std::getenv("RO_HEAL_PREVIEW_PLAYER")!=nullptr;
    CPlayer player;player.m_gid=1;player.m_pos=room?vector3d{-232.5f,-10,-12.5f}:vector3d{};g_world.m_player=&player;
    if (const char* pos=std::getenv("RO_HEAL_PREVIEW_POS")) std::sscanf(pos,"%f,%f,%f",&player.m_pos.x,&player.m_pos.y,&player.m_pos.z);
    if (std::getenv("RO_HEAL_PREVIEW_CONFUSION")) player.m_healthState |= 0x08;
    if (std::getenv("RO_HEAL_PREVIEW_HALLUCINATION")) g_session.SetActiveStatusIcon(34,true,0);
    if (std::getenv("RO_HEAL_PREVIEW_BLIND")) player.m_healthState |= 0x10;
    player.m_job=8;player.m_head=1;player.m_sex=1;player.m_isPc=1;player.m_isVisible=1;
    {
        const int effect=std::getenv("RO_HEAL_PREVIEW_CAST")?58:312;
        float cameraDepth = 500, separation = 0, pitch = 45;
        const char* test = std::getenv("RO_ACTOR_OCCLUSION_TEST");
        const bool occlusion = test && std::sscanf(test, "%f,%f,%f", &cameraDepth, &separation, &pitch) >= 2
            && cameraDepth > 80 && cameraDepth + separation > 80;
        std::unique_ptr<CRagEffect> heal;
        if (!occlusion && !std::getenv("RO_HEAL_PREVIEW_SKILL_EFFECT")) {
            heal = std::make_unique<CRagEffect>();
            heal->Init(&player,effect,{});
        }
        const int refresh=std::getenv("RO_HEAL_PREVIEW_REFRESH")?std::clamp(std::atoi(std::getenv("RO_HEAL_PREVIEW_REFRESH")),1,16):1;
        for(int frame=0;frame<(refresh>1?60*refresh:30);++frame) {
            g_isSkipFrame=(frame%refresh)==0?1:0;
            if(heal&&!heal->OnProcess())heal.reset();
            g_world.UpdateGameObjects();
        }
        DbgLog("[HealPreview] refresh=%d parentAlive=%d parentState=%d\n",refresh,heal?1:0,heal?heal->GetStateCount():-1);
        matrix view{};
        const float radians = (occlusion ? pitch : 45.0f) * 0.017453292f;
        const float c = std::cos(radians), s = std::sin(radians);
        view.m[0][0]=1;view.m[1][1]=c;view.m[2][1]=-s;
        view.m[1][2]=s;view.m[2][2]=c;view.m[3][3]=1;
        view.m[3][0]=-player.m_pos.x;
        view.m[3][1]=-player.m_pos.y*c+player.m_pos.z*s;
        view.m[3][2]=(occlusion ? cameraDepth : 500)-player.m_pos.y*s-player.m_pos.z*c;
        g_renderer.m_nClearColor=0xFF202020;
        // Exercise map loading outside the frame, as on a live map transition.
        const bool streaming = room && occlusion && separation == 0 &&
            std::getenv("RO_HEAL_PREVIEW_STREAM_MAP");
        if (!streaming) { g_renderer.ClearBackground(); g_renderer.Clear(0); }
        CTexture occluder;
        if (occlusion && separation != 0) {
            unsigned pixel = 0xFF365472u;
            occluder.Create(1,1,PF_A8R8G8B8,false);
            occluder.Update(0,0,1,1,&pixel,true,4);
            if (auto* face = g_renderer.BorrowNullRP()) {
                const float distance = cameraDepth + separation;
                const bool wall = std::getenv("RO_ACTOR_OCCLUSION_WALL") != nullptr;
                const char* objectEdge = std::getenv("RO_ACTOR_OCCLUSION_OBJECT_EDGE");
                // A drape leans toward the camera, crossing the upright sprite
                // near the face while leaving the base behind the actor.
                const bool drape = std::getenv("RO_ACTOR_OCCLUSION_DRAPE") != nullptr;
                const float surfaceSlope = drape ? s / c + 0.4f : (wall ? s / c : 0.0f);
                face->primType = D3DPT_TRIANGLESTRIP;
                face->verts = face->m_verts;
                face->numVerts = 4;
                face->indices = nullptr;
                face->numIndices = 0;
                face->tex = &occluder;
                face->mtPreset = 0;
                face->cullMode = D3DCULL_NONE;
                face->srcAlphaMode = D3DBLEND_SRCALPHA;
                face->destAlphaMode = D3DBLEND_INVSRCALPHA;
                face->alphaSortKey = 0;
                for (int i = 0; i < 4; ++i) {
                    const float x = (i % 2) * (objectEdge ? static_cast<float>(std::atof(objectEdge)) : 2.0f * g_renderer.m_xoffset);
                    const float y = (i / 2) * 2.0f * g_renderer.m_yoffset;
                    // An upright wall satisfies viewZ - tan(pitch) * viewY = distance.
                    const float rayY = (y - g_renderer.m_yoffset) / g_renderer.m_vpc;
                    const float oow = (1.0f - rayY * surfaceSlope) / distance;
                    const float z = (1500.0f / 1490.0f) * (1.0f - 10.0f * oow);
                    face->m_verts[i] = {x,y,z,oow,0xFFFFFFFFu,0,0,0};
                }
                const size_t firstFace = g_renderer.m_mapFaces.size();
                g_renderer.AddMapFace(face,0);
                if (objectEdge) g_renderer.EndMapObject(firstFace);
            }
        }
        if(room) {
            const std::string mapPath=previewMap ? std::string("data\\")+previewMap+".rsw" : "data\\new_zone01.rsw";
            if(auto* world=g_resMgr.GetAs<C3dWorldRes>(mapPath.c_str())) {
                DbgLog("[MapPreview] %s waterLevel=%.3f waterType=%d wave=%.3f\n",mapPath.c_str(),world->m_waterLevel,world->m_waterType,world->m_waveHeight);
                g_world.BuildBackgroundObjects(*world,world->m_lightDir,world->m_diffuseCol,world->m_ambientCol);
                if (streaming) { g_renderer.ClearBackground(); g_renderer.Clear(0); }
                if (std::getenv("RO_HEAL_PREVIEW_GROUND")) {
                    const std::string ground="data\\"+world->m_gndFile;
                    if(auto* gnd=g_resMgr.GetAs<CGndRes>(ground.c_str())) {
                        // Exercise the same scene twice to validate cached lighting after
                        // the original ground and its GPU resources have been released.
                        const int passes = std::getenv("RO_HEAL_PREVIEW_REPEAT_GROUND") ? 2 : 1;
                        for (int pass = 0; pass < passes; ++pass) {
                            g_world.BuildGroundFromGnd(*gnd,world->m_lightDir,world->m_diffuseCol,world->m_ambientCol,
                                world->m_waterLevel,world->m_waterType,world->m_waterAnimSpeed,world->m_wavePitch,world->m_waveSpeed,world->m_waveHeight);
                        }
                        if(std::getenv("RO_HEAL_PREVIEW_NIGHT")) {
                            // Replay rAthena's timed status and short removal with
                            // distinct account and character IDs, as in a real login.
                            CGameMode mode;
                            mode.m_world = &g_world;
                            CGameModePacketRouter router;
                            RegisterDefaultGameModePacketHandlers(router);
                            g_session.m_aid = player.m_gid;
                            g_session.m_gid = 2;
                            const auto sendStatus = [&](u8 aid, bool enable, u8 status = 160) {
                                return SendPreviewStatus(router, mode, aid, enable, status);
                            };
                            if (!sendStatus(2,true) || g_world.m_isNightMode
                                || !sendStatus(1,true) || !g_world.m_isNightMode
                                || !sendStatus(3,false) || !g_world.m_isNightMode
                                || !sendStatus(1,true,68) || !sendStatus(1,false,68)
                                || !sendStatus(1,true,149) || !sendStatus(1,false,149)
                                || !g_world.m_isNightMode) return;
                            for(int tick=0;tick<120;++tick)g_world.UpdateNightLighting();
                            if(std::getenv("RO_HEAL_PREVIEW_DAY_AFTER_NIGHT")) {
                                if (!sendStatus(1,false) || g_world.m_isNightMode) return;
                                for(int tick=0;tick<120;++tick)g_world.UpdateNightLighting();
                            }
                        }
                        ro::scene::referenceCapture = std::getenv("RO_HEAL_PREVIEW_REFERENCE_OUT") != nullptr;
                        g_world.m_ground->FlushGround(view);
                        DbgLog("[MapPreview] liquid texture loaded=%d set=%d dimensions=%ux%u\n",
                            g_world.m_ground->m_waterTex?1:0,g_world.m_ground->m_waterSet,
                            g_world.m_ground->m_waterTex?g_world.m_ground->m_waterTex->m_w:0,
                            g_world.m_ground->m_waterTex?g_world.m_ground->m_waterTex->m_h:0);
                    }
                }
                const bool translucent = std::getenv("RO_HEAL_PREVIEW_TRANSLUCENT") != nullptr;
                const auto queueScenery = [&](const matrix& camera) {
                    g_world.RenderBackgroundObjects(camera);
                    if (!translucent) return;
                    for (auto& part : g_renderer.m_mapFaces) {
                        part.flags = 1;
                        for (int i = 0; i < part.face->numVerts; ++i) {
                            auto& color = part.face->verts[i].color;
                            color = (color & 0xffffffu) | 0x99000000u;
                        }
                    }
                };
                queueScenery(view);
                if (const char* enabled = std::getenv("RO_HEAL_PREVIEW_EMITTERS")) {
                    const bool previous = g_session.m_isEffectOn;
                    g_session.m_isEffectOn = std::atoi(enabled) != 0;
                    g_world.BuildFixedEffects(*world);
                    const auto before = g_renderer.m_rpAlphaOPList.size();
                    g_world.RenderGameObjects(view);
                    DbgLog("[MapPreview] effects=%d depth-tested AlphaOP quads=%zu\n",
                        int(g_session.m_isEffectOn), g_renderer.m_rpAlphaOPList.size() - before);
                    g_session.m_isEffectOn = previous;
                }
                if (std::getenv("RO_HEAL_PREVIEW_REFERENCE_OUT") && g_world.m_ground) {
                    // Render both paths with identical texture handles, camera,
                    // water phase and model poses, avoiding cross-run sort ties.
                    g_renderer.DrawScene();
                    GetRenderDevice().Present(false);
                    ro::scene::referenceCapture = false;
                    // Populate the repeated-transform face cache, then compare
                    // its hot path with the original uncached reference frame.
                    queueScenery(view);
                    g_renderer.DiscardRenderList();
                    g_world.m_ground->m_lastWaterAnimTick = 0;
                    for (auto& zone : g_world.m_ground->waterZones) zone.m_lastWaterAnimTick = 0;
                    g_renderer.ClearBackground();
                    g_renderer.Clear(0);
                    g_world.m_ground->FlushGround(view);
                    queueScenery(view);
                }
                // Fixed sequence for comparing CPU submission and GPU time without
                // readback, login, network traffic or a frame limiter.
                if (std::getenv("RO_HEAL_PREVIEW_BENCH") && g_world.m_ground) {
                    EnableDebugLogFlags(DebugLogPerformance);
                    using Clock = std::chrono::steady_clock;
                    auto start = Clock::now();
                    for (int frame = 0; frame < 360; ++frame) {
                        g_renderer.DrawScene();
                        GetRenderDevice().Present(false);
                        if ((frame + 1) % 120 == 0) {
                            DbgAlways("[SceneBench] frames=%d avg=%.3fms\n",frame+1,
                                std::chrono::duration<double,std::milli>(Clock::now()-start).count()/120);
                            start = Clock::now();
                        }
                        auto camera = view;
                        camera.m[3][0] += float(frame % 120) * 0.25f;
                        PrepareGroundProjection(*g_world.m_ground, camera);
                        g_world.PrepareBackgroundObjects(camera);
                        g_renderer.ClearBackground();
                        g_renderer.Clear(0);
                        g_world.m_ground->FlushGround(camera);
                        queueScenery(camera);
                    }
                }
            }
        }
        if(const char* weatherId=std::getenv("RO_HEAL_PREVIEW_WEATHER")) {
            CRagEffect weather;weather.Init(&player,std::atoi(weatherId),{});
            weather.OnProcess();
            const char* age=std::getenv("RO_HEAL_PREVIEW_WEATHER_FRAMES");
            const int frames=age?std::clamp(std::atoi(age),0,5000):200;
            int clouds=0,maxAlpha=0;
            for(CGameObject* object:g_world.m_gameObjectList) {
                auto* cloud=dynamic_cast<CEffectPrim*>(object);
                if(!cloud || cloud->m_type!=PP_CLOUD)continue;
                for(int frame=0;frame<frames;++frame)cloud->ProcessPrimitiveFrame();
                // This fixture has no gameplay view; match its fixed camera tilt.
                cloud->m_gi[0].alphaT=0;cloud->m_gi[1].alphaT=45;
                for(const auto& gi:cloud->m_gi)maxAlpha=(std::max)(maxAlpha,static_cast<int>(gi.alphaB));
                cloud->Render(&view);++clouds;
            }
            DbgLog("[WeatherPreview] effect=%s clouds=%d frames=%d maxAlpha=%d\n",weatherId,clouds,frames,maxAlpha);
        }
        if(avatar) {
            vector3d eye{player.m_pos.x,player.m_pos.y-500*s,player.m_pos.z-500*c};
            vector3d at=player.m_pos,up{0,1,0};g_renderer.SetLookAt(eye,at,up);
            CPc monster;
            if (const char* job=std::getenv("RO_HEAL_PREVIEW_MONSTER")) {
                monster.m_gid=17;monster.m_job=std::atoi(job);monster.m_isPc=0;monster.m_isVisible=1;
                if(const char* rotation=std::getenv("RO_HEAL_PREVIEW_MONSTER_ROTATION"))monster.m_roty=std::atof(rotation);
                if(const char* zoom=std::getenv("RO_HEAL_PREVIEW_MONSTER_ZOOM"))monster.m_zoom=std::atof(zoom);
                monster.m_pos=player.m_pos;
                if (occlusion) {
                    // Isolate one actor from the network actor list at the test wall.
                    player.m_isVisible = 0;
                    // Reference and wall captures run in separate processes.
                    monster.m_isMotionFreezed = 1;
                    monster.m_curMotion = 0;
                    if (std::getenv("RO_ACTOR_OCCLUSION_REMOTE_PC")) {
                        monster.m_isPc = 1;
                        monster.m_head = player.m_head;
                        monster.m_sex = player.m_sex;
                        if (const char* equipment = std::getenv("RO_ACTOR_PREVIEW_EQUIPMENT")) {
                            int sex = 1, weapon = 0, dye = 0;
                            if (std::sscanf(equipment, "%d,%d,%d", &sex, &weapon, &dye) == 3) {
                                monster.m_sex = sex != 0;
                                monster.m_weapon = weapon;
                                monster.m_bodyPalette = dye;
                            }
                        }
                    }
                } else {
                    monster.m_pos.x += 25;
                }
                monster.m_stateId=std::getenv("RO_HEAL_PREVIEW_MONSTER_STATE")?std::atoi(std::getenv("RO_HEAL_PREVIEW_MONSTER_STATE")):0;
                if (monster.m_isPc && std::getenv("RO_ACTOR_PREVIEW_EQUIPMENT")) {
                    const int state = monster.m_stateId;
                    monster.m_stateId = 0;
                    monster.SetState(state);
                    if (const char* pose = std::getenv("RO_ACTOR_PREVIEW_POSE")) {
                        int action, frame;
                        if (std::sscanf(pose, "%d,%d", &action, &frame) == 2) {
                            monster.m_isForceState = 1;
                            monster.m_curAction = action;
                            monster.m_curMotion = frame;
                        }
                    }
                }
                monster.m_stateStartTick=timeGetTime()-(std::getenv("RO_HEAL_PREVIEW_MONSTER_AGE")?std::atoi(std::getenv("RO_HEAL_PREVIEW_MONSTER_AGE")):0);
                g_world.m_actorList.push_back(&monster);
                g_world.m_bgLightDir={0.5f,0.70710678f,0.5f};g_world.m_bgDiffuseCol={1,1,1};g_world.m_bgAmbientCol={0.5f,0.5f,0.5f};
                if(monster.m_job==722 && std::getenv("RO_HEAL_PREVIEW_FLAG_EMBLEM")) {
                    CGameMode packetMode;packetMode.m_world=&g_world;
                    packetMode.m_runtimeActors[17]=&monster;
                    CGameModePacketRouter router;RegisterDefaultGameModePacketHandlers(router);
                    // Legacy flag idle uses accessory/head words for ownership.
                    std::array<u8,55> spawn{};spawn[0]=0x78;spawn[2]=6;
                    auto put=[&](int at,u32 value,int bytes){for(int i=0;i<bytes;++i)spawn[at+i]=static_cast<u8>(value>>(8*i));};
                    put(3,17,4);put(7,150,2);put(15,722,2);put(21,0,2);put(25,1,2);put(27,7,2);spawn[46]=1;
                    spawn[47]=1;spawn[48]=0x40;spawn[49]=0x50;
                    const auto pos=monster.m_pos;const float rotation=monster.m_roty;
                    const bool dispatched=router.Dispatch(packetMode,{0x0078,55,spawn.data()});
                    const bool ownership=dispatched && monster.m_gdid==65543 && monster.m_emblemVersion==0;
                    std::array<u8,42> legacy{};legacy[0]=0x7c;legacy[2]=6;legacy[3]=17;legacy[7]=150;
                    legacy[21]=0xd2;legacy[22]=2;legacy[23]=4;legacy[25]=2;legacy[27]=8;legacy[36]=1;
                    legacy[37]=1;legacy[38]=0x40;legacy[39]=0x50;
                    const bool legacyOwnership=router.Dispatch(packetMode,{0x007c,42,legacy.data()}) && monster.m_gdid==131080 && monster.m_emblemVersion==4;
                    std::array<u8,12> clear{};clear[0]=0xb4;clear[1]=1;clear[2]=17;
                    const bool cleared=router.Dispatch(packetMode,{0x01b4,12,clear.data()}) && monster.m_gdid==0 && monster.m_emblemVersion==0;
                    router.Dispatch(packetMode,{0x0078,55,spawn.data()});
                    monster.m_pos=pos;monster.m_roty=rotation;
                    std::ifstream input(std::getenv("RO_HEAL_PREVIEW_FLAG_EMBLEM"),std::ios::binary);
                    const std::vector<unsigned char> bitmap((std::istreambuf_iterator<char>(input)),std::istreambuf_iterator<char>());
                    packetMode.m_guildEmblems[65543]={3,bitmap};
                    const u32 resolved=PrepareGuildEmblem(packetMode,65543,0);
                    auto* emblemTexture=Gr2GuildEmblemTexture(65543,3);
                    const bool cached=resolved==3 && emblemTexture!=nullptr;
                    DbgLog("[GuildFlagPreview] referencePadding=%d\n",emblemTexture && emblemTexture->m_w==32 && emblemTexture->m_h==32 && emblemTexture->m_surfaceUpdateWidth==32 && emblemTexture->m_surfaceUpdateHeight==32);
                    const bool missing=PrepareGuildEmblem(packetMode,65544,0)==0;
                    const bool newVersion=PrepareGuildEmblem(packetMode,65543,4)==0;
                    monster.m_emblemVersion=static_cast<int>(resolved);
                    const bool isolated=!Gr2GuildEmblemTexture(65544,3) && !Gr2GuildEmblemTexture(65543,4);
                    // Populate the hit cache before the first model has bounds.
                    CGameActor* ignored=nullptr;g_world.FindHoveredActorScreen(view,0,0,0,&ignored,nullptr,nullptr,false);
                    DbgLog("[GuildFlagPreview] ownership=%d texture=%d isolated=%d legacy=%d clear=%d unspecified=%d\n",ownership,cached,isolated,legacyOwnership,cleared,missing && newVersion && resolved==3);
                    packetMode.m_runtimeActors.clear();
                    packetMode.m_world=nullptr;
                }
            }
            const int monsterFrames=std::getenv("RO_HEAL_PREVIEW_MONSTER_FRAMES")
                ? std::clamp(std::atoi(std::getenv("RO_HEAL_PREVIEW_MONSTER_FRAMES")),1,240) : 1;
            for(int frame=0;frame<monsterFrames;++frame) {
                g_world.RenderActors(view,0);
                if(frame+1<monsterFrames) {
                    g_renderer.DrawScene();GetRenderDevice().Present(false);
                    g_renderer.ClearBackground();g_renderer.Clear(0);
                }
            }
            if (std::getenv("RO_HEAL_PREVIEW_MONSTER")) {
#if RO_PLATFORM_WINDOWS
                DbgLog("[MonsterPreview] proprietaryRuntimeLoaded=%d\n",
                    (GetModuleHandleA("granny2.dll") || GetModuleHandleA("granny2_x64.dll"))?1:0);
#endif
                RECT bounds{};const bool rendered=GetGr2MonsterBounds(monster.m_gid,&bounds);
                CGameActor* picked=nullptr;
                const bool pick=rendered && g_world.FindHoveredActorScreen(view,0,(bounds.left+bounds.right)/2,(bounds.top+bounds.bottom)/2,&picked,nullptr,nullptr,false);
                DbgLog("[MonsterPreview] job=%d rendered=%d pick=%d picked=%u bounds=%ld,%ld,%ld,%ld\n",monster.m_job,rendered?1:0,pick?1:0,picked?picked->m_gid:0,bounds.left,bounds.top,bounds.right,bounds.bottom);
                if(monster.m_job==111) {
                    int x=0,y=0,top=0;
                    const bool marker=g_world.GetActorScreenMarker(view,0,17,&x,&top,&y);
                    picked=nullptr;
                    const bool hiddenPick=marker && g_world.FindHoveredActorScreen(view,0,x,y-4,&picked,nullptr,nullptr,false);
                    DbgLog("[HiddenNpcPreview] pick=%d picked=%u sprite=%d\n",hiddenPick,picked?picked->m_gid:0,monster.m_billboardTexture?1:0);
                }
                monster.ProcessMotion();
                DbgLog("[MonsterPreview] motionFinished=%d\n",monster.m_isMotionFinished?1:0);
                g_world.m_actorList.remove(&monster);
            }
        } else for (CGameObject* object : g_world.m_gameObjectList) {
            auto* primitive=dynamic_cast<CEffectPrim*>(object);
            if (primitive && primitive->m_type==PP_HEAL) primitive->Render(&view);
        }
        if (std::getenv("RO_HEAL_PREVIEW_MONSTER")) {
            RECT bounds{};
            DbgLog("[MonsterPreview] instanceCleanup=%d\n",GetGr2MonsterBounds(17,&bounds)?0:1);
        }
        if (const char* status = std::getenv("RO_HEAL_PREVIEW_STATUS"))
            player.SendMsg(&player,std::atoi(status),0,0,0);
        if (const char* emotion = std::getenv("RO_HEAL_PREVIEW_EMOTION")) {
            auto* act = g_resMgr.GetAs<CActRes>("data\\sprite\\\xC0\xCC\xC6\xD1\xC6\xAE\\emotion.act");
            int supported=0;
            for (int id=0;id<=80;++id) if (act && act->GetMotionCount(EmotionAction(id))>0) ++supported;
            DbgLog("[StatusPreview] emotion actions available=%d/81\n",supported);
            if (std::getenv("RO_HEAL_PREVIEW_EMOTION_AUDIT")) {
                auto* sprite=g_resMgr.GetAs<CSprRes>("data\\sprite\\\xC0\xCC\xC6\xD1\xC6\xAE\\emotion.spr");
                for (int id=0;sprite && act && id<=80;++id) {
                    const int action=EmotionAction(id);
                    for (int frame=0;frame<act->GetMotionCount(action);++frame) {
                        const auto* motion=act->GetMotion(action,frame);
                        float bottom=-1e9f,top=1e9f;
                        for (const auto& clip : motion->sprClips) {
                            const auto* image=sprite->GetSprite(clip.clipType,clip.sprIndex);
                            if (!image || clip.a==0) continue;
                            for (const auto& point : OverheadClipQuad(clip.x,clip.y,image->width*(image->isHalfW+1),
                                image->height*(image->isHalfH+1),clip.zoomX,clip.zoomY,clip.angle)) {
                                bottom=(std::max)(bottom,point.y);top=(std::min)(top,point.y);
                            }
                        }
                        DbgLog("[EmotionAudit] id=%d frame=%d top=%.3f bottom=%.3f clips=%d\n",id,frame,top,bottom,static_cast<int>(motion->sprClips.size()));
                    }
                }
            }
            player.SendMsg(&player,21,std::atoi(emotion),0,0);
        }
        std::unique_ptr<CItem> previewDrop;
        if (const char* drop = std::getenv("RO_HEAL_PREVIEW_DROP")) {
            int id = 0, ageMs = 0;
            if (std::sscanf(drop, "%d,%d", &id, &ageMs) == 2 && id > 0 && ageMs >= 0) {
                previewDrop = std::make_unique<CItem>();
                previewDrop->m_itemId = id;
                previewDrop->m_identified = 1;
                previewDrop->m_resourceName = g_ttemmgr.GetResourceName(id, true);
                previewDrop->m_pos = player.m_pos;
                previewDrop->m_pos.x += 20.0f;
                previewDrop->m_stateStartTick = timeGetTime() - static_cast<u32>(ageMs);
                previewDrop->OnProcess();
                previewDrop->Render(&view);
            }
        }
        const char* criticalDamage = std::getenv("RO_HEAL_PREVIEW_CRITICAL_DAMAGE");
        const char* skillDamage = std::getenv("RO_HEAL_PREVIEW_SKILL_DAMAGE");
        if (skillDamage) {
            player.SendMsg(&player, 88, std::atoi(skillDamage), -1, 22);
            player.SendMsg(&player, 132, 0, 0, 0);
        }
        if (criticalDamage) {
            player.SendMsg(&player, 88, std::atoi(criticalDamage), -256, 16);
            player.SendMsg(&player, 92, 0, 0, 0);
        }
        const bool miss = std::getenv("RO_HEAL_PREVIEW_MISS") != nullptr;
        if (miss) player.SendMsg(&player, 89, 0, 0, 0);
        if (miss || criticalDamage || skillDamage || std::getenv("RO_HEAL_PREVIEW_EMOTION") || std::getenv("RO_HEAL_PREVIEW_STATUS")) {
            for (CGameObject* object : g_world.m_gameObjectList) {
                if (auto* message=dynamic_cast<CMsgEffect*>(object)) {
                    bool alive=true;
                    if (const char* age=std::getenv("RO_HEAL_PREVIEW_MESSAGE_AGE_MS")) {
                        message->m_stateStartTick=timeGetTime()-static_cast<unsigned int>(std::atoi(age));
                        alive=message->OnProcess()!=0;
                    }
                    const char* path=message->m_customActPath.empty()
                        ? "data\\sprite\\\xC0\xCC\xC6\xD1\xC6\xAE\\msg.act" : message->m_customActPath.c_str();
                    auto* act=g_resMgr.GetAs<CActRes>(path);
                    DbgLog("[StatusPreview] type=%d action=%d motion=%d delay=%.3f frames=%d alive=%d\n",
                        message->m_msgEffectType,message->m_spriteActionIndex,message->m_spriteMotionIndex,
                        act?act->GetDelay(message->m_spriteActionIndex):0,
                        act?act->GetMotionCount(message->m_spriteActionIndex):0,alive?1:0);
                    if (alive) message->Render(&view);
                }
            }
            QueueQueuedMsgEffectsQuads();
        }
        CTexture overlayTexture;
        CTexture lightingBase,lightingShadow,lightingColor;
        if(std::getenv("RO_HEAL_PREVIEW_LIGHTMAP_TEST")) {
            unsigned base=0xFF808080u,shadow=0x80000000u,color=0x80002080u;
            lightingBase.Create(1,1,PF_A8R8G8B8,false);lightingBase.Update(0,0,1,1,&base,true,4);
            lightingShadow.Create(1,1,PF_A8R8G8B8,false);lightingShadow.Update(0,0,1,1,&shadow,true,4);
            lightingColor.Create(1,1,PF_A8R8G8B8,false);lightingColor.Update(0,0,1,1,&color,true,4);
            for(int i=0;i<2;++i)if(auto* face=g_renderer.BorrowLmQuadRP()) {
                face->lmverts=face->m_lmverts;face->numVerts=4;face->numIndices=0;face->indices=nullptr;
                face->primType=D3DPT_TRIANGLESTRIP;face->tex=&lightingBase;face->tex2=i?&lightingColor:&lightingShadow;
                const float x=16+i*80.0f;
                for(int k=0;k<4;++k) {
                    face->m_lmverts[k].vert={x+(k/2)*64.0f,16+(k%2)*64.0f,0,1,0xFFFFFFFFu,0,0,0};
                    face->m_lmverts[k].tu2=0;face->m_lmverts[k].tv2=0;
                }
                g_renderer.AddLmRP(reinterpret_cast<RPLmFace*>(face),0x800);
            }
        }
        CTexture chatTexture;
        if (std::getenv("RO_HEAL_PREVIEW_CHAT")) {
            for(auto* window:g_windowMgr.m_children)window->SetShow(0);
            // Optional workload for the offline Qt overlay benchmark. Commerce
            // publishes the bag and cart even when only chat is open.
            if (const char* setting = std::getenv("RO_HEAL_PREVIEW_CHAT_ITEMS")) {
                const int count = std::clamp(std::atoi(setting), 0, 100);
                for (int i = 0; i < count; ++i) {
                    ITEM_INFO item{};
                    item.m_itemIndex = 2 + i;
                    item.SetItemId(501 + i);
                    item.m_itemType = 0;
                    item.m_num = i + 1;
                    item.m_isIdentified = 1;
                    g_session.SetInventoryItem(item);
                    ro::commerce::state.cartItems[item.m_itemIndex] = item;
                }
            }
            g_windowMgr.EnsureChatWindowVisible();
            auto* chat=g_windowMgr.m_chatWnd;
            chat->Move(12,170);chat->Resize(620,300);
            chat->AddChatLine(u8"Swedish: åäö ÅÄÖ",0x00E8DFCF,0,GetTickCount());
            chat->AddChatLine(u8"Cyrillic: Привет мир",0x008FD3EF,0,GetTickCount());
            chat->AddChatLine(u8"Japanese: ひらがな カタカナ 日本語 漢字",0x00AEDB9D,0,GetTickCount());
            chat->SetQtInputText(2,u8"åäö Привет 日本語 ");chat->FocusQtInput(2);
            CGameMode mode;mode.m_world=&g_world;
            const int width=g_renderer.m_width,height=g_renderer.m_height;
            bool rendered=chatTexture.Create(width,height,PF_A8R8G8B8,false);
            if(rendered)rendered=RenderQtUiGameplayOverlayTexture(mode,&chatTexture,width,height);
            ProcessQtUiRuntimeEvents();
            SendMessageW(g_hMainWnd,WM_CHAR,0x00F6,0);
            const bool dirty=QtUiRuntimeNeedsRender();
            if(rendered)rendered=RenderQtUiGameplayOverlayTexture(mode,&chatTexture,width,height,true);
            ProcessQtUiRuntimeEvents();
            if(rendered)rendered=RenderQtUiGameplayOverlayTexture(mode,&chatTexture,width,height,true);
            // Optional offline benchmark. Compare the same live scene with
            // forced repaints and retained targets without changing normal play.
            if (const auto* setting = std::getenv("RO_HEAL_PREVIEW_CHAT_BENCH")) {
                const bool retain = std::atoi(setting) != 0;
                const char* scene = std::getenv("RO_HEAL_PREVIEW_CHAT_WINDOW");
                if (scene)
                    OpenOverlayBenchmarkWindow(scene);
                // Let the 160 ms chat opacity animation settle before sampling.
                for (int i = 0; rendered && i < 24; ++i) {
                    std::this_thread::sleep_for(std::chrono::milliseconds(10));
                    const auto start = std::chrono::steady_clock::now();
                    rendered = RenderQtUiGameplayOverlayTexture(mode, &chatTexture, width, height, retain);
                    if (i == 0) DbgLog("[ChatPreview] firstOverlayMs=%.3f\n",
                        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
                }
#if RO_ENABLE_QT6_UI
                std::vector<POINT> hoverPoints;
                auto* skills = g_windowMgr.m_skillListWnd;
                if (skills && scene && std::string(scene) == "skills") {
                    g_windowMgr.DeleteWindow(skills);
                    rendered = rendered && RenderQtUiGameplayOverlayTexture(mode, &chatTexture, width, height, retain);
                    skills = static_cast<UISkillListWnd*>(g_windowMgr.MakeWindow(UIWindowMgr::WID_SKILLLISTWND));
                    if (!skills) return;
                    skills->Move(40, 35);
                    skills->SetShow(1);
                    const auto reopen = std::chrono::steady_clock::now();
                    rendered = rendered && RenderQtUiGameplayOverlayTexture(mode, &chatTexture, width, height, retain);
                    DbgLog("[ChatPreview] reopenOverlayMs=%.3f\n",
                        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - reopen).count());
                    const auto nodes = skills->GetTreeDataForQt().value("nodes").toList();
                    for (const auto& entry : nodes) {
                        const auto node = entry.toMap();
                        const int x = node.value("x").toInt() + 16;
                        const int y = node.value("y").toInt() + 16;
                        if (x >= 0 && x < skills->m_w - 16 && y >= 0 && y < skills->m_h - 142)
                            hoverPoints.push_back({skills->m_x + 8 + x, skills->m_y + 50 + y});
                    }
                    DbgLog("[ChatPreview] hoverPoints=%d\n", int(hoverPoints.size()));
                    // Exercise the same native message bridge as gameplay. Calling
                    // OnMouseHover alone bypasses Qt input routing completely.
                    if (!hoverPoints.empty()) {
                        constexpr int samples = 480;
                        const auto start = std::chrono::steady_clock::now();
                        for (int i = 0; i < samples; ++i) {
                            const auto point = hoverPoints[i % hoverPoints.size()];
                            HandleQtUiRuntimeWindowMessage(WM_MOUSEMOVE, 0, MAKELPARAM(point.x, point.y));
                        }
                        const auto elapsed = std::chrono::steady_clock::now() - start;
                        DbgLog("[ChatPreview] pointerRouteUs=%.3f samples=%d\n",
                            std::chrono::duration<double, std::micro>(elapsed).count() / samples, samples);
                    }
                }
#endif
                for (int i = 0; rendered && i < 333; ++i) {
                    ProcessQtUiRuntimeEvents();
#if RO_ENABLE_QT6_UI
                    if (!hoverPoints.empty()) {
                        const auto point = hoverPoints[(i / 3) % hoverPoints.size()];
                        skills->OnMouseHover(point.x + i % 3, point.y);
                    }
#endif
                    rendered = RenderQtUiGameplayOverlayTexture(mode, &chatTexture, width, height, retain);
                }
            }
            const bool typed=chat->GetInputText()==u8"åäö Привет 日本語 ö";
#if RO_PLATFORM_WINDOWS
            const int previewUnicode = IsWindowUnicode(g_hMainWnd) ? 1 : 0;
#else
            const int previewUnicode = 1;
#endif
            DbgLog("[ChatPreview] nativeUnicode=%d rendered=%d typed=%d sceneDirty=%d settledDirty=%d\n",previewUnicode,rendered?1:0,typed?1:0,dirty?1:0,QtUiRuntimeNeedsRender()?1:0);
            if(rendered)if(RPFace* face=g_renderer.BorrowNullRP()) {
                face->primType=D3DPT_TRIANGLESTRIP;face->verts=face->m_verts;face->numVerts=4;face->indices=nullptr;face->numIndices=0;
                face->tex=&chatTexture;face->mtPreset=0;face->cullMode=D3DCULL_NONE;
                face->srcAlphaMode=D3DBLEND_SRCALPHA;face->destAlphaMode=D3DBLEND_INVSRCALPHA;face->alphaSortKey=3;
                face->m_verts[0]={0,0,0,1,0xFFFFFFFFu,0,0,0};
                face->m_verts[1]={static_cast<float>(width),0,0,1,0xFFFFFFFFu,0,1,0};
                face->m_verts[2]={0,static_cast<float>(height),0,1,0xFFFFFFFFu,0,0,1};
                face->m_verts[3]={static_cast<float>(width),static_cast<float>(height),0,1,0xFFFFFFFFu,0,1,1};
                g_renderer.AddRP(face,1|8);
            }
        }
#if RO_ENABLE_QT6_UI
        if(std::getenv("RO_HEAL_PREVIEW_SELF_HOVER")) {
            for(auto* window:g_windowMgr.m_children)window->SetShow(0);
            CGameMode mode;mode.m_world=&g_world;
            CView camera;camera.SetWorld(&g_world);camera.SetInitialCamera(0,-45,500);camera.OnCalcViewInfo();mode.m_view=&camera;
            g_session.m_gid=player.m_gid;g_session.m_partyName="Test Party";
            std::strcpy(g_session.m_playerName,"Test Player");
            // Exercise real packet framing, decompression, version cache and Qt
            // decoding with a 24x24 emblem containing transparent magenta corners.
            CGameModePacketRouter router;RegisterDefaultGameModePacketHandlers(router);
            std::array<u8,43> belong{};belong[0]=0x6c;belong[1]=1;belong[2]=7;belong[6]=1;
            std::memcpy(belong.data()+19,"Test Guild",10);
            std::array<u8,102> nameReply{};
            const u16 nameOpcode=ro::net::GetActiveMapReceiveProfile().actorNameAckFull;
            nameReply[0]=static_cast<u8>(nameOpcode);nameReply[1]=static_cast<u8>(nameOpcode>>8);nameReply[2]=static_cast<u8>(player.m_gid);
            std::memcpy(nameReply.data()+6,"Test Player",11);std::memcpy(nameReply.data()+30,"Test Party",10);
            std::memcpy(nameReply.data()+54,"Test Guild",10);std::memcpy(nameReply.data()+78,"Guild Master",12);
            // Exercise both login packet orders before opening any guild UI.
            if (!std::getenv("RO_HEAL_PREVIEW_NAME_FIRST"))
                router.Dispatch(mode,{0x016c,43,belong.data()});
            router.Dispatch(mode,{nameOpcode,102,nameReply.data()});
            if (std::getenv("RO_HEAL_PREVIEW_NAME_FIRST"))
                router.Dispatch(mode,{0x016c,43,belong.data()});
            QImage icon(24,24,QImage::Format_RGB32);icon.fill(QColor(255,0,255));
            for(int y=3;y<21;++y)for(int x=3;x<21;++x)icon.setPixel(x,y,qRgb(30,190,220));
            QByteArray bmp;QBuffer buffer(&bmp);buffer.open(QIODevice::WriteOnly);icon.save(&buffer,"BMP");
            const QByteArray compressed=qCompress(bmp).mid(4);
            std::vector<u8> packet(12+compressed.size());packet[0]=0x52;packet[1]=1;
            packet[2]=static_cast<u8>(packet.size());packet[3]=static_cast<u8>(packet.size()>>8);packet[4]=7;packet[8]=1;
            std::memcpy(packet.data()+12,compressed.data(),compressed.size());
            PacketView decoded{};int consumed=0;
            const bool framed=TryReadPacket(packet.data(),static_cast<int>(packet.size()),decoded,consumed);
            mode.m_pendingEmblemGuild=7;mode.m_pendingEmblemVersion=0;
            mode.m_pendingEmblemData.assign(packet.begin()+12,packet.end());
            const bool handled=framed && router.Dispatch(mode,decoded);
            const bool uploadConfirmed=mode.m_pendingEmblemGuild==0 && mode.m_pendingEmblemData.empty();
            // Corrupt compressed data must not replace the valid cached emblem.
            mode.m_pendingEmblemGuild=7;mode.m_pendingEmblemData.assign(packet.begin()+12,packet.end());
            auto corrupt=packet;corrupt[12]^=0xff;router.Dispatch(mode,{0x0152,static_cast<u16>(corrupt.size()),corrupt.data()});
            const bool corruptIgnored=mode.m_guildEmblems.count(7) && mode.m_guildEmblems.at(7).bitmap.size()==static_cast<size_t>(bmp.size());
            DbgLog("[GuildEmblemPreview] confirmed=%d corruptUnconfirmed=%d\n",uploadConfirmed,mode.m_pendingEmblemGuild==7);
            mode.m_pendingEmblemGuild=0;mode.m_pendingEmblemData.clear();
            // Map changes discard name entries and recreate the self actor.
            // Membership and rank must remain usable before fresh replies arrive.
            mode.m_actorNameListByGID.clear();mode.m_actorNameList.clear();
            player.m_gdid=0;player.m_emblemVersion=0;
            const bool persisted=g_session.m_localGuild.guildId==7 && g_session.m_localGuild.emblemVersion==1
                && g_session.m_localGuild.name=="Test Guild" && g_session.m_localGuild.title=="Guild Master";
            if(const char* tab=std::getenv("RO_HEAL_PREVIEW_GUILD_WINDOW")) {
                auto make=[](u16 op,int size){std::vector<u8> p(size);p[0]=static_cast<u8>(op);p[1]=static_cast<u8>(op>>8);p[2]=static_cast<u8>(size);p[3]=static_cast<u8>(size>>8);return p;};
                auto put=[](std::vector<u8>& p,int at,u32 value){for(int i=0;i<4;++i)p[at+i]=static_cast<u8>(value>>(8*i));};
                auto text=[](std::vector<u8>& p,int at,const char* str){std::memcpy(p.data()+at,str,std::strlen(str));};
                bool allFramed=true;
                auto deliver=[&](const std::vector<u8>& p){PacketView view{};int consumed=0;const bool framed=TryReadPacket(p.data(),static_cast<int>(p.size()),view,consumed)&&consumed==static_cast<int>(p.size());allFramed &= framed;if(framed)router.Dispatch(mode,view);};
                g_session.m_localGuild.isMaster=true;
                auto menu=make(0x14e,6);put(menu,2,std::strcmp(tab,"member")==0?0x57:0xd7);deliver(menu);
                auto basic=make(0x1b6,114);put(basic,2,7);put(basic,6,12);put(basic,10,3);put(basic,14,36);put(basic,18,88);put(basic,22,120000);put(basic,26,250000);put(basic,42,1);
                text(basic,46,"Test Guild");text(basic,70,"Test Player");text(basic,94,"No castles");deliver(basic);
                auto names=make(0x166,4+28*ro::guild::kMaxPositions);auto positions=make(0x160,4+16*ro::guild::kMaxPositions);
                for(u32 i=0;i<ro::guild::kMaxPositions;++i){put(names,4+i*28,i);put(positions,4+i*16,i);put(positions,12+i*16,i);}
                const char* titles[]={"Guild Master","Officer","Member"};
                for(int i=0;i<3;++i){text(names,8+i*28,titles[i]);put(positions,8+i*16,i<2?17:0);put(positions,16+i*16,5);}
                deliver(names);deliver(positions);
                auto members=make(0x154,4+104*4);const char* players[]={"Test Player","Kafra Enthusiast","Rune Knight","Merchant"};
                for(int i=0;i<4;++i){int at=4+i*104;put(members,at,100+i);put(members,at+4,i?200+i:player.m_gid);members[at+14]=8;members[at+16]=90+i;put(members,at+18,15000+i*3000);put(members,at+22,i!=3);put(members,at+26,i?2:0);text(members,at+80,players[i]);}deliver(members);
                auto notice=make(0x16f,182);text(notice,2,"Welcome to Test Guild");text(notice,62,"Meet in Prontera before tonight's hunt. Bring potions, and help our newer members!");deliver(notice);
                auto relations=make(0x14c,36);put(relations,8,22);text(relations,12,"Midgard Explorers");deliver(relations);
                auto bans=make(0x163,92);text(bans,4,"Former Member");text(bans,52,"Inactive");deliver(bans);
                auto skills=make(0x162,6+37*3);skills[4]=2;
                for(int i=0;i<3;++i){int at=6+37*i;const int id=10000+i;skills[at]=static_cast<u8>(id);skills[at+1]=static_cast<u8>(id>>8);skills[at+6]=1;skills[at+36]=1;}deliver(skills);
                if(std::strcmp(tab,"member")==0)g_session.m_localGuild.isMaster=false;
                if(std::strcmp(tab,"none")==0){g_session.m_localGuild={};g_session.m_guildWindow={};g_session.ClearGuildSkillItems();}
                const bool key=g_windowMgr.OnQtKeyDown('G',true,false,false);
                auto* guild=g_windowMgr.m_guildWnd;
                const bool opened=key && guild && guild->m_show;
                g_windowMgr.OnQtKeyDown('G',true,false,false);
                const bool closed=guild && !guild->m_show;
                g_windowMgr.OnQtKeyDown('G',true,false,false);
                if(guild)guild->tab=std::clamp(std::atoi(tab),0,5);
                DbgLog("[GuildWindowPreview] altOpen=%d altClose=%d loaded=%d members=%u positions=%u skills=%u tab=%s framed=%d\n",opened,closed,g_session.m_guildWindow.loaded,
                    static_cast<unsigned>(g_session.m_guildWindow.members.size()),static_cast<unsigned>(g_session.m_guildWindow.positions.size()),static_cast<unsigned>(g_session.GetGuildSkillItems().size()),tab,allFramed);
            }
            if(const char* commerce=std::getenv("RO_HEAL_PREVIEW_COMMERCE")) {
                using namespace ro::commerce;Reset();UpdateTradeContext(GetTickCount(),{{999,{"Other Player",1}}});g_session.ClearInventoryItems();
                ITEM_INFO potion;potion.SetItemId(501);potion.m_itemIndex=2;potion.m_itemType=0;potion.m_isIdentified=1;potion.m_num=8;g_session.SetInventoryItem(potion);
                ITEM_INFO armor;armor.SetItemId(2301);armor.m_itemIndex=3;armor.m_itemType=5;armor.m_isIdentified=1;armor.m_num=1;armor.m_location=16;g_session.SetInventoryItem(armor);
                auto* inventory=static_cast<UIItemWnd*>(g_windowMgr.MakeWindow(UIWindowMgr::WID_ITEMWND));inventory->Move(10,60);inventory->SetShow(1);
                inventory->SetCurrentTab(0);
                state.hasCart=true;state.cart.visible=true;state.cart.x=385;state.cart.y=60;
                potion.SetItemId(502);potion.m_num=20;state.cartCount=1;state.cartMaxWeight=80000;
                std::array<u8,26> cartPacket{};cartPacket[0]=0xe9;cartPacket[1]=2;cartPacket[2]=26;cartPacket[4]=2;cartPacket[6]=0xf6;cartPacket[7]=1;cartPacket[9]=1;cartPacket[10]=20;
                PacketView framed{};int consumed=0;
                const bool cartRoute=TryReadPacket(cartPacket.data(),int(cartPacket.size()),framed,consumed)&&router.Dispatch(mode,framed)&&state.cartItems.count(2);
                std::array<u8,30> cartEquip{};cartEquip[0]=0xd2;cartEquip[1]=2;cartEquip[2]=30;cartEquip[4]=3;cartEquip[6]=0xfd;cartEquip[7]=8;cartEquip[8]=5;cartEquip[9]=1;cartEquip[10]=16;
                const bool equipRoute=TryReadPacket(cartEquip.data(),int(cartEquip.size()),framed,consumed)&&router.Dispatch(mode,framed)&&state.cartItems.count(3);
                const u8 removed[]={0x25,1,3,0,1,0,0,0};router.Dispatch(mode,{0x125,8,removed});
                std::array<u8,34> friendRequest{};friendRequest[0]=7;friendRequest[1]=2;friendRequest[2]=77;friendRequest[6]=88;std::memcpy(friendRequest.data()+10,"Test Friend",11);
                router.Dispatch(mode,{0x207,34,friendRequest.data()});const bool friendRoute=state.promptKind=="friend";state.promptKind.clear();
                mode.CloseFriendInvitation();
                DbgLog("[CommercePreview] timedCartRoute=%d equipmentCartRoute=%d friendPromptRoute=%d\n",cartRoute,equipRoute,friendRoute);
                std::string type=commerce;
                if(type=="shopboard"){
                    // Reproduce a buffed blacksmith entering another client's
                    // screen. OPTION=cart; OPT3=Overthrust/Energy Coat/Aura Blade.
                    std::array<u8,60> spawn{};
                    const auto op=ro::net::GetActiveMapReceiveProfile().actorSpawnModernIdleFont;
                    spawn[0]=u8(op);spawn[1]=u8(op>>8);spawn[2]=0xe7;spawn[3]=3;
                    spawn[6]=150;spawn[13]=4;spawn[16]=10;spawn[18]=1;spawn[44]=0x46;spawn[49]=1;
                    spawn[50]=12;spawn[51]=0x83;spawn[52]=0x20;spawn[53]=spawn[54]=5;spawn[56]=90;
                    router.Dispatch(mode,{op,60,spawn.data()});
                    auto found=mode.m_runtimeActors.find(999);
                    const bool visible=found!=mode.m_runtimeActors.end()&&found->second->m_isVisible&&found->second->m_isVisibleBody&&found->second->m_effectState==0x400;
                    if(visible)found->second->m_pos={40,0,0};
                    std::vector<u8> stream(10+33+9);
                    stream[0]=0xeb;stream[1]=1;stream[2]=0xe7;stream[3]=3;stream[6]=156;stream[8]=179;
                    const auto act=ro::net::GetActiveMapReceiveProfile().actorActionNotifyExtended;
                    stream[10]=u8(act);stream[11]=u8(act>>8);stream[12]=0xe7;stream[13]=3;stream[38]=2;
                    stream[43]=0xf5;stream[44]=1;stream[45]=3;
                    stream[46]=0xe7;stream[47]=3;
                    PacketView pending{};int bytes=0;const bool partial=!TryReadPacket(stream.data(),9,pending,bytes);
                    int at=0,packets=0;
                    while(at<int(stream.size())&&TryReadPacket(stream.data()+at,int(stream.size())-at,pending,bytes)){router.Dispatch(mode,pending);at+=bytes;++packets;}
                    const bool guildMarker=mode.m_guildPosList.count(999)&&mode.m_guildPosList.at(999).x==156&&mode.m_guildPosList.at(999).y==179;
                    std::array<u8,10> removeMarker{};removeMarker[0]=0xeb;removeMarker[1]=1;removeMarker[2]=0xe7;removeMarker[3]=3;std::fill(removeMarker.begin()+6,removeMarker.end(),0xff);
                    router.Dispatch(mode,{0x1eb,10,removeMarker.data()});
                    bool guildFraming=true;
                    for(const auto& spec:std::vector<std::pair<u16,int>>{{0x14c,-1},{0x14e,6},{0x150,110},{0x152,-1},{0x154,-1},{0x156,-1},{0x15a,66},{0x15c,90},{0x15e,6},{0x15f,42},{0x160,-1},{0x162,-1},{0x163,-1},{0x166,-1},{0x167,3},{0x169,3},{0x16a,30},{0x16c,43},{0x16d,14},{0x16f,182},{0x171,30},{0x173,3},{0x174,-1},{0x176,106},{0x17f,-1},{0x181,3},{0x182,106},{0x184,10},{0x185,34},{0x1b4,12},{0x1b6,114},{0x1eb,10}}){
                        std::vector<u8> framed(spec.second<0?4:spec.second);framed[0]=u8(spec.first);framed[1]=u8(spec.first>>8);if(spec.second<0)framed[2]=4;
                        PacketView value{};int count=0;guildFraming &= TryReadPacket(framed.data(),int(framed.size()),value,count)&&count==int(framed.size());
                    }
                    std::array<u8,10> guildChat{};guildChat[0]=0x7f;guildChat[1]=1;guildChat[2]=10;std::memcpy(guildChat.data()+4,"Hello",6);router.Dispatch(mode,{0x17f,10,guildChat.data()});
                    DbgLog("[CommercePreview] guildMarker=%d guildMarkerRemoved=%d guildFraming=%d guildChat=%d\n",guildMarker,!mode.m_guildPosList.count(999),guildFraming,mode.m_lastChat=="Hello");
                    const bool seated=visible&&found->second->m_isSitting;
                    const bool unsolicitedTradeIgnored = !state.tradeActive && !state.trade.visible;
                    stream[38]=3;router.Dispatch(mode,{act,33,stream.data()+10});
                    DbgLog("[CommercePreview] guildPositionStream=%d packets=%d sit=%d stand=%d unsolicitedTradeIgnored=%d\n",partial&&at==int(stream.size()),packets,seated,visible&&!found->second->m_isSitting,unsolicitedTradeIgnored);
                    const u8 cancel[]={0xee,0};router.Dispatch(mode,{0xee,2,cancel});
                    std::array<u8,86> board{};board[0]=0x31;board[1]=1;board[2]=0xe7;board[3]=3;std::memcpy(board.data()+6,"Midgard's forge",16);
                    router.Dispatch(mode,{0x131,86,board.data()});
                    CHARACTER_INFO selected{};selected.speed=150;g_session.m_speed=112;g_session.SetSelectedCharacterAppearance(selected);
                    std::snprintf(g_session.m_curMap, sizeof(g_session.m_curMap), "prontera");
                    FRIEND_INFO member{};member.AID=999;member.characterName="Test Vendor";member.mapName="prontera.gat";
                    g_session.AddMemberToParty(member);mode.m_actorNameListByGID[999].name=member.characterName;
                    const u8 hp[]{6, 1, 0xe7, 3, 0, 0, 25, 0, 100, 0};
                    router.Dispatch(mode, {0x0106, sizeof(hp), hp});
                    bool cartDepth=false;
                    if(visible&&found->second->m_cartEffect){
                        auto* cart=found->second->m_cartEffect;cart->m_pos=cart->m_orgPos=found->second->m_pos;cart->m_followInitialized=1;cart->m_followRenderInitialized=0;
                        matrix view=camera.GetViewMatrix();const auto begin=g_renderer.m_rpAlphaList.size();
                        const bool drawn=RenderAttachedActorEffectPass(*cart,&view,0.001f,-10000,true,12345);
                        cartDepth=drawn&&g_renderer.m_rpAlphaList.size()>begin;
                        for(size_t i=begin;i<g_renderer.m_rpAlphaList.size();++i)for(int k=0;k<g_renderer.m_rpAlphaList[i].second->numVerts;++k)cartDepth &= g_renderer.m_rpAlphaList[i].second->verts[k].z>0;
                        g_renderer.m_rpAlphaList.resize(begin);
                    }
                    DbgLog("[CommercePreview] frontCartWorldDepth=%d\n",cartDepth);
                    DbgLog("[CommercePreview] buffedBlacksmithVisible=%d selectedSpeed=%u boardReceived=%d\n",visible,g_session.m_speed,state.shopBoards.count(999)!=0);
                    state.cart.visible=false;inventory->SetShow(0);
                }
                if(type=="vending"){const u8 open[]={0x2d,1,4,0};router.Dispatch(mode,{0x12d,4,open});state.vending.x=800;state.vending.y=60;state.draft.push_back({potion,3,250});}
                if(type=="trade"||type=="incoming"){state.cart.visible=false;state.trade.visible=true;state.trade.x=390;state.trade.y=60;state.partner="Trading Partner";state.tradeIncoming=type=="incoming";state.tradeActive=type=="trade";if(state.tradeActive){state.trade.width=660;state.trade.height=420;}state.localOffer.push_back({potion,2,0});state.remoteOffer.push_back({armor,1,0});state.remoteZeny=500;}
                if(type=="mail"){
                    mode.CloseFriendInvitation();
                    inventory->SetCurrentTab(0);
                    state.cart.visible=false;
                    state.mail.visible=true;
                    state.mailTo="Recipient";
                }
                if(type=="own-equipment" || type=="own-equipment-wing"){
                    state.cart.visible=false;
                    g_session.m_playerJob=1;
                    g_session.m_playerHead=1;
                    // Evil Wing (2255) uses upper headgear view 39.
                    g_session.m_playerAccessory2 = type=="own-equipment-wing" ? 39 : 0;
                    g_session.m_sex=1;
                    auto* gear=static_cast<UIEquipWnd*>(g_windowMgr.MakeWindow(UIWindowMgr::WID_EQUIPWND));
                    gear->Move(480,130);
                    gear->SetShow(1);
                }
                if(type=="equipment"){
                    state.cart.visible=false;std::array<u8,69> viewEquip{};viewEquip[0]=0xd7;viewEquip[1]=2;viewEquip[2]=69;std::memcpy(viewEquip.data()+4,"Test Player",11);std::copy(cartEquip.begin()+4,cartEquip.end(),viewEquip.begin()+43);viewEquip[51]=16;
                    // Male swordsman with a staggered stance for inspection alignment.
                    viewEquip[28]=1; viewEquip[30]=1; viewEquip[42]=1;
                    router.Dispatch(mode,{0x2d7,69,viewEquip.data()});DbgLog("[CommercePreview] equipmentViewRoute=%d\n",state.equipment.visible&&state.viewedEquipment.size()==1);
                }
                if(type=="prompt"){
                    state.cart.visible=false;
                    g_session.m_localGuild = {};
                    std::array<u8, 30> invitation{0x6a, 1, 7, 0, 0, 0};
                    std::memcpy(invitation.data() + 6, "Example Guild", 13);
                    router.Dispatch(mode, {0x016a, sizeof(invitation), invitation.data()});
                }
                if(type=="context"){
                    auto* menu=static_cast<UIPlayerContextMenuWnd*>(g_windowMgr.MakeWindow(UIWindowMgr::WID_PLAYERCONTEXTMENUWND));
                    std::vector<PlayerContextMenuEntry> entries;for(int i=0;i<8;++i)entries.push_back({i,"Action"});menu->SetMenu(999,"Other Player",entries,700,70);
                }
                if(const char* port=std::getenv("RO_HEAL_PREVIEW_COMMERCE_PORT"))CRagConnection::instance()->Connect("127.0.0.1",std::atoi(port));
                DbgLog("[CommercePreview] case=%s cartItems=%u inventory=%u\n",commerce,unsigned(state.cartItems.size()),unsigned(g_session.GetInventoryItems().size()));
            }
            int labelX=0,labelY=0;g_world.GetPlayerScreenLabel(camera.GetViewMatrix(),0,&labelX,&labelY);
            const int mouseY=labelY-40;
            QtUiStateAdapter adapter;adapter.syncGameplay(mode,GetRenderDevice().GetBackendType(),GetRenderDevice().GetBackendType(),labelX,mouseY);
            const auto* state=static_cast<QtUiState*>(adapter.stateObject());
            if(const char* fixture=std::getenv("RO_HEAL_PREVIEW_COMMERCE");fixture&&std::strcmp(fixture,"shopboard")==0){
                const auto metrics=ResolvePlayerVitalsScreenMetrics(&camera);bool matching=false;
                for(const auto& value:state->anchors()){const auto a=value.toMap();if(a.value("kind")=="partyHpBar")matching=a.value("width").toInt()==metrics.barWidth+2*metrics.border&&a.value("height").toInt()==metrics.barHeight+2*metrics.border&&a.value("z").toInt()<0&&a.value("currentHp").toInt()==25;}
                DbgLog("[CommercePreview] partyHpMatchesPlayer=%d\n",matching);
                bool aligned=true;int samples=0;
                if(auto peer=mode.m_runtimeActors.find(999);peer!=mode.m_runtimeActors.end()){
                    for(float distance:{250.0f,500.0f,800.0f}){
                        camera.SetInitialCamera(0,-45,distance);camera.OnCalcViewInfo();
                        const auto metrics=ResolvePlayerVitalsScreenMetrics(&camera);
                        const auto saved=player.m_pos;player.m_pos=peer->second->m_pos;
                        int selfX=0,selfY=0;g_world.GetPlayerScreenLabel(camera.GetViewMatrix(),0,&selfX,&selfY);player.m_pos=saved;
                        int x=0,top=0,y=0;g_world.GetActorScreenMarker(camera.GetViewMatrix(),0,999,&x,&top,&y);
                        aligned &= x==selfX&&y==selfY;
                        adapter.syncGameplay(mode,GetRenderDevice().GetBackendType(),GetRenderDevice().GetBackendType(),x,top+4);
                        bool hp=false,name=false;
                        for(const auto& value:state->anchors()){
                            const auto a=value.toMap();
                            if(a.value("kind")=="partyHpBar")hp=a.value("y").toInt()==selfY+metrics.topDelta;
                            if(a.value("text").toString().startsWith("Test Vendor"))name=a.value("y").toInt()==selfY+metrics.topDelta+metrics.totalHeight+metrics.namePadding;
                        }
                        aligned &= hp&&name;++samples;
                    }
                }
                camera.SetInitialCamera(0,-45,500);camera.OnCalcViewInfo();
                adapter.syncGameplay(mode,GetRenderDevice().GetBackendType(),GetRenderDevice().GetBackendType(),labelX,mouseY);
                DbgLog("[CommercePreview] remotePlayerAnchorsAligned=%d zoomSamples=%d\n",aligned,samples);
                const auto peer = mode.m_runtimeActors.find(999);
                auto* partyActor = peer == mode.m_runtimeActors.end() ? nullptr : dynamic_cast<CPc*>(peer->second);
                const auto checkHp = [&](int expected) {
                    const auto backend = GetRenderDevice().GetBackendType();
                    adapter.syncGameplay(mode, backend, backend, labelX, mouseY);
                    const QVariantList anchors = state->anchors();
                    const auto anchor = std::find_if(anchors.begin(), anchors.end(), [](const auto& value) {
                        return value.toMap().value("kind") == "partyHpBar";
                    });
                    if (!partyActor) return false;
                    if (expected < 0) {
                        return anchor == anchors.end() && !partyActor->m_bIsMemberAndVisible && !partyActor->m_gage;
                    }
                    return anchor != anchors.end() && anchor->toMap().value("currentHp").toInt() == expected
                        && partyActor->m_bIsMemberAndVisible && partyActor->m_gage;
                };
                CGameModePacketRouter partyRouter;
                RegisterDefaultGameModePacketHandlers(partyRouter);
                const auto dispatch = [&](const auto& bytes) {
                    PacketView packet{};
                    int consumed = 0;
                    return TryReadPacket(bytes.data(), int(bytes.size()), packet, consumed)
                        && consumed == int(bytes.size()) && partyRouter.Dispatch(mode, packet);
                };
                std::array<u8, 74> roster{0xfb, 0, 74, 0};
                roster[28] = 0xe7;
                roster[29] = 3;
                std::memcpy(roster.data() + 32, "Test Vendor", 11);
                std::memcpy(roster.data() + 56, "payon.gat", 9);
                const bool departed = dispatch(roster) && checkHp(-1);
                const std::array<u8, 10> hp{6, 1, 0xe7, 3, 0, 0, 60, 0, 100, 0};
                const bool remoteUpdate = dispatch(hp);
                const auto* cachedPeer = g_session.FindPartyMemberByAid(999);
                const bool remoteCache = remoteUpdate && cachedPeer && cachedPeer->partyHp == 60 && checkHp(-1);
                std::memcpy(roster.data() + 56, "prontera.gat", 12);
                const bool returned = dispatch(roster) && checkHp(60);
                const std::array<u8, 28> emptyRoster{0xfb, 0, 28, 0};
                const bool removed = dispatch(emptyRoster) && checkHp(-1);
                DbgLog("[CommercePreview] partyHpDeparted=%d remoteCache=%d returned=%d removed=%d\n",
                    departed, remoteCache, returned, removed);
            }
            if(std::getenv("RO_HEAL_PREVIEW_GUILD_WINDOW"))DbgLog("[GuildWindowPreview] visible=%d joined=%d canEdit=%d\n",state->guildWindow().value("visible").toBool(),state->guildWindow().value("joined").toBool(),state->guildWindow().value("isMaster").toBool());
            bool name=false,guild=false,emblem=false,belowBars=true;int nameplates=0;
            const auto metrics=ResolvePlayerVitalsScreenMetrics(&camera);
            for(const auto& value:state->anchors()) {
                const auto anchor=value.toMap();const QString text=anchor.value("text").toString();
                if(text.contains("Test Party")){name=true;++nameplates;}
                if(anchor.value("guildText").toString().contains("Guild Master")){guild=true;emblem=!anchor.value("emblemSource").toString().isEmpty();}
                if(text.contains("Test Party"))
                    belowBars &= anchor.value("y").toInt()>=labelY+metrics.topDelta+metrics.totalHeight;
            }
            adapter.syncGameplay(mode,GetRenderDevice().GetBackendType(),GetRenderDevice().GetBackendType(),0,0);
            bool cleared=true;
            for(const auto& value:state->anchors())if(value.toMap().value("text").toString().contains("Test Party"))cleared=false;
            DbgLog("[SelfHoverPreview] framed=%d handled=%d nameParty=%d guildRank=%d emblem=%d belowBars=%d corruptIgnored=%d cleared=%d persisted=%d singleBubble=%d\n",framed,handled,name,guild,emblem,belowBars,corruptIgnored,cleared,persisted,nameplates==1);
            SendMessageW(g_hMainWnd,WM_MOUSEMOVE,0,MAKELPARAM(labelX,mouseY));
            const int width=g_renderer.m_width,height=g_renderer.m_height;
            chatTexture.Create(width,height,PF_A8R8G8B8,false);
            for(int i=0;i<3;++i){RenderQtUiGameplayOverlayTexture(mode,&chatTexture,width,height);ProcessQtUiRuntimeEvents();}
            if(const char* input=std::getenv("RO_HEAL_PREVIEW_COMMERCE_INPUT")) {
                using namespace ro::commerce;
                auto& commerceState=ro::commerce::state;
                auto render=[&]{RenderQtUiGameplayOverlayTexture(mode,&chatTexture,width,height);ProcessQtUiRuntimeEvents();};
                QQuickItem* scene=nullptr;for(auto* w:QGuiApplication::allWindows())if(w->title()=="open-midgard-qt-ui")if(auto* quick=qobject_cast<QQuickWindow*>(w))scene=quick->contentItem();
                std::function<QQuickItem*(QQuickItem*,const QString&)> find=[&](QQuickItem* root,const QString& name)->QQuickItem* {
                    if(!root)return nullptr;if(root->objectName()==name && root->isVisible())return root;
                    for(auto* child:root->childItems())if(auto* result=find(child,name))return result;return nullptr;
                };
                auto item=[&](const QString& name){return find(scene,name);};
                auto point=[&](QQuickItem* target){return target->mapToScene(QPointF(target->width()/2,target->height()/2)).toPoint();};
                auto click=[&](const QString& name){auto* target=item(name);if(!target)return false;const auto p=point(target);const bool down=HandleQtUiRuntimeWindowMessage(WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(p.x(),p.y()));const bool up=HandleQtUiRuntimeWindowMessage(WM_LBUTTONUP,0,MAKELPARAM(p.x(),p.y()));render();return down&&up;};
                auto drag=[&](const QString& source,QPoint to){auto* target=item(source);if(!target)return false;const auto from=point(target);
                    HandleQtUiRuntimeWindowMessage(WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(from.x(),from.y()));
                    for(int step=1;step<=5;++step){const auto p=from+(to-from)*step/5;HandleQtUiRuntimeWindowMessage(WM_MOUSEMOVE,MK_LBUTTON,MAKELPARAM(p.x(),p.y()));render();}
                    HandleQtUiRuntimeWindowMessage(WM_LBUTTONUP,0,MAKELPARAM(to.x(),to.y()));render();return true;
                };
                auto quantity=[&]{auto* field=item("commerceQuantity");if(!field)return false;HandleQtUiRuntimeWindowMessage(WM_CHAR,'3',0);render();return field->property("text").toString()=="3" && click("commerceQuantityConfirm");};
                bool result=false;const std::string type=input;
                if(type=="inventory"){
                    const bool toggled=click("commerceCartButton")&&!commerceState.cart.visible&&click("commerceCartButton")&&commerceState.cart.visible;
                    const bool there=drag("commerceTile_inventory_2",QPoint(550,260))&&quantity();
                    auto* inventoryTile = item("commerceTile_inventory_2");
                    const bool back=inventoryTile&&drag("commerceTile_cart_2",point(inventoryTile))&&quantity();
                    DbgLog("[CommerceInputPreview] toggle=%d inventoryToCart=%d cartToInventory=%d\n",toggled,there,back);
                    const bool checked = click("cartWholeStack") && UIStorageWnd::WholeStack();
                    const bool full = checked && drag("commerceTile_inventory_2",QPoint(550,260))
                        && !item("commerceQuantity") && inventoryTile
                        && drag("commerceTile_cart_2",point(inventoryTile)) && !item("commerceQuantity");
                    result = toggled && there && back && full && click("cartWholeStack") && !UIStorageWnd::WholeStack();
                }else if(type=="storage-transfer"){
                    // Use the application's WindowProc with an active game mode so
                    // a native storage drag can hand off to the Qt cart.
                    struct StoragePreviewMode final : CGameMode {
                        std::function<void()> exercise;
                        void OnInit(const char*) override {}
                        void OnExit() override {}
                        int OnRun() override {
                            exercise();
                            g_modeMgr.Quit();
                            return 1;
                        }
                    };
                    ModeRunServices services;
                    services.presentLoading = [](const char*, float) {};
                    services.createMode = [&](int) -> CMode* {
                        auto* previewMode = new StoragePreviewMode();
                        previewMode->m_world = mode.m_world;
                        previewMode->m_view = mode.m_view;
                        previewMode->exercise = [&] {
                            g_session.ClearStorageItems();
                            const u8 status[] = {0xf2, 0, 2, 0, 100, 0};
                            router.Dispatch(mode, {0xf2, 6, status});
                            auto* storage = g_windowMgr.m_storageWnd;
                            if (!storage) return;
                            storage->Move(755, 100);
                            storage->Resize(360, 318);
                            storage->SetShow(1);
                            const u8 stack[] = {0xc4, 1, 7, 0, 8, 0, 0, 0, 0xf5, 1, 0, 1, 0, 0,
                                0, 0, 0, 0, 0, 0, 0, 0};
                            const u8 single[] = {0xc4, 1, 8, 0, 1, 0, 0, 0, 0xf6, 1, 0, 1, 0, 0,
                                0, 0, 0, 0, 0, 0, 0, 0};
                            router.Dispatch(mode, {0x1c4, 22, stack});
                            router.Dispatch(mode, {0x1c4, 22, single});
                            render();

                            auto* cartItem = item("commerceTile_cart_2");
                            UIStorageWnd::DisplayData storageData;
                            if (!cartItem || !storage->GetDisplayDataForQt(&storageData)) return;
                            const QPoint cartPosition = point(cartItem);
                            const auto storagePosition = [&](unsigned int itemId) {
                                for (const auto& slot : storageData.displaySlots) {
                                    if (slot.occupied && slot.itemId == itemId)
                                        return QPoint(slot.x + 10, slot.y + slot.height / 2);
                                }
                                return QPoint{};
                            };
                            const QPoint stackPosition = storagePosition(501);
                            const QPoint singlePosition = storagePosition(502);
                            if (stackPosition.isNull() || singlePosition.isNull()) return;
                            const auto mouse = [&](UINT message, WPARAM buttons, QPoint position) {
                                SendMessageW(g_hMainWnd, message, buttons,
                                    MAKELPARAM(UiScaleLogicalToRawCoordinate(position.x()),
                                        UiScaleLogicalToRawCoordinate(position.y())));
                            };
                            const auto windowDrag = [&](QPoint from, QPoint to) {
                                mouse(WM_MOUSEMOVE, 0, from);
                                mouse(WM_LBUTTONDOWN, MK_LBUTTON, from);
                                mouse(WM_MOUSEMOVE, MK_LBUTTON, from + QPoint(6, 0));
                                const auto* activeMode = g_modeMgr.GetCurrentGameMode();
                                const bool nativeDrag = activeMode
                                    && activeMode->m_dragType != static_cast<int>(DragType::None);
                                for (int step = 1; step <= 5; ++step)
                                    mouse(WM_MOUSEMOVE, MK_LBUTTON, from + (to - from) * step / 5);
                                mouse(WM_LBUTTONUP, 0, to);
                                render();
                                return nativeDrag;
                            };
                            const auto hasNativePrompt = [] {
                                const auto* prompt = g_windowMgr.m_npcInputWnd;
                                return prompt && prompt->m_show
                                    && prompt->IsGameNumberPromptFor(CGameMode::GameMsg_RequestStorageToCart);
                            };

                            windowDrag(stackPosition, cartPosition);
                            const bool nativePrompt = hasNativePrompt();
                            if (nativePrompt) {
                                SendMessageW(g_hMainWnd, WM_KEYDOWN, VK_BACK, 0);
                                SendMessageW(g_hMainWnd, WM_CHAR, '4', 0);
                                SendMessageW(g_hMainWnd, WM_KEYDOWN, VK_RETURN, 0);
                                render();
                            }
                            const bool stackConfirmed = nativePrompt && !hasNativePrompt();
                            windowDrag(singlePosition, cartPosition);
                            const bool singleImmediate = !hasNativePrompt();
                            windowDrag(cartPosition, stackPosition);
                            const bool reverseConfirmed = quantity();
                            auto* cartPanel = item("commerce_cart");
                            if (!cartPanel) return;
                            const auto cartBodyOrigin = cartPanel->mapToScene(QPointF(0, 30)).toPoint();
                            const QRect cartBody(cartBodyOrigin, QSize(int(cartPanel->width()), int(cartPanel->height()) - 30));
                            const QRect storageBounds(storage->m_x, storage->m_y, storage->m_w, storage->m_h);
                            const QRect overlap = cartBody.intersected(storageBounds);
                            const bool overlapKeptStorage = !overlap.isEmpty()
                                && windowDrag(stackPosition, overlap.center()) && !hasNativePrompt();
                            const bool checked = click("cartWholeStack") && UIStorageWnd::WholeStack();
                            windowDrag(stackPosition, cartPosition);
                            const bool wholeToCart = checked && !hasNativePrompt();
                            windowDrag(cartPosition, stackPosition);
                            const bool wholeToStorage = !item("commerceQuantity") && click("cartWholeStack")
                                && !UIStorageWnd::WholeStack();
                            auto* inventoryItem = item("commerceTile_inventory_2");
                            if (!inventoryItem) return;
                            const QPoint inventoryPosition = point(inventoryItem);
#if RO_PLATFORM_WINDOWS
                            BYTE savedKeys[256]{}, shiftKeys[256]{};
                            if (!GetKeyboardState(savedKeys)) return;
                            shiftKeys[VK_SHIFT] = 0x80;
                            if (!SetKeyboardState(shiftKeys)) return;
                            windowDrag(stackPosition, inventoryPosition);
                            windowDrag(inventoryPosition, stackPosition);
                            windowDrag(stackPosition, cartPosition);
                            windowDrag(cartPosition, stackPosition);
                            SetKeyboardState(savedKeys);
#endif
                            const auto* stackItem = g_session.GetStorageItemByIndex(7);
                            const auto* singleItem = g_session.GetStorageItemByIndex(8);
                            const auto cartEntry = commerceState.cartItems.find(2);
                            const bool unchanged = stackItem && stackItem->m_num == 8
                                && singleItem && singleItem->m_num == 1
                                && cartEntry != commerceState.cartItems.end() && cartEntry->second.m_num == 20;
                            result = stackConfirmed && singleImmediate && reverseConfirmed && overlapKeptStorage
                                && wholeToCart && wholeToStorage && unchanged;
                            DbgLog("[CommerceInputPreview] storageStack=%d storageSingle=%d cartToStorage=%d overlapKeptStorage=%d unchanged=%d\n",
                                stackConfirmed, singleImmediate, reverseConfirmed, overlapKeptStorage, unchanged);
                        };
                        return previewMode;
                    };
                    g_modeMgr.Run(1, "storage-transfer-preview", &services);
                }else if(type=="vending"){
                    commerceState.draft.clear();render();const bool added=drag("commerceTile_cart_2",QPoint(1000,270))&&commerceState.draft.size()==1;
                    const bool removed=drag("commerceTile_vending_2",QPoint(1250,650))&&commerceState.draft.empty();result=added&&removed;
                    DbgLog("[CommerceInputPreview] vendAdd=%d vendRemove=%d\n",added,removed);
                }else if(type=="trade"){
                    commerceState.localOffer.clear();render();const bool offered=drag("commerceTile_inventory_2",QPoint(550,220))&&quantity()&&commerceState.tradeAddPending;
                    const u8 ack[]={0xea,0,2,0,0};Receive(mode,{0xea,5,ack});render();
                    const bool locked=click("commerceLockTrade")&&commerceState.lockPending;
                    const u8 local[]={0xec,0,0},remote[]={0xec,0,1};Receive(mode,{0xec,3,local});Receive(mode,{0xec,3,remote});render();
                    const bool committed=click("commerceCommitTrade")&&commerceState.commitPending;result=offered&&locked&&committed;
                }else if(type=="mail"){
                    auto* composer=item("commerce_mail");
                    const bool staged=composer && drag("commerceTile_inventory_2",point(composer))
                        && quantity() && commerceState.mailAttachment.pending
                        && commerceState.mailAttachment.pending->amount==3;
                    const u8 ack[]={0x55,2,2,0,0};
                    router.Dispatch(mode,{0x255,5,ack});render();
                    const auto* attachmentLabel=item("mailComposerAttachment");
                    const bool shown=commerceState.mailAttachment.staged.has_value()
                        && attachmentLabel && attachmentLabel->property("text").toString().startsWith("3 ");
                    const bool remove=click("mailComposerRemoveItem")
                        && commerceState.mailAttachment.pending
                        && commerceState.mailAttachment.pending->amount==0;
                    router.Dispatch(mode,{0x255,5,ack});render();
                    const auto* inventoryItem=g_session.GetInventoryItemByIndex(2);
                    result=staged && shown && remove && !commerceState.mailAttachment.staged
                        && inventoryItem && inventoryItem->m_num==8;
                    DbgLog("[CommerceInputPreview] mailStage=%d mailShown=%d mailRemove=%d\n",staged,shown,remove);
                }else if(type=="context"){
                    const bool requested = click("commerceContext1") && commerceState.tradeWaiting
                        && !commerceState.tradeActive;
                    const u32 start = GetTickCount();
                    while (requested && commerceState.tradeWaiting && GetTickCount() - start < 3000u) {
                        ProcessGameModePacketLoop(mode, *CRagConnection::instance(), router, 4);
                        if (commerceState.tradeWaiting) Sleep(5);
                    }
                    render();
                    const auto* panel = item("commerce_trade");
                    const auto* heading = item("commerceTradeHeading_remote");
                    result = requested && !commerceState.tradeWaiting && commerceState.tradeActive
                        && commerceState.partnerId == 999 && commerceState.tradePartnerLevel == 37
                        && panel && heading && heading->property("text").toString().contains("Other Player");
                    DbgLog("[CommerceInputPreview] tradeRequested=%d tradeActivated=%d peerRendered=%d\n",
                        requested, commerceState.tradeActive, heading != nullptr);
                }
                else if(type=="prompt")result=click("commercePromptAccept")&&commerceState.promptKind.empty();
                else if(type=="shopboard"){
                    const bool browsed=click("commerceShopBoard_999");
                    std::array<u8,30> stock{};stock[0]=0x33;stock[1]=1;stock[2]=30;stock[4]=0xe7;stock[5]=3;
                    stock[8]=250;stock[12]=3;stock[14]=2;stock[17]=0xf5;stock[18]=1;stock[19]=1;
                    router.Dispatch(mode,{0x133,30,stock.data()});render();
                    result=browsed&&commerceState.shop.visible&&click("commerceBuy_2");
                }
                DbgLog("[CommerceInputPreview] case=%s passed=%d\n",input,result);
            }
            {
                std::function<QQuickItem*(QQuickItem*)> findEmblem=[&](QQuickItem* root)->QQuickItem* {
                    if(root->objectName()=="hoverGuildEmblem" && root->isVisible() && root->width()>0)return root;
                    for(auto* child:root->childItems())if(auto* found=findEmblem(child))return found;
                    return nullptr;
                };
                bool spansRows=false;
                for(auto* window:QGuiApplication::allWindows())if(window->title()=="open-midgard-qt-ui")if(auto* quick=qobject_cast<QQuickWindow*>(window))
                    if(auto* icon=findEmblem(quick->contentItem())) {
                        auto* name=icon->parentItem()->findChild<QQuickItem*>("hoverPlayerName");
                        auto* guild=icon->parentItem()->findChild<QQuickItem*>("hoverGuildName");
                        if(name && guild){
                            const auto bounds=icon->mapRectToScene(icon->boundingRect());
                            const auto nameBounds=name->mapRectToScene(name->boundingRect()),guildBounds=guild->mapRectToScene(guild->boundingRect());
                            spansRows=icon->width()>24 && icon->width()==icon->height() && std::abs(bounds.top()-nameBounds.top())<=1 && std::abs(bounds.bottom()-guildBounds.bottom())<=1
                                && bounds.right()<nameBounds.left() && bounds.right()<guildBounds.left();
                        }
                    }
                DbgLog("[GuildEmblemPreview] spansBothRows=%d\n",spansRows);
            }
            if(std::getenv("RO_HEAL_PREVIEW_GUILD_INPUT") && g_windowMgr.m_guildWnd) {
                auto render=[&](){RenderQtUiGameplayOverlayTexture(mode,&chatTexture,width,height);ProcessQtUiRuntimeEvents();};
                QQuickItem* scene=nullptr;
                for(auto* window:QGuiApplication::allWindows())if(window->title()=="open-midgard-qt-ui")if(auto* quick=qobject_cast<QQuickWindow*>(window))scene=quick->contentItem();
                std::function<QQuickItem*(QQuickItem*,const QString&)> find=[&](QQuickItem* root,const QString& name)->QQuickItem* {
                    if(!root)return nullptr;if(root->objectName()==name)return root;
                    for(auto* child:root->childItems())if(auto* match=find(child,name))return match;return nullptr;
                };
                auto item=[&](const QString& name){return find(scene,name);};
                auto point=[&](QQuickItem* target){return target->mapToScene(QPointF(target->width()/2,target->height()/2)).toPoint();};
                auto click=[&](const QString& name){auto* target=item(name);if(!target)return false;const auto p=point(target);
                    HandleQtUiRuntimeWindowMessage(WM_MOUSEMOVE,0,MAKELPARAM(p.x(),p.y()));
                    const bool down=HandleQtUiRuntimeWindowMessage(WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(p.x(),p.y()));
                    const bool up=HandleQtUiRuntimeWindowMessage(WM_LBUTTONUP,0,MAKELPARAM(p.x(),p.y()));render();return down&&up;};
                auto* guild=g_windowMgr.m_guildWnd;
                bool tabs=true;
                for(int tab:{1,2,3,4,5,0})tabs &= click("guildTab"+QString::number(tab)) && guild->tab==tab;
                bool dragged=false;
                if(auto* header=item("guildDragHeader")) {
                    const int oldX=guild->m_x,oldY=guild->m_y;const auto p=point(header);
                    HandleQtUiRuntimeWindowMessage(WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(p.x(),p.y()));
                    HandleQtUiRuntimeWindowMessage(WM_MOUSEMOVE,MK_LBUTTON,MAKELPARAM(p.x()+20,p.y()+10));render();
                    HandleQtUiRuntimeWindowMessage(WM_LBUTTONUP,0,MAKELPARAM(p.x()+20,p.y()+10));render();
                    dragged=guild->m_x==oldX+20 && guild->m_y==oldY+10;
                }
                bool edited=click("guildNoticeSubject");
                HandleQtUiRuntimeWindowMessage(WM_KEYDOWN,VK_END,0);
                edited &= HandleQtUiRuntimeWindowMessage(WM_CHAR,0x00f6,0);
                if(auto* editor=item("guildNoticeSubject"))edited &= editor->property("text").toString().endsWith(QChar(0x00f6));else edited=false;
                HandleQtUiRuntimeWindowMessage(WM_KEYDOWN,VK_BACK,0);
                const auto savedMembers=g_session.m_guildWindow.members;
                if(!savedMembers.empty())for(int i=0;i<35;++i){auto member=savedMembers[0];member.character=1000+i;g_session.m_guildWindow.members.push_back(member);}
                click("guildTab1");render();bool scrolled=false;
                if(auto* scroll=item("guildScroll")) {
                    auto p=point(scroll);POINT screen{p.x(),p.y()};
#if RO_PLATFORM_WINDOWS
                    ClientToScreen(g_hMainWnd,&screen);
#endif
                    HandleQtUiRuntimeWindowMessage(WM_MOUSEWHEEL,MAKEWPARAM(0,static_cast<WORD>(-1200)),MAKELPARAM(screen.x,screen.y));
                    for(int frame=0;frame<12;++frame)render();
                    scrolled=scroll->property("contentY").toReal()>0;
                }
                g_session.m_guildWindow.members=savedMembers;
                click("guildTab0");
                const bool wasGuildMaster = g_session.m_localGuild.isMaster;
                g_session.m_localGuild.isMaster = false;
                render();
                auto* guildPanel = item("guildWindowPanel");
                const bool openedLeave = click("guildLeaveButton") && guildPanel
                    && guildPanel->property("confirmation").toString() == "leave";
                bool retainedReason = false;
                bool cancelledLeave = false;
                if (openedLeave && click("guildDepartureReason")) {
                    HandleQtUiRuntimeWindowMessage(WM_KEYDOWN, VK_END, 0);
                    HandleQtUiRuntimeWindowMessage(WM_CHAR, '!', 0);
                    auto* reason = item("guildDepartureReason");
                    const QString typed = reason ? reason->property("text").toString() : QString{};
                    const bool clicked = click("guildDepartureConfirm");
                    auto* error = item("guildDepartureError");
                    retainedReason = clicked && typed.endsWith('!') && reason
                        && reason->property("text").toString() == typed && error && error->isVisible()
                        && guildPanel->property("confirmation").toString() == "leave"
                        && guildPanel->property("feedback").toString().isEmpty();
                    cancelledLeave = click("guildDepartureCancel")
                        && guildPanel->property("confirmation").toString().isEmpty();
                }
                DbgLog("[GuildDepartureInputPreview] opened=%d failedSendRetainedReason=%d cancelled=%d\n",
                    openedLeave, retainedReason, cancelledLeave);
                g_session.m_localGuild.isMaster = wasGuildMaster;
                render();
                const auto confirmation = [&]() {
                    return guildPanel ? guildPanel->property("confirmation").toString() : QString{};
                };
                const auto confirmEnabled = [&]() {
                    auto* confirm = item("guildDepartureConfirm");
                    return confirm && confirm->isEnabled();
                };
                const auto hasDepartureError = [&]() {
                    auto* error = item("guildDepartureError");
                    return error && error->isVisible();
                };
                const auto reasonMatches = [&](const QString& text) {
                    auto* reason = item("guildDepartureReason");
                    return reason && reason->property("text").toString() == text;
                };
                const auto typeReason = [&](const QString& text) {
                    if (!click("guildDepartureReason")) return false;
                    for (const auto character : text) {
                        HandleQtUiRuntimeWindowMessage(WM_CHAR, character.unicode(), 0);
                    }
                    return reasonMatches(text);
                };
                const std::string guildName = g_session.m_localGuild.name;
                const u32 guildId = g_session.m_localGuild.guildId;
                const bool wrongNameRejected = click("guildDisbandButton") && confirmation() == "disband"
                    && typeReason("Wrong name") && !confirmEnabled() && !hasDepartureError();
                const bool cancelledWrongName = click("guildDepartureCancel") && confirmation().isEmpty();
                const QString typedGuildName = QString::fromStdString(guildName);
                const bool disbandFailed = click("guildDisbandButton") && confirmation() == "disband"
                    && typeReason(typedGuildName) && confirmEnabled() && click("guildDepartureConfirm")
                    && hasDepartureError() && confirmation() == "disband"
                    && reasonMatches(typedGuildName);
                const bool cancelledDisband = click("guildDepartureCancel") && confirmation().isEmpty();
                const auto target = std::find_if(savedMembers.begin(), savedMembers.end(), [](const auto& member) {
                    return member.character != g_session.m_gid && member.name != g_session.m_guildWindow.master;
                });
                const bool membersTab = click("guildTab1");
                if (auto* scroll = item("guildScroll")) scroll->setProperty("contentY", 0);
                render();
                const QString expelReason = QStringLiteral("Fixture reason");
                const bool expelFailed = membersTab && target != savedMembers.end()
                    && click("guildMemberRow" + QString::number(target->character))
                    && click("guildExpelButton") && confirmation() == "expel"
                    && typeReason(expelReason) && click("guildDepartureConfirm")
                    && hasDepartureError() && confirmation() == "expel"
                    && reasonMatches(expelReason);
                const bool cancelledExpel = click("guildDepartureCancel") && confirmation().isEmpty();
                const bool guildPreserved = g_session.m_localGuild.guildId == guildId
                    && g_session.m_guildWindow.members.size() == savedMembers.size();
                DbgLog("[GuildManagementInputPreview] wrongName=%d cancelledWrongName=%d disbandRetainedReason=%d cancelledDisband=%d expelRetainedReason=%d cancelledExpel=%d guildPreserved=%d\n",
                    wrongNameRejected, cancelledWrongName, disbandFailed, cancelledDisband,
                    expelFailed, cancelledExpel, guildPreserved);
                if (const char* port = std::getenv("RO_HEAL_PREVIEW_GUILD_PERMISSION_PORT")) {
                    const auto savedGuild = g_session.m_localGuild;
                    const auto savedWindow = g_session.m_guildWindow;
                    const u32 savedAid = g_session.m_aid;
                    g_session.m_aid = 100;
                    g_session.m_localGuild.isMaster = false;
                    auto& connection = *CRagConnection::instance();
                    CGameModePacketRouter rankRouter;
                    RegisterDefaultGameModePacketHandlers(rankRouter);
                    const auto receiveRank = [&] {
                        const u32 started = GetTickCount();
                        while (connection.IsOpen() && GetTickCount() - started < 2000) {
                            if (ProcessGameModePacketLoop(mode, connection, rankRouter, 1).packetsDispatched == 1) {
                                render();
                                return true;
                            }
                            Sleep(1);
                        }
                        return false;
                    };
                    const auto expelVisible = [&] {
                        const auto* button = item("guildExpelButton");
                        return button && button->isVisible();
                    };
                    const bool connected = connection.Connect("127.0.0.1", std::atoi(port));
                    const bool memberRank = connected && receiveRank() && !expelVisible()
                        && g_session.m_localGuild.title == "Member";
                    const bool officerRank = receiveRank() && expelVisible()
                        && g_session.m_localGuild.title == "Officer";
                    const bool opened = officerRank && click("guildExpelButton") && confirmation() == "expel"
                        && typeReason("Rank granted");
                    const bool revoked = receiveRank() && !expelVisible() && !confirmEnabled()
                        && g_session.m_localGuild.permissions == 0;
                    const bool denied = opened && revoked && target != savedMembers.end()
                        && !static_cast<QtUiState*>(adapter.stateObject())->guildAction("expel", {
                            {"confirmed", true}, {"guildId", guildId}, {"account", target->account},
                            {"character", target->character}, {"reason", "Rank granted"}});
                    const bool restored = receiveRank() && expelVisible() && confirmEnabled()
                        && g_session.m_localGuild.permissions == 0x10;
                    const bool sent = restored && click("guildDepartureConfirm") && confirmation().isEmpty();
                    DbgLog("[GuildPermissionInputPreview] member=%d officer=%d opened=%d revoked=%d denied=%d restored=%d sent=%d\n",
                        memberRank, officerRank, opened, revoked, denied, restored, sent);
                    connection.Disconnect();
                    g_session.m_localGuild = savedGuild;
                    g_session.m_guildWindow = savedWindow;
                    g_session.m_aid = savedAid;
                    render();
                }
                click("guildTab0");
                const bool closed=click("guildCloseButton") && !guild->m_show;
                guild->SetShow(1);render();click("guildNoticeSubject");
                const bool escaped=HandleQtUiRuntimeWindowMessage(WM_KEYDOWN,VK_ESCAPE,0) && !guild->m_show;
                guild->SetShow(1);render();click("guildNoticeSubject");
#if RO_PLATFORM_WINDOWS
                BYTE savedKeys[256]{},altKeys[256]{};GetKeyboardState(savedKeys);std::memcpy(altKeys,savedKeys,256);altKeys[VK_MENU]=0x80;SetKeyboardState(altKeys);
                SendMessageW(g_hMainWnd,WM_SYSKEYDOWN,'G',0);SetKeyboardState(savedKeys);
#else
                QKeyEvent altG(QEvent::KeyPress, Qt::Key_G, Qt::AltModifier);
                QCoreApplication::sendEvent(RoQtGetQWindow(g_hMainWnd), &altG);
                QKeyEvent release(QEvent::KeyRelease, Qt::Key_G, Qt::NoModifier);
                QCoreApplication::sendEvent(RoQtGetQWindow(g_hMainWnd), &release);
#endif
                const bool altShortcut=!guild->m_show;
                const bool title=item("guildWindowTitle") && item("guildWindowTitle")->property("text").toString()=="Guild";
                DbgLog("[GuildInputPreview] tabs=%d drag=%d unicodeEdit=%d wheel=%d close=%d title=%d escape=%d altShortcut=%d\n",tabs,dragged,edited,scrolled,closed,title,escaped,altShortcut);
                guild->Move(40,65);guild->SetShow(1);guild->tab=0;render();
            }
            if(RPFace* face=g_renderer.BorrowNullRP()) {
                face->primType=D3DPT_TRIANGLESTRIP;face->verts=face->m_verts;face->numVerts=4;face->indices=nullptr;face->numIndices=0;
                face->tex=&chatTexture;face->mtPreset=0;face->cullMode=D3DCULL_NONE;
                face->srcAlphaMode=D3DBLEND_SRCALPHA;face->destAlphaMode=D3DBLEND_INVSRCALPHA;face->alphaSortKey=3;
                face->m_verts[0]={0,0,0,1,0xFFFFFFFFu,0,0,0};face->m_verts[1]={static_cast<float>(width),0,0,1,0xFFFFFFFFu,0,1,0};
                face->m_verts[2]={0,static_cast<float>(height),0,1,0xFFFFFFFFu,0,0,1};face->m_verts[3]={static_cast<float>(width),static_cast<float>(height),0,1,0xFFFFFFFFu,0,1,1};
                g_renderer.AddRP(face,1|8);
            }
            mode.m_view=nullptr;mode.m_world=nullptr;
        }
#endif
        if (const char* skill = std::getenv("RO_HEAL_PREVIEW_SKILL_EFFECT"))
            PreviewSkillEffect(player,view,std::atoi(skill));
        if (std::getenv("RO_HEAL_PREVIEW_GUI")) {
            unsigned int pixel=0xFF00FFFFu;
            overlayTexture.Create(1,1,PF_A8R8G8B8);
            overlayTexture.Update(0,0,1,1,&pixel,false,4);
            if (RPFace* face=g_renderer.BorrowNullRP()) {
                face->primType=D3DPT_TRIANGLESTRIP;face->verts=face->m_verts;face->numVerts=4;
                face->tex=&overlayTexture;face->mtPreset=0;face->cullMode=D3DCULL_NONE;
                face->srcAlphaMode=D3DBLEND_SRCALPHA;face->destAlphaMode=D3DBLEND_INVSRCALPHA;
                face->alphaSortKey=3;
                face->m_verts[0]={16,16,0,1,0xFFFFFFFFu,0,0,0};
                face->m_verts[1]={48,16,0,1,0xFFFFFFFFu,0,1,0};
                face->m_verts[2]={16,48,0,1,0xFFFFFFFFu,0,0,1};
                face->m_verts[3]={48,48,0,1,0xFFFFFFFFu,0,1,1};
                g_renderer.AddRP(face,1|8);
            }
        }
        g_renderer.DrawScene();GetRenderDevice().Present(false);
        DbgLog("[HealPreview] rendered isolated Heal with installed assets\n");
    }
    g_world.UpdateGameObjects();g_world.m_player=nullptr;
    g_world.ClearBackgroundObjects();g_world.ClearGround();
}
