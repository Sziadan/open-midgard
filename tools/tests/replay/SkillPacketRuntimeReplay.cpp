#include "Types.h"
#include "DebugLog.h"
#include "core/Timer.h"
#include "core/File.h"
#include "gamemode/Commerce.h"
#include "gamemode/GameMode.h"
#include "gamemode/GameModePacket.h"
#include "gamemode/Mode.h"
#include "item/Item.h"
#include "network/GronPacket.h"
#include "res/Bitmap.h"
#include "res/ModelRes.h"
#include "render/Renderer.h"
#include "session/Session.h"
#include "skill/Skill.h"
#include "ui/UIWindowMgr.h"
#include "world/3dActor.h"
#include "res/WorldRes.h"
#include "world/GameActor.h"
#include "world/RagEffect.h"
#include "world/World.h"

#include <chrono>
#include <algorithm>
#include <array>
#include <string_view>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <memory>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>

struct SkillPacketReplayAccess {
    static void SetCurrent(CGameMode* mode)
    {
        g_modeMgr.m_curMode = mode;
        g_modeMgr.m_curModeType = mode ? 1 : 0;
    }

    static CMode* Current() { return g_modeMgr.m_curMode; }
    static int CurrentType() { return g_modeMgr.m_curModeType; }
    static void Restore(CMode* mode, int type)
    {
        g_modeMgr.m_curMode = mode;
        g_modeMgr.m_curModeType = type;
    }
};

namespace {

void Require(bool condition, const std::string& message)
{
    if (!condition) {
        throw std::runtime_error(message);
    }
}

u16 ReadU16LE(const u8* bytes)
{
    return static_cast<u16>(bytes[0]) | (static_cast<u16>(bytes[1]) << 8);
}

u32 ReadU32LE(const u8* bytes)
{
    return static_cast<u32>(bytes[0])
        | (static_cast<u32>(bytes[1]) << 8)
        | (static_cast<u32>(bytes[2]) << 16)
        | (static_cast<u32>(bytes[3]) << 24);
}

std::vector<u8> DecodeHex(const std::string& text)
{
    Require(text.size() % 2 == 0, "packet hex field has odd length");
    std::vector<u8> bytes;
    bytes.reserve(text.size() / 2);
    for (std::size_t i = 0; i < text.size(); i += 2) {
        const unsigned long value = std::stoul(text.substr(i, 2), nullptr, 16);
        Require(value <= 0xFF, "packet byte is out of range");
        bytes.push_back(static_cast<u8>(value));
    }
    return bytes;
}

struct ScenarioPacket {
    u16 opcode;
    std::vector<u8> bytes;
};

struct ReplayGameMode : CGameMode {
    struct SentMessage { int id; msgparam_t wparam; msgparam_t lparam; msgparam_t extra; };
    std::vector<SentMessage> sentMessages;

    msgresult_t SendMsg(int msg, msgparam_t wparam, msgparam_t lparam, msgparam_t extra) override
    {
        sentMessages.push_back(SentMessage{ msg, wparam, lparam, extra });
        return CGameMode::SendMsg(msg, wparam, lparam, extra);
    }
};

void ReplayGroundScopeRender()
{
    CWorld& world = g_world;
    ReplayGameMode mode;
    C3dAttr attr;
    C3dGround ground;
    CMode* oldMode = SkillPacketReplayAccess::Current();
    const int oldModeType = SkillPacketReplayAccess::CurrentType();
    C3dGround* oldGround = world.m_ground;
    C3dAttr* oldWorldAttr = world.m_attr;
    IRenderDevice* oldRenderDevice = g_renderer.m_renderDevice;
    const int oldXOffset = g_renderer.m_xoffset;
    const int oldYOffset = g_renderer.m_yoffset;
    const float oldHpc = g_renderer.m_hpc;
    const float oldVpc = g_renderer.m_vpc;
    const bool oldIsFoggy = g_renderer.m_isFoggy;
    CTexture& texture = CTexMgr::s_dummy_texture;
    const unsigned int oldTextureWidth = texture.m_w;
    const unsigned int oldTextureHeight = texture.m_h;
    const unsigned int oldUpdateWidth = texture.m_updateWidth;
    const unsigned int oldUpdateHeight = texture.m_updateHeight;
    const std::string cacheKey = "@ck:effect\\magic_target.tga";
    const auto oldTextureEntry = g_texMgr.m_texTable.find(cacheKey.c_str());
    CTexture* oldTextureEntryValue = oldTextureEntry == g_texMgr.m_texTable.end() ? nullptr : oldTextureEntry->second;
    const size_t oldFaceCount = g_renderer.m_rpAlphaList.size();

    attr.m_width = 32;
    attr.m_height = 32;
    attr.m_cells.resize(32u * 32u, CAttrCell{ 0.0f, 0.0f, 0.0f, 0.0f, 0 });
    ground.m_attr = &attr;
    ground.m_width = 16;
    ground.m_height = 16;
    ground.m_numSurfaces = 1;
    ground.m_cells.resize(16u * 16u);
    for (CGroundCell& cell : ground.m_cells) {
        cell.topSurfaceId = 0;
    }
    ground.m_surfaces.resize(1);
    CGroundSurface& surface = ground.m_surfaces.front();
    surface.vertex[0].wvert = vector3d{ 0.0f, 0.0f, 0.0f };
    surface.vertex[1].wvert = vector3d{ 1.0f, 0.0f, 0.0f };
    surface.vertex[2].wvert = vector3d{ 0.0f, 0.0f, 1.0f };
    surface.vertex[3].wvert = vector3d{ 1.0f, 0.0f, 1.0f };
    world.m_ground = &ground;
    world.m_attr = &attr;
    mode.m_world = &world;
    SkillPacketReplayAccess::SetCurrent(&mode);

    texture.m_w = texture.m_h = 16;
    texture.m_updateWidth = texture.m_updateHeight = 16;
    if (oldTextureEntry == g_texMgr.m_texTable.end()) {
        g_texMgr.m_texTable.emplace(cacheKey.c_str(), &texture);
    } else {
        oldTextureEntry->second = &texture;
    }

    g_renderer.Init();
    g_renderer.m_xoffset = 320;
    g_renderer.m_yoffset = 240;
    g_renderer.m_hpc = 320.0f;
    g_renderer.m_vpc = 240.0f;
    g_renderer.m_isFoggy = false;
    matrix view{};
    view.m[0][0] = 1.0f;
    view.m[1][1] = 1.0f;
    view.m[3][2] = 100.0f;

    CGroundScope scope;
    scope.SendMsg(nullptr, 14, 10, 10, 0);
    scope.SendMsg(nullptr, 117, 89, 0, 0);
    scope.Render(&view);
    Require(g_renderer.m_rpAlphaList.size() == oldFaceCount + 121,
        "11x11 ground scope must submit all 121 valid ground tiles");
    auto firstFace = g_renderer.m_rpAlphaList.begin();
    std::advance(firstFace, static_cast<std::ptrdiff_t>(oldFaceCount));
    Require(firstFace->second && firstFace->second->tex == &texture
        && firstFace->second->numVerts == 4
        && std::fabs(firstFace->second->verts[0].tu) < 1.0e-6f
        && std::fabs(firstFace->second->verts[0].tv) < 1.0e-6f,
        "first rendered scope tile must submit the cached target texture and normalized UV origin");

    // Duplicate draws can share a phase. Allow a full 60 Hz tick before checking rotation.
    std::this_thread::sleep_for(std::chrono::milliseconds(34));
    scope.Render(&view);
    Require(g_renderer.m_rpAlphaList.size() == oldFaceCount + 242,
        "second scope frame must submit another complete 121-tile grid");
    auto secondFrameFirstFace = g_renderer.m_rpAlphaList.begin();
    std::advance(secondFrameFirstFace, static_cast<std::ptrdiff_t>(oldFaceCount + 121));
    Require(secondFrameFirstFace->second
        && std::fabs(secondFrameFirstFace->second->verts[0].tu) > 1.0e-5f,
        "scope rotation must advance UVs after a reference frame elapses");

    Require(g_renderer.m_groundDecals.empty(), "targeting scope was moved into the decal pass");
    const vector2d uv[4] = {{0, 0}, {1, 0}, {0, 1}, {1, 1}};
    ground.RenderGroundTile(view, 10, 10, 0xffffffffu, &texture, uv, true);
    Require(g_renderer.m_groundDecals.size() == 1
        && g_renderer.m_groundDecals.front().destBlend == D3DBLEND_INVSRCALPHA,
        "Graffiti tile must use normal alpha under actors");

    CTexture glyph;
    CRagEffect protector;
    protector.InitAtWorldPosition(242, {});
    const auto oldObjects = world.m_gameObjectList.size();
    const int oldSkipFrame = g_isSkipFrame;
    g_isSkipFrame = 1;
    protector.OnProcess();
    g_isSkipFrame = oldSkipFrame;
    Require(world.m_gameObjectList.size() == oldObjects + 1, "Land Protector primitive missing");
    auto* prim = dynamic_cast<CEffectPrim*>(world.m_gameObjectList.back());
    Require(prim && prim->m_type == PP_LANDPROTECTOR, "unexpected Land Protector primitive");
    prim->m_texture = {&glyph}; // A real texture handle without depending on installed map assets.
    prim->Render(&view);
    Require(g_renderer.m_groundDecals.size() == 3 && g_renderer.m_rpAlphaOPList.empty()
        && g_renderer.m_groundDecals[1].destBlend == D3DBLEND_ONE
        && g_renderer.m_groundDecals[2].face->tex == &glyph,
        "Land Protector must submit both additive triangles before sprites");
    g_renderer.m_groundDecals.clear();
    protector.DiscardPrimitive(prim);
    world.m_gameObjectList.pop_back();
    delete prim;

    g_renderer.m_rpAlphaList.resize(oldFaceCount);
    g_renderer.m_rpNullFaceListIter = g_renderer.m_rpNullFaceList.begin();
    if (oldTextureEntry == g_texMgr.m_texTable.end()) {
        g_texMgr.m_texTable.erase(cacheKey.c_str());
    } else {
        oldTextureEntry->second = oldTextureEntryValue;
    }
    texture.m_w = oldTextureWidth;
    texture.m_h = oldTextureHeight;
    texture.m_updateWidth = oldUpdateWidth;
    texture.m_updateHeight = oldUpdateHeight;
    world.m_ground = oldGround;
    world.m_attr = oldWorldAttr;
    SkillPacketReplayAccess::Restore(oldMode, oldModeType);
    g_renderer.m_renderDevice = oldRenderDevice;
    g_renderer.m_xoffset = oldXOffset;
    g_renderer.m_yoffset = oldYOffset;
    g_renderer.m_hpc = oldHpc;
    g_renderer.m_vpc = oldVpc;
    g_renderer.m_isFoggy = oldIsFoggy;
}

struct ScenarioActor {
    std::string role;
    u32 aid;
    int job;
    int cellX;
    int cellY;
};

std::vector<ScenarioActor> LoadScenarioActors(const std::string& path)
{
    std::ifstream input(path);
    Require(static_cast<bool>(input), "cannot open scenario actor setup: " + path);
    std::vector<ScenarioActor> actors;
    std::string line;
    while (std::getline(input, line)) {
        if (line.rfind("# actor\t", 0) != 0) {
            continue;
        }
        std::istringstream fields(line);
        std::string marker;
        std::string role;
        unsigned long aid = 0;
        int job = 0;
        int cellX = 0;
        int cellY = 0;
        Require(static_cast<bool>(std::getline(fields, marker, '\t'))
            && static_cast<bool>(std::getline(fields, role, '\t'))
            && static_cast<bool>(fields >> aid >> job >> cellX >> cellY),
            "actor setup row must be '# actor<TAB>role<TAB>aid job cellX cellY'");
        Require(aid <= 0xFFFFFFFFul, "scenario actor AID out of range");
        Require(role == "source" || role == "target" || role == "actor", "unsupported scenario actor role");
        actors.push_back(ScenarioActor{ role, static_cast<u32>(aid), job, cellX, cellY });
    }
    return actors;
}

std::vector<ScenarioPacket> LoadPacketSequence(const std::string& path)
{
    std::ifstream input(path);
    Require(static_cast<bool>(input), "cannot open packet sequence: " + path);
    std::vector<ScenarioPacket> packets;
    std::string line;
    while (std::getline(input, line)) {
        if (line.empty() || line[0] == '#') {
            continue;
        }
        std::istringstream fields(line);
        std::string opcodeText;
        std::string hexBytes;
        std::string comment;
        Require(static_cast<bool>(std::getline(fields, opcodeText, '\t'))
            && static_cast<bool>(std::getline(fields, hexBytes, '\t'))
            && static_cast<bool>(std::getline(fields, comment)),
            "packet sequence row must contain opcode, hexBytes, comment");
        const unsigned long parsedOpcode = std::stoul(opcodeText, nullptr, 0);
        Require(parsedOpcode <= 0xFFFF, "packet sequence opcode out of range");
        std::vector<u8> bytes = DecodeHex(hexBytes);
        Require(bytes.size() >= 2 && bytes[0] == (parsedOpcode & 0xFF)
            && bytes[1] == ((parsedOpcode >> 8) & 0xFF), "packet sequence opcode differs from packet header");
        packets.push_back(ScenarioPacket{ static_cast<u16>(parsedOpcode), std::move(bytes) });
    }
    Require(!packets.empty(), "packet sequence contains no packets");
    return packets;
}

struct Fixture {
    ReplayGameMode mode;
    CPlayer source;
    CGameActor target;
    C3dAttr attr;
    std::vector<std::unique_ptr<CGameActor>> extraActors;
    CWorld& world;
    CPlayer* oldPlayer;
    C3dAttr* oldAttr;
    const u32 oldAid;
    CMode* oldMode;
    const int oldModeType;

    explicit Fixture(const std::string& scenarioPath, bool registerRuntimeTarget = false)
        : target(), world(g_world), oldPlayer(g_world.m_player), oldAttr(g_world.m_attr), oldAid(g_session.m_aid),
          oldMode(SkillPacketReplayAccess::Current()), oldModeType(SkillPacketReplayAccess::CurrentType())
    {
        source.m_gid = 1;
        source.m_attackMotion = 1.0f;
        source.m_motionSpeed = 1.0f;
        target.m_gid = 2;
        target.m_pos = vector3d{ 1.0f, 0.0f, 0.0f };
        attr.m_width = 32;
        attr.m_height = 32;
        attr.m_zoom = 5;
        attr.m_cells.resize(32u * 32u, CAttrCell{ 7.5f, 7.5f, 7.5f, 7.5f, 0 });
        g_session.m_aid = source.m_gid;
        world.m_player = &source;
        world.m_attr = &attr;
        world.RegisterActor(&target);
        mode.m_world = &world;
        SkillPacketReplayAccess::SetCurrent(&mode);

        for (const ScenarioActor& actor : LoadScenarioActors(scenarioPath)) {
            CGameActor* configuredActor = nullptr;
            if (actor.role == "source") {
                configuredActor = &source;
                source.m_gid = actor.aid;
                g_session.m_aid = actor.aid;
            } else if (actor.role == "target") {
                configuredActor = &target;
                world.UnregisterActor(&target);
            } else {
                auto extra = std::make_unique<CGameActor>();
                configuredActor = extra.get();
                extraActors.push_back(std::move(extra));
            }
            configuredActor->m_gid = actor.aid;
            configuredActor->m_job = actor.job;
            mode.GetClientCoor(actor.cellX, actor.cellY, configuredActor->m_pos.x, configuredActor->m_pos.z);
            configuredActor->m_pos.y = attr.GetHeight(configuredActor->m_pos.x, configuredActor->m_pos.z);
            if (actor.role == "target" || actor.role == "actor") {
                world.RegisterActor(configuredActor);
            }
        }
        if (registerRuntimeTarget) {
            mode.m_runtimeActors.emplace(target.m_gid, &target);
        }
    }

    ~Fixture()
    {
        SkillPacketReplayAccess::Restore(oldMode, oldModeType);
        const auto runtimeTarget = mode.m_runtimeActors.find(target.m_gid);
        if (runtimeTarget != mode.m_runtimeActors.end() && runtimeTarget->second == &target) {
            mode.m_runtimeActors.erase(runtimeTarget);
        }
        for (const std::unique_ptr<CGameActor>& actor : extraActors) {
            world.UnregisterActor(actor.get());
        }
        world.UnregisterActor(&target);
        world.m_player = oldPlayer;
        world.m_attr = oldAttr;
        g_session.m_aid = oldAid;
    }
};

void DispatchLiteralReplayPacket(CGameModePacketRouter& router, CGameMode& mode, const char* hex)
{
    const std::vector<u8> bytes = DecodeHex(hex);
    PacketView packet{};
    int consumed = 0;
    Require(TryReadPacket(bytes.data(), static_cast<int>(bytes.size()), packet, consumed),
        "production packet reader rejected cast-announcement fixture packet");
    Require(consumed == static_cast<int>(bytes.size()), "cast-announcement packet framing left trailing bytes");
    Require(router.Dispatch(mode, packet), "default client router did not dispatch cast-announcement packet");
}

void RequireAnnouncement(CGameActor& actor, u32 before, const std::string& expected)
{
    const u32 after = GetTickCount();
    const u32 expiryOffset = static_cast<u32>(actor.m_chatTick - before);
    const u32 elapsed = static_cast<u32>(after - before);
    Require(actor.GetChatBubbleText() == expected, "skill announcement bubble text differs from skill metadata");
    Require(expiryOffset >= 5000u && expiryOffset <= elapsed + 5000u,
        "skill announcement bubble expiry is not approximately five seconds after dispatch");
    Require(actor.HasActiveChatBubble(after), "skill announcement bubble was not active after dispatch");
    Require(!actor.HasActiveChatBubble(actor.m_chatTick), "skill announcement bubble remained active at its expiry tick");
}

void ReplayCastAnnouncements(const std::string& fixturePath)
{
    g_skillMgr.EnsureLoaded();
    const SkillMetadata* fireBolt = g_skillMgr.GetSkillMetadata(19);
    Require(fireBolt != nullptr && !fireBolt->displayName.empty(),
        "real skill metadata did not provide the Fire Bolt display name");
    const std::string fireBoltText = fireBolt->displayName + " !!";

    CGameModePacketRouter router;
    RegisterDefaultGameModePacketHandlers(router);
    {
        Fixture fixture(fixturePath);
        auto& seller = fixture.target;
        seller.m_job = 5; // Merchant
        const int action = seller.m_curAction;
        // rAthena broadcasts the self-targeted ACK before shop setup. The
        // seller may cancel the dialog without sending observers any result.
        DispatchLiteralReplayPacket(router, fixture.mode, "3E0102000000020000000000000029000000000000000000");
        Require(seller.m_stateId == 0 && seller.m_curAction == action
            && !seller.m_skillRechargeEndTick && !seller.m_beginSpellEffect,
            "remote Vending started a persistent cast during shop setup");
        Require(fixture.mode.sentMessages.size() == 1 && fixture.mode.sentMessages.front().id == 99
            && fixture.mode.sentMessages.front().wparam == 41,
            "remote Vending lost the Ref skill announcement");

        const std::string board = "31010200000053686F70" + std::string(76 * 2, '0');
        DispatchLiteralReplayPacket(router, fixture.mode, board.c_str());
        Require(ro::commerce::state.shopBoards.at(2).title == "Shop" && seller.m_stateId == 0,
            "opening the shop did not preserve the board and idle pose");
        DispatchLiteralReplayPacket(router, fixture.mode, "320102000000");
        Require(!ro::commerce::state.shopBoards.count(2) && seller.m_stateId == 0,
            "closing the shop left the board or a cast pose behind");
        std::cout << "PASS remote Vending setup, board and close preserve actor pose\n";
    }
    {
        Fixture fixture(fixturePath);
        const u32 before = GetTickCount();
        DispatchLiteralReplayPacket(router, fixture.mode, "3E0101000000020000000A00140013000000000040060000");
        RequireAnnouncement(fixture.source, before, fireBoltText);
        Require(fixture.mode.sentMessages.size() == 1, "cast ACK did not send exactly one mode message99");
        const auto& sent = fixture.mode.sentMessages.back();
        Require(sent.id == 99 && sent.wparam == 19
            && sent.lparam == reinterpret_cast<msgparam_t>(&fixture.source) && sent.extra == 0,
            "cast acknowledgement mode99 tuple differs from source, skill, or normal destination extra");
        Require(fixture.target.GetChatBubbleText().empty(), "cast ACK announced on the destination instead of the caster");
        std::cout << "PASS cast-announcement timed-ordinary nonzero-target extra=0 text/expiry/source\n";
    }
    {
        Fixture fixture(fixturePath);
        fixture.mode.m_actorNameListByGID[2].name = "Fixture Target";
        const u32 before = GetTickCount();
        DispatchLiteralReplayPacket(router, fixture.mode, "3E0101000000020000000A0014004E010000000040060000");
        RequireAnnouncement(fixture.source, before, "Fixture Target !!  I love you.");
        const auto& sent = fixture.mode.sentMessages.back();
        Require(sent.id == 99 && sent.wparam == 334
            && sent.lparam == reinterpret_cast<msgparam_t>(&fixture.source) && sent.extra == 2,
            "wedding skill mode99 tuple did not carry destination AID2");
        std::cout << "PASS cast-announcement wedding334 target-name extra=2 text/expiry\n";
    }
    {
        Fixture fixture(fixturePath);
        fixture.mode.m_actorNameListByGID[2].name = "Fixture Target";
        const u32 before = GetTickCount();
        DispatchLiteralReplayPacket(router, fixture.mode, "3E0101000000020000000A0014004F010000000040060000");
        RequireAnnouncement(fixture.source, before, "Fixture Target !!  I love you.");
        Require(fixture.mode.sentMessages.size() == 1 && fixture.mode.sentMessages.back().wparam == 335
            && fixture.mode.sentMessages.back().lparam == reinterpret_cast<msgparam_t>(&fixture.source)
            && fixture.mode.sentMessages.back().extra == 2,
            "wedding skill335 announcement lost source/skill/target arguments");
        std::cout << "PASS cast-announcement wedding335 target-name extra=2 text/expiry\n";
    }
    {
        Fixture fixture(fixturePath);
        fixture.source.m_job = 1001;
        DispatchLiteralReplayPacket(router, fixture.mode, "3E0101000000020000000A00140013000000000040060000");
        Require(std::none_of(fixture.mode.sentMessages.begin(), fixture.mode.sentMessages.end(),
            [](const ReplayGameMode::SentMessage& message) { return message.id == 99; }),
            "monster cast ACK incorrectly emitted player mode message99");
        Require(fixture.source.GetChatBubbleText().empty(), "monster cast ACK incorrectly showed player bubble");
        std::cout << "PASS cast-announcement monster excluded\n";
    }
    {
        Fixture fixture(fixturePath);
        DispatchLiteralReplayPacket(router, fixture.mode, "3E0194010000020000000A00140013000000000040060000");
        Require(fixture.mode.sentMessages.empty() && fixture.source.GetChatBubbleText().empty(),
            "missing-source cast acknowledgement emitted a mode99 announcement");
        std::cout << "PASS cast-announcement unresolved-source excluded\n";
    }
    {
        Fixture fixture(fixturePath);
        DispatchLiteralReplayPacket(router, fixture.mode, "3E0101000000020000000A00140039000000000040060000");
        Require(fixture.source.IsMotionFrozen() && fixture.source.m_castFreezeEndTick,
            "skill 57 ACK did not arm a cast freeze");
        fixture.source.ClearCastMotionFreeze();
        DispatchLiteralReplayPacket(router, fixture.mode, "3E0101000000020000000A0014003E000000000040060000");
        Require(fixture.mode.sentMessages.empty() && fixture.source.GetChatBubbleText().empty(),
            "freeze skills57/62 incorrectly emitted a cast announcement");
        Require(fixture.source.IsMotionFrozen() && fixture.source.m_castFreezeEndTick,
            "skill 62 ACK did not arm a cast freeze");
        std::cout << "PASS cast-announcement freeze57/62 excluded\n";
    }
    {
        Fixture fixture(fixturePath);
        DispatchLiteralReplayPacket(router, fixture.mode, "3E0101000000020000000A00140013000000000000000000");
        Require(fixture.source.m_stateId == 0, "zero-time local cast acknowledgement was not deferred");
        DispatchLiteralReplayPacket(router, fixture.mode, "10011300000000000000");
        Require(fixture.mode.sentMessages.empty() && fixture.source.GetChatBubbleText().empty(),
            "local zero-time cast plus failure acknowledgement created an announcement");
        std::cout << "PASS cast-announcement local-zero/rejection excluded\n";
        DispatchLiteralReplayPacket(router, fixture.mode, "B90101000000");
        const u32 remoteBefore = GetTickCount();
        DispatchLiteralReplayPacket(router, fixture.mode, "3E0102000000010000000A00140013000000000000000000");
        RequireAnnouncement(fixture.target, remoteBefore, fireBoltText);
        Require(fixture.mode.sentMessages.size() == 1
            && fixture.mode.sentMessages.back().id == 99 && fixture.mode.sentMessages.back().wparam == 19
            && fixture.mode.sentMessages.back().lparam == reinterpret_cast<msgparam_t>(&fixture.target)
            && fixture.mode.sentMessages.back().extra == 0,
            "zero-time remote cast acknowledgement did not preserve the Ref announcement");
        std::cout << "PASS cast-announcement remote-zero text/expiry/source extra=0\n";
        const u32 castBefore = GetTickCount();
        DispatchLiteralReplayPacket(router, fixture.mode, "3E0101000000020000000A00140013000000000040060000");
        RequireAnnouncement(fixture.source, castBefore, fireBoltText);
        const u32 firstExpiry = fixture.source.m_chatTick;
        DispatchLiteralReplayPacket(router, fixture.mode, "B90101000000");
        Require(fixture.source.GetChatBubbleText() == fireBoltText && fixture.source.m_chatTick == firstExpiry,
            "cast cancel incorrectly cleared or renewed the existing head bubble");
        Require(fixture.source.m_beginSpellEffect == nullptr && fixture.source.m_isMotionFreezed == 0,
            "cast cancel did not clean up the cast effect/freeze");
        std::cout << "PASS cast-announcement cancel preserves bubble expiry\n";
        const u32 repeatBefore = GetTickCount();
        DispatchLiteralReplayPacket(router, fixture.mode, "3E0101000000020000000A00140013000000000040060000");
        RequireAnnouncement(fixture.source, repeatBefore, fireBoltText);
        Require(static_cast<u32>(fixture.source.m_chatTick - firstExpiry) < 5000u,
            "repeated ACK moved bubble expiry backwards");
        Require(fixture.mode.sentMessages.size() == 3, "repeated cast acknowledgements did not preserve repeated announcements");
        std::cout << "PASS cast-announcement repeat-after-cancel refreshes bubble\n";
    }
    for (const char* packet : {
        "3E0101000000020000000A00140046010000000040060000",
        "3E0101000000020000000A0014003E010000000040060000",
        "3E0101000000020000000A001400EC010000000040060000",
        "3E0101000000020000000A00140085010000000040060000" }) {
        Fixture fixture(fixturePath);
        DispatchLiteralReplayPacket(router, fixture.mode, packet);
        Require(fixture.mode.sentMessages.size() == 1 && fixture.mode.sentMessages.back().id == 99,
            "filtered skill did not reach the production head-bubble helper");
        Require(fixture.source.GetChatBubbleText().empty(), "filtered skill unexpectedly created a head bubble");
        std::cout << "PASS cast-announcement filtered-skill=" << fixture.mode.sentMessages.back().wparam << '\n';
    }
    std::cout << "CastAnnouncements metadata=FireBolt wedding=334/335 filters=4 packets=literal\n";
}

std::vector<u8> LoadOnePacket(const std::string& path, u16& expectedOpcode)
{
    std::ifstream input(path);
    Require(static_cast<bool>(input), "cannot open scenario: " + path);
    std::string line;
    while (std::getline(input, line)) {
        if (line.empty() || line[0] == '#') {
            continue;
        }
        std::istringstream fields(line);
        std::string opcode;
        std::string hexBytes;
        std::string comment;
        Require(static_cast<bool>(std::getline(fields, opcode, '\t'))
            && static_cast<bool>(std::getline(fields, hexBytes, '\t'))
            && static_cast<bool>(std::getline(fields, comment)),
            "scenario row must contain opcode, hexBytes, comment");
        const unsigned long parsedOpcode = std::stoul(opcode, nullptr, 0);
        Require(parsedOpcode <= 0xFFFF, "scenario opcode out of range");
        expectedOpcode = static_cast<u16>(parsedOpcode);
        std::vector<u8> bytes = DecodeHex(hexBytes);
        const std::size_t expectedLength = expectedOpcode == 0x011A ? 15u : (expectedOpcode == 0x0117 ? 18u : 31u);
        Require(bytes.size() == expectedLength, "scenario packet length does not match its active opcode layout");
        Require(input.peek() == std::char_traits<char>::eof(), "scenario must contain one packet");
        return bytes;
    }
    throw std::runtime_error("scenario contains no packets");
}

void ReplayScenario(const std::string& path)
{
    u16 expectedOpcode = 0;
    const std::vector<u8> bytes = LoadOnePacket(path, expectedOpcode);
    const u16 skillId = static_cast<u16>(bytes[2]) | (static_cast<u16>(bytes[3]) << 8);
    Require(skillId == 5 || skillId == 19 || skillId == 28 || skillId == 34 || skillId == 46 || skillId == 70
        || skillId == 83
        || skillId == 89 || skillId == 136 || skillId == 137 || skillId == 271,
        "runtime replay only has Ref assertions for skills 5, 19, 28, 34, 46, 70, 83, 89, 136, 137, and 271");
    Fixture fixture(path);

    CGameModePacketRouter router;
    RegisterDefaultGameModePacketHandlers(router);

    PacketView packet{};
    int consumed = 0;
    Require(TryReadPacket(bytes.data(), static_cast<int>(bytes.size()), packet, consumed),
        "production packet reader rejected Bash fixture");
    Require(packet.packetId == expectedOpcode && (packet.packetId == 0x0114 || packet.packetId == 0x0117 || packet.packetId == 0x011A),
        "scenario opcode does not match an active skill packet route");
    Require(consumed == static_cast<int>(bytes.size()), "packet reader left trailing scenario bytes");
    Require(router.Dispatch(fixture.mode, packet), "default client router did not dispatch skill packet");
    const u32 replayStartTick = timeGetTime();

    const std::size_t expectedTargetWbaCount = skillId == 46 ? 2u
        : ((skillId == 28 || skillId == 34 || skillId == 70 || skillId == 83 || skillId == 89 || skillId == 271) ? 0u : (skillId == 136 ? 4u : 1u));
    const std::size_t expectedSelfWbaCount = skillId == 136 ? 3u : 0u;
    const std::size_t expectedWbaCount = skillId == 271 ? 1u : expectedTargetWbaCount + expectedSelfWbaCount;
    Require(fixture.target.m_willBeAttackedList.size() == expectedTargetWbaCount,
        "skill packet enqueued an unexpected number of target WBAs");
    Require(fixture.source.m_willBeAttackedList.size() == expectedSelfWbaCount,
        "skill packet enqueued an unexpected number of source/self WBAs");
    std::vector<WBA> queuedHits(fixture.target.m_willBeAttackedList.begin(),
        fixture.target.m_willBeAttackedList.end());
    std::vector<WBA> queuedSelfHits(fixture.source.m_willBeAttackedList.begin(),
        fixture.source.m_willBeAttackedList.end());
    for (const WBA& hit : queuedHits) {
        Require(hit.sourceSkillId == skillId && hit.damage == 100 && hit.effectLevel == 5,
            "WBA skill, per-hit damage, or level differs from packet/Ref fields");
    }
    if (skillId == 5) {
        Require(queuedHits[0].message == 96 && queuedHits[0].effectId1 == -1 && queuedHits[0].effectId2 == -1,
            "Bash WBA message/effect fields differ from Ref skill action");
    } else if (skillId == 19) {
        Require(queuedHits[0].message == 39 && queuedHits[0].effectId1 == 49 && queuedHits[0].effectId2 == -1,
            "Fire Bolt WBA message/effect fields differ from Ref action-4 target-skill path");
    } else if (skillId == 46) {
        Require(queuedHits[0].message == 111 && queuedHits[0].effectId1 == 0 && queuedHits[0].effectId2 == 1,
            "Double Strafe first WBA differs from Ref action-9 path");
        Require(queuedHits[1].message == 111 && queuedHits[1].effectId1 == 0 && queuedHits[1].effectId2 == -1,
            "Double Strafe follow-up WBA differs from Ref multi-hit path");
        Require(queuedHits[1].time - queuedHits[0].time == 200,
            "Double Strafe follow-up WBA delay differs from executable doubleAttackTerm");
    } else if (skillId == 136) {
        for (const WBA& hit : queuedHits) {
            Require(hit.message == 111 && hit.effectId2 == 122 && hit.damage == 100 && hit.effectLevel == 5,
                "Sonic Blow target WBA fields differ from Ref multi-hit path");
        }
        Require(queuedHits[0].effectId1 == 0 && queuedHits[1].effectId1 == 0
            && queuedHits[2].effectId1 == 0 && queuedHits[3].effectId1 == 1,
            "Sonic Blow target hit effect1 sequence differs from Ref fourth-hit branch");
        for (const WBA& hit : queuedSelfHits) {
            Require(hit.message == 108 && hit.effectId1 == 0 && hit.effectId2 == 122
                && hit.damage == 100 && hit.effectLevel == 5,
                "Sonic Blow self WBA fields differ from Ref attack-animation path");
        }
        Require(queuedHits[1].time - queuedHits[0].time == 200
            && queuedHits[2].time - queuedHits[1].time == 200
            && queuedHits[3].time - queuedHits[2].time == 200,
            "Sonic Blow target hit intervals differ from executable doubleAttackTerm");
    } else if (skillId == 137) {
        Require(queuedHits[0].message == 39 && queuedHits[0].effectId1 == 0 && queuedHits[0].effectId2 == 132,
            "Grimtooth WBA message/effect fields differ from Ref action-4 path: msg="
                + std::to_string(queuedHits[0].message) + " effects="
                + std::to_string(queuedHits[0].effectId1) + "/" + std::to_string(queuedHits[0].effectId2));
    } else if (skillId == 271) {
        Require(queuedHits.empty(), "Asura Strike must dispatch its hit immediately instead of enqueuing a WBA");
    }

    std::vector<u32> expectedDelays;
    for (const WBA& hit : queuedHits) {
        expectedDelays.push_back(hit.time - replayStartTick);
    }
    std::vector<u32> expectedSelfDelays;
    for (const WBA& hit : queuedSelfHits) {
        expectedSelfDelays.push_back(hit.time - replayStartTick);
    }

    std::vector<u32> deliveredAtElapsedMs;
    std::vector<u32> deliveryStepMs;
    std::vector<u32> selfDeliveredAtElapsedMs;
    std::vector<u32> selfDeliveryStepMs;
    std::size_t previousQueueSize = fixture.target.m_willBeAttackedList.size();
    std::size_t previousSelfQueueSize = fixture.source.m_willBeAttackedList.size();
    u32 previousStepElapsedMs = 0;
    for (unsigned int worldTick = 24;
        (!fixture.target.m_willBeAttackedList.empty() || !fixture.source.m_willBeAttackedList.empty()) && worldTick <= 3000;
        worldTick += 24) {
        std::this_thread::sleep_for(std::chrono::milliseconds(24));
        fixture.target.ProcessWillBeAttacked();
        fixture.source.ProcessWillBeAttacked();
        const u32 elapsedMs = timeGetTime() - replayStartTick;
        const u32 stepMs = elapsedMs - previousStepElapsedMs;
        const std::size_t currentQueueSize = fixture.target.m_willBeAttackedList.size();
        const std::size_t currentSelfQueueSize = fixture.source.m_willBeAttackedList.size();
        while (previousQueueSize > currentQueueSize) {
            deliveredAtElapsedMs.push_back(elapsedMs);
            deliveryStepMs.push_back(stepMs);
            --previousQueueSize;
        }
        while (previousSelfQueueSize > currentSelfQueueSize) {
            selfDeliveredAtElapsedMs.push_back(elapsedMs);
            selfDeliveryStepMs.push_back(stepMs);
            --previousSelfQueueSize;
        }
        previousStepElapsedMs = elapsedMs;
    }
    Require(fixture.target.m_willBeAttackedList.empty() && fixture.source.m_willBeAttackedList.empty(),
        "skill source/target WBA queues were not fully delivered");
    Require(deliveredAtElapsedMs.size() == expectedDelays.size(),
        "WBA delivery count differs from expected real-time 24 ms polling steps");
    for (std::size_t index = 0; index < deliveredAtElapsedMs.size(); ++index) {
        Require(deliveredAtElapsedMs[index] >= expectedDelays[index]
            && deliveredAtElapsedMs[index] <= expectedDelays[index] + deliveryStepMs[index] + 24,
            "WBA delivery elapsed time outside polling-step window: delay=" + std::to_string(expectedDelays[index])
                + " step=" + std::to_string(deliveryStepMs[index])
                + " actual=" + std::to_string(deliveredAtElapsedMs[index]));
    }
    Require(selfDeliveredAtElapsedMs.size() == expectedSelfDelays.size(),
        "source/self WBA delivery count differs from expected 24 ms polling steps");
    for (std::size_t index = 0; index < selfDeliveredAtElapsedMs.size(); ++index) {
        Require(selfDeliveredAtElapsedMs[index] >= expectedSelfDelays[index]
            && selfDeliveredAtElapsedMs[index] <= expectedSelfDelays[index] + selfDeliveryStepMs[index] + 24,
            "source/self WBA delivery elapsed time outside polling-step window");
    }

    const std::string logPath = "log/debug_midgard_" + std::to_string(GetCurrentProcessId()) + ".log";
    std::ifstream runtimeLog(logPath);
    Require(static_cast<bool>(runtimeLog), "production runtime log was not created");
    std::string logLine;
    struct WbaLogEntry {
        int message;
        int skill;
        int effect1;
        int effect2;
        unsigned int delivery;
        int damage;
        int level;
        std::string wave;
    };
    std::vector<WbaLogEntry> wbaEvents;
    while (std::getline(runtimeLog, logLine)) {
        unsigned long processId = 0;
        unsigned long logTick = 0;
        int parsedMessage = 0;
        int parsedSkill = 0;
        int parsedEffect1 = 0;
        int parsedEffect2 = 0;
        unsigned int delivery = 0;
        int parsedDamage = 0;
        int parsedLevel = 0;
        char parsedWave[128]{};
        if (std::sscanf(logLine.c_str(),
                "[pid:%lu t:%lu] [WBA] msg=%d skill=%d effect=%d/%d wave=%127s delivery=%u damage=%d level=%d",
                &processId,
                &logTick,
                &parsedMessage,
                &parsedSkill,
                &parsedEffect1,
                &parsedEffect2,
                parsedWave,
                &delivery,
                &parsedDamage,
                &parsedLevel) == 10
            && processId == GetCurrentProcessId()) {
            wbaEvents.push_back(WbaLogEntry{
                parsedMessage, parsedSkill, parsedEffect1, parsedEffect2,
                delivery, parsedDamage, parsedLevel, parsedWave });
        }
    }
    Require(wbaEvents.size() == expectedWbaCount, "runtime log has an unexpected number of WBA events");
    for (std::size_t index = 0; index < wbaEvents.size(); ++index) {
        const WbaLogEntry& event = wbaEvents[index];
        const int expectedDamage = skillId == 271 ? 1000 : 100;
        const char* expectedWave = event.message == 108 ? "(none)"
            : (skillId == 5 ? "_enemy_hit_normal2.wav" : "player_clothes.wav");
        Require(event.skill == skillId && event.damage == expectedDamage && event.level == 5
            && event.wave == expectedWave,
            "production WBA log skill/damage/level/wave differs from Ref walk-through");
        if (skillId == 5) {
            Require(event.message == 96 && event.effect1 == -1 && event.effect2 == -1,
                "Bash production WBA log differs from Ref walk-through");
        } else if (skillId == 19) {
            Require(event.message == 39 && event.effect1 == 49 && event.effect2 == -1,
                "Fire Bolt production WBA log differs from Ref action-4 path");
        } else if (skillId == 136) {
            if (event.message == 108) {
                Require(event.effect1 == 0 && event.effect2 == 122,
                    "Sonic Blow self WBA runtime trace differs from Ref");
            } else {
                Require(event.message == 111 && event.effect2 == 122,
                    "Sonic Blow target WBA runtime trace differs from Ref");
            }
        } else if (skillId == 271) {
            Require(event.message == 39 && event.effect1 == 0 && event.effect2 == -1,
                "Asura Strike immediate WBA differs from Ref action-4 path");
        } else if (skillId == 137) {
            Require(event.message == 39 && event.effect1 == 0 && event.effect2 == 132,
                "Grimtooth production WBA log differs from Ref action-4 path");
        } else if (index == 0) {
            Require(event.message == 111 && event.effect1 == 0 && event.effect2 == 1,
                "Double Strafe first production WBA log differs from Ref walk-through");
        } else {
            Require(event.message == 111 && event.effect1 == 0 && event.effect2 == -1,
                "Double Strafe second production WBA log differs from Ref walk-through");
        }
        u32 deliveredElapsedMs = 0;
        if (skillId == 271) {
            Require(event.delivery != 0, "Asura Strike runtime WBA log has no scheduled motion timestamp");
        } else if (event.message == 108) {
            const std::size_t selfIndex = static_cast<std::size_t>(std::count_if(wbaEvents.begin(),
                wbaEvents.begin() + static_cast<std::ptrdiff_t>(index),
                [](const WbaLogEntry& previous) { return previous.message == 108; }));
            Require(event.delivery == queuedSelfHits[selfIndex].time,
                "runtime self WBA log timestamp differs from queued hit");
            deliveredElapsedMs = selfDeliveredAtElapsedMs[selfIndex];
        } else {
            const std::size_t targetIndex = static_cast<std::size_t>(std::count_if(wbaEvents.begin(),
                wbaEvents.begin() + static_cast<std::ptrdiff_t>(index),
                [](const WbaLogEntry& previous) { return previous.message != 108; }));
            Require(event.delivery == queuedHits[targetIndex].time,
                "runtime target WBA log timestamp differs from queued hit");
            deliveredElapsedMs = deliveredAtElapsedMs[targetIndex];
        }
        std::cout << "WBA msg=" << event.message
            << " skill=" << event.skill
            << " effectId1=" << event.effect1
            << " effectId2=" << event.effect2
            << " wave=" << event.wave
            << " deliveredElapsedMs=" << deliveredElapsedMs
            << " (runtime=" << event.delivery << ")\n";
    }

    if (skillId == 28) {
        const int healValue = static_cast<int>(ReadU16LE(bytes.data() + 4));
        const int expectedHealEffect = healValue < 200 ? 7 : (healValue < 2000 ? 312 : (healValue < 4000 ? 313 : 325));
        runtimeLog.clear();
        runtimeLog.seekg(0);
        bool foundHealEffect = false;
        bool foundHealNumber = false;
        while (std::getline(runtimeLog, logLine)) {
            foundHealEffect = foundHealEffect || logLine.find("[REPLAY] LaunchEffect id=" + std::to_string(expectedHealEffect) + " actor=2") != std::string::npos;
            foundHealNumber = foundHealNumber || logLine.find("[REPLAY] SendMsg88 actor=2 value=" + std::to_string(healValue) + " color=-16711936 kind=114") != std::string::npos;
        }
        Require(foundHealEffect, "Heal 28 amount threshold did not launch its Ref effect on target");
        Require(foundHealNumber, "Heal 28 packet did not send Ref damage-number message88");
        std::cout << "Heal skill=28 value=" << healValue << " effect=" << expectedHealEffect
            << " target=2 message=88 color=-16711936 kind=114\n";
    } else if (skillId == 34) {
        runtimeLog.clear();
        runtimeLog.seekg(0);
        bool foundBlessingEffect = false;
        while (std::getline(runtimeLog, logLine)) {
            foundBlessingEffect = foundBlessingEffect || logLine.find("[REPLAY] LaunchEffect id=42 actor=2") != std::string::npos;
        }
        Require(foundBlessingEffect, "Blessing 34 success packet did not launch Ref effect42 on target");
        std::cout << "Buff skill=34 effect=42 target=2\n";
    } else if (skillId == 70 || skillId == 83 || skillId == 89) {
        runtimeLog.clear();
        runtimeLog.seekg(0);
        const int expectedEffect = skillId == 70 ? 83 : (skillId == 83 ? 92 : 89);
        const std::string expectedPlace = "[REPLAY] PlaceEffect id=" + std::to_string(expectedEffect)
            + " lastTime=";
        bool foundGroundEffect = false;
        while (std::getline(runtimeLog, logLine)) {
            if (logLine.find(expectedPlace) != std::string::npos) {
                const float expectedX = (10.0f - 16.0f) * 5.0f + 2.5f;
                const float expectedZ = (20.0f - 16.0f) * 5.0f + 2.5f;
                std::ostringstream expectedPosition;
                expectedPosition << std::fixed << std::setprecision(3)
                    << "extra=0 pos=(" << expectedX << ",7.500," << expectedZ << ")";
                foundGroundEffect = logLine.find(expectedPosition.str()) != std::string::npos;
            }
        }
        Require(foundGroundEffect, "ground-skill packet did not place the Ref-mapped effect at the packet cell and attr height");
        if (skillId == 83) {
            Require(fixture.source.m_curAction == 88,
                "Meteor Storm did not take the Ref action-88 special branch");
        }
        std::cout << "GroundSkill skill=" << skillId << " effect=" << expectedEffect << " cell=(10,20) pos=(-27.500,7.500,22.500)\n";
    }
}

void ReplaySkillCastCancel(const std::string& path)
{
    const std::vector<ScenarioPacket> packets = LoadPacketSequence(path);
    Require(packets.size() == 1 && packets[0].opcode == 0x01B9 && packets[0].bytes.size() == 6,
        "skill cast cancel scenario requires one 6-byte 0x01B9 packet");
    Fixture fixture(path);
    fixture.source.SendMsg(&fixture.source, 85, 7, 1000, 0);
    fixture.source.SendMsg(&fixture.source, 86, 49, 1000, 0);
    Require(fixture.source.m_beginSpellEffect != nullptr && fixture.source.m_magicTargetEffect != nullptr
        && fixture.source.m_effectList.size() == 2,
        "cast-cancel fixture failed to seed begin-spell and magic-target effects");

    CGameModePacketRouter router;
    RegisterDefaultGameModePacketHandlers(router);
    PacketView packet{};
    int consumed = 0;
    Require(TryReadPacket(packets[0].bytes.data(), static_cast<int>(packets[0].bytes.size()), packet, consumed),
        "production packet reader rejected cast-cancel packet");
    Require(packet.packetId == 0x01B9 && consumed == static_cast<int>(packets[0].bytes.size()),
        "cast-cancel packet framing differs from scenario metadata");
    Require(router.Dispatch(fixture.mode, packet), "default client router did not dispatch cast-cancel packet");
    Require(fixture.source.m_beginSpellEffect == nullptr && fixture.source.m_magicTargetEffect == nullptr
        && fixture.source.m_effectList.empty(),
        "cast-cancel packet did not clear both attached skill effects");

    std::ifstream runtimeLog("log/debug_midgard_" + std::to_string(GetCurrentProcessId()) + ".log");
    Require(static_cast<bool>(runtimeLog), "production runtime log was not created for cast cancel");
    std::vector<int> actorMessages;
    std::string logLine;
    while (std::getline(runtimeLog, logLine)) {
        unsigned int actorAid = 0;
        int message = 0;
        if (std::sscanf(logLine.c_str(), "[pid:%*u t:%*u] [REPLAY] ActorMsg actor=%u msg=%d", &actorAid, &message) == 2
            && actorAid == fixture.source.m_gid) {
            actorMessages.push_back(message);
        }
    }
    Require(actorMessages == std::vector<int>({ 84, 87, 83 }),
        "cast-cancel actor message order differs from Ref (expected84,87,83)");
    std::cout << "SkillCastCancel opcode=0x01B9 messages=84,87,83 attachedEffectsCleared=2\n";
}

bool IsSkillFailAckScenario(const std::string& path)
{
    const std::vector<ScenarioPacket> packets = LoadPacketSequence(path);
    return !packets.empty() && packets.front().opcode == 0x0110;
}

void ReplaySkillFailAck(const std::string& path)
{
    const std::vector<ScenarioPacket> packets = LoadPacketSequence(path);
    Require(packets.size() == 27 && std::all_of(packets.begin(), packets.end(), [](const ScenarioPacket& packet) {
        return packet.opcode == 0x0110 && packet.bytes.size() == 10;
    }), "skill-failure acknowledgement replay requires twenty-seven fixed 10-byte 0x0110 packets");
    Fixture fixture(path);
    CGameModePacketRouter router;
    RegisterDefaultGameModePacketHandlers(router);
    g_session.m_isSkillFail = 1;
    fixture.mode.m_isReqEmotion = 1;
    auto oversized = packets.front().bytes;
    oversized.push_back(0);
    fixture.source.SetState(8);
    fixture.source.m_isMotionFreezed = 1;
    Require(router.Dispatch(fixture.mode, {0x0110, 11, oversized.data()})
        && fixture.source.m_isMotionFreezed == 1 && fixture.source.m_stateId == 8
        && fixture.mode.m_isReqEmotion == 1,
        "oversized 0x0110 changed player motion or pending emotion");
    for (std::size_t index = 0; index < packets.size(); ++index) {
        if (index >= 10 && index <= 12) {
            g_session.m_isSkillFail = 0;
        } else {
            g_session.m_isSkillFail = 1;
        }
        fixture.source.SetState(8);
        fixture.source.m_isMotionFreezed = 1;
        if (index == 14) {
            fixture.mode.m_isReqEmotion = 1;
        }
        PacketView packet{};
        int consumed = 0;
        Require(TryReadPacket(packets[index].bytes.data(), static_cast<int>(packets[index].bytes.size()), packet, consumed),
            "production packet reader rejected skill-failure acknowledgement");
        Require(packet.packetId == 0x0110 && consumed == 10,
            "skill-failure acknowledgement framing differs from packetver23");
        Require(router.Dispatch(fixture.mode, packet), "default client router did not dispatch 0x0110");
        Require(fixture.source.m_isMotionFreezed == 0,
            "0x0110 did not clear local-player motion freeze for every result value");
        Require(fixture.source.m_stateId == (packets[index].bytes[8] == 0 ? 0 : 8),
            "0x0110 did not restrict cast-pose reset to a rejected result");
        if (index == 14) {
            Require(fixture.mode.m_isReqEmotion == 0,
                "skill1 cause0 btype1 did not clear the pending emotion request");
        }
    }
    g_session.m_isSkillFail = 1;

    const std::vector<int> expectedNoticeIds = {
        0xCA, 0xCB, 0x328, 0xDB, 0xE9, 0xEF, 0xF6, 0xF7, 0x244, 0x11D,
        0xA0, 0xD6, 0xCD, 0xCF, 0x17F, 0x518, 0x518, 0xCC, -1, -1
    };
    std::ifstream runtimeLog("log/debug_midgard_" + std::to_string(GetCurrentProcessId()) + ".log");
    Require(static_cast<bool>(runtimeLog), "production runtime log was not created for 0x0110 replay");
    std::vector<int> actualNoticeIds;
    std::string logLine;
    constexpr const char* noticePrefix = "[GameMode] skill fail notice msgId=";
    const std::string requiredItemText = g_ttemmgr.GetDisplayName(678, true, false) + " required.";
    const std::string requiredEquipmentText = g_ttemmgr.GetDisplayName(2301, true, false)
        + " must be equipped to use this skill.";
    bool foundRequiredItem = false;
    while (std::getline(runtimeLog, logLine)) {
        const std::size_t marker = logLine.find(noticePrefix);
        if (marker != std::string::npos) {
            actualNoticeIds.push_back(std::stoi(logLine.substr(marker + std::strlen(noticePrefix))));
            if (logLine.find(requiredItemText, marker) != std::string::npos) foundRequiredItem = true;
        }
    }
    Require(actualNoticeIds == expectedNoticeIds,
        "0x0110 Ref message IDs or cause/skill-fail gates differ from the expected source order");
    Require(foundRequiredItem, "0x0110 cause 71 did not use the separate item ID and signed quantity");
    const auto& chatEvents = g_windowMgr.GetChatEvents();
    Require(std::count_if(chatEvents.begin(), chatEvents.end(), [&](const auto& event) {
        return event.text == requiredItemText;
    }) == 1, "0x0110 cause 71 did not deliver exactly one item requirement to chat");
    Require(std::count_if(chatEvents.begin(), chatEvents.end(), [&](const auto& event) {
        return event.text == requiredEquipmentText;
    }) == 1, "0x0110 cause 72 did not deliver exactly one equipment requirement to chat");
    // Epiclesis reports the first missing ingredient, one per cast.
    const std::pair<u8,const char*> dedicated[] = {
        {14,"Ancilla required."}, {13,"Holy Water required."}, {24,"Paint Brush required."},
        {34,"Kunai must be equipped to use this skill."}, {37,"Cannon Ball required."},
        {43,"Guillotine Cross poison required."}, {84,"More bullets required."},
        {90,"Bullets required."}, {91,"Arrows required."}
    };
    for (const auto& [cause,text] : dedicated) {
        const auto before = g_windowMgr.GetChatEvents().size();
        std::array<u8,10> ack{0x10,1,0xfc,7,0,0,0,0,0,cause};
        Require(router.Dispatch(fixture.mode,{0x0110,10,ack.data()}), "0x0110 requirement rejected");
        const auto& events = g_windowMgr.GetChatEvents();
        Require(events.size() == before+1 && events.back().text == text,
            "Missing or duplicate dedicated item failure notice");
    }
    std::cout << "SkillFailAck opcode=0x0110 packets=" << packets.size() << " notices=" << actualNoticeIds.size()
        << " motionUnfreeze=" << packets.size() << " emotionRequestCleared=1 requiredItem=1\n";
}

bool IsGroundArrowShowerScenario(const std::string& path)
{
    const std::vector<ScenarioPacket> packets = LoadPacketSequence(path);
    return packets.size() == 1 && packets[0].opcode == 0x0117 && packets[0].bytes.size() == 18
        && ReadU16LE(packets[0].bytes.data() + 2) == 47;
}

void ReplayGroundArrowShower(const std::string& path)
{
    const std::vector<ScenarioPacket> packets = LoadPacketSequence(path);
    Require(packets.size() == 1 && packets[0].opcode == 0x0117 && packets[0].bytes.size() == 18
        && ReadU16LE(packets[0].bytes.data() + 2) == 47,
        "Arrow Shower replay requires one 18-byte skill-47 0x0117 packet");
    Fixture fixture(path);
    CGameModePacketRouter router;
    RegisterDefaultGameModePacketHandlers(router);
    PacketView packet{};
    int consumed = 0;
    Require(TryReadPacket(packets[0].bytes.data(), static_cast<int>(packets[0].bytes.size()), packet, consumed),
        "production packet reader rejected Arrow Shower ground-skill packet");
    Require(router.Dispatch(fixture.mode, packet), "default client router did not dispatch Arrow Shower ground-skill packet");

    std::vector<vector3d> actualTargets;
    for (CGameObject* object : fixture.world.m_gameObjectList) {
        if (CArrowEffect* arrow = dynamic_cast<CArrowEffect*>(object)) {
            actualTargets.push_back(arrow->TargetPosition());
        }
    }
    for (auto it = fixture.world.m_gameObjectList.begin(); it != fixture.world.m_gameObjectList.end();) {
        CGameObject* object = *it;
        if (dynamic_cast<CArrowEffect*>(object) != nullptr) {
            delete object;
            it = fixture.world.m_gameObjectList.erase(it);
        } else {
            ++it;
        }
    }

    const std::vector<vector3d> expectedTargets = {
        { 2.5f, -2.5f, 2.5f },
        { -22.5f, -2.5f, 22.5f },
        { -22.5f, -2.5f, 27.5f },
        { -22.5f, -2.5f, 17.5f },
        { -32.5f, -2.5f, 22.5f },
        { -32.5f, -2.5f, 27.5f },
        { -32.5f, -2.5f, 17.5f },
        { -27.5f, -2.5f, 27.5f },
        { -27.5f, -2.5f, 17.5f },
    };
    bool targetsMatch = actualTargets.size() == expectedTargets.size();
    for (std::size_t index = 0; targetsMatch && index < expectedTargets.size(); ++index) {
        targetsMatch = std::fabs(actualTargets[index].x - expectedTargets[index].x) < 0.001f
            && std::fabs(actualTargets[index].y - expectedTargets[index].y) < 0.001f
            && std::fabs(actualTargets[index].z - expectedTargets[index].z) < 0.001f;
    }
    if (!targetsMatch) {
        std::ostringstream actual;
        actual << "Arrow Shower targets expected=9 actual=" << actualTargets.size();
        for (const vector3d& target : actualTargets) {
            actual << " (" << target.x << ',' << target.y << ',' << target.z << ')';
        }
        Require(false, actual.str());
    }
    std::cout << "GroundSkill skill=47 arrows=9 cell=(10,20) offsets=8 hideTime=18 processedTargets=source-plus-neighbors\n";
}

bool IsSkillDamageExtendedExtraScenario(const std::string& path)
{
    const std::vector<ScenarioPacket> packets = LoadPacketSequence(path);
    if (packets.size() != 1 || packets[0].opcode != 0x01DE || packets[0].bytes.size() != 33) {
        return false;
    }
    const u16 skillId = ReadU16LE(packets[0].bytes.data() + 2);
    return skillId == 141 || skillId == 662;
}

bool IsSkillDamagePositionScenario(const std::string& path)
{
    const std::vector<ScenarioPacket> packets = LoadPacketSequence(path);
    return packets.size() == 2 && packets[0].opcode == 0x011F && packets[0].bytes.size() == 16
        && packets[1].opcode == 0x0115 && packets[1].bytes.size() == 35;
}

void ReplaySkillDamagePosition(const std::string& path)
{
    const std::vector<ScenarioPacket> packets = LoadPacketSequence(path);
    Require(packets.size() == 2 && packets[0].opcode == 0x011F && packets[1].opcode == 0x0115
        && packets[1].bytes.size() == 35, "position-skill replay requires unit entry and one 35-byte 0x0115 packet");
    Fixture fixture(path);
    CGameModePacketRouter router;
    RegisterDefaultGameModePacketHandlers(router);
    for (const ScenarioPacket& item : packets) {
        PacketView packet{};
        int consumed = 0;
        Require(TryReadPacket(item.bytes.data(), static_cast<int>(item.bytes.size()), packet, consumed),
            "production packet reader rejected position-skill replay packet");
        Require(packet.packetId == item.opcode && consumed == static_cast<int>(item.bytes.size()),
            "position-skill packet framing differs from scenario metadata");
        Require(router.Dispatch(fixture.mode, packet), "default client router did not dispatch position-skill packet");
    }
    CSkill* source = fixture.world.GetSkillByAID(100);
    Require(source != nullptr && source->m_job == 133, "0x011F did not create source skill unit AID100/job133");
    Require(fixture.target.m_willBeAttackedList.size() == 3, "0x0115 div=3 did not enqueue three unit hit updates");
    int runningDamage = 10;
    for (WBA& hit : fixture.target.m_willBeAttackedList) {
        Require(hit.targetGid == 100 && hit.tCellX == 12 && hit.tCellY == 23
            && hit.effectId1 == 49 && hit.effectLevel == 2 && hit.damage == 10 && hit.message == 111,
            "0x0115 position, source, damage, level or Ref unit-hit effect was not preserved");
        Require(hit.cumulativeDamage == runningDamage && std::abs(hit.attackedSpeedFactor - 1.0f) < 0.001f,
            "0x0115 hit queue mixed up the cumulative damage and reaction speed");
        hit.time = 0;
        runningDamage += 10;
    }
    fixture.target.m_isPc = 1;
    fixture.target.ProcessWillBeAttacked();
    Require(fixture.target.m_willBeAttackedList.empty() && fixture.target.m_baseAction == 48,
        "0x0115 cumulative hits did not play the target's reaction pose");
    std::cout << "SkillDamagePosition opcode=0x0115 source=unit:100 skill=18 target=2 cell=(12,23) damage=30 div=3\n";
}

void ReplaySkillMessagePacket(const std::string& path)
{
    const std::vector<ScenarioPacket> packets = LoadPacketSequence(path);
    Require(packets.size() == 14, "0215 replay requires all selected messages and the three unmapped IDs");
    std::vector<u8> stream;
    for (const ScenarioPacket& item : packets) {
        Require(item.opcode == 0x0215 && item.bytes.size() == 6,
            "0215 replay packet must be a fixed six-byte frame");
        stream.insert(stream.end(), item.bytes.begin(), item.bytes.end());
    }

    Fixture fixture(path);
    g_windowMgr.ClearChatEvents();
    CGameModePacketRouter router;
    RegisterDefaultGameModePacketHandlers(router);
    PacketView incomplete{};
    int incompleteLength = 0;
    Require(!TryReadPacket(stream.data(), 5, incomplete, incompleteLength),
        "0215 framing accepted an incomplete message ID");
    size_t offset = 0;
    int dispatched = 0;
    while (offset < stream.size()) {
        PacketView packet{};
        int consumed = 0;
        Require(TryReadPacket(stream.data() + offset, static_cast<int>(stream.size() - offset), packet, consumed),
            "production packet reader rejected coalesced 0215 stream");
        Require(packet.packetId == 0x0215 && consumed == 6,
            "0215 framing consumed bytes from the following coalesced frame");
        Require(router.Dispatch(fixture.mode, packet), "default client router did not dispatch 0215 frame");
        offset += static_cast<size_t>(consumed);
        ++dispatched;
    }
    const auto& events = g_windowMgr.GetChatEvents();
    Require(dispatched == static_cast<int>(packets.size()) && offset == stream.size(),
        "coalesced 0215 stream boundary was not preserved");
    constexpr std::array<std::string_view, 11> expected{
        "All abnormal status effects have been removed.",
        "You will be immune to abnormal status effects for the next minute.",
        "Your Max HP will stay increased for the next minute.",
        "Your Max SP will stay increased for the next minute.",
        "All of your Stats will stay increased for the next minute.",
        "Your weapon will remain blessed with Holy power for the next minute.",
        "Your armor will remain blessed with Holy power for the next minute.",
        "Your Defense will stay increased for the next 10 seconds.",
        "Your Attack strength will be increased for the next minute.",
        "Your Accuracy and Flee Rate will be increased for the next minute.",
        "This target is fully coated, so Full Strip will not work."
    };
    Require(events.size() == expected.size(), "unknown 0215 ID changed the transcript");
    for (size_t i = 0; i < expected.size(); ++i) {
        Require(events[i].text == expected[i], "0215 notice text or dispatch order differs");
    }
    std::cout << "SkillMessage opcode=0x0215 frames=14 mappedNotices=11 coalescedBoundary=preserved\n";
}

void ReplaySkillDamageExtendedExtra(const std::string& path)
{
    const std::vector<ScenarioPacket> packets = LoadPacketSequence(path);
    Require(packets.size() == 1 && packets[0].opcode == 0x01DE && packets[0].bytes.size() == 33,
        "extended skill damage replay requires one 33-byte 0x01DE packet");
    const u16 skillId = ReadU16LE(packets[0].bytes.data() + 2);
    const int expectedEffect = skillId == 662 ? 372 : 129;
    Require(skillId == 662 || (skillId == 141 && ReadU16LE(packets[0].bytes.data() + 28) == 0xFFFF),
        "extended skill damage replay supports skill662 or skill141 with level0xFFFF");

    Fixture fixture(path);
    CGameModePacketRouter router;
    RegisterDefaultGameModePacketHandlers(router);
    PacketView packet{};
    int consumed = 0;
    Require(TryReadPacket(packets[0].bytes.data(), static_cast<int>(packets[0].bytes.size()), packet, consumed),
        "production packet reader rejected extended skill damage packet");
    Require(packet.packetId == 0x01DE && consumed == static_cast<int>(packets[0].bytes.size()),
        "extended skill damage packet framing differs from scenario metadata");
    Require(router.Dispatch(fixture.mode, packet), "default client router did not dispatch extended skill damage packet");

    const bool targetEffectAttached = std::any_of(fixture.target.m_effectList.begin(), fixture.target.m_effectList.end(),
        [expectedEffect](const CRagEffect* effect) {
            return effect != nullptr && effect->GetEffectType() == expectedEffect;
        });
    std::ifstream runtimeLog("log/debug_midgard_" + std::to_string(GetCurrentProcessId()) + ".log");
    Require(static_cast<bool>(runtimeLog), "production runtime log was not created for extended skill damage");
    const std::string expectedLaunch = "[REPLAY] LaunchEffect id=" + std::to_string(expectedEffect) + " actor=2";
    std::string logLine;
    bool targetLaunchLogged = false;
    while (std::getline(runtimeLog, logLine)) {
        targetLaunchLogged = targetLaunchLogged || logLine.find(expectedLaunch) != std::string::npos;
    }
    Require(targetEffectAttached && targetLaunchLogged,
        "0x01DE Ref special-skill branch did not attach its expected effect to target AID2");
    std::cout << "SkillDamageExtended opcode=0x01DE skill=" << skillId << " target=2 effect=" << expectedEffect << "\n";
}

void ReplaySelectedSkillDamage(const std::string& path)
{
    const std::vector<ScenarioPacket> packets = LoadPacketSequence(path);
    Require(packets.size() == 15, "selected damage fixture requires fifteen frames");
    Fixture fixture(path);
    CGameModePacketRouter router;
    RegisterDefaultGameModePacketHandlers(router);
    const auto dispatch = [&](std::size_t index, u16 expectedOpcode, int expectedLength) {
        const auto& bytes = packets[index].bytes;
        PacketView packet{};
        int consumed = 0;
        Require(TryReadPacket(bytes.data(), static_cast<int>(bytes.size()), packet, consumed)
            && packet.packetId == expectedOpcode && consumed == expectedLength
            && consumed == static_cast<int>(bytes.size()) && router.Dispatch(fixture.mode, packet),
            "selected damage fixture framing or production dispatch failed");
    };

    dispatch(0, 0x01de, 33);
    Require(fixture.target.m_willBeAttackedList.size() == 1, "local caster did not queue a remote hit");
    const WBA& remoteHit = fixture.target.m_willBeAttackedList.back();
    Require(remoteHit.targetGid == 1 && remoteHit.sourceSkillId == 18 && remoteHit.damage == 70000
        && remoteHit.effectLevel == -2 && remoteHit.tCellX == -1 && remoteHit.tCellY == -1
        && std::abs(remoteHit.attackedSpeedFactor - 1.0f) < 0.001f,
        "extended damage, signed level, target, or attacked delay did not reach the hit queue");

    dispatch(1, 0x01de, 33);
    Require(fixture.source.m_willBeAttackedList.size() == 1, "remote caster did not queue a local hit");
    const WBA& localHit = fixture.source.m_willBeAttackedList.back();
    Require(localHit.targetGid == 2 && localHit.damage == -1 && localHit.effectLevel == 2,
        "signed damage did not reach the local player");

    dispatch(2, 0x01de, 33);
    dispatch(3, 0x01de, 33);
    Require(fixture.target.m_willBeAttackedList.size() == 1 && fixture.source.m_willBeAttackedList.size() == 1
        && fixture.world.GetGameActorByAID(900) == nullptr,
        "unresolved source or destination created a hit or actor");

    dispatch(4, 0x011f, 16);
    Require(fixture.world.GetSkillByAID(100) != nullptr, "source skill unit was not created");
    dispatch(5, 0x01de, 33);
    Require(fixture.target.m_willBeAttackedList.size() == 2, "unit caster did not queue its hit");
    const WBA& unitHit = fixture.target.m_willBeAttackedList.back();
    Require(unitHit.targetGid == 100 && unitHit.damage == 70 && unitHit.effectLevel == -1,
        "selected extended damage did not preserve unit source and signed level");

    fixture.source.m_willBeAttackedList.back().time = 0;
    fixture.source.ProcessWillBeAttacked();
    auto* localNumber = fixture.source.m_lastDamageNumberEffect;
    Require(localNumber && localNumber->m_numberValue == 1,
        "ordinary signed feedback did not produce its existing damage number");
    dispatch(6, 0x01de, 33);
    Require(fixture.source.m_willBeAttackedList.size() == 1
            && fixture.source.m_willBeAttackedList.back().damage == -30000,
        "selected Cursed Circle did not retain its animation-only hit");
    fixture.source.m_willBeAttackedList.back().time = 0;
    fixture.source.ProcessWillBeAttacked();
    Require(fixture.source.m_lastDamageNumberEffect == localNumber,
        "animation-only skill queued a spurious damage number");

    fixture.target.m_willBeAttackedList.clear();
    dispatch(7, 0x01de, 33);
    Require(fixture.target.m_willBeAttackedList.size() == 3,
        "selected action 8 with div 3 did not queue all three hits");
    u32 expectedTime = fixture.target.m_willBeAttackedList.front().time;
    int cumulative = 300;
    for (WBA& hit : fixture.target.m_willBeAttackedList) {
        Require(hit.message == 111 && hit.damage == 300 && hit.cumulativeDamage == cumulative
                && hit.time == expectedTime,
            "selected divided hit lost its damage, cumulative total or delivery time");
        hit.time = 0;
        cumulative += 300;
        expectedTime += 200;
    }
    fixture.target.ProcessWillBeAttacked();
    auto* remoteNumber = fixture.target.m_lastDamageNumberEffect;
    Require(remoteNumber && remoteNumber->m_numberValue == 900,
        "selected action 8 did not present its final cumulative damage");

    dispatch(8, 0x01de, 33);
    Require(fixture.target.m_willBeAttackedList.size() == 2,
        "source unit lost the divided animation-only hit");
    for (WBA& hit : fixture.target.m_willBeAttackedList) {
        Require(hit.damage == -30000, "source unit divided the no-number marker");
        hit.time = 0;
    }
    fixture.target.ProcessWillBeAttacked();
    Require(fixture.target.m_lastDamageNumberEffect == remoteNumber,
        "source unit produced a number for an animation-only hit");

    dispatch(9, 0x01de, 33);
    Require(fixture.source.m_willBeAttackedList.size() == 1
        && fixture.source.m_willBeAttackedList.back().targetGid == 2
        && fixture.source.m_willBeAttackedList.back().damage == 70000,
        "target SELF copy did not queue the real hit on the disguised player");
    fixture.source.m_willBeAttackedList.clear();

    dispatch(0, 0x01de, 33);
    dispatch(10, 0x01de, 33);
    Require(fixture.target.m_willBeAttackedList.size() == 1
        && fixture.target.m_willBeAttackedList.back().damage == 70000,
        "source SELF copy duplicated or replaced the ordinary hit");
    fixture.target.m_willBeAttackedList.back().time = 0;
    fixture.target.ProcessWillBeAttacked();
    Require(fixture.target.m_lastDamageNumberEffect && fixture.target.m_lastDamageNumberEffect->m_numberValue == 70000,
        "paired frames did not display the real damage");

    dispatch(11, 0x01de, 33);
    dispatch(12, 0x01de, 33);
    Require(fixture.source.m_willBeAttackedList.size() == 1
        && fixture.source.m_willBeAttackedList.back().damage == 70000,
        "paired SELF frames did not queue exactly one real self-hit");

    fixture.source.SetState(0);
    dispatch(10, 0x01de, 33);
    Require(fixture.source.m_stateId != 0 && fixture.source.m_targetGid == 2
        && fixture.target.m_willBeAttackedList.size() == 1
        && fixture.target.m_willBeAttackedList.back().damage == -1,
        "standalone source SELF copy lost the cast motion or changed the masked hit");
    fixture.target.m_willBeAttackedList.clear();

    dispatch(13, 0x01de, 33);
    dispatch(14, 0x01de, 33);
    Require(fixture.target.m_willBeAttackedList.size() == 1
        && fixture.target.m_willBeAttackedList.back().damage == -30000,
        "paired animation-only result did not leave exactly one hit");
    fixture.target.m_willBeAttackedList.clear();

    dispatch(0, 0x01de, 33);
    dispatch(4, 0x011f, 16);
    dispatch(10, 0x01de, 33);
    Require(fixture.target.m_willBeAttackedList.size() == 2
        && fixture.target.m_willBeAttackedList.front().damage == 70000
        && fixture.target.m_willBeAttackedList.back().damage == -1,
        "intervening packet did not break the damage copy match");
    std::cout << "SkillDamageSelected opcode=0x01DE localRemote=1 remoteLocal=1 unit=1 unresolved=2 divided=3 silent=3\n";
}

void ReplayNoDamageResultTargets(const std::string& path)
{
    const auto packets = LoadPacketSequence(path);
    Require(packets.size() == 16, "no-damage result fixture requires sixteen frames");
    Fixture fixture(path);
    CGameModePacketRouter router;
    RegisterDefaultGameModePacketHandlers(router);
    const auto dispatch = [&](std::size_t index, u16 opcode, int length) {
        const auto& bytes = packets[index].bytes;
        PacketView packet{};
        int consumed = 0;
        Require(TryReadPacket(bytes.data(), static_cast<int>(bytes.size()), packet, consumed)
            && packet.packetId == opcode && consumed == length
            && consumed == static_cast<int>(bytes.size()) && router.Dispatch(fixture.mode, packet),
            "no-damage result fixture framing or production dispatch failed");
    };
    const auto effectCount = [](const CAbleToMakeEffect& owner, int effectId) {
        return std::count_if(owner.m_effectList.begin(), owner.m_effectList.end(), [effectId](const CRagEffect* effect) {
            return effect != nullptr && effect->GetEffectType() == effectId;
        });
    };
    const auto facing = [&](float angle) { return std::abs(fixture.source.m_roty - angle) < 0.01f; };

    fixture.source.m_roty = 11.0f;
    dispatch(0, 0x011a, 15);
    Require(facing(90.0f) && effectCount(fixture.target, 7) == 0,
        "failed actor result did not face the target without applying Heal");
    Require(std::any_of(fixture.mode.sentMessages.begin(), fixture.mode.sentMessages.end(), [&](const auto& message) {
        return message.id == 99 && message.wparam == 28
            && message.lparam == reinterpret_cast<msgparam_t>(&fixture.source) && message.extra == -1;
    }), "actor result did not deliver signed level to the caster announcement");

    dispatch(1, 0x011a, 15);
    Require(effectCount(fixture.target, 7) == 1, "successful actor result did not apply Heal to its target");
    fixture.source.m_roty = 31.0f;
    dispatch(2, 0x011a, 15);
    Require(facing(31.0f) && effectCount(fixture.source, 7) == 0,
        "failed self result changed facing or applied Heal");
    fixture.mode.sentMessages.clear();
    dispatch(3, 0x011a, 15);
    Require(effectCount(fixture.target, 7) == 2
        && std::none_of(fixture.mode.sentMessages.begin(), fixture.mode.sentMessages.end(),
            [](const auto& message) { return message.id == 99; }),
        "zero-source result lost its target effect or announced a caster");
    dispatch(4, 0x011a, 15);
    Require(facing(31.0f) && fixture.world.GetGameActorByAID(900) == nullptr
        && effectCount(fixture.target, 7) == 2 && effectCount(fixture.source, 7) == 0,
        "missing actor destination changed facing, created an actor, or applied Heal");

    fixture.mode.GetClientCoor(5, 8, fixture.source.m_pos.x, fixture.source.m_pos.z);
    dispatch(5, 0x011a, 15);
    Require(facing(90.0f), "packed-cell result did not face the encoded destination");

    dispatch(6, 0x011f, 16);
    CSkill* const unit = fixture.world.GetSkillByAID(100);
    Require(unit != nullptr, "unit result fixture did not create its destination");
    unit->m_pos.x = fixture.source.m_pos.x;
    unit->m_pos.z = fixture.source.m_pos.z + 10.0f;
    dispatch(7, 0x011a, 15);
    Require(facing(180.0f) && effectCount(*unit, 100) == 0,
        "failed skill-unit result did not face its destination without applying the effect");
    dispatch(8, 0x011a, 15);
    Require(effectCount(*unit, 100) == 1, "successful Remove Trap did not apply effect to the skill unit");

    dispatch(9, 0x011a, 15);
    Require(effectCount(fixture.source, 7) == 1, "remote Heal missed the disguised local target");
    dispatch(10, 0x011a, 15);
    Require(effectCount(fixture.source, 7) == 2, "source-less Heal missed the disguised local target");
    dispatch(11, 0x011a, 15);
    dispatch(12, 0x011a, 15);
    Require(effectCount(fixture.target, 7) == 3, "AREA and source SELF copies must apply Heal once");
    dispatch(13, 0x011a, 15);
    dispatch(14, 0x011a, 15);
    Require(effectCount(fixture.source, 7) == 3, "two SELF copies must apply disguised self-Heal once");
    dispatch(15, 0x011a, 15);
    Require(effectCount(fixture.source, 7) == 3 && effectCount(fixture.target, 7) == 3,
        "unrelated negative target ID applied Heal to an actor");

    dispatch(11, 0x011a, 15);
    dispatch(6, 0x011f, 16);
    fixture.mode.sentMessages.clear();
    dispatch(12, 0x011a, 15);
    Require(effectCount(fixture.target, 7) == 5, "isolated source SELF copy did not apply Heal");
    Require(std::any_of(fixture.mode.sentMessages.begin(), fixture.mode.sentMessages.end(), [&](const auto& message) {
        return message.id == 99 && message.wparam == 28
            && message.lparam == reinterpret_cast<msgparam_t>(&fixture.source) && message.extra == 199;
    }), "isolated source SELF copy did not announce the local caster");
    std::cout << "NoDamageResultTargets opcode=0x011A actor=1 self=1 zeroSource=1 packedCell=1 skillUnit=1\n";
}

bool IsGroundSkillWaveScenario(const std::string& path)
{
    const std::vector<ScenarioPacket> packets = LoadPacketSequence(path);
    if (packets.size() != 1 || packets[0].opcode != 0x0117 || packets[0].bytes.size() != 18) {
        return false;
    }
    const u16 skillId = ReadU16LE(packets[0].bytes.data() + 2);
    return skillId == 362 || skillId == 369;
}

void ReplayGroundSkillWave(const std::string& path)
{
    const std::vector<ScenarioPacket> packets = LoadPacketSequence(path);
    Require(packets.size() == 1 && packets[0].opcode == 0x0117 && packets[0].bytes.size() == 18,
        "ground-skill wave replay requires one 18-byte 0x0117 packet");
    const u16 skillId = ReadU16LE(packets[0].bytes.data() + 2);
    Require(skillId == 362 || skillId == 369, "ground-skill wave replay supports only skills362 and369");
    const std::string expectedWave = skillId == 362
        ? "effect\\\xB0\xA1\xBD\xBA\xC6\xE7.wav"
        : "effect\\\xB9\xD9\xBD\xC7\xB8\xAE\xC4\xAB.wav";

    Fixture fixture(path);
    CGameModePacketRouter router;
    RegisterDefaultGameModePacketHandlers(router);
    PacketView packet{};
    int consumed = 0;
    Require(TryReadPacket(packets[0].bytes.data(), static_cast<int>(packets[0].bytes.size()), packet, consumed),
        "production packet reader rejected ground-skill wave packet");
    auto oversized = packets[0].bytes;
    oversized.push_back(0);
    Require(router.Dispatch(fixture.mode, {0x0117, 19, oversized.data()}), "oversized ground-skill route missing");
    Require(router.Dispatch(fixture.mode, packet), "default client router did not dispatch ground-skill wave packet");

    std::ifstream runtimeLog("log/debug_midgard_" + std::to_string(GetCurrentProcessId()) + ".log");
    Require(static_cast<bool>(runtimeLog), "production runtime log was not created for ground-skill wave");
    const std::string expectedTrace = "[REPLAY] PlayWave name='" + expectedWave + "' relative=(0.000,0.000,0.000)";
    std::string logLine;
    int waveCount = 0;
    while (std::getline(runtimeLog, logLine)) {
        if (logLine.find(expectedTrace) != std::string::npos) {
            ++waveCount;
        }
    }
    Require(waveCount == 1, "ground skill did not play its exact wave once for the valid frame");
    std::cout << "GroundSkillWave skill=" << skillId << " wave=" << expectedWave << " relative=(0,0,0)\n";
}

bool IsMonsterGroundSkillScenario(const std::string& path)
{
    const std::vector<ScenarioPacket> packets = LoadPacketSequence(path);
    if (packets.size() != 1 || packets[0].opcode != 0x0117 || packets[0].bytes.size() != 18
        || ReadU16LE(packets[0].bytes.data() + 2) != 47) {
        return false;
    }
    const u32 sourceAid = ReadU32LE(packets[0].bytes.data() + 4);
    const std::vector<ScenarioActor> actors = LoadScenarioActors(path);
    return std::any_of(actors.begin(), actors.end(), [sourceAid](const ScenarioActor& actor) {
        return actor.role == "actor" && actor.aid == sourceAid && actor.job > 1000 && actor.job < 4000;
    });
}

bool IsMissingActorGroundSkillScenario(const std::string& path)
{
    const std::vector<ScenarioPacket> packets = LoadPacketSequence(path);
    return packets.size() == 1 && packets[0].opcode == 0x0117 && packets[0].bytes.size() == 18
        && ReadU16LE(packets[0].bytes.data() + 2) == 47
        && ReadU32LE(packets[0].bytes.data() + 4) == 404;
}

void ReplayMissingActorGroundSkill(const std::string& path)
{
    const std::vector<ScenarioPacket> packets = LoadPacketSequence(path);
    Require(packets.size() == 1 && packets[0].opcode == 0x0117 && packets[0].bytes.size() == 18
        && ReadU16LE(packets[0].bytes.data() + 2) == 47
        && ReadU32LE(packets[0].bytes.data() + 4) == 404,
        "missing-actor ground-skill replay requires skill47 sourced from absent AID404");
    Fixture fixture(path);
    Require(fixture.world.GetGameActorByAID(404) == nullptr,
        "missing-actor fixture unexpectedly registered source AID404");

    CGameModePacketRouter router;
    RegisterDefaultGameModePacketHandlers(router);
    PacketView packet{};
    int consumed = 0;
    Require(TryReadPacket(packets[0].bytes.data(), static_cast<int>(packets[0].bytes.size()), packet, consumed),
        "production packet reader rejected missing-actor ground-skill packet");
    Require(router.Dispatch(fixture.mode, packet), "default client router did not dispatch missing-actor ground-skill packet");

    const auto modeMessage = std::find_if(fixture.mode.sentMessages.begin(), fixture.mode.sentMessages.end(),
        [](const ReplayGameMode::SentMessage& message) { return message.id == 99; });
    Require(modeMessage != fixture.mode.sentMessages.end()
        && modeMessage->wparam == 47 && modeMessage->lparam == 0 && modeMessage->extra == 5,
        "missing-source nonmonster path did not send mode message99 with skill47, null source, and level5");
    Require(fixture.world.GetGameActorByAID(404) == nullptr,
        "ground-skill packet handling synthesized an actor for unknown source AID404");
    Require(std::none_of(fixture.world.m_gameObjectList.begin(), fixture.world.m_gameObjectList.end(),
            [](CGameObject* object) { return dynamic_cast<CArrowEffect*>(object) != nullptr; }),
        "Arrow Shower fan-out should return early when its source actor is missing");
    std::cout << "MissingActorGroundSkill skill=47 source=404 modeMsg99=(skill47,null,level5) arrowFanout=0 actorCreated=0\n";

    // The server negates the caster's account ID for the disguised SELF copy.
    for (const u32 aid : {u32{404}, g_session.m_aid}) {
        std::vector<u8> bytes = packets[0].bytes;
        const u32 disguiseId = u32{0} - aid;
        for (int byte = 0; byte < 4; ++byte) {
            bytes[4 + byte] = static_cast<u8>(disguiseId >> (8 * byte));
        }
        fixture.mode.sentMessages.clear();
        Require(TryReadPacket(bytes.data(), static_cast<int>(bytes.size()), packet, consumed),
            "production packet reader rejected disguised ground-skill packet");
        Require(router.Dispatch(fixture.mode, packet), "default client router did not dispatch disguised ground-skill packet");

        const bool localCaster = aid == g_session.m_aid;
        CGameActor* expectedSource = localCaster ? &fixture.source : nullptr;
        const auto disguiseMessage = std::find_if(fixture.mode.sentMessages.begin(), fixture.mode.sentMessages.end(),
            [](const ReplayGameMode::SentMessage& message) { return message.id == 99; });
        Require(disguiseMessage != fixture.mode.sentMessages.end()
            && disguiseMessage->wparam == 47 && disguiseMessage->extra == 5
            && disguiseMessage->lparam == reinterpret_cast<msgparam_t>(expectedSource),
            "ground-skill notification did not resolve the expected source for the disguised ID");
        const auto arrowCount = std::count_if(fixture.world.m_gameObjectList.begin(), fixture.world.m_gameObjectList.end(),
            [](CGameObject* object) { return dynamic_cast<CArrowEffect*>(object) != nullptr; });
        Require(arrowCount == (localCaster ? 9 : 0),
            "ground-skill notification produced unexpected Arrow Shower fan-out for the disguised ID");
    }
}

void ReplayMonsterGroundSkill(const std::string& path)
{
    const std::vector<ScenarioPacket> packets = LoadPacketSequence(path);
    Require(packets.size() == 1 && packets[0].opcode == 0x0117 && packets[0].bytes.size() == 18
        && ReadU16LE(packets[0].bytes.data() + 2) == 47,
        "monster ground-skill replay requires one 18-byte skill-47 0x0117 packet");
    const u32 sourceAid = ReadU32LE(packets[0].bytes.data() + 4);
    Fixture fixture(path);
    CGameActor* source = fixture.world.GetGameActorByAID(sourceAid);
    Require(source != nullptr && source->m_job > 1000 && source->m_job < 4000,
        "monster ground-skill fixture did not register its monster source actor");

    CGameModePacketRouter router;
    RegisterDefaultGameModePacketHandlers(router);
    PacketView packet{};
    int consumed = 0;
    Require(TryReadPacket(packets[0].bytes.data(), static_cast<int>(packets[0].bytes.size()), packet, consumed),
        "production packet reader rejected monster ground-skill packet");
    Require(router.Dispatch(fixture.mode, packet), "default client router did not dispatch monster ground-skill packet");

    Require(source->m_stateId != 0,
        "monster source did not receive its production message38 ground-skill state update");
    Require(std::none_of(fixture.mode.sentMessages.begin(), fixture.mode.sentMessages.end(),
            [](const ReplayGameMode::SentMessage& message) { return message.id == 99; }),
        "monster ground-skill path incorrectly sent player-only mode message99");
    Require(std::none_of(fixture.world.m_gameObjectList.begin(), fixture.world.m_gameObjectList.end(),
            [](CGameObject* object) { return dynamic_cast<CArrowEffect*>(object) != nullptr; }),
        "monster Arrow Shower path incorrectly emitted player-only arrow fan-out effects");
    std::cout << "MonsterGroundSkill skill=47 source=" << sourceAid
        << " state=" << source->m_stateId << " modeMsg99=0 arrowFanout=0\n";
}

bool IsLordOfVermilionScenario(const std::string& path)
{
    const std::vector<ScenarioPacket> packets = LoadPacketSequence(path);
    return packets.size() == 1 && packets[0].opcode == 0x0117 && packets[0].bytes.size() == 18
        && ReadU16LE(packets[0].bytes.data() + 2) == 85;
}

void ReplayLordOfVermilion(const std::string& path)
{
    const std::vector<ScenarioPacket> packets = LoadPacketSequence(path);
    Require(packets.size() == 1 && packets[0].opcode == 0x0117 && packets[0].bytes.size() == 18,
        "Lord of Vermilion replay requires one 18-byte 0x0117 packet");
    Fixture fixture(path);
    CGameModePacketRouter router;
    RegisterDefaultGameModePacketHandlers(router);
    PacketView packet{};
    int consumed = 0;
    Require(TryReadPacket(packets[0].bytes.data(), static_cast<int>(packets[0].bytes.size()), packet, consumed),
        "production packet reader rejected Lord of Vermilion packet");
    Require(router.Dispatch(fixture.mode, packet), "default client router did not dispatch Lord of Vermilion packet");

    std::ifstream runtimeLog("log/debug_midgard_" + std::to_string(GetCurrentProcessId()) + ".log");
    Require(static_cast<bool>(runtimeLog), "production runtime log was not created for Lord of Vermilion");
    const float expectedX = (10.0f - 16.0f) * 5.0f + 2.5f;
    const float expectedZ = (20.0f - 16.0f) * 5.0f + 2.5f;
    std::ostringstream expectedPosition;
    expectedPosition << std::fixed << std::setprecision(3)
        << "extra=0 pos=(" << expectedX << ",7.500," << expectedZ << ")";
    std::string logLine;
    bool foundEffect = false;
    while (std::getline(runtimeLog, logLine)) {
        foundEffect = foundEffect || (logLine.find("[REPLAY] PlaceEffect id=90 lastTime=") != std::string::npos
            && logLine.find(expectedPosition.str()) != std::string::npos);
    }
    Require(foundEffect, "Lord of Vermilion did not place Ref effect90 at the server cell and terrain height");
    std::cout << "GroundSkill skill=85 effect=90 cell=(10,20) pos=(-27.500,7.500,22.500)\n";
}

bool IsSkillCastAckScenario(const std::string& path)
{
    const std::vector<ScenarioPacket> packets = LoadPacketSequence(path);
    return packets.size() == 1 && packets[0].opcode == 0x013E && packets[0].bytes.size() == 24;
}

bool IsGroundScopeCastAckScenario(const std::string& path)
{
    return path.find("cast_ack_ground_scope") != std::string::npos;
}

void ReplayGroundScopeCastAck(const std::string& path)
{
    const std::vector<ScenarioPacket> packets = LoadPacketSequence(path);
    Require(packets.size() == 2 && packets[0].opcode == 0x013E && packets[1].opcode == 0x01B9,
        "ground-scope cast fixture requires ACK and cancel frames");
    Fixture fixture(path);
    CGameModePacketRouter router;
    RegisterDefaultGameModePacketHandlers(router);
    const auto dispatch = [&](const ScenarioPacket& item, int expectedLength) {
        PacketView packet{};
        int consumed = 0;
        Require(TryReadPacket(item.bytes.data(), static_cast<int>(item.bytes.size()), packet, consumed)
            && packet.packetId == item.opcode && consumed == expectedLength
            && consumed == static_cast<int>(item.bytes.size()) && router.Dispatch(fixture.mode, packet),
            "ground-scope cast fixture framing or production dispatch failed");
    };
    const auto countScopes = [&fixture]() {
        return std::count_if(fixture.world.m_gameObjectList.begin(), fixture.world.m_gameObjectList.end(),
            [](const CGameObject* object) { return dynamic_cast<const CGroundScope*>(object) != nullptr; });
    };
    const std::ptrdiff_t scopesBefore = countScopes();
    dispatch(packets[0], 24);

    Require(countScopes() == scopesBefore + 1, "ground cast ACK did not add exactly one CGroundScope");
    auto scopeIt = std::find_if(fixture.world.m_gameObjectList.begin(), fixture.world.m_gameObjectList.end(),
        [](CGameObject* object) { return dynamic_cast<CGroundScope*>(object) != nullptr; });
    Require(scopeIt != fixture.world.m_gameObjectList.end() && (*scopeIt)->OnProcess() != 0,
        "new ground scope was not active immediately after cast ACK");
    Require(fixture.source.m_skillRechargeEndTick
        && *fixture.source.m_skillRechargeEndTick - fixture.source.m_skillRechargeStartTick == 1600,
        "ground ACK did not start the selected cast interval");
    Require(fixture.source.m_beginSpellEffect && fixture.source.m_skillRechargeGage,
        "ground ACK did not start the caster's begin effect and cast bar");
    dispatch(packets[1], 6);
    Require(!fixture.source.m_beginSpellEffect && !fixture.source.m_skillRechargeGage,
        "cancel did not clear the caster's begin effect and cast bar");
    Require(countScopes() == scopesBefore + 1 && (*scopeIt)->OnProcess() != 0,
        "actor cancel ended the independent ground scope before its deadline");

    std::this_thread::sleep_for(std::chrono::milliseconds(1700));
    fixture.world.UpdateGameObjects();
    Require(countScopes() == scopesBefore, "expired ground scope survived the production world object sweep");
    std::cout << "GroundScopeCastAck opcode=0x013E skill=89 castMs=1600 actorCancel=1 expiry=swept\n";
}

void ReplaySkillCastAck(const std::string& path)
{
    const std::vector<ScenarioPacket> packets = LoadPacketSequence(path);
    Require(packets.size() == 1 && packets[0].opcode == 0x013E && packets[0].bytes.size() == 24,
        "skill cast acknowledgement requires one 24-byte 0x013E packet");
    Fixture fixture(path);
    CGameModePacketRouter router;
    RegisterDefaultGameModePacketHandlers(router);
    PacketView packet{};
    int consumed = 0;
    Require(TryReadPacket(packets[0].bytes.data(), static_cast<int>(packets[0].bytes.size()), packet, consumed),
        "production packet reader rejected skill cast acknowledgement");
    Require(packet.packetId == 0x013E && consumed == static_cast<int>(packets[0].bytes.size()),
        "skill cast acknowledgement framing differs from scenario metadata");
    auto oversized = packets[0].bytes;
    oversized.push_back(0);
    const int previousState = fixture.source.m_stateId;
    Require(router.Dispatch(fixture.mode, {0x013E, 25, oversized.data()})
        && fixture.source.m_stateId == previousState && !fixture.source.m_beginSpellEffect
        && !fixture.target.m_magicTargetEffect, "oversized 0x013E started cast motion or effects");
    Require(router.Dispatch(fixture.mode, packet), "default client router did not dispatch skill cast acknowledgement");

    std::ifstream runtimeLog("log/debug_midgard_" + std::to_string(GetCurrentProcessId()) + ".log");
    Require(static_cast<bool>(runtimeLog), "production runtime log was not created for skill cast acknowledgement");
    bool sourceState = false;
    bool sourceBeginEffect = false;
    bool targetLockEffect = false;
    std::string logLine;
    while (std::getline(runtimeLog, logLine)) {
        unsigned int actorAid = 0;
        int effectId = 0;
        if (std::sscanf(logLine.c_str(), "[pid:%*u t:%*u] [REPLAY] LaunchEffect id=%d actor=%u", &effectId, &actorAid) == 2) {
            sourceBeginEffect = sourceBeginEffect || (actorAid == fixture.source.m_gid && effectId == 12);
            targetLockEffect = targetLockEffect || (actorAid == fixture.target.m_gid && effectId == 60);
        }
        int state = 0;
        if (std::sscanf(logLine.c_str(), "[pid:%*u t:%*u] [REPLAY] SetState state=%d actor=%u", &state, &actorAid) == 2
            && actorAid == fixture.source.m_gid && state == 8) sourceState = true;
    }
    Require(sourceState, "skill 19 cast acknowledgement did not set source motion state 8");
    Require(fixture.source.m_beginSpellEffect != nullptr && fixture.source.m_magicTargetEffect == nullptr,
        "skill cast acknowledgement did not create the source begin-spell effect");
    Require(sourceBeginEffect, "skill cast acknowledgement did not launch begin effect 12");
    Require(fixture.source.m_targetGid == fixture.target.m_gid,
        "skill cast acknowledgement did not set the source target AID");
    Require(fixture.source.m_skillRechargeEndTick
        && *fixture.source.m_skillRechargeEndTick - fixture.source.m_skillRechargeStartTick == 1600,
        "skill cast acknowledgement did not set the 1600ms recharge interval");
    Require(fixture.target.m_magicTargetEffect != nullptr,
        "skill cast acknowledgement did not create the target magic effect");
    Require(targetLockEffect, "skill cast acknowledgement did not launch target lock effect 60");

    CPc disguise;
    disguise.m_gid = u32{0} - fixture.source.m_gid;
    disguise.m_isPc = 1;
    fixture.world.RegisterActor(&disguise);
    fixture.mode.m_runtimeActors.emplace(disguise.m_gid, &disguise);
    std::array<u8, 6> selfCancel{0xb9, 0x01};
    auto aliasCast = packets[0].bytes;
    for (unsigned byte = 0; byte < 4; ++byte) {
        selfCancel[2 + byte] = static_cast<u8>(fixture.source.m_gid >> (8 * byte));
        aliasCast[2 + byte] = static_cast<u8>(disguise.m_gid >> (8 * byte));
    }
    Require(router.Dispatch(fixture.mode, {0x01B9, 6, selfCancel.data()}),
        "could not clear the first cast before testing the aliased acknowledgement");
    const auto announcements = fixture.mode.sentMessages.size();
    Require(router.Dispatch(fixture.mode, {0x013E, 24, aliasCast.data()})
            && disguise.m_stateId == 8 && disguise.m_roty == fixture.source.m_roty
            && disguise.m_skillRechargeEndTick == fixture.source.m_skillRechargeEndTick
            && disguise.m_skillRechargeGage == nullptr && disguise.m_beginSpellEffect == nullptr
            && fixture.source.m_beginSpellEffect != nullptr
            && fixture.mode.sentMessages.size() == announcements + 1,
        "aliased cast acknowledgement did not mirror the pose or duplicated its UI or effects");
    Require(router.Dispatch(fixture.mode, {0x01B9, 6, selfCancel.data()})
            && disguise.m_stateId == 0 && !disguise.m_skillRechargeEndTick
            && fixture.source.m_stateId == 0 && fixture.source.m_beginSpellEffect == nullptr,
        "real-ID cast cancellation left a player-view disguise in its casting pose");
    fixture.mode.m_runtimeActors.erase(disguise.m_gid);
    fixture.world.UnregisterActor(&disguise);

    std::cout << "SkillCastAck opcode=0x013E skill=19 state=8 sourceEffect=12 targetEffect=60 target=2 castMs=1600\n";
}

void ReplayPk23CastActorTargets(const std::string& path)
{
    const std::vector<ScenarioPacket> packets = LoadPacketSequence(path);
    Require(packets.size() == 1 && packets[0].opcode == 0x013E && packets[0].bytes.size() == 24,
        "PK23.03 actor-target replay requires one 24-byte 0x013E packet");
    Fixture fixture(path);
    CGameActor* const remoteCaster = fixture.world.GetGameActorByAID(3);
    Require(remoteCaster != nullptr, "cast target fixture did not register the remote caster");
    fixture.target.m_objectType = 9;
    CGameModePacketRouter router;
    RegisterDefaultGameModePacketHandlers(router);
    PacketView packet{};
    int consumed = 0;
    Require(TryReadPacket(packets[0].bytes.data(), static_cast<int>(packets[0].bytes.size()), packet, consumed)
        && consumed == static_cast<int>(packets[0].bytes.size()), "PK23.03 actor-target packet framing failed");
    Require(router.Dispatch(fixture.mode, packet), "PK23.03 actor-target packet was not dispatched");
    Require(remoteCaster->m_targetGid == 0,
        "beneficial cast set a hostile target for object type 9 outside PK mode");
    Require(remoteCaster->m_beginSpellEffect != nullptr && fixture.target.m_magicTargetEffect != nullptr,
        "0x013E did not attach source and target effects to their resolved actors");
    Require(fixture.source.m_beginSpellEffect == nullptr && fixture.source.m_targetGid == 0,
        "remote 0x013E cast mutated the local player instead of the resolved caster");
    Require(fixture.mode.sentMessages.size() == 1
        && fixture.mode.sentMessages[0].id == 99 && fixture.mode.sentMessages[0].lparam == reinterpret_cast<msgparam_t>(remoteCaster),
        "mode99 ACK actor reference did not use the resolved caster");
    const int oldPkZone = fixture.world.m_isPKZone;
    fixture.world.m_isPKZone = 1;
    const bool pkDispatch = router.Dispatch(fixture.mode, packet);
    fixture.world.m_isPKZone = oldPkZone;
    Require(pkDispatch && remoteCaster->m_targetGid == fixture.target.m_gid,
        "PK mode did not override the beneficial cast's target gate");
    std::cout << "CastActorTargets opcode=0x013E remoteCaster=1 beneficialGate=1 pkOverride=1\n";
}

void ReplayPk23RemoteCastCancel(const std::string& path)
{
    const std::vector<ScenarioPacket> packets = LoadPacketSequence(path);
    Require(packets.size() == 1 && packets[0].opcode == 0x01B9 && packets[0].bytes.size() == 6,
        "PK23.03 remote-cancel replay requires one 6-byte 0x01B9 packet");
    Fixture fixture(path);
    CGameActor* const remoteCaster = fixture.world.GetGameActorByAID(3);
    Require(remoteCaster != nullptr, "cast cancel fixture did not register the remote caster");
    remoteCaster->m_stateId = 1;
    remoteCaster->m_isMotionFreezed = 1;
    CGameModePacketRouter router;
    RegisterDefaultGameModePacketHandlers(router);
    PacketView packet{};
    int consumed = 0;
    Require(TryReadPacket(packets[0].bytes.data(), static_cast<int>(packets[0].bytes.size()), packet, consumed)
        && consumed == static_cast<int>(packets[0].bytes.size()), "PK23.03 remote-cancel packet framing failed");
    auto oversized = packets[0].bytes;
    oversized.push_back(0);
    Require(router.Dispatch(fixture.mode, {0x01b9, 7, oversized.data()}),
        "oversized cast cancellation did not reach the receiver");
    const auto previousCharacterId = g_session.m_gid;
    g_session.m_gid = remoteCaster->m_gid;
    Require(router.Dispatch(fixture.mode, packet), "PK23.03 remote-cancel packet was not dispatched");
    g_session.m_gid = previousCharacterId;
    Require(remoteCaster->m_stateId == 1 && remoteCaster->m_isMotionFreezed == 1 && remoteCaster->m_effectList.empty()
        && fixture.source.m_stateId == 0 && fixture.source.m_effectList.empty(),
        "noncasting remote cancellation changed actor state or local player effects");
    std::ifstream runtimeLog("log/debug_midgard_" + std::to_string(GetCurrentProcessId()) + ".log");
    Require(static_cast<bool>(runtimeLog), "runtime log unavailable for PK23.03 remote cancel");
    std::vector<int> messages;
    std::string line;
    while (std::getline(runtimeLog, line)) {
        unsigned int actorAid = 0;
        int message = 0;
        if (std::sscanf(line.c_str(), "[pid:%*u t:%*u] [REPLAY] ActorMsg actor=%u msg=%d", &actorAid, &message) == 2
            && actorAid == remoteCaster->m_gid) messages.push_back(message);
    }
    Require(messages == std::vector<int>({84, 87, 83}),
        "remote noncasting 0x01B9 actor messages differ from Ref order84,87,83");
    std::cout << "PASS PK23.03 01B9 remote noncasting actor messages=84,87,83 state unchanged\n";
}

void ReplaySkillUnitLifecycle(const std::string& path)
{
    const std::vector<ScenarioPacket> packets = LoadPacketSequence(path);
    Require(packets.size() == 2, "skill-unit lifecycle requires set and remove packets");
    Require(packets[0].opcode == 0x011F && packets[0].bytes.size() == 16,
        "Firewall unit entry must use the 16-byte 0x011F packet");
    Require(packets[1].opcode == 0x0120 && packets[1].bytes.size() == 6,
        "skill-unit removal must use the 6-byte 0x0120 packet");
    const int unitJob = packets[0].bytes[14];
    Require(unitJob == 126 || unitJob == 127 || unitJob == 130 || unitJob == 131 || unitJob == 132 || unitJob == 133
            || unitJob == 136 || unitJob == 141 || unitJob == 142 || unitJob == 146
            || unitJob == 195 || unitJob == 196 || unitJob == 197 || (unitJob >= 154 && unitJob <= 157)
            || (unitJob >= 158 && unitJob <= 175) || unitJob == 177 || unitJob == 178 || unitJob == 179
            || unitJob == 180 || unitJob == 182 || unitJob == 183 || unitJob == 184 || unitJob == 185
            || unitJob == 187 || unitJob == 188 || unitJob == 199 || unitJob == 200 || unitJob == 201
            || (unitJob >= 189 && unitJob <= 194),
        "unsupported skill-unit replay job");
    int expectedLoopEffect = 0;
    switch (unitJob) {
    case 126: expectedLoopEffect = 315; break;
    case 127: expectedLoopEffect = 25; break;
    case 130: expectedLoopEffect = 91; break;
    case 131: expectedLoopEffect = 319; break;
    case 132: expectedLoopEffect = 318; break;
    case 133: expectedLoopEffect = 0; break;
    case 136: expectedLoopEffect = 97; break;
    case 141: expectedLoopEffect = 74; break;
    case 142: expectedLoopEffect = 95; break;
    case 146: expectedLoopEffect = 171; break;
    case 195: expectedLoopEffect = 74; break;
    case 196: expectedLoopEffect = 74; break;
    case 197: expectedLoopEffect = 138; break;
    case 154: expectedLoopEffect = 239; break;
    case 155: expectedLoopEffect = 240; break;
    case 156: expectedLoopEffect = 241; break;
    case 157: expectedLoopEffect = 242; break;
    case 158: expectedLoopEffect = 278; break;
    case 159: expectedLoopEffect = 279; break;
    case 160: expectedLoopEffect = 280; break;
    case 161: expectedLoopEffect = 281; break;
    case 162: expectedLoopEffect = 282; break;
    case 163: expectedLoopEffect = 283; break;
    case 164: expectedLoopEffect = 284; break;
    case 165: expectedLoopEffect = 285; break;
    case 166: expectedLoopEffect = 277; break;
    case 167: expectedLoopEffect = 286; break;
    case 168: expectedLoopEffect = 287; break;
    case 169: expectedLoopEffect = 288; break;
    case 170: expectedLoopEffect = 289; break;
    case 171: expectedLoopEffect = 290; break;
    case 172: expectedLoopEffect = 291; break;
    case 173: expectedLoopEffect = 292; break;
    case 174: expectedLoopEffect = 293; break;
    case 175: expectedLoopEffect = 294; break;
    case 177: expectedLoopEffect = 302; break;
    case 178: expectedLoopEffect = 341; break;
    case 179: expectedLoopEffect = 370; break;
    case 180: expectedLoopEffect = 374; break;
    case 182: expectedLoopEffect = 405; break;
    case 183: expectedLoopEffect = 404; break;
    case 184: expectedLoopEffect = 522; break;
    case 185: expectedLoopEffect = 517; break;
    case 187: expectedLoopEffect = 620; break;
    case 188: expectedLoopEffect = 631; break;
    case 189: expectedLoopEffect = 634; break;
    case 190: expectedLoopEffect = 638; break;
    case 191: expectedLoopEffect = 639; break;
    case 192: expectedLoopEffect = 640; break;
    case 193: expectedLoopEffect = 641; break;
    case 194: expectedLoopEffect = 642; break;
    case 199: expectedLoopEffect = 674; break;
    case 200: expectedLoopEffect = 671; break;
    case 201: expectedLoopEffect = 672; break;
    default: Require(false, "unsupported skill-unit replay effect mapping");
    }

    Fixture fixture(path);
    CGameActor* configuredActor = fixture.world.GetGameActorByAID(3);
    Require(configuredActor != nullptr && configuredActor->m_job == unitJob
        && configuredActor->m_pos.x == -27.5f && configuredActor->m_pos.y == 7.5f && configuredActor->m_pos.z == 22.5f,
        "scenario actor setup did not create AID3 with the unit job at configured cell(10,20)");
    CGameModePacketRouter router;
    RegisterDefaultGameModePacketHandlers(router);
    std::size_t processSteps = 0;
    u32 lifetimeElapsedMs = 0;
    for (const ScenarioPacket& scenarioPacket : packets) {
        PacketView packet{};
        int consumed = 0;
        Require(TryReadPacket(scenarioPacket.bytes.data(), static_cast<int>(scenarioPacket.bytes.size()), packet, consumed),
            "production packet reader rejected skill-unit lifecycle packet");
        Require(packet.packetId == scenarioPacket.opcode && consumed == static_cast<int>(scenarioPacket.bytes.size()),
            "skill-unit lifecycle packet framing differs from scenario metadata");
        Require(router.Dispatch(fixture.mode, packet), "default client router did not dispatch skill-unit packet");
        if (scenarioPacket.opcode == 0x011F) {
            CSkill* unit = fixture.world.GetSkillByAID(100);
            Require(unit != nullptr, "skill-unit entry did not add unit AID100 to CWorld");
            Require(unit->m_job == unitJob && unit->m_isVisibleBody == 1,
                "skill-unit job or visibility differs from Ref stand-entry handling");
            Require(std::fabs(unit->m_pos.x + 27.5f) < 0.001f
                && std::fabs(unit->m_pos.y - 7.5f) < 0.001f
                && std::fabs(unit->m_pos.z - 22.5f) < 0.001f,
                "skill-unit position differs from decoded cell and terrain height");
            Require(std::find(fixture.world.m_gameObjectList.begin(), fixture.world.m_gameObjectList.end(), unit)
                    != fixture.world.m_gameObjectList.end(),
                "skill-unit is missing from CWorld game-object ownership list");
            if (unitJob == 127) {
                const u32 unitStartTick = unit->m_SkillStartTime;
                Require(unit->m_serverOwnedUnit, "network Firewall must retain server lifetime ownership");
                while (lifetimeElapsedMs <= 3200) {
                    std::this_thread::sleep_for(std::chrono::milliseconds(24));
                    lifetimeElapsedMs = timeGetTime() - unitStartTick;
                    Require(unit->OnProcess() != 0,
                        "server-owned Firewall must await removal instead of expiring at three seconds");
                    ++processSteps;
                }
                CSkill synthetic;
                synthetic.m_job = 127;
                synthetic.m_SkillStartTime = unitStartTick;
                Require(synthetic.OnProcess() == 0,
                    "synthetic legacy Firewall must retain its Ref three-second timeout");
            } else if (unitJob == 142) {
                for (; processSteps < 140; ++processSteps) {
                    std::this_thread::sleep_for(std::chrono::milliseconds(24));
                    lifetimeElapsedMs = timeGetTime() - unit->m_SkillStartTime;
                    Require(unit->OnProcess() != 0,
                        "Quagmire unit should remain active during periodic effect steps");
                }
                Require(processSteps >= 131,
                    "Quagmire unit was not stepped through the Ref periodic effect threshold");
            } else if (unitJob >= 189 && unitJob <= 194) {
                for (; processSteps < 17; ++processSteps) {
                    std::this_thread::sleep_for(std::chrono::milliseconds(24));
                    lifetimeElapsedMs = timeGetTime() - unit->m_SkillStartTime;
                    Require(unit->OnProcess() != 0,
                        "Kaen/Ground Drift unit should remain active during periodic effect steps");
                }
            } else if (unitJob == 130 || unitJob == 136 || unitJob == 178) {
                for (; processSteps < 9992; ++processSteps) {
                    Require(unit->OnProcess() != 0,
                        "periodic ground unit should remain active through its Ref effect threshold");
                }
            } else {
                std::this_thread::sleep_for(std::chrono::milliseconds(24));
                lifetimeElapsedMs = timeGetTime() - unit->m_SkillStartTime;
                Require(unit->OnProcess() != 0, "persistent skill unit should remain active after its first 24 ms process step");
                ++processSteps;
            }
        } else {
            Require(fixture.world.GetSkillByAID(100) == nullptr,
                "0x0120 did not remove Firewall unit AID100 from CWorld skill list");
            Require(std::none_of(fixture.world.m_gameObjectList.begin(), fixture.world.m_gameObjectList.end(),
                    [](CGameObject* object) {
                        const CSkill* skill = dynamic_cast<const CSkill*>(object);
                        return skill != nullptr && skill->m_aid == 100;
                    }),
                "0x0120 did not remove Firewall unit AID100 from CWorld object ownership list");
        }
    }

    std::ifstream runtimeLog("log/debug_midgard_" + std::to_string(GetCurrentProcessId()) + ".log");
    Require(static_cast<bool>(runtimeLog), "production runtime log was not created for Firewall unit lifecycle");
    std::string logLine;
    bool foundExpectedWave = unitJob != 127;
    bool foundExpectedLoop = expectedLoopEffect == 0;
    bool foundAnyUnitEffect = false;
    while (std::getline(runtimeLog, logLine)) {
        foundExpectedWave = foundExpectedWave
            || logLine.find("[REPLAY] PlayWave name='effect\\EF_FireWall.wav'") != std::string::npos;
        foundExpectedLoop = foundExpectedLoop
            || logLine.find("[REPLAY] LaunchEffect id=" + std::to_string(expectedLoopEffect) + " actor=100") != std::string::npos;
        foundAnyUnitEffect = foundAnyUnitEffect
            || (logLine.find("[REPLAY] LaunchEffect id=") != std::string::npos
                && logLine.find("actor=100") != std::string::npos);
    }
    Require(foundExpectedWave, "skill-unit entry did not play the expected Ref wave");
    if (expectedLoopEffect == 0) {
        Require(!foundAnyUnitEffect,
            "Pneuma job133 follows the Ref default path and must not launch a unit effect");
    } else {
        Require(foundExpectedLoop, "skill-unit OnProcess did not launch its Ref loop effect");
    }
    std::cout << "SkillUnit job=" << unitJob << " aid=100 cell=(10,20) pos=(-27.500,7.500,22.500) loopEffect="
        << expectedLoopEffect << " steps=" << processSteps << " elapsedMs=" << lifetimeElapsedMs << " removed=1\n";
}

void ReplayMultiUnitWorldUpdate(const std::string& path)
{
    const std::vector<ScenarioPacket> packets = LoadPacketSequence(path);
    Require(packets.size() == 4 && packets[0].opcode == 0x011F && packets[0].bytes.size() == 16
        && packets[1].opcode == 0x011F && packets[1].bytes.size() == 16
        && packets[2].opcode == 0x0120 && packets[2].bytes.size() == 6
        && packets[3].opcode == 0x0120 && packets[3].bytes.size() == 6,
        "multi-unit world update requires two job133 entries followed by both removals");
    Require(packets[0].bytes[14] == 133 && packets[1].bytes[14] == 133
        && ReadU32LE(packets[0].bytes.data() + 2) == 100
        && ReadU32LE(packets[1].bytes.data() + 2) == 200
        && ReadU32LE(packets[2].bytes.data() + 2) == 100
        && ReadU32LE(packets[3].bytes.data() + 2) == 200,
        "multi-unit world update fixture must use distinct Pneuma AIDs100 and 200");

    Fixture fixture(path);
    CGameModePacketRouter router;
    RegisterDefaultGameModePacketHandlers(router);
    for (std::size_t index = 0; index < 2; ++index) {
        PacketView packet{};
        int consumed = 0;
        Require(TryReadPacket(packets[index].bytes.data(), static_cast<int>(packets[index].bytes.size()), packet, consumed),
            "production packet reader rejected a multi-unit entry");
        Require(router.Dispatch(fixture.mode, packet), "default client router did not dispatch a Pneuma unit entry");
    }

    CSkill* first = fixture.world.GetSkillByAID(100);
    CSkill* second = fixture.world.GetSkillByAID(200);
    Require(first != nullptr && second != nullptr && first->m_job == 133 && second->m_job == 133,
        "two distinct Pneuma units were not registered before the world update");
    fixture.world.UpdateGameObjects();
    Require(fixture.world.GetSkillByAID(100) == first && fixture.world.GetSkillByAID(200) == second
        && std::find(fixture.world.m_gameObjectList.begin(), fixture.world.m_gameObjectList.end(), first)
            != fixture.world.m_gameObjectList.end()
        && std::find(fixture.world.m_gameObjectList.begin(), fixture.world.m_gameObjectList.end(), second)
            != fixture.world.m_gameObjectList.end(),
        "CWorld::UpdateGameObjects did not process and retain both active job133 units");

    for (std::size_t index = 2; index < packets.size(); ++index) {
        PacketView packet{};
        int consumed = 0;
        Require(TryReadPacket(packets[index].bytes.data(), static_cast<int>(packets[index].bytes.size()), packet, consumed),
            "production packet reader rejected a multi-unit removal");
        Require(router.Dispatch(fixture.mode, packet), "default client router did not dispatch a Pneuma unit removal");
    }
    Require(fixture.world.GetSkillByAID(100) == nullptr && fixture.world.GetSkillByAID(200) == nullptr
        && std::none_of(fixture.world.m_gameObjectList.begin(), fixture.world.m_gameObjectList.end(),
            [](CGameObject* object) {
                const CSkill* skill = dynamic_cast<const CSkill*>(object);
                return skill != nullptr && (skill->m_aid == 100 || skill->m_aid == 200);
            }),
        "0x0120 did not remove both updated units from CWorld registries");

    auto dispatch = [&](const std::vector<u8>& bytes) {
        PacketView packet{};
        int consumed = 0;
        Require(TryReadPacket(bytes.data(), static_cast<int>(bytes.size()), packet, consumed)
            && consumed == static_cast<int>(bytes.size()) && router.Dispatch(fixture.mode, packet),
            "skill unit reuse fixture did not reach its production route");
    };
    dispatch(packets[2].bytes);
    auto foreignEntry = packets[0].bytes;
    foreignEntry[6] = 2;
    auto oversizedEntry = foreignEntry;
    oversizedEntry.push_back(0);
    Require(router.Dispatch(fixture.mode, {0x011F, 17, oversizedEntry.data()})
        && !fixture.world.GetSkillByAID(100), "oversized unit entry created a skill object");

    dispatch(foreignEntry);
    CSkill* reused = fixture.world.GetSkillByAID(100);
    Require(reused && reused->m_isVisibleBody, "reused unit ID inherited stale visibility");
    foreignEntry[15] = 0;
    dispatch(foreignEntry);
    Require(fixture.world.GetSkillByAID(100) == reused && !reused->m_isVisibleBody,
        "invisible unit update ignored the wire flag or duplicated the unit");
    foreignEntry[15] = 1;
    dispatch(foreignEntry);
    Require(fixture.world.GetSkillByAID(100) == reused && reused->m_isVisibleBody,
        "visible update after a hidden unit did not restore visibility");

    auto oversizedRemoval = packets[2].bytes;
    oversizedRemoval.push_back(0);
    auto unknownRemoval = packets[2].bytes;
    unknownRemoval[2] = 99;
    dispatch(unknownRemoval);
    Require(router.Dispatch(fixture.mode, {0x0120, 7, oversizedRemoval.data()})
        && fixture.world.GetSkillByAID(100) == reused && reused->m_isVisibleBody,
        "unknown or oversized removal mutated the active unit");
    dispatch(packets[2].bytes);
    Require(!fixture.world.GetSkillByAID(100), "valid removal did not retire the reused unit");
    std::cout << "CWorld::UpdateGameObjects units=2 jobs=133,133 retained=2 removed=2\n";
}

void ReplayResourceBackedMultiUnitWorldUpdate(const std::string& path)
{
    const std::vector<ScenarioPacket> packets = LoadPacketSequence(path);
    Require(packets.size() == 4 && packets[0].opcode == 0x011F && packets[0].bytes.size() == 16
        && packets[1].opcode == 0x011F && packets[1].bytes.size() == 16
        && packets[2].opcode == 0x0120 && packets[2].bytes.size() == 6
        && packets[3].opcode == 0x0120 && packets[3].bytes.size() == 6,
        "resource-backed world update requires two unit entries followed by both removals");
    Require(packets[0].bytes[14] == 131 && packets[1].bytes[14] == 131
        && ReadU32LE(packets[0].bytes.data() + 2) == 100
        && ReadU32LE(packets[1].bytes.data() + 2) == 200
        && ReadU32LE(packets[2].bytes.data() + 2) == 100
        && ReadU32LE(packets[3].bytes.data() + 2) == 200,
        "resource-backed fixture must use two distinct job131 unit AIDs");

    g_resMgr.RegisterType("tga", "", new CBitmapRes());
    Fixture fixture(path);
    CGameModePacketRouter router;
    RegisterDefaultGameModePacketHandlers(router);
    for (std::size_t index = 0; index < 2; ++index) {
        PacketView packet{};
        int consumed = 0;
        Require(TryReadPacket(packets[index].bytes.data(), static_cast<int>(packets[index].bytes.size()), packet, consumed),
            "production packet reader rejected a resource-backed unit entry");
        Require(router.Dispatch(fixture.mode, packet), "default client router did not dispatch resource-backed unit entry");
    }

    CSkill* first = fixture.world.GetSkillByAID(100);
    CSkill* second = fixture.world.GetSkillByAID(200);
    Require(first != nullptr && second != nullptr && first->m_job == 131 && second->m_job == 131,
        "two job131 units were not registered before the resource-backed world update");
    const int oldSkipFrame = g_isSkipFrame;
    g_isSkipFrame = 1;
    fixture.world.UpdateActors();
    g_isSkipFrame = oldSkipFrame;

    const auto countRegisteredSkill = [&fixture](CSkill* skill) {
        return std::count(fixture.world.m_skillList.begin(), fixture.world.m_skillList.end(), skill);
    };
    const auto countRegisteredObject = [&fixture](CGameObject* object) {
        return std::count(fixture.world.m_gameObjectList.begin(), fixture.world.m_gameObjectList.end(), object);
    };
    Require(countRegisteredSkill(first) == 1 && countRegisteredSkill(second) == 1
        && countRegisteredObject(first) == 1 && countRegisteredObject(second) == 1,
        "full world frame did not retain each job131 unit exactly once in both registries");

    const auto isActiveLoopEffect = [&fixture](CSkill* skill) {
        return skill->m_LoopEffect != nullptr
            && skill->m_LoopEffect->GetEffectType() == 319
            && skill->m_LoopEffect->GetStateCount() > 0
            && std::find(fixture.world.m_gameObjectList.begin(), fixture.world.m_gameObjectList.end(), skill->m_LoopEffect)
                != fixture.world.m_gameObjectList.end();
    };
    const bool firstEffectProcessed = isActiveLoopEffect(first);
    const bool secondEffectProcessed = isActiveLoopEffect(second);
    CGameObject* const firstLoopEffect = first->m_LoopEffect;
    CGameObject* const secondLoopEffect = second->m_LoopEffect;
    Require(firstLoopEffect != nullptr && secondLoopEffect != nullptr
        && countRegisteredObject(firstLoopEffect) == 1 && countRegisteredObject(secondLoopEffect) == 1,
        "full world frame did not register each unit's loop effect exactly once");
    CBitmapRes* alphaDown = g_resMgr.GetAs<CBitmapRes>("data\\texture\\effect\\alpha_down.tga");
    const bool alphaDownLoaded = alphaDown != nullptr && alphaDown->m_data != nullptr
        && alphaDown->m_width > 0 && alphaDown->m_height > 0;

    for (std::size_t index = 2; index < packets.size(); ++index) {
        PacketView packet{};
        int consumed = 0;
        Require(TryReadPacket(packets[index].bytes.data(), static_cast<int>(packets[index].bytes.size()), packet, consumed),
            "production packet reader rejected a resource-backed unit removal");
        Require(router.Dispatch(fixture.mode, packet), "default client router did not dispatch resource-backed unit removal");
    }
    fixture.world.UpdateGameObjects();
    Require(firstEffectProcessed && secondEffectProcessed,
        "full world frame did not process both appended effect319 objects in the live-object pass");
    Require(alphaDownLoaded,
        "effect319 did not load its source alpha_down.tga texture during the world update");
    Require(fixture.world.GetSkillByAID(100) == nullptr && fixture.world.GetSkillByAID(200) == nullptr,
        "0x0120 did not remove both resource-backed job131 units");
    Require(countRegisteredObject(firstLoopEffect) == 0 && countRegisteredObject(secondLoopEffect) == 0,
        "full world frame fixture cleanup left detached effect319 objects registered");
    std::cout << "CWorld::UpdateActors units=2 jobs=131,131 effects=319,319 texture=alpha_down.tga processed=2 removed=2\n";
}

void ReplayTrapRevealLifecycle(const std::string& path)
{
    const std::vector<ScenarioPacket> packets = LoadPacketSequence(path);
    Require(packets.size() == 4, "trap lifecycle requires set, hide, reveal, and remove packets");
    Require(packets[0].opcode == 0x011F && packets[0].bytes.size() == 16
        && packets[1].opcode == 0x011F && packets[1].bytes.size() == 16,
        "trap lifecycle must begin with two 16-byte skill-unit entries");
    Require(packets[2].opcode == 0x01AC && packets[2].bytes.size() == 6,
        "trap lifecycle reveal must use the 6-byte 0x01AC packet");
    Require(packets[3].opcode == 0x0120 && packets[3].bytes.size() == 6,
        "trap lifecycle removal must use the 6-byte 0x0120 packet");

    Fixture fixture(path);
    CGameModePacketRouter router;
    RegisterDefaultGameModePacketHandlers(router);
    const bool expectedVisibility[] = { true, false, true, false };
    for (std::size_t index = 0; index < packets.size(); ++index) {
        if (index == 2) {
            auto oversized = packets[index].bytes;
            oversized.push_back(0);
            Require(router.Dispatch(fixture.mode, {0x01ac, static_cast<u16>(oversized.size()), oversized.data()}),
                "oversized trap update did not reach the validation path");
            const auto* hidden = fixture.world.GetSkillByAID(100);
            Require(hidden && !hidden->m_isVisibleBody, "oversized trap update revealed the hidden unit");
        }
        PacketView packet{};
        int consumed = 0;
        Require(TryReadPacket(packets[index].bytes.data(), static_cast<int>(packets[index].bytes.size()), packet, consumed),
            "production packet reader rejected trap lifecycle packet");
        Require(packet.packetId == packets[index].opcode && consumed == static_cast<int>(packets[index].bytes.size()),
            "trap lifecycle packet framing differs from scenario metadata");
        Require(router.Dispatch(fixture.mode, packet), "default client router did not dispatch trap lifecycle packet");
        CSkill* trap = fixture.world.GetSkillByAID(100);
        if (index < 3) {
            Require(trap != nullptr, "trap lifecycle packet unexpectedly lost unit AID100");
            Require((trap->m_isVisibleBody != 0) == expectedVisibility[index],
                "trap visibility does not match set-hidden-reveal packet sequence");
            Require(trap->m_job == 143 && trap->m_pos.x == -27.5f && trap->m_pos.y == 7.5f && trap->m_pos.z == 22.5f,
                "trap job or packet-cell terrain position differs from Ref");
            Require(trap->m_3dactor == nullptr, "trap fixture unexpectedly loaded an external model resource");
        } else {
            Require(trap == nullptr, "trap removal did not erase unit AID100");
        }
    }
    Require(router.Dispatch(fixture.mode, {0x01ac, 6, packets[2].bytes.data()})
        && fixture.world.GetSkillByAID(100) == nullptr, "late trap update restored a removed unit");
    std::cout << "Trap job=143 aid=100 hidden=1 revealed=1 removed=1 model_resource=not-loaded\n";
}

void ReplayTrapModelResource(const std::string& path)
{
    const std::vector<ScenarioPacket> packets = LoadPacketSequence(path);
    Require(packets.size() == 4 && packets[0].opcode == 0x011F && packets[0].bytes[14] == 143
        && packets[3].opcode == 0x0120,
        "trap model resource replay requires job143 entry template and final removal packet");

    g_resMgr.RegisterType("rsm", "", new C3dModelRes());
    g_resMgr.RegisterType("bmp", "", new CBitmapRes());
    const std::string modelDirectory = "\xBF\xDC\xBA\xCE\xBC\xD2\xC7\xB0";
    const std::string modelStem = "\xC6\xAE\xB7\xA6";
    struct TrapModelPath { int job; const char* suffix; };
    const TrapModelPath trapModelPaths[] = {
        { 143, "03_3" }, { 144, "02" }, { 145, "01" }, { 147, "03" },
        { 148, "03_6" }, { 149, "03_4" }, { 150, "03_5" }, { 151, "03_2" },
        { 152, "04" }, { 153, "05" },
    };
    std::vector<std::pair<int, C3dModelRes*>> models;
    std::map<int, std::string> modelNames;
    std::set<std::string> materialNames;
    for (const TrapModelPath& mapping : trapModelPaths) {
        const std::string modelPath = "data\\model\\" + modelDirectory + "\\" + modelStem + mapping.suffix + ".rsm";
        Require(g_fileMgr.IsDataExist(modelPath.c_str()), "bundled trap RSM is not staged: " + modelPath);
        C3dModelRes* model = g_resMgr.GetAs<C3dModelRes>(modelPath.c_str());
        Require(model != nullptr && !model->m_objectList.empty() && !model->m_materialNames.empty(),
            "trap RSM failed to parse its node/material resources: " + modelPath);
        for (const std::string& materialName : model->m_materialNames) {
            materialNames.emplace(materialName);
        }
        models.emplace_back(mapping.job, model);
        modelNames.emplace(mapping.job, modelDirectory + "\\" + modelStem + mapping.suffix + ".rsm");
    }

    for (const std::string& materialName : materialNames) {
        const std::string bitmapPath = "data\\texture\\" + materialName;
        CBitmapRes* bitmap = g_resMgr.GetAs<CBitmapRes>(bitmapPath.c_str());
        Require(bitmap != nullptr && bitmap->m_data != nullptr && bitmap->m_width > 0 && bitmap->m_height > 0,
            "trap material BMP failed to load from the bundled texture fixture: " + bitmapPath);
    }

    struct TextureCacheRestore {
        std::map<std::string, std::optional<CTexture*>> previous;

        ~TextureCacheRestore()
        {
            for (const auto& [key, value] : previous) {
                const auto entry = g_texMgr.m_texTable.find(key.c_str());
                if (entry == g_texMgr.m_texTable.end()) continue;
                if (value) entry->second = *value;
                else g_texMgr.m_texTable.erase(entry);
            }
        }
    } textureCacheRestore;
    for (const std::string& materialName : materialNames) {
        const std::string textureCacheKey = "@mk:" + materialName;
        const auto existing = g_texMgr.m_texTable.find(textureCacheKey.c_str());
        const auto saved = textureCacheRestore.previous.emplace(textureCacheKey,
            existing == g_texMgr.m_texTable.end() ? std::nullopt : std::optional<CTexture*>{existing->second}).first;
        if (existing == g_texMgr.m_texTable.end()) {
            g_texMgr.m_texTable.emplace(saved->first.c_str(), &CTexMgr::s_dummy_texture);
        } else {
            existing->second = &CTexMgr::s_dummy_texture;
        }
    }

    for (const auto& [job, model] : models) {
        C3dActor actor;
        Require(actor.AssignModel(*model), "C3dActor rejected a mapped trap model for job" + std::to_string(job));
        actor.SetFrame(3);
        Require(actor.m_node != nullptr && actor.m_curMotion == 3,
            "trap model actor did not create its node and Ref frame for job" + std::to_string(job));
    }
    // Exercise multiple worker ranges and repeated, interleaved model
    // bindings. Compare each result with the individual actor path.
    {
        C3dWorldRes scene;
        CWorld world;
        const vector3d light{0.5f, 0.7f, 0.5f}, diffuse{0.8f, 0.9f, 1.0f}, ambient{0.3f, 0.2f, 0.4f};
        for (int i = 0; i < 256; ++i) {
            auto* info = new C3dWorldRes::actorInfo{};
            scene.m_3dActors.push_back(info);
            const auto& file = modelNames.at(models[i % models.size()].first);
            Require(file.size() < sizeof(info->modelName), "map model fixture name too long");
            std::strcpy(info->modelName, file.c_str());
            info->pos = vector3d{float(i), 2.0f, float(i % 11)};
            info->rot.y = float(i);
            info->scale = vector3d{1.0f, 1.5f, 1.0f};
        }
        Require(world.BuildBackgroundObjects(scene, light, diffuse, ambient)
            && world.m_bgObjList.size() == scene.m_3dActors.size(), "map assembly lost instances");
        const auto compareNodes = [&](auto&& visit, const C3dNode& a, const C3dNode& b) -> void {
            Require(a.m_mesh == b.m_mesh && a.m_textures == b.m_textures
                && a.m_children.size() == b.m_children.size() && a.m_colorInfo.size() == b.m_colorInfo.size(),
                "prepared map changed geometry or materials");
            for (size_t j = 0; j < a.m_colorInfo.size(); ++j)
                Require(a.m_colorInfo[j].baseColor == b.m_colorInfo[j].baseColor
                    && a.m_colorInfo[j].lightmapColor == b.m_colorInfo[j].lightmapColor, "map lighting changed");
            for (size_t j = 0; j < a.m_children.size(); ++j) visit(visit, *a.m_children[j], *b.m_children[j]);
        };
        size_t index = 0;
        for (const auto* info : scene.m_3dActors) {
            C3dActor single;
            single.m_pos = info->pos;
            single.m_scale = info->scale;
            single.m_rot = info->rot;
            Require(single.AssignModel(*models[index % models.size()].second), "single map assignment failed");
            single.UpdateVertexColor(light, diffuse, ambient);
            const auto* built = world.m_bgObjList[index++];
            Require(built->m_pos.x == single.m_pos.x && built->m_boundRadius == single.m_boundRadius
                && !std::memcmp(built->m_wtm.m, single.m_wtm.m, sizeof(single.m_wtm.m)), "map order or transform changed");
            compareNodes(compareNodes, *built->m_node, *single.m_node);
        }
    }
    Fixture fixture(path);
    CGameModePacketRouter router;
    RegisterDefaultGameModePacketHandlers(router);
    auto writeU32LE = [](std::vector<u8>& bytes, std::size_t offset, u32 value) {
        Require(offset + 4 <= bytes.size(), "trap model packet AID field is out of bounds");
        for (int byte = 0; byte < 4; ++byte) {
            bytes[offset + byte] = static_cast<u8>((value >> (byte * 8)) & 0xFF);
        }
    };
    for (std::size_t index = 0; index < models.size(); ++index) {
        const int job = models[index].first;
        const u32 aid = static_cast<u32>(100 + index);
        std::vector<u8> entryBytes = packets[0].bytes;
        entryBytes[14] = static_cast<u8>(job);
        entryBytes[15] = 1;
        writeU32LE(entryBytes, 2, aid);
        PacketView entry{};
        int consumed = 0;
        Require(TryReadPacket(entryBytes.data(), static_cast<int>(entryBytes.size()), entry, consumed)
            && consumed == static_cast<int>(entryBytes.size()) && router.Dispatch(fixture.mode, entry),
            "production router rejected resource-backed trap job" + std::to_string(job) + " entry");
        CSkill* trap = fixture.world.GetSkillByAID(aid);
        Require(trap != nullptr && trap->m_job == job && trap->m_isVisibleBody != 0
            && trap->m_3dactor != nullptr && trap->m_3dactor->m_node != nullptr,
            "visible trap job" + std::to_string(job) + " did not attach its parsed RSM actor");
        Require(std::string(trap->m_3dactor->m_name) == modelNames.at(job)
            && std::fabs(trap->m_3dactor->m_animSpeed - 0.33333334f) < 1.0e-6f
            && trap->m_3dactor->m_curMotion == 3
            && trap->m_3dactor->m_blockType == 0
            && trap->m_3dactor->m_isHideCheck == 0
            && trap->m_3dactor->m_animType == 0
            && trap->m_3dactor->m_pos.x == trap->m_pos.x
            && trap->m_3dactor->m_pos.y == trap->m_pos.y
            && trap->m_3dactor->m_pos.z == trap->m_pos.z,
            "trap model actor fields differ from ShowModel Ref parameters for job" + std::to_string(job));

        std::vector<u8> removalBytes = packets[3].bytes;
        writeU32LE(removalBytes, 2, aid);
        PacketView removal{};
        consumed = 0;
        Require(TryReadPacket(removalBytes.data(), static_cast<int>(removalBytes.size()), removal, consumed)
            && consumed == static_cast<int>(removalBytes.size()) && router.Dispatch(fixture.mode, removal),
            "production router rejected resource-backed job" + std::to_string(job) + " removal");
        Require(fixture.world.GetSkillByAID(aid) == nullptr
            && std::none_of(fixture.world.m_gameObjectList.begin(), fixture.world.m_gameObjectList.end(),
                [aid](CGameObject* object) {
                    const CSkill* skill = dynamic_cast<const CSkill*>(object);
                    return skill != nullptr && skill->m_aid == aid;
                }),
            "job" + std::to_string(job) + " removal did not destroy its resource-backed skill unit");
    }

    std::cout << "Trap models packet_attached_removed=" << models.size()
        << " materials_loaded=" << materialNames.size() << "\n";
}

void ReplayLandMineTriggerLifecycle(const std::string& path)
{
    const std::vector<ScenarioPacket> packets = LoadPacketSequence(path);
    Require(packets.size() == 4, "Land Mine trigger requires entry, damage, active-look, and removal packets");
    Require(packets[0].opcode == 0x011F && packets[0].bytes.size() == 16
            && packets[0].bytes[14] == 147,
        "Land Mine trigger must begin with a job147 0x011F unit entry");
    Require(packets[1].opcode == 0x01DE && packets[1].bytes.size() == 33
            && ReadU16LE(packets[1].bytes.data() + 2) == 116,
        "Land Mine trigger must include a 33-byte HT_LANDMINE 0x01DE damage notification");
    Require(packets[2].opcode == 0x01D7 && packets[2].bytes.size() == 11
            && ReadU32LE(packets[2].bytes.data() + 2) == 100
            && ReadU32LE(packets[2].bytes.data() + 7) == 135,
        "Land Mine trigger must transform unit AID100 to active Fire Pillar job135");
    Require(packets[3].opcode == 0x0120 && packets[3].bytes.size() == 6,
        "Land Mine trigger must end with a 0x0120 removal packet");

    Fixture fixture(path);
    CGameModePacketRouter router;
    RegisterDefaultGameModePacketHandlers(router);
    bool dispatchedDamageNotify = false;
    bool foundDamageNotify = false;
    bool foundActiveEffect = false;
    for (const ScenarioPacket& scenarioPacket : packets) {
        PacketView packet{};
        int consumed = 0;
        Require(TryReadPacket(scenarioPacket.bytes.data(), static_cast<int>(scenarioPacket.bytes.size()), packet, consumed),
            "production packet reader rejected Land Mine trigger packet");
        Require(packet.packetId == scenarioPacket.opcode && consumed == static_cast<int>(scenarioPacket.bytes.size()),
            "Land Mine trigger packet framing differs from scenario metadata");
        Require(router.Dispatch(fixture.mode, packet), "default client router did not dispatch Land Mine trigger packet");
        if (scenarioPacket.opcode == 0x011F) {
            CSkill* unit = fixture.world.GetSkillByAID(100);
            Require(unit != nullptr && unit->m_job == 147 && unit->m_isVisibleBody == 1,
                "Land Mine entry did not create the visible job147 unit");
        } else if (scenarioPacket.opcode == 0x01DE) {
            dispatchedDamageNotify = true;
            Require(ReadU32LE(scenarioPacket.bytes.data() + 4) == 100
                    && ReadU32LE(scenarioPacket.bytes.data() + 8) == 2,
                "HT_LANDMINE trigger packet must report trap-unit AID100 attacking target AID2");
        } else if (scenarioPacket.opcode == 0x01D7) {
            CSkill* unit = fixture.world.GetSkillByAID(100);
            Require(unit != nullptr && unit->m_job == 135,
                "0x01D7 did not change Land Mine unit to active Fire Pillar job135");
            std::this_thread::sleep_for(std::chrono::milliseconds(24));
            Require(unit->OnProcess() != 0,
                "active Fire Pillar unit should remain alive after its first nominal process step");
        } else {
            Require(fixture.world.GetSkillByAID(100) == nullptr,
                "0x0120 did not remove triggered Land Mine from CWorld skill list");
            Require(std::none_of(fixture.world.m_gameObjectList.begin(), fixture.world.m_gameObjectList.end(),
                    [](CGameObject* object) {
                        const CSkill* skill = dynamic_cast<const CSkill*>(object);
                        return skill != nullptr && skill->m_aid == 100;
                    }),
                "0x0120 did not remove triggered Land Mine from CWorld object ownership list");
        }
    }

    std::ifstream runtimeLog("log/debug_midgard_" + std::to_string(GetCurrentProcessId()) + ".log");
    Require(static_cast<bool>(runtimeLog), "production runtime log was not created for Land Mine trigger");
    std::string logLine;
    while (std::getline(runtimeLog, logLine)) {
        foundDamageNotify = foundDamageNotify
            || logLine.find("[GameMode] skill damage opcode=0x01DE src=100 dst=2 skill=116") != std::string::npos;
        foundActiveEffect = foundActiveEffect
            || logLine.find("[REPLAY] LaunchEffect id=138 actor=100") != std::string::npos;
    }
    Require(dispatchedDamageNotify && foundDamageNotify,
        "runtime trace did not record the HT_LANDMINE damage notification");
    Require(foundActiveEffect, "active Fire Pillar did not launch Ref effect138");
    std::cout << "LandMine trigger aid=100 skill=116 activeJob=135 effect=138 removed=1\n";
}

void ReplayGraffitiLifecycle(const std::string& path)
{
    const std::vector<ScenarioPacket> packets = LoadPacketSequence(path);
    Require(packets.size() == 2 && packets[0].opcode == 0x01C9 && packets[0].bytes.size() == 97
        && packets[1].opcode == 0x0120 && packets[1].bytes.size() == 6,
        "Graffiti lifecycle requires a 97-byte entry and 6-byte removal packet");
    Require(packets[0].bytes[16] == 1 && ReadU32LE(packets[0].bytes.data() + 2) == 200
        && ReadU32LE(packets[0].bytes.data() + 6) == 1
        && ReadU16LE(packets[0].bytes.data() + 10) == 10
        && ReadU16LE(packets[0].bytes.data() + 12) == 20,
        "Graffiti entry must identify unit AID200, creator AID1, and cell(10,20)");
    Require(std::find(packets[0].bytes.begin() + 17, packets[0].bytes.begin() + 97, 0) != packets[0].bytes.begin() + 97,
        "Graffiti text must be NUL-terminated within its 80-byte field");

    Fixture fixture(path);
    CGameModePacketRouter router;
    RegisterDefaultGameModePacketHandlers(router);
    for (std::size_t index = 0; index < packets.size(); ++index) {
        PacketView packet{};
        int consumed = 0;
        Require(TryReadPacket(packets[index].bytes.data(), static_cast<int>(packets[index].bytes.size()), packet, consumed),
            "production packet reader rejected Graffiti lifecycle packet");
        Require(packet.packetId == packets[index].opcode && consumed == static_cast<int>(packets[index].bytes.size()),
            "Graffiti packet framing differs from scenario metadata");
        Require(router.Dispatch(fixture.mode, packet), "default client router did not dispatch Graffiti lifecycle packet");

        CSkill* skill = fixture.world.GetSkillByAID(200);
        if (index == 0) {
            auto* graffiti = dynamic_cast<CGraffiSkill*>(skill);
            Require(graffiti != nullptr, "0x01C9 did not create a CGraffiSkill");
            Require(std::find(fixture.world.m_gameObjectList.begin(), fixture.world.m_gameObjectList.end(), graffiti)
                    != fixture.world.m_gameObjectList.end(),
                "Graffiti was not registered in CWorld game object ownership");
            Require(graffiti->OnProcess() != 0, "Graffiti did not remain active after entry");
            const auto objects = fixture.world.m_gameObjectList.size();
            const auto units = fixture.world.m_skillList.size();
            Require(router.Dispatch(fixture.mode, packet)
                && fixture.world.GetSkillByAID(200) == graffiti
                && fixture.world.m_gameObjectList.size() == objects && fixture.world.m_skillList.size() == units,
                "repeated graffiti entry registered a second object for the same unit");
        } else {
            Require(skill == nullptr, "0x0120 did not remove Graffiti from CWorld skill lookup");
            Require(std::none_of(fixture.world.m_gameObjectList.begin(), fixture.world.m_gameObjectList.end(),
                    [](CGameObject* object) {
                        const CSkill* candidate = dynamic_cast<const CSkill*>(object);
                        return candidate != nullptr && candidate->m_aid == 200;
                    }),
                "0x0120 did not remove Graffiti from CWorld object ownership");
        }
    }
    std::cout << "Graffiti aid=200 creator=1 cell=(10,20) text_field=80 active=1 removed=1\n";
}

void ReplaySavedEffectTrapTriggerLifecycle(const std::string& path, int trapJob, int skillId, int effectId,
    const std::string& trapName)
{
    const std::vector<ScenarioPacket> packets = LoadPacketSequence(path);
    Require(packets.size() == 6 && packets[0].opcode == 0x011F && packets[0].bytes.size() == 16
        && packets[1].opcode == 0x011F && packets[1].bytes.size() == 16
        && packets[2].opcode == 0x01AC && packets[2].bytes.size() == 6
        && packets[3].opcode == 0x01DE && packets[3].bytes.size() == 33
        && packets[4].opcode == 0x01D7 && packets[4].bytes.size() == 11
        && packets[5].opcode == 0x0120 && packets[5].bytes.size() == 6,
        "saved-effect trap trigger requires set, hide, reveal, damage, used-trap update, and removal packets");
    Require(packets[0].bytes[14] == trapJob && packets[1].bytes[14] == trapJob
        && ReadU16LE(packets[3].bytes.data() + 2) == skillId
        && ReadU32LE(packets[3].bytes.data() + 4) == 100 && ReadU32LE(packets[3].bytes.data() + 8) == 2
        && ReadU32LE(packets[4].bytes.data() + 2) == 100 && ReadU32LE(packets[4].bytes.data() + 7) == 140,
        "trap trigger job, damage skill, actor ids, or used-trap activation differs from Ref");

    Fixture fixture(path);
    CGameModePacketRouter router;
    RegisterDefaultGameModePacketHandlers(router);
    bool sawDamageNotify = false;
    bool sawExpectedEffect = false;
    for (std::size_t index = 0; index < packets.size(); ++index) {
        PacketView packet{};
        int consumed = 0;
        Require(TryReadPacket(packets[index].bytes.data(), static_cast<int>(packets[index].bytes.size()), packet, consumed),
            "production packet reader rejected Blast Mine trigger packet");
        Require(packet.packetId == packets[index].opcode && consumed == static_cast<int>(packets[index].bytes.size()),
            "trap packet framing differs from scenario metadata");
        Require(router.Dispatch(fixture.mode, packet), "default client router did not dispatch trap trigger packet");

        CSkill* unit = fixture.world.GetSkillByAID(100);
        if (index == 0) {
            Require(unit != nullptr && unit->m_job == trapJob && unit->m_effectId == effectId
                    && unit->m_isVisibleBody == 1,
                trapName + " entry did not initialize its Ref saved-effect trap job");
        } else if (index == 1) {
            Require(unit != nullptr && unit->m_job == trapJob && unit->m_isVisibleBody == 0,
                "duplicate trap entry did not hide " + trapName);
        } else if (index == 2) {
            Require(unit != nullptr && unit->m_isVisibleBody == 1,
                "0x01AC did not reveal hidden " + trapName);
        } else if (index == 3) {
            Require(unit != nullptr && unit->m_job == trapJob,
                trapName + " damage notification unexpectedly changed its unit job");
        } else if (index == 4) {
            Require(unit != nullptr && unit->m_job == 140,
                "0x01D7 did not activate " + trapName + " as used-trap job140");
        } else {
            Require(unit == nullptr, "0x0120 did not remove triggered " + trapName + " from CWorld skill list");
            Require(std::none_of(fixture.world.m_gameObjectList.begin(), fixture.world.m_gameObjectList.end(),
                    [](CGameObject* object) {
                        const CSkill* skill = dynamic_cast<const CSkill*>(object);
                        return skill != nullptr && skill->m_aid == 100;
                    }),
                "0x0120 did not remove triggered " + trapName + " from CWorld object ownership list");
        }
    }

    std::ifstream runtimeLog("log/debug_midgard_" + std::to_string(GetCurrentProcessId()) + ".log");
    Require(static_cast<bool>(runtimeLog), "production runtime log was not created for " + trapName + " trigger");
    std::string logLine;
    while (std::getline(runtimeLog, logLine)) {
        sawDamageNotify = sawDamageNotify
            || logLine.find("[GameMode] skill damage opcode=0x01DE src=100 dst=2 skill=" + std::to_string(skillId)) != std::string::npos;
        sawExpectedEffect = sawExpectedEffect
            || logLine.find("[REPLAY] LaunchEffect id=" + std::to_string(effectId) + " actor=100") != std::string::npos;
    }
    Require(sawDamageNotify, "runtime trace did not record the trap damage notification");
    Require(sawExpectedEffect, "used-trap job140 did not launch the saved Ref effect");
    std::cout << trapName << " trigger aid=100 skill=" << skillId << " hidden=1 revealed=1 activeJob=140 effect="
        << effectId << " removed=1\n";
}

void ReplayFlasherTriggerLifecycle(const std::string& path)
{
    const std::vector<ScenarioPacket> packets = LoadPacketSequence(path);
    Require(packets.size() == 6 && packets[0].opcode == 0x011F && packets[0].bytes.size() == 16
        && packets[1].opcode == 0x011F && packets[1].bytes.size() == 16
        && packets[2].opcode == 0x01AC && packets[2].bytes.size() == 6
        && packets[3].opcode == 0x0119 && packets[3].bytes.size() == 13
        && packets[4].opcode == 0x01D7 && packets[4].bytes.size() == 11
        && packets[5].opcode == 0x0120 && packets[5].bytes.size() == 6,
        "Flasher trigger requires entry, hide, reveal, blind state, used-trap update, and removal packets");
    Require(packets[0].bytes[14] == 150 && packets[1].bytes[14] == 150
        && ReadU32LE(packets[3].bytes.data() + 2) == 2
        && ReadU16LE(packets[3].bytes.data() + 8) == 0x0010
        && ReadU32LE(packets[4].bytes.data() + 7) == 140,
        "Flasher must apply OPT2_BLIND to target AID2 and switch unit job150 to used-trap job140");

    Fixture fixture(path);
    CGameModePacketRouter router;
    RegisterDefaultGameModePacketHandlers(router);
    bool sawEffect99 = false;
    for (std::size_t index = 0; index < packets.size(); ++index) {
        PacketView packet{};
        int consumed = 0;
        Require(TryReadPacket(packets[index].bytes.data(), static_cast<int>(packets[index].bytes.size()), packet, consumed),
            "production packet reader rejected Flasher trigger packet");
        Require(packet.packetId == packets[index].opcode && consumed == static_cast<int>(packets[index].bytes.size()),
            "Flasher packet framing differs from scenario metadata");
        Require(router.Dispatch(fixture.mode, packet), "default client router did not dispatch Flasher trigger packet");

        CSkill* unit = fixture.world.GetSkillByAID(100);
        if (index == 0) {
            Require(unit != nullptr && unit->m_job == 150 && unit->m_effectId == 99
                    && unit->m_isVisibleBody == 1,
                "Flasher entry did not initialize visible job150 with saved effect99");
        } else if (index == 1) {
            Require(unit != nullptr && unit->m_job == 150 && unit->m_isVisibleBody == 0,
                "duplicate trap entry did not hide Flasher job150");
        } else if (index == 2) {
            Require(unit != nullptr && unit->m_isVisibleBody == 1,
                "0x01AC did not reveal hidden Flasher job150");
        } else if (index == 3) {
            Require(unit != nullptr && unit->m_job == 150 && fixture.target.m_healthState == 0x0010,
                "0x0119 did not apply Ref OPT2_BLIND to the target while preserving Flasher job150");
        } else if (index == 4) {
            Require(unit != nullptr && unit->m_job == 140,
                "0x01D7 did not transition Flasher to used-trap job140");
        } else {
            Require(unit == nullptr, "0x0120 did not remove triggered Flasher from CWorld skill list");
            Require(std::none_of(fixture.world.m_gameObjectList.begin(), fixture.world.m_gameObjectList.end(),
                    [](CGameObject* object) {
                        const CSkill* skill = dynamic_cast<const CSkill*>(object);
                        return skill != nullptr && skill->m_aid == 100;
                    }),
                "0x0120 did not remove triggered Flasher from CWorld object ownership list");
        }
    }

    std::ifstream runtimeLog("log/debug_midgard_" + std::to_string(GetCurrentProcessId()) + ".log");
    Require(static_cast<bool>(runtimeLog), "production runtime log was not created for Flasher trigger");
    std::string logLine;
    while (std::getline(runtimeLog, logLine)) {
        sawEffect99 = sawEffect99 || logLine.find("[REPLAY] LaunchEffect id=99 actor=100") != std::string::npos;
    }
    Require(sawEffect99, "used-trap job140 did not launch saved Ref Flasher effect99");
    std::cout << "Flasher trigger aid=100 skill=120 target=2 blind=1 activeJob=140 effect=99 removed=1\n";
}

void ReplayAnkleSnareTriggerLifecycle(const std::string& path)
{
    const std::vector<ScenarioPacket> packets = LoadPacketSequence(path);
    Require(packets.size() == 4 && packets[0].opcode == 0x011F && packets[0].bytes.size() == 16
        && packets[1].opcode == 0x0088 && packets[1].bytes.size() == 10
        && packets[2].opcode == 0x01AC && packets[2].bytes.size() == 6
        && packets[3].opcode == 0x0120 && packets[3].bytes.size() == 6,
        "Ankle Snare trigger requires entry, target fix-position, unit update, and removal packets");
    Require(packets[0].bytes[14] == 145
        && ReadU32LE(packets[1].bytes.data() + 2) == 2
        && static_cast<s16>(ReadU16LE(packets[1].bytes.data() + 6)) == 10
        && static_cast<s16>(ReadU16LE(packets[1].bytes.data() + 8)) == 20,
        "Ankle Snare must retain unit job145 and snap target AID2 to trap cell(10,20)");

    Fixture fixture(path, true);
    fixture.target.m_isMoving = 1;
    vector3d trapPos{};
    fixture.mode.GetClientCoor(10, 20, trapPos.x, trapPos.z);
    CGameModePacketRouter router;
    RegisterDefaultGameModePacketHandlers(router);
    for (std::size_t index = 0; index < packets.size(); ++index) {
        PacketView packet{};
        int consumed = 0;
        Require(TryReadPacket(packets[index].bytes.data(), static_cast<int>(packets[index].bytes.size()), packet, consumed),
            "production packet reader rejected Ankle Snare trigger packet");
        Require(packet.packetId == packets[index].opcode && consumed == static_cast<int>(packets[index].bytes.size()),
            "Ankle Snare packet framing differs from scenario metadata");
        Require(router.Dispatch(fixture.mode, packet), "default client router did not dispatch Ankle Snare trigger packet");

        CSkill* unit = fixture.world.GetSkillByAID(100);
        if (index == 0) {
            Require(unit != nullptr && unit->m_job == 145 && unit->m_isVisibleBody == 1,
                "Ankle Snare entry did not initialize visible unit job145");
        } else if (index == 1) {
            const auto cell = fixture.mode.m_actorPosList.find(2);
            Require(unit != nullptr && unit->m_job == 145 && cell != fixture.mode.m_actorPosList.end()
                    && cell->second.x == 10 && cell->second.y == 20
                    && fixture.target.m_moveSrcX == 10 && fixture.target.m_moveSrcY == 20
                    && fixture.target.m_pos.x == trapPos.x && fixture.target.m_pos.z == trapPos.z
                    && !fixture.target.m_isMoving,
                "0x0088 did not snap Ankle Snare target AID2 to cell(10,20)");
        } else if (index == 2) {
            Require(unit != nullptr && unit->m_job == 145 && unit->m_isVisibleBody == 1,
                "0x01AC did not update/reveal Ankle Snare while preserving trap job145");
        } else {
            Require(unit == nullptr, "0x0120 did not remove expired Ankle Snare from CWorld skill list");
            Require(std::none_of(fixture.world.m_gameObjectList.begin(), fixture.world.m_gameObjectList.end(),
                    [](CGameObject* object) {
                        const CSkill* skill = dynamic_cast<const CSkill*>(object);
                        return skill != nullptr && skill->m_aid == 100;
                    }),
                "0x0120 did not remove expired Ankle Snare from CWorld object ownership list");
        }
    }
    std::cout << "AnkleSnare aid=100 job=145 target=2 snapped=(10,20) updated=1 removed=1\n";
}

bool IsAnkleSnareDummyRevealScenario(const std::string& path)
{
    const std::vector<ScenarioPacket> packets = LoadPacketSequence(path);
    return packets.size() == 4 && packets[0].opcode == 0x011F && packets[0].bytes.size() == 16
        && packets[0].bytes[14] == 134 && packets[1].opcode == 0x01AC && packets[2].opcode == 0x01D7
        && packets[3].opcode == 0x0120;
}

void ReplayAnkleSnareDummyRevealLifecycle(const std::string& path)
{
    const std::vector<ScenarioPacket> packets = LoadPacketSequence(path);
    Require(IsAnkleSnareDummyRevealScenario(path)
        && packets[1].bytes.size() == 6 && packets[2].bytes.size() == 11 && packets[3].bytes.size() == 6,
        "selected Ankle Snare reveal requires dummy entry, 0x01AC, 0x01D7 and removal");
    Require(ReadU32LE(packets[0].bytes.data() + 2) == 100 && packets[0].bytes[14] == 134
        && packets[0].bytes[15] == 0 && ReadU32LE(packets[1].bytes.data() + 2) == 100
        && ReadU32LE(packets[2].bytes.data() + 2) == 100 && packets[2].bytes[6] == 0
        && ReadU32LE(packets[2].bytes.data() + 7) == 145
        && ReadU32LE(packets[3].bytes.data() + 2) == 100,
        "selected Ankle Snare reveal packet identities, dummy visibility, or LOOK_BASE job differ");

    Fixture fixture(path);
    CGameModePacketRouter router;
    RegisterDefaultGameModePacketHandlers(router);
    u8 initialVisible = 0;
    for (std::size_t index = 0; index < packets.size(); ++index) {
        PacketView packet{};
        int consumed = 0;
        Require(TryReadPacket(packets[index].bytes.data(), static_cast<int>(packets[index].bytes.size()), packet, consumed),
            "production packet reader rejected selected Ankle Snare reveal packet");
        Require(packet.packetId == packets[index].opcode && consumed == static_cast<int>(packets[index].bytes.size()),
            "selected Ankle Snare reveal framing differs from scenario metadata");
        Require(router.Dispatch(fixture.mode, packet), "default client router did not dispatch selected Ankle Snare reveal packet");

        CSkill* unit = fixture.world.GetSkillByAID(100);
        if (index == 0) {
            Require(unit != nullptr && unit->m_job == 134,
                "hidden selected-server Ankle Snare entry must create dummy job134");
            initialVisible = unit->m_isVisibleBody;
        } else if (index == 1) {
            Require(unit != nullptr && unit->m_job == 134 && unit->m_isVisibleBody == initialVisible,
                "0x01AC must not change dummy job134 or visibility before the base-look update");
        } else if (index == 2) {
            Require(unit != nullptr && unit->m_job == 145 && unit->m_isVisibleBody == initialVisible,
                "0x01D7 LOOK_BASE=145 must reveal the same Ankle Snare unit without changing visibility state");
        } else {
            Require(unit == nullptr, "0x0120 did not remove selected Ankle Snare from CWorld skill lookup");
            Require(std::none_of(fixture.world.m_gameObjectList.begin(), fixture.world.m_gameObjectList.end(),
                    [](CGameObject* object) {
                        const CSkill* skill = dynamic_cast<const CSkill*>(object);
                        return skill != nullptr && skill->m_aid == 100;
                    }),
                "0x0120 did not remove selected Ankle Snare from CWorld object ownership");
        }
    }
    std::cout << "AnkleSnare selected-hidden aid=100 dummyJob=134 updateNoop=1 revealJob=145 removed=1\n";
}

void ReplayShockwaveTrapTriggerLifecycle(const std::string& path)
{
    const std::vector<ScenarioPacket> packets = LoadPacketSequence(path);
    Require(packets.size() == 5 && packets[0].opcode == 0x011F && packets[0].bytes.size() == 16
        && packets[1].opcode == 0x011F && packets[1].bytes.size() == 16
        && packets[2].opcode == 0x01AC && packets[2].bytes.size() == 6
        && packets[3].opcode == 0x01D7 && packets[3].bytes.size() == 11
        && packets[4].opcode == 0x0120 && packets[4].bytes.size() == 6,
        "Shockwave Trap trigger requires entry, hide, reveal, used-trap update, and removal packets");
    Require(packets[0].bytes[14] == 148 && packets[1].bytes[14] == 148
        && ReadU32LE(packets[3].bytes.data() + 2) == 100
        && ReadU32LE(packets[3].bytes.data() + 7) == 140,
        "Shockwave Trap must retain unit job148 until its job140 used-trap update");

    Fixture fixture(path);
    CGameModePacketRouter router;
    RegisterDefaultGameModePacketHandlers(router);
    for (std::size_t index = 0; index < packets.size(); ++index) {
        PacketView packet{};
        int consumed = 0;
        Require(TryReadPacket(packets[index].bytes.data(), static_cast<int>(packets[index].bytes.size()), packet, consumed),
            "production packet reader rejected Shockwave Trap trigger packet");
        Require(packet.packetId == packets[index].opcode && consumed == static_cast<int>(packets[index].bytes.size()),
            "Shockwave Trap packet framing differs from scenario metadata");
        Require(router.Dispatch(fixture.mode, packet), "default client router did not dispatch Shockwave Trap packet");

        CSkill* unit = fixture.world.GetSkillByAID(100);
        if (index == 0) {
            Require(unit != nullptr && unit->m_job == 148 && unit->m_effectId == -1
                    && unit->m_isVisibleBody == 1,
                "Shockwave Trap entry did not initialize visible job148 with no saved effect");
        } else if (index == 1) {
            Require(unit != nullptr && unit->m_job == 148 && unit->m_isVisibleBody == 0,
                "duplicate trap entry did not hide Shockwave Trap job148");
        } else if (index == 2) {
            Require(unit != nullptr && unit->m_job == 148 && unit->m_isVisibleBody == 1,
                "0x01AC did not reveal Shockwave Trap while preserving job148");
        } else if (index == 3) {
            Require(unit != nullptr && unit->m_job == 140 && unit->m_effectId == -1,
                "0x01D7 did not activate Shockwave Trap as job140 without a saved effect");
        } else {
            Require(unit == nullptr, "0x0120 did not remove triggered Shockwave Trap from CWorld skill list");
            Require(std::none_of(fixture.world.m_gameObjectList.begin(), fixture.world.m_gameObjectList.end(),
                    [](CGameObject* object) {
                        const CSkill* skill = dynamic_cast<const CSkill*>(object);
                        return skill != nullptr && skill->m_aid == 100;
                    }),
                "0x0120 did not remove triggered Shockwave Trap from CWorld object ownership list");
        }
    }

    std::ifstream runtimeLog("log/debug_midgard_" + std::to_string(GetCurrentProcessId()) + ".log");
    Require(static_cast<bool>(runtimeLog), "production runtime log was not created for Shockwave Trap trigger");
    std::string logLine;
    int shockwaveEntryEffectCount = 0;
    while (std::getline(runtimeLog, logLine)) {
        if (logLine.find("[REPLAY] LaunchEffect id=") == std::string::npos
            || logLine.find(" actor=100") == std::string::npos) {
            continue;
        }
        if (logLine.find("[REPLAY] LaunchEffect id=145 actor=100") != std::string::npos) {
            ++shockwaveEntryEffectCount;
        } else {
            throw std::runtime_error("Shockwave Trap launched an unexpected actor effect: " + logLine);
        }
    }
    Require(shockwaveEntryEffectCount == 1,
        "Shockwave Trap entry must launch its single Ref effect145 and job140 must launch no saved effect");
    std::cout << "ShockwaveTrap aid=100 skill=118 hidden=1 revealed=1 activeJob=140 entryEffect=145 savedEffect=none removed=1\n";
}

void ReplaySkidTrapTriggerLifecycle(const std::string& path)
{
    const std::vector<ScenarioPacket> packets = LoadPacketSequence(path);
    Require(packets.size() == 6 && packets[0].opcode == 0x011F && packets[0].bytes.size() == 16
        && packets[1].opcode == 0x011F && packets[1].bytes.size() == 16
        && packets[2].opcode == 0x01AC && packets[2].bytes.size() == 6
        && packets[3].opcode == 0x01FF && packets[3].bytes.size() == 10
        && packets[4].opcode == 0x01D7 && packets[4].bytes.size() == 11
        && packets[5].opcode == 0x0120 && packets[5].bytes.size() == 6,
        "Skid Trap trigger requires entry, hide, reveal, actor slide, used-trap update, and removal packets");
    Require(packets[0].bytes[14] == 144 && packets[1].bytes[14] == 144
        && ReadU32LE(packets[3].bytes.data() + 2) == 2
        && ReadU32LE(packets[4].bytes.data() + 2) == 100
        && ReadU32LE(packets[4].bytes.data() + 7) == 140,
        "Skid Trap must keep job144 until the 0x01D7 job140 update and slide target AID2");
    const int slideX = static_cast<s16>(ReadU16LE(packets[3].bytes.data() + 6));
    const int slideY = static_cast<s16>(ReadU16LE(packets[3].bytes.data() + 8));

    Fixture fixture(path, true);
    fixture.target.m_moveSrcX = 18;
    fixture.target.m_moveSrcY = 16;
    fixture.target.m_isMoving = 1;
    fixture.mode.m_actorPosList[fixture.target.m_gid] = CellPos{18, 16};
    vector3d slidePos{};
    fixture.mode.GetClientCoor(slideX, slideY, slidePos.x, slidePos.z);
    CGameModePacketRouter router;
    RegisterDefaultGameModePacketHandlers(router);
    for (std::size_t index = 0; index < packets.size(); ++index) {
        PacketView packet{};
        int consumed = 0;
        Require(TryReadPacket(packets[index].bytes.data(), static_cast<int>(packets[index].bytes.size()), packet, consumed),
            "production packet reader rejected Skid Trap trigger packet");
        Require(packet.packetId == packets[index].opcode && consumed == static_cast<int>(packets[index].bytes.size()),
            "Skid Trap packet framing differs from scenario metadata");
        Require(router.Dispatch(fixture.mode, packet), "default client router did not dispatch Skid Trap packet");

        CSkill* unit = fixture.world.GetSkillByAID(100);
        if (index == 0) {
            Require(unit != nullptr && unit->m_job == 144 && unit->m_effectId == -1
                    && unit->m_isVisibleBody == 1,
                "Skid Trap entry did not initialize visible job144 without a saved effect");
        } else if (index == 1) {
            Require(unit != nullptr && unit->m_job == 144 && unit->m_isVisibleBody == 0,
                "duplicate trap entry did not hide Skid Trap job144");
        } else if (index == 2) {
            Require(unit != nullptr && unit->m_job == 144 && unit->m_isVisibleBody == 1,
                "0x01AC did not reveal Skid Trap while preserving job144");
        } else if (index == 3) {
            const auto cell = fixture.mode.m_actorPosList.find(2);
            Require(unit != nullptr && unit->m_job == 144 && cell != fixture.mode.m_actorPosList.end()
                    && cell->second.x == 18 && cell->second.y == 16
                    && fixture.target.m_moveSrcX == 18 && fixture.target.m_moveSrcY == 16
                    && fixture.target.m_pos.x == slidePos.x && fixture.target.m_pos.z == slidePos.z
                    && fixture.target.m_isMoving,
                "0x01FF did not slide Skid Trap target AID2 while preserving its movement state");
        } else if (index == 4) {
            Require(unit != nullptr && unit->m_job == 140 && unit->m_effectId == -1,
                "0x01D7 did not activate Skid Trap as job140 without a saved effect");
        } else {
            Require(unit == nullptr, "0x0120 did not remove triggered Skid Trap from CWorld skill list");
            Require(std::none_of(fixture.world.m_gameObjectList.begin(), fixture.world.m_gameObjectList.end(),
                    [](CGameObject* object) {
                        const CSkill* skill = dynamic_cast<const CSkill*>(object);
                        return skill != nullptr && skill->m_aid == 100;
                    }),
                "0x0120 did not remove triggered Skid Trap from CWorld object ownership list");
        }
    }
    std::cout << "SkidTrap aid=100 skill=115 target=2 slide=(" << slideX << ',' << slideY
        << ") activeJob=140 savedEffect=none removed=1\n";
}

void ReplayVenomDustTriggerLifecycle(const std::string& path)
{
    const std::vector<ScenarioPacket> packets = LoadPacketSequence(path);
    Require(packets.size() == 3 && packets[0].opcode == 0x011F && packets[0].bytes.size() == 16
        && packets[1].opcode == 0x0119 && packets[1].bytes.size() == 13
        && packets[2].opcode == 0x0120 && packets[2].bytes.size() == 6,
        "Venom Dust requires unit entry, target poison-state update, and eventual removal");
    Require(packets[0].bytes[14] == 146 && ReadU32LE(packets[1].bytes.data() + 2) == 2
        && ReadU16LE(packets[1].bytes.data() + 8) == 0x0001,
        "Venom Dust must retain job146 and apply OPT2_POISON to target AID2");

    Fixture fixture(path);
    CGameModePacketRouter router;
    RegisterDefaultGameModePacketHandlers(router);
    for (std::size_t index = 0; index < packets.size(); ++index) {
        PacketView packet{};
        int consumed = 0;
        Require(TryReadPacket(packets[index].bytes.data(), static_cast<int>(packets[index].bytes.size()), packet, consumed),
            "production packet reader rejected Venom Dust trigger packet");
        Require(router.Dispatch(fixture.mode, packet), "default client router did not dispatch Venom Dust packet");
        CSkill* unit = fixture.world.GetSkillByAID(100);
        if (index == 0) {
            Require(unit != nullptr && unit->m_job == 146,
                "Venom Dust entry did not create unit job146");
        } else if (index == 1) {
            Require(unit != nullptr && unit->m_job == 146 && fixture.target.m_healthState == 0x0001,
                "0x0119 did not apply OPT2_POISON while retaining Venom Dust job146");
            Require(unit->OnProcess() != 0,
                "triggered Venom Dust should remain active and process its Ref unit effect");
        } else {
            Require(unit == nullptr, "0x0120 did not remove expired Venom Dust from CWorld skill list");
            Require(std::none_of(fixture.world.m_gameObjectList.begin(), fixture.world.m_gameObjectList.end(),
                    [](CGameObject* object) {
                        const CSkill* skill = dynamic_cast<const CSkill*>(object);
                        return skill != nullptr && skill->m_aid == 100;
                    }),
                "0x0120 did not remove expired Venom Dust from CWorld object ownership list");
        }
    }

    std::ifstream runtimeLog("log/debug_midgard_" + std::to_string(GetCurrentProcessId()) + ".log");
    Require(static_cast<bool>(runtimeLog), "production runtime log was not created for Venom Dust trigger");
    bool sawEffect171 = false;
    std::string logLine;
    while (std::getline(runtimeLog, logLine)) {
        sawEffect171 = sawEffect171 || logLine.find("[REPLAY] LaunchEffect id=171 actor=100") != std::string::npos;
    }
    Require(sawEffect171, "Venom Dust unit process did not launch Ref effect171");
    std::cout << "VenomDust aid=100 job=146 target=2 poisonOpt2=1 active=1 effect=171 removed=1\n";
}

void ReplayTalkieBoxTriggerLifecycle(const std::string& path)
{
    const std::vector<ScenarioPacket> packets = LoadPacketSequence(path);
    Require(packets.size() == 4 && packets[0].opcode == 0x011F && packets[0].bytes.size() == 16
        && packets[1].opcode == 0x0191 && packets[1].bytes.size() == 87
        && packets[1].bytes.back() == 0x5A
        && packets[2].opcode == 0x01D7 && packets[2].bytes.size() == 11
        && packets[3].opcode == 0x0120 && packets[3].bytes.size() == 6,
        "Talkie Box trigger requires entry, text contents, used-trap update, and removal packets");
    Require(packets[0].bytes[14] == 153 && ReadU32LE(packets[1].bytes.data() + 2) == 100
        && ReadU32LE(packets[2].bytes.data() + 2) == 100
        && ReadU32LE(packets[2].bytes.data() + 7) == 140,
        "Talkie Box must retain job153 through the contents packet before the job140 update");

    Fixture fixture(path);
    CGameModePacketRouter router;
    RegisterDefaultGameModePacketHandlers(router);
    for (std::size_t index = 0; index < packets.size(); ++index) {
        PacketView packet{};
        int consumed = 0;
        Require(TryReadPacket(packets[index].bytes.data(), static_cast<int>(packets[index].bytes.size()), packet, consumed),
            "production packet reader rejected Talkie Box trigger packet");
        if (index == 1) {
            Require(consumed == 86 && packets[index].bytes[consumed] == 0x5A,
                "0x0191 fixed-width text handling consumed the following marker byte");
        } else {
            Require(consumed == static_cast<int>(packets[index].bytes.size()),
                "Talkie Box lifecycle packet framing differs from scenario metadata");
        }
        Require(router.Dispatch(fixture.mode, packet), "default client router did not dispatch Talkie Box packet");
        CSkill* unit = fixture.world.GetSkillByAID(100);
        if (index == 0) {
            Require(unit != nullptr && unit->m_job == 153,
                "Talkie Box entry did not create unit job153");
        } else if (index == 1) {
            Require(unit != nullptr && unit->m_job == 153
                    && unit->GetChatBubbleText().size() == 80
                    && unit->GetChatBubbleText() == std::string(80, 'A'),
                "0x0191 did not bound the full non-NUL 80-byte Talkie Box field before used-trap conversion");
        } else if (index == 2) {
            Require(unit != nullptr && unit->m_job == 140,
                "0x01D7 did not convert triggered Talkie Box to used-trap job140");
        } else {
            Require(unit == nullptr, "0x0120 did not remove triggered Talkie Box from CWorld skill list");
            Require(std::none_of(fixture.world.m_gameObjectList.begin(), fixture.world.m_gameObjectList.end(),
                    [](CGameObject* object) {
                        const CSkill* skill = dynamic_cast<const CSkill*>(object);
                        return skill != nullptr && skill->m_aid == 100;
                    }),
                "0x0120 did not remove triggered Talkie Box from CWorld object ownership list");
        }
    }
    std::cout << "TalkieBox aid=100 job=153 text_bytes=80 nonnul=1 activeJob=140 removed=1\n";
}

void ReplayWarpUnitLifecycle(const std::string& path)
{
    const std::vector<ScenarioPacket> packets = LoadPacketSequence(path);
    Require(packets.size() == 3 && packets[0].opcode == 0x011F && packets[0].bytes.size() == 16
        && packets[1].opcode == 0x01D7 && packets[1].bytes.size() == 11
        && packets[2].opcode == 0x0120 && packets[2].bytes.size() == 6,
        "Warp unit lifecycle requires entry, sprite job update, and removal packets");
    Fixture fixture(path);
    CGameModePacketRouter router;
    RegisterDefaultGameModePacketHandlers(router);
    for (std::size_t index = 0; index < packets.size(); ++index) {
        PacketView packet{};
        int consumed = 0;
        Require(TryReadPacket(packets[index].bytes.data(), static_cast<int>(packets[index].bytes.size()), packet, consumed),
            "production packet reader rejected Warp unit lifecycle packet");
        Require(packet.packetId == packets[index].opcode && consumed == static_cast<int>(packets[index].bytes.size()),
            "Warp unit lifecycle packet framing differs from scenario metadata");
        Require(router.Dispatch(fixture.mode, packet), "default client router did not dispatch Warp unit packet");
        CSkill* unit = fixture.world.GetSkillByAID(100);
        if (index == 0) {
            Require(unit != nullptr && unit->m_job == 128,
                "Warp waiting entry did not create the expected unit job128");
            std::this_thread::sleep_for(std::chrono::milliseconds(24));
            Require(unit->OnProcess() != 0 && unit->m_job == 128,
                "Warp waiting unit did not remain active through its first 24 ms step");
        } else if (index == 1) {
            Require(unit != nullptr && unit->m_job == 129,
                "0x01D7 did not route the skill-unit base-look update to message47/job129");
            std::this_thread::sleep_for(std::chrono::milliseconds(24));
            Require(unit->OnProcess() != 0 && unit->m_job == 129,
                "Warp active unit did not remain active through its first 24 ms step");
        } else {
            Require(unit == nullptr, "0x0120 did not remove the active Warp unit");
        }
    }

    std::ifstream runtimeLog("log/debug_midgard_" + std::to_string(GetCurrentProcessId()) + ".log");
    Require(static_cast<bool>(runtimeLog), "production runtime log was not created for Warp lifecycle");
    bool waitingLoop = false;
    bool activeLoop = false;
    std::string logLine;
    while (std::getline(runtimeLog, logLine)) {
        waitingLoop = waitingLoop || logLine.find("[REPLAY] LaunchEffect id=317 actor=100") != std::string::npos
            || logLine.find("[REPLAY] LaunchEffect id=36 actor=100") != std::string::npos;
        activeLoop = activeLoop || logLine.find("[REPLAY] LaunchEffect id=316 actor=100") != std::string::npos;
    }
    Require(waitingLoop && activeLoop, "Warp waiting/active states did not launch Ref loop effects317/316 (or effect-off36)");
    std::cout << "WarpUnit aid=100 waitingJob=128 activeJob=129 loopEffects=317/316 removed=1\n";
}

void ReplayWarpMapList(const std::string& path)
{
    const std::vector<ScenarioPacket> packets = LoadPacketSequence(path);
    Require(packets.size() == 1 && packets[0].opcode == 0x011C && packets[0].bytes.size() == 68,
        "Warp map-list replay requires one 68-byte 0x011C packet");
    Fixture fixture(path);
    CGameModePacketRouter router;
    RegisterDefaultGameModePacketHandlers(router);
    PacketView packet{};
    int consumed = 0;
    Require(TryReadPacket(packets[0].bytes.data(), static_cast<int>(packets[0].bytes.size()), packet, consumed),
        "production packet reader rejected the Warp map-list packet");
    Require(packet.packetId == 0x011C && consumed == 68,
        "Warp map-list framing differs from the packetver23 packet_db length");
    Require(router.Dispatch(fixture.mode, packet), "default client router did not dispatch 0x011C");
    Require(fixture.mode.m_warpSkillId == 27 && fixture.mode.m_warpMapDestinations.size() == 2
        && fixture.mode.m_warpMapDestinations[0] == "prontera.gat"
        && fixture.mode.m_warpMapDestinations[1] == "geffen.gat",
        "Warp map-list handler did not preserve skill id and nonempty fixed-width map fields in source order");
    Require(!fixture.mode.SendWarpMapSelection("payon.gat"),
        "Warp map selection accepted a destination that was not offered by 0x011C");
    std::cout << "WarpMapList opcode=0x011C skill=27 destinations=prontera.gat,geffen.gat\n";
}

bool IsFirewallUnitScenario(const std::string& path)
{
    const std::vector<ScenarioPacket> packets = LoadPacketSequence(path);
    return packets.front().opcode == 0x011F;
}

bool IsTrapRevealScenario(const std::string& path)
{
    const std::vector<ScenarioPacket> packets = LoadPacketSequence(path);
    return packets.size() == 4 && packets.front().opcode == 0x011F
        && packets.front().bytes.size() == 16 && packets.front().bytes[14] == 143;
}

bool IsSkillCastCancelScenario(const std::string& path)
{
    const std::vector<ScenarioPacket> packets = LoadPacketSequence(path);
    return packets.front().opcode == 0x01B9;
}

bool IsWarpUnitLifecycleScenario(const std::string& path)
{
    const std::vector<ScenarioPacket> packets = LoadPacketSequence(path);
    return packets.size() == 3 && packets.front().opcode == 0x011F
        && packets.front().bytes.size() == 16 && packets.front().bytes[14] == 128;
}

bool IsWarpMapListScenario(const std::string& path)
{
    const std::vector<ScenarioPacket> packets = LoadPacketSequence(path);
    return packets.size() == 1 && packets.front().opcode == 0x011C
        && packets.front().bytes.size() == 68;
}

bool IsLandMineTriggerScenario(const std::string& path)
{
    const std::vector<ScenarioPacket> packets = LoadPacketSequence(path);
    return packets.size() == 4 && packets.front().opcode == 0x011F
        && packets.front().bytes.size() == 16 && packets.front().bytes[14] == 147
        && packets[1].opcode == 0x01DE && packets[2].opcode == 0x01D7;
}

bool IsGraffitiLifecycleScenario(const std::string& path)
{
    const std::vector<ScenarioPacket> packets = LoadPacketSequence(path);
    return packets.size() == 2 && packets.front().opcode == 0x01C9
        && packets.front().bytes.size() == 97 && packets.back().opcode == 0x0120;
}

bool IsSavedEffectTrapScenario(const std::string& path, int trapJob, int skillId)
{
    const std::vector<ScenarioPacket> packets = LoadPacketSequence(path);
    return packets.size() == 6 && packets.front().opcode == 0x011F
        && packets.front().bytes.size() == 16 && packets.front().bytes[14] == trapJob
        && packets[3].opcode == 0x01DE && ReadU16LE(packets[3].bytes.data() + 2) == skillId;
}

bool IsFlasherTriggerScenario(const std::string& path)
{
    const std::vector<ScenarioPacket> packets = LoadPacketSequence(path);
    return packets.size() == 6 && packets.front().opcode == 0x011F
        && packets.front().bytes.size() == 16 && packets.front().bytes[14] == 150
        && packets[3].opcode == 0x0119;
}

bool IsAnkleSnareTriggerScenario(const std::string& path)
{
    const std::vector<ScenarioPacket> packets = LoadPacketSequence(path);
    return packets.size() == 4 && packets.front().opcode == 0x011F
        && packets.front().bytes.size() == 16 && packets.front().bytes[14] == 145
        && packets[1].opcode == 0x0088 && packets[2].opcode == 0x01AC;
}

bool IsShockwaveTrapTriggerScenario(const std::string& path)
{
    const std::vector<ScenarioPacket> packets = LoadPacketSequence(path);
    return packets.size() == 5 && packets.front().opcode == 0x011F
        && packets.front().bytes.size() == 16 && packets.front().bytes[14] == 148
        && packets[3].opcode == 0x01D7;
}

bool IsSkidTrapTriggerScenario(const std::string& path)
{
    const std::vector<ScenarioPacket> packets = LoadPacketSequence(path);
    return packets.size() == 6 && packets.front().opcode == 0x011F
        && packets.front().bytes.size() == 16 && packets.front().bytes[14] == 144
        && packets[3].opcode == 0x01FF && packets[4].opcode == 0x01D7;
}

bool IsMultiUnitWorldUpdateScenario(const std::string& path)
{
    const std::vector<ScenarioPacket> packets = LoadPacketSequence(path);
    return packets.size() == 4 && packets[0].opcode == 0x011F && packets[1].opcode == 0x011F
        && ReadU32LE(packets[0].bytes.data() + 2) == 100
        && ReadU32LE(packets[1].bytes.data() + 2) == 200;
}

bool IsResourceBackedMultiUnitWorldUpdateScenario(const std::string& path)
{
    const std::vector<ScenarioPacket> packets = LoadPacketSequence(path);
    return packets.size() == 4 && packets[0].opcode == 0x011F && packets[0].bytes.size() == 16
        && packets[0].bytes[14] == 131 && packets[1].opcode == 0x011F && packets[1].bytes.size() == 16
        && packets[1].bytes[14] == 131 && packets[2].opcode == 0x0120 && packets[3].opcode == 0x0120;
}

bool IsVenomDustTriggerScenario(const std::string& path)
{
    const std::vector<ScenarioPacket> packets = LoadPacketSequence(path);
    return packets.size() == 3 && packets.front().opcode == 0x011F
        && packets.front().bytes.size() == 16 && packets.front().bytes[14] == 146
        && packets[1].opcode == 0x0119;
}

bool IsTalkieBoxTriggerScenario(const std::string& path)
{
    const std::vector<ScenarioPacket> packets = LoadPacketSequence(path);
    return packets.size() == 4 && packets.front().opcode == 0x011F
        && packets.front().bytes.size() == 16 && packets.front().bytes[14] == 153
        && packets[1].opcode == 0x0191;
}

} // namespace

int main(int argc, char** argv)
{
    SetDebugLogFlags(DebugLogInfo);
    try {
        g_skillMgr.EnsureLoaded();
        const bool trapModelResourceReplay = argc == 3 && std::string(argv[1]) == "--trap-model-resource";
        const bool castAnnouncementReplay = argc == 3 && std::string(argv[1]) == "--cast-announcements";
        Require(argc == 2 || trapModelResourceReplay || castAnnouncementReplay,
            "expected one replay scenario path or a fixture command");
        std::filesystem::create_directory("log");
        const std::string runtimeLogPath = "log/debug_midgard_" + std::to_string(GetCurrentProcessId()) + ".log";
        std::ofstream freshRuntimeLog(runtimeLogPath, std::ios::trunc);
        Require(static_cast<bool>(freshRuntimeLog), "could not reset per-run production runtime log");
        freshRuntimeLog.close();
        if (std::string(argv[1]) == "--ground-scope-render") {
            ReplayGroundScopeRender();
        } else if (trapModelResourceReplay) {
            ReplayTrapModelResource(argv[2]);
        } else if (castAnnouncementReplay) {
            ReplayCastAnnouncements(argv[2]);
        } else if (IsGroundSkillWaveScenario(argv[1])) {
            ReplayGroundSkillWave(argv[1]);
        } else if (IsMissingActorGroundSkillScenario(argv[1])) {
            ReplayMissingActorGroundSkill(argv[1]);
        } else if (IsMonsterGroundSkillScenario(argv[1])) {
            ReplayMonsterGroundSkill(argv[1]);
        } else if (IsLordOfVermilionScenario(argv[1])) {
            ReplayLordOfVermilion(argv[1]);
        } else if (std::string(argv[1]).find("skill_message_0215") != std::string::npos) {
            ReplaySkillMessagePacket(argv[1]);
        } else if (std::string(argv[1]).find("skill_damage_selected_01de") != std::string::npos) {
            ReplaySelectedSkillDamage(argv[1]);
        } else if (std::string(argv[1]).find("skill_result_targets_011a") != std::string::npos) {
            ReplayNoDamageResultTargets(argv[1]);
        } else if (IsSkillDamagePositionScenario(argv[1])) {
            ReplaySkillDamagePosition(argv[1]);
        } else if (IsSkillDamageExtendedExtraScenario(argv[1])) {
            ReplaySkillDamageExtendedExtra(argv[1]);
        } else if (IsGroundArrowShowerScenario(argv[1])) {
            ReplayGroundArrowShower(argv[1]);
        } else if (IsGroundScopeCastAckScenario(argv[1])) {
            ReplayGroundScopeCastAck(argv[1]);
        } else if (std::string(argv[1]).find("pk23_cast_actor_targets") != std::string::npos) {
            ReplayPk23CastActorTargets(argv[1]);
        } else if (std::string(argv[1]).find("pk23_remote_cast_cancel") != std::string::npos) {
            ReplayPk23RemoteCastCancel(argv[1]);
        } else if (IsSkillCastAckScenario(argv[1])) {
            ReplaySkillCastAck(argv[1]);
        } else if (IsSkillCastCancelScenario(argv[1])) {
            ReplaySkillCastCancel(argv[1]);
        } else if (IsSkillFailAckScenario(argv[1])) {
            ReplaySkillFailAck(argv[1]);
        } else if (IsTrapRevealScenario(argv[1])) {
            ReplayTrapRevealLifecycle(argv[1]);
        } else if (IsLandMineTriggerScenario(argv[1])) {
            ReplayLandMineTriggerLifecycle(argv[1]);
        } else if (IsGraffitiLifecycleScenario(argv[1])) {
            ReplayGraffitiLifecycle(argv[1]);
        } else if (IsSavedEffectTrapScenario(argv[1], 143, 122)) {
            ReplaySavedEffectTrapTriggerLifecycle(argv[1], 143, 122, 106, "BlastMine");
        } else if (IsSavedEffectTrapScenario(argv[1], 152, 123)) {
            ReplaySavedEffectTrapTriggerLifecycle(argv[1], 152, 123, 107, "ClaymoreTrap");
        } else if (IsSavedEffectTrapScenario(argv[1], 149, 119)) {
            ReplaySavedEffectTrapTriggerLifecycle(argv[1], 149, 119, 139, "Sandman");
        } else if (IsSavedEffectTrapScenario(argv[1], 151, 121)) {
            ReplaySavedEffectTrapTriggerLifecycle(argv[1], 151, 121, 108, "FreezingTrap");
        } else if (IsFlasherTriggerScenario(argv[1])) {
            ReplayFlasherTriggerLifecycle(argv[1]);
        } else if (IsAnkleSnareDummyRevealScenario(argv[1])) {
            ReplayAnkleSnareDummyRevealLifecycle(argv[1]);
        } else if (IsAnkleSnareTriggerScenario(argv[1])) {
            ReplayAnkleSnareTriggerLifecycle(argv[1]);
        } else if (IsShockwaveTrapTriggerScenario(argv[1])) {
            ReplayShockwaveTrapTriggerLifecycle(argv[1]);
        } else if (IsSkidTrapTriggerScenario(argv[1])) {
            ReplaySkidTrapTriggerLifecycle(argv[1]);
        } else if (IsResourceBackedMultiUnitWorldUpdateScenario(argv[1])) {
            ReplayResourceBackedMultiUnitWorldUpdate(argv[1]);
        } else if (IsMultiUnitWorldUpdateScenario(argv[1])) {
            ReplayMultiUnitWorldUpdate(argv[1]);
        } else if (IsVenomDustTriggerScenario(argv[1])) {
            ReplayVenomDustTriggerLifecycle(argv[1]);
        } else if (IsTalkieBoxTriggerScenario(argv[1])) {
            ReplayTalkieBoxTriggerLifecycle(argv[1]);
        } else if (IsWarpUnitLifecycleScenario(argv[1])) {
            ReplayWarpUnitLifecycle(argv[1]);
        } else if (IsWarpMapListScenario(argv[1])) {
            ReplayWarpMapList(argv[1]);
        } else if (IsFirewallUnitScenario(argv[1])) {
            ReplaySkillUnitLifecycle(argv[1]);
        } else {
            ReplayScenario(argv[1]);
        }
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "production skill replay failed: " << error.what() << '\n';
        return 1;
    }
}
