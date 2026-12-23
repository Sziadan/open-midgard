#include "ClientStartup.h"
#include "ClientPreferences.h"
#include "WinMain.h"
#include "DebugLog.h"
#include "audio/Audio.h"
#include "core/File.h"
#include "lua/LuaBridge.h"
#include "res/ActRes.h"
#include "res/Bitmap.h"
#include "res/EzEffectRes.h"
#include "res/GndRes.h"
#include "res/ImfRes.h"
#include "res/ModelRes.h"
#include "res/PaletteRes.h"
#include "res/Sprite.h"
#include "res/WorldRes.h"
#include "ui/UIOptionWnd.h"
#include "world/World.h"

#include <cstdlib>
#include <string>

namespace ro {
void RegisterClientArchives(bool skipBase)
{
    if (!skipBase) {
        const auto* assets = std::getenv("RO_HEAL_PREVIEW_ASSETS");
        if (std::getenv("RO_HEAL_PREVIEW_OUT") && assets && *assets) {
            const std::string path = std::string(assets) + "/data.grf";
            g_fileMgr.AddPak(path.c_str());
        } else {
            g_fileMgr.AddPak("data.grf");
        }
    }
    g_fileMgr.AddPak("data_hp.grf");
    g_fileMgr.AddPak("event.grf");
    g_fileMgr.AddPak("fdata.grf");
}

void RegisterClientResources()
{
    g_resMgr.RegisterType("gat", "", new C3dAttr());
    g_resMgr.RegisterType("gnd", "", new CGndRes());
    g_resMgr.RegisterType("bmp", "", new CBitmapRes());
    g_resMgr.RegisterType("jpg", "", new CBitmapRes());
    g_resMgr.RegisterType("jpeg", "", new CBitmapRes());
    g_resMgr.RegisterType("tga", "", new CBitmapRes());
    g_resMgr.RegisterType("rsm", "", new C3dModelRes());
    g_resMgr.RegisterType("rsm2", "", new C3dModelRes());
    // Relative effect sprite names resolve under data\sprite. Paths that
    // already start with that directory are left unchanged.
    g_resMgr.RegisterType("spr", "data\\sprite\\", new CSprRes());
    g_resMgr.RegisterType("act", "data\\sprite\\", new CActRes());
    g_resMgr.RegisterType("str", "data\\texture\\effect\\", new CEZeffectRes());
    g_resMgr.RegisterType("pal", "", new CPaletteRes());
    g_resMgr.RegisterType("imf", "", new CImfRes());
    g_resMgr.RegisterType("rsw", "", new C3dWorldRes());
    // GRF entries live under data\wav\ (data\wav\effect\ for skill waves).
    // Callers pass a bare name or an effect\ relative path.
    g_resMgr.RegisterType("wav", "data\\wav\\", new CWave());
}

bool InitializeClientUiAndLua()
{
    ApplySavedAudioSettings();

    if (!g_windowMgr.Init()) {
        ErrorMsg("UI system initialization failed.");
        return false;
    }
    ro::InitializeClientOptions();

    if (!g_buabridge.Initialize()) {
        ErrorMsg("Lua runtime initialization failed.");
        return false;
    }

    const char* const kBootstrapLuaScripts[] = {
        "lua files\\datainfo\\enumvar.lub",
        "lua files\\datainfo\\weapontable.lub",
        "lua files\\admin\\pcidentity.lub",
        "lua files\\admin\\pcjobname.lub",
        "lua files\\datainfo\\pcjobnamegender.lub",
        "lua files\\datainfo\\jobname.lub",
    };
    for (const char* scriptPath : kBootstrapLuaScripts) {
        if (!g_buabridge.LoadRagnarokScriptOnce(scriptPath)) {
            DbgError("[Lua] Bootstrap preload failed for '%s': %s\n",
                scriptPath,
                g_buabridge.GetLastError().c_str());
        }
    }

    return true;
}
}
