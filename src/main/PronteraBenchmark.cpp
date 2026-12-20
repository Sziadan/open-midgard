#include "ClientStartup.h"
#include "WinMain.h"
#include "DebugLog.h"
#include "render/Renderer.h"
#include "render3d/GraphicsSettings.h"
#include "render3d/RenderDevice.h"
#include <cstdlib>
#include <string>
#include "world/World.h"
#include "res/GndRes.h"
#include "res/WorldRes.h"
#include "world/GroundProjection.h"
#include "render3d/ZoomDetail.h"
#include "session/Session.h"
#include <chrono>

// Fixed camera sweep for comparing the production rendering passes without a server.
bool ro::RunPronteraBenchmark()
{
    using Clock = std::chrono::steady_clock;
    EnableDebugLogFlags(DebugLogPerformance);
    auto* world = g_resMgr.GetAs<C3dWorldRes>("data\\prontera.rsw");
    if (!world) return false;
    const auto path = std::string("data\\") + world->m_gndFile;
    auto* ground = g_resMgr.GetAs<CGndRes>(path.c_str());
    if (!ground) return false;
    g_world.BuildGroundFromGnd(*ground, world->m_lightDir, world->m_diffuseCol, world->m_ambientCol,
        world->m_waterLevel, world->m_waterType, world->m_waterAnimSpeed, world->m_wavePitch,
        world->m_waveSpeed, world->m_waveHeight);
    if (!g_world.m_ground) return false;
    g_session.m_playerPosX = g_world.m_ground->m_width / 2;
    g_session.m_playerPosY = g_world.m_ground->m_height / 2;
    g_world.BuildBackgroundObjects(*world, world->m_lightDir, world->m_diffuseCol, world->m_ambientCol);
    matrix camera{};
    camera.m[0][0] = camera.m[3][3] = 1;
    camera.m[1][1] = camera.m[1][2] = camera.m[2][2] = 0.70710678f;
    camera.m[2][1] = -camera.m[1][1];
    if (const char* value = std::getenv("RO_PRONTERA_DISTANCE")) {
        const float distance = std::strtof(value, nullptr);
        if (!(distance >= 150 && distance <= 700)) return false;
        ro::zoom::previewDistance = distance;
    }
    camera.m[3][2] = ro::zoom::previewDistance;
    int width, height;
    GetSceneRenderSize(GetRenderDevice().GetRenderWidth(), GetRenderDevice().GetRenderHeight(), &width, &height);
    DbgAlways("[SceneBench] scene=%dx%d distance=%.1f\n", width, height, ro::zoom::previewDistance);
    auto start = Clock::now();
    for (int frame = 0; frame < 480; ++frame) {
        camera.m[3][0] = float(frame % 120) * 0.25f;
        PrepareGroundProjection(*g_world.m_ground, camera);
        g_world.PrepareBackgroundObjects(camera);
        g_renderer.ClearBackground();
        g_renderer.Clear(0);
        g_world.m_ground->FlushGround(camera);
        g_world.RenderBackgroundObjects(camera);
        g_renderer.DrawScene();
        GetRenderDevice().Present(false);
        if ((frame + 1) % 120 == 0) {
            DbgAlways("[SceneBench] frames=%d avg=%.4fms\n", frame + 1,
                std::chrono::duration<double, std::milli>(Clock::now() - start).count() / 120);
            start = Clock::now();
        }
        if (std::getenv("RO_HEAL_PREVIEW_OUT") && !std::getenv("RO_HEAL_PREVIEW_BENCH")) break;
    }
    return true;
}
