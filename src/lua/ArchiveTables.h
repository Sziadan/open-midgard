#pragma once
extern "C" {
#include "lua.h"
#include "lauxlib.h"
}
#include <cstdlib>
#include <memory>

namespace ro::tables {
// Run only the archive's table initializer, isolated from the game Lua state.
inline void* allocate(void* context, void* ptr, size_t oldSize, size_t size)
{
    auto& available = *static_cast<size_t*>(context);
    if (!ptr) oldSize = 0;
    if (!size) {
        available += oldSize;
        std::free(ptr);
        return nullptr;
    }
    if (size > available + oldSize) return nullptr;
    void* next = std::realloc(ptr, size);
    if (next) available = available + oldSize - size;
    return next;
}

class State {
    size_t budget = 32*1024*1024;
    std::unique_ptr<lua_State,decltype(&lua_close)> state{lua_newstate(allocate,&budget),lua_close};
public:
    State() = default;
    State(const State&) = delete;
    lua_State* get() const { return state.get(); }

    bool run(const unsigned char* bytes, int size, const char* name)
    {
        auto* L = get();
        if (!L || !bytes || size <= 0 || size > 8*1024*1024) return false;
        lua_sethook(L, [](lua_State* s, lua_Debug*) { luaL_error(s,"Table instruction limit"); },
            LUA_MASKCOUNT, 2000000);
        // Keep headroom for the field lookups following the protected call.
        return !luaL_loadbuffer(L,reinterpret_cast<const char*>(bytes),size,name)
            && !lua_pcall(L,0,0,0) && budget >= 1024*1024;
    }
};
}
