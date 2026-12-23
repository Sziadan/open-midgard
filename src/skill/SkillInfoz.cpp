#include "SkillInfoz.h"
#include "lua/LuaBridge.h"
#include "core/File.h"
#include "core/SourceTextCodec.h"
#include "DebugLog.h"
#include "lua/ArchiveTables.h"
#include <algorithm>
#include <set>

namespace skillinfoz {
namespace {
struct Tables {
    std::map<int,Entry> skills;
    std::map<int,LuaSkillEffectInfo> effects;
    std::map<int,int> parents, aliases;
    std::map<int,std::map<int,int>> trees;
};
Tables tables;

// Keep the standard libraries closed. JobInheritList uses setmetatable
// for unknown-key diagnostics. Our table readers use raw numeric keys.
int SetTableMeta(lua_State* L)
{
    luaL_checktype(L,1,LUA_TTABLE);
    luaL_checktype(L,2,LUA_TTABLE);
    lua_settop(L,2);
    lua_setmetatable(L,1);
    return 1;
}

int Number(lua_State* L, int index, int limit = 65535)
{
    if (lua_type(L,index) != LUA_TNUMBER) return -1;
    const double n = lua_tonumber(L,index);
    return n >= 0 && n <= limit && n == int(n) ? int(n) : -1;
}

std::string Text(lua_State* L)
{
    size_t size = 0;
    if (lua_type(L,-1) != LUA_TSTRING) return {};
    const char* text = lua_tolstring(L,-1,&size);
    return size <= 256 ? std::string(text,size) : std::string{};
}

// Callback sees the numeric key and the value on top of the stack.
template<class F> void Each(lua_State* L, F read)
{
    if (!lua_istable(L,-1)) return;
    lua_pushnil(L);
    while (lua_next(L,-2)) {
        const int key = Number(L,-2);
        if (key >= 0) read(key);
        lua_pop(L,1);
    }
}

std::vector<int> Levels(lua_State* L, const char* field, int cap)
{
    std::vector<int> values;
    lua_getfield(L,-1,field);
    if (lua_istable(L,-1)) {
        const auto count = std::min<size_t>(cap,lua_objlen(L,-1));
        for (size_t i = 1; i <= count; ++i) {
            lua_rawgeti(L,-1,int(i));
            values.push_back(Number(L,-1));
            lua_pop(L,1);
        }
    }
    lua_pop(L,1);
    return values;
}

bool ReadNeeds(lua_State* L, Requirements& needs)
{
    if (lua_isnil(L,-1)) return true;
    if (!lua_istable(L,-1) || lua_objlen(L,-1) > 64) return false;
    const int count = int(lua_objlen(L,-1));
    for (int i = 1; i <= count; ++i) {
        lua_rawgeti(L,-1,i);
        if (!lua_istable(L,-1)) { lua_pop(L,1); return false; }
        lua_rawgeti(L,-1,1);
        lua_rawgeti(L,-2,2);
        // Single-element requirements (Spring Trap, Cart Boost) require
        // possession of the parent skill, i.e. its first level.
        const int id = Number(L,-2), level = lua_isnil(L,-1) ? 1 : Number(L,-1,255);
        lua_pop(L,3);
        if (id <= 0 || level <= 0) return false;
        needs.emplace_back(id,level);
    }
    return true;
}

bool ReadEntry(lua_State* L, Entry& row)
{
    if (!lua_istable(L,-1)) return false;
    lua_rawgeti(L,-1,1);
    row.symbol = Text(L);
    lua_pop(L,1);
    lua_getfield(L,-1,"MaxLv");
    row.cap = Number(L,-1,255);
    lua_pop(L,1);
    if (row.symbol.empty() || row.cap < 1) return false;
    lua_getfield(L,-1,"SkillName");
    row.name = ro::DecodeSourceName(Text(L));
    lua_pop(L,1);
    lua_getfield(L,-1,"IsPassive");
    row.passive = lua_isboolean(L,-1) ? lua_toboolean(L,-1) != 0 : Number(L,-1) == 1;
    lua_pop(L,1);
    lua_getfield(L,-1,"Type");
    row.quest = Text(L) == "Quest";
    lua_pop(L,1);
    row.costs = Levels(L,"SpAmount",row.cap);
    row.ranges = Levels(L,"AttackRange",row.cap);
    lua_getfield(L,-1,"_NeedSkillList");
    bool valid = ReadNeeds(L,row.needs);
    lua_pop(L,1);
    lua_getfield(L,-1,"NeedSkillList");
    Each(L,[&](int job) {
        if (!ReadNeeds(L,row.jobNeeds[job])) valid = false;
    });
    lua_pop(L,1);
    return valid;
}

int AtLevel(const std::vector<int>& values, int level, int cap)
{
    if (level < 1 || level > cap || values.empty()) return -1;
    if (values.size() == 1) return values.front();
    return size_t(level) <= values.size() ? values[level-1] : -1;
}
}

int Entry::cost(int level) const { return AtLevel(costs,level,cap); }
int Entry::range(int level) const { return AtLevel(ranges,level,cap); }

void Load(ro::tables::State& state)
{
    auto* L = state.get();
    lua_register(L,"setmetatable",SetTableMeta);
    // SkillInfo_F defines JobSkillTab, required by the end of SkillTreeView.
    for (const char* name : {"jobinheritlist","skillinfolist","skillinfo_f","skilltreeview"}) {
        const auto path = std::string("data\\luafiles514\\lua files\\skillinfoz\\")+name+".lub";
        const auto bytes = g_fileMgr.ReadModernBaseTable(path.c_str());
        if (!state.run(bytes.data(),static_cast<int>(bytes.size()),name)) {
            DbgLog("[SkillInfoz] unavailable %s, retaining built-in tree\n",name);
            return;
        }
    }
    Tables data;
    lua_getglobal(L,"SKILL_INFO_LIST");
    Each(L,[&](int id) {
        Entry row;
        row.id = id;
        if (id && ReadEntry(L,row)) data.skills.emplace(id,std::move(row));
    });
    lua_pop(L,1);
    auto links = [&](const char* name, auto& dest) {
        lua_getglobal(L,name);
        Each(L,[&](int job) {
            const int parent = Number(L,-1);
            if (parent >= 0 && job != parent) dest.emplace(job,parent);
        });
        lua_pop(L,1);
    };
    links("JOB_INHERIT_LIST",data.parents);
    links("JOB_INHERIT_LIST2",data.aliases);
    lua_getglobal(L,"SKILL_TREEVIEW_FOR_JOB");
    Each(L,[&](int job) {
        // Slots are sparse, including slot zero. They indicate membership;
        // the existing Qt graph remains responsible for layout.
        Each(L,[&](int slot) {
            const int id = Number(L,-1);
            if (data.skills.count(id)) data.trees[job].emplace(slot,id);
        });
    });
    lua_pop(L,1);
    if (data.trees.empty() || data.parents.empty()) return;
    // Reuse the isolated SkillID state. Never consult loose scripts or invent
    // effect numbers for an older installation without these archive tables.
    bool effectsReady = true;
    for (const char* name : {"actorstate","effectid","skilleffectinfolist"}) {
        const auto path = std::string("data\\luafiles514\\lua files\\skilleffectinfo\\")+name+".lub";
        const auto bytes = g_fileMgr.ReadModernBaseTable(path.c_str());
        if (!state.run(bytes.data(),static_cast<int>(bytes.size()),name)) {
            DbgLog("[SkillEffects] optional table unavailable: %s (%s)\n",name,
                lua_isstring(L,-1) ? lua_tostring(L,-1) : "missing");
            effectsReady = false;
            break;
        }
    }
    if (effectsReady) lua_getglobal(L,"SKILL_EFFECT_INFO_LIST");
    else lua_pushnil(L);
    Each(L,[&](int key) {
        if (!lua_istable(L,-1)) return;
        lua_getfield(L,-1,"SKID");
        const int id = Number(L,-1);
        lua_pop(L,1);
        const int skill = id > 0 ? id : key;
        if (skill >= 2001 && data.skills.count(skill))
            data.effects.emplace(skill,ReadSkillEffectRow(L));
    });
    lua_pop(L,1);
    DbgLog("[SkillEffects] modern archive definitions=%zu\n",data.effects.size());
    tables = std::move(data);
    DbgLog("[SkillInfoz] skills=%zu trees=%zu parents=%zu aliases=%zu\n",
        tables.skills.size(),tables.trees.size(),tables.parents.size(),tables.aliases.size());
}

namespace {
std::map<std::string,StateIcon,std::less<>> LoadStateIcons()
{
    std::map<std::string,StateIcon,std::less<>> result;
    ro::tables::State state;
    auto* L = state.get();
    if (!L) return result;
    lua_register(L,"setmetatable",SetTableMeta);
    auto run = [&](const char* name) {
        const auto path = std::string("data\\luafiles514\\lua files\\stateicon\\")+name+".lub";
        const auto bytes = g_fileMgr.ReadModernBaseTable(path.c_str());
        lua_settop(L,0);
        return state.run(bytes.data(),static_cast<int>(bytes.size()),name);
    };
    if (!run("efstids")) return result;

    std::map<int,StateIcon> byId;
    if (run("stateiconimginfo")) {
        lua_getglobal(L,"StateIconImgList");
        // Image rows are grouped by display priority, then by archive EFST.
        Each(L,[&](int) {
            Each(L,[&](int id) {
                auto file = Text(L);
                if (file.empty() || file.size() > 160 || file.find("..") != std::string::npos
                    || file.find_first_of("\\/:") != std::string::npos || file.find('\0') != std::string::npos) return;
                byId[id].path = "effect\\" + file;
            });
        });
    }
    if (run("stateiconinfo")) {
        lua_getglobal(L,"StateIconList");
        Each(L,[&](int id) {
            if (!lua_istable(L,-1)) return;
            lua_pushliteral(L,"descript");
            lua_rawget(L,-2);
            if (lua_istable(L,-1)) {
                lua_rawgeti(L,-1,1);
                if (lua_istable(L,-1)) {
                    lua_rawgeti(L,-1,1);
                    const auto title = Text(L);
                    if (!title.empty()) byId[id].label = ro::DecodeSourceName(title);
                    lua_pop(L,1);
                }
                lua_pop(L,1);
            }
            lua_pop(L,1);
        });
    }

    // Resolve through the symbol. A different archive may number a status
    // differently from the server's status.hpp.
    lua_settop(L,0);
    lua_getglobal(L,"EFST_IDs");
    if (lua_istable(L,-1)) {
        lua_pushnil(L);
        while (lua_next(L,-2)) {
            const auto row = byId.find(Number(L,-1));
            lua_pop(L,1);
            if (row != byId.end() && lua_type(L,-1) == LUA_TSTRING)
                result.emplace(Text(L),row->second);
        }
    }
    DbgLog("[StateIcons] archive definitions=%zu\n",result.size());
    return result;
}
}

const StateIcon* FindStateIcon(const char* symbol)
{
    if (!symbol) return nullptr;
    static const auto icons = LoadStateIcons();
    const auto it = icons.find(symbol);
    return it == icons.end() ? nullptr : &it->second;
}

const LuaSkillEffectInfo* Effect(int id)
{
    const auto it = tables.effects.find(id);
    return it != tables.effects.end() ? &it->second : nullptr;
}

const Entry* Find(int id)
{
    const auto it = tables.skills.find(id);
    return it == tables.skills.end() ? nullptr : &it->second;
}

std::vector<Node> Tree(int job)
{
    if (tables.trees.empty()) return {};
    std::vector<int> groups;
    std::set<int> seen;
    for (;;) {
        if (!seen.insert(job).second || groups.size() >= 32) return {};
        const auto alias = tables.aliases.find(job);
        groups.push_back(alias == tables.aliases.end() ? job : alias->second);
        const auto parent = tables.parents.find(job);
        if (parent == tables.parents.end()) break;
        job = parent->second;
    }
    std::vector<Node> result;
    std::set<int> included;
    for (int group : groups) {
        const auto tree = tables.trees.find(group);
        if (tree == tables.trees.end()) continue;
        for (const auto& pair : tree->second) {
            const auto* entry = Find(pair.second);
            if (!entry || !included.insert(entry->id).second) continue;
            const auto* needs = &entry->needs;
            for (int owner : groups) {
                const auto it = entry->jobNeeds.find(owner);
                if (it != entry->jobNeeds.end()) { needs = &it->second; break; }
            }
            result.push_back({entry,group,needs});
        }
    }
    return result;
}
}
