// The few Lua 5.1 C API functions bootleg's Windower module uses. Windower's LuaCore.dll embeds Lua 5.1 and exports
// its C API; the module imports these from it (windower/luacore.def).
#pragma once
#include <cstddef>

extern "C" {
struct lua_State;
using lua_CFunction = int (*)(lua_State*);
using lua_Integer = ptrdiff_t;

struct luaL_Reg {
    const char* name;
    lua_CFunction func;
};

__declspec(dllimport) void luaL_register(lua_State* L, const char* libname, const luaL_Reg* l);
__declspec(dllimport) const char* luaL_checklstring(lua_State* L, int index, size_t* len);
__declspec(dllimport) lua_Integer luaL_checkinteger(lua_State* L, int index);
__declspec(dllimport) int lua_toboolean(lua_State* L, int index);
__declspec(dllimport) void lua_pushstring(lua_State* L, const char* s);
__declspec(dllimport) void lua_pushlstring(lua_State* L, const char* s, size_t len);
__declspec(dllimport) void lua_pushboolean(lua_State* L, int b);
__declspec(dllimport) void lua_pushnil(lua_State* L);
__declspec(dllimport) void lua_createtable(lua_State* L, int narr, int nrec);
__declspec(dllimport) void lua_rawseti(lua_State* L, int index, int n);
}
