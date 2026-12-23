#include "EffectTool.h"
#include "core/File.h"
#include "lua/ArchiveTables.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <memory>

namespace effecttool {
namespace {
bool field(lua_State* L, const char* name, float* values, int n, float limit = 10000)
{
    lua_getfield(L, -1, name);
    bool valid = lua_istable(L, -1);
    for (int i = 0; valid && i < n; ++i) {
        lua_rawgeti(L, -1, i + 1);
        const double v = lua_tonumber(L, -1);
        valid = lua_isnumber(L, -1) && std::isfinite(v) && std::abs(v) <= limit;
        if (valid) values[i] = static_cast<float>(v);
        lua_pop(L, 1);
    }
    lua_pop(L, 1);
    return valid;
}

bool parse(lua_State* L, Emitter& e)
{
    lua_getfield(L, -1, "texture");
    size_t length = 0;
    const char* text = lua_type(L,-1) == LUA_TSTRING ? lua_tolstring(L,-1,&length) : nullptr;
    if (text && length < 128) e.texture.assign(text,length);
    lua_pop(L,1);
    std::replace(e.texture.begin(), e.texture.end(), '/', '\\');
    if (e.texture.empty() || e.texture.front() == '\\' || e.texture.find("..") != std::string::npos
        || e.texture.find(':') != std::string::npos || e.texture.find('\0') != std::string::npos) return false;

    auto vec = [&](const char* key, vector3d& value) {
        float v[3]{};
        if (!field(L,key,v,3,100000)) return false;
        value = {v[0],v[1],v[2]};
        return true;
    };
    auto scalar = [&](const char* key, float fallback) {
        float v;
        return field(L,key,&v,1) ? v : fallback;
    };
    if (!vec("pos",e.pos)) return false;
    vec("radius",e.radius);
    vec("dir1",e.dir1);
    vec("dir2",e.dir2);
    vec("gravity",e.gravity);
    vec("rotate_angle",e.angles);
    field(L,"color",e.color,4);
    field(L,"scale",e.scale,2,100);
    field(L,"rate",e.rate,2);
    field(L,"life",e.life,2,600);
    field(L,"size",e.size,2);
    e.speed = scalar("speed",0);
    e.count = std::clamp(int(scalar("maxcount",1)),0,512);
    e.src = int(scalar("srcmode",5));
    e.dest = int(scalar("destmode",2));
    e.fixed = scalar("billboard_off",0) != 0;
    e.depth = scalar("zenable",1) != 0;
    e.permanent = scalar("eternity",0) != 0;
    return e.src >= 1 && e.src <= 11 && e.dest >= 1 && e.dest <= 10 && e.count > 0;
}
}

float Emitter::bounds() const
{
    auto length = [](vector3d v) { return std::sqrt(v.x*v.x + v.y*v.y + v.z*v.z); };
    const float t = permanent ? 0 : std::max(life[0],life[1]);
    return length(radius) + std::max(std::abs(size[0]),std::abs(size[1])) *
        (std::abs(scale[0])+std::abs(scale[1])) * 0.5f +
        std::abs(speed)*t*(length(dir1)+length(dir2)+0.5f*t*length(gravity));
}

Emitters load(const C3dWorldRes& world)
{
    std::vector<const C3dWorldRes::effectSrcInfo*> sources;
    for (auto* p : world.m_particles)
        if (p && p->type == effectId) sources.push_back(p);
    if (sources.empty()) return {};

    std::string map = world.m_gndFile.substr(world.m_gndFile.find_last_of("\\/")+1);
    map = map.substr(0,map.find_last_of('.'));
    if (map.empty() || map.find("..") != std::string::npos) return {};
    std::unique_ptr<unsigned char[]> bytes;
    int size = 0;
    for (auto root : {"data\\luafiles514\\lua files\\effecttool\\","data\\lua files\\effecttool\\"}) {
        for (auto ext : {".lub",".lua"}) {
            bytes.reset(g_fileMgr.GetData((root+map+ext).c_str(), &size));
            if (bytes && size > 0) break;
        }
        if (bytes && size > 0) break;
    }
    ro::tables::State state;
    if (!state.run(bytes.get(),size,map.c_str())) return {};
    auto* L = state.get();
    map.erase(std::remove(map.begin(),map.end(),'@'),map.end());
    lua_getglobal(L,("_"+map+"_emitterInfo").c_str());
    if (!lua_istable(L,-1)) return {};

    Emitters result;
    int remaining = 32768;
    lua_pushnil(L);
    while (lua_next(L,-2)) {
        Emitter e;
        const double id = lua_tonumber(L,-2);
        if (lua_type(L,-2)==LUA_TNUMBER && id>=0 && id<=100000 && lua_istable(L,-1) && parse(L,e)) {
            e.seed = unsigned(id)+1;
            // Match actual coordinates, including sparse indices and coincident layers.
            auto matches = [&](const auto* p) {
                return std::abs(p->pos.x-e.pos.x)<0.11f && std::abs(p->pos.y-e.pos.y)<0.11f &&
                    std::abs(p->pos.z-e.pos.z)<0.11f && !result.count(p);
            };
            auto it = id<sources.size() && matches(sources[size_t(id)]) ? sources.begin()+size_t(id)
                : std::find_if(sources.begin(),sources.end(),matches);
            if (it != sources.end()) {
                e.count = std::min(e.count,remaining);
                remaining -= e.count;
                result.emplace(*it,std::move(e));
                if (!remaining) break;
            }
        }
        lua_pop(L,1);
    }
    return result;
}
}
