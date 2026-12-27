// The native half of drawtest (drawtest.lua): hooks Present and BeginScene in the game device's method table, the two
// drawing functions bootleg hooks, and draws a bar on every frame its Present sees.
#include <windows.h>
#include <d3d8.h>

#include <atomic>
#include <string>

#include "win/client.h"
#include "windower/lua_api.h"
#include "windower/method_hook.h"
#include "windower/swap_entry.h"

namespace {

using PresentFn = HRESULT(STDMETHODCALLTYPE*)(IDirect3DDevice8*, const RECT*, const RECT*, HWND, const RGNDATA*);
using BeginSceneFn = HRESULT(STDMETHODCALLTYPE*)(IDirect3DDevice8*);

std::atomic<unsigned> g_frames{0}, g_scenes{0};
std::atomic<int> g_in_hook{0};
std::atomic<bool> g_drawing{false};
extern bootleg::windower::MethodHook g_present, g_begin_scene;

HRESULT STDMETHODCALLTYPE hook_present(IDirect3DDevice8* device, const RECT* a, const RECT* b, HWND w,
                                       const RGNDATA* r) {
    ++g_in_hook;
    const unsigned frame = ++g_frames;
    if (g_drawing) {
        const LONG step = LONG(frame % 120);
        const D3DRECT bar = {20, 20, 60 + 4 * (step < 60 ? step : 120 - step), 50};
        device->Clear(1, &bar, D3DCLEAR_TARGET, 0xFF00FF00, 1.0f, 0);
    }
    const HRESULT hr = g_present.original<PresentFn>()(device, a, b, w, r);
    --g_in_hook;
    return hr;
}

HRESULT STDMETHODCALLTYPE hook_begin_scene(IDirect3DDevice8* device) {
    ++g_in_hook;
    ++g_scenes;
    const HRESULT hr = g_begin_scene.original<BeginSceneFn>()(device);
    --g_in_hook;
    return hr;
}

bootleg::windower::MethodHook g_present(reinterpret_cast<void*>(&hook_present), &bootleg::windower::swap_entry);
bootleg::windower::MethodHook g_begin_scene(reinterpret_cast<void*>(&hook_begin_scene), &bootleg::windower::swap_entry);

// start() -> true once the game's device exists and is hooked
int l_start(lua_State* L) {
    bootleg::win::client::Addresses addresses;
    std::string missing;
    bootleg::win::client::find(addresses, missing);
    const uintptr_t device = bootleg::win::client::game_device(addresses);
    void** methods = device ? *reinterpret_cast<void***>(device) : nullptr;
    g_drawing = methods && g_present.install(&methods[15]) && g_begin_scene.install(&methods[34]);
    lua_pushboolean(L, g_drawing);
    return 1;
}

int l_status(lua_State* L) {
    lua_pushstring(L, ("frames " + std::to_string(g_frames) + ", scenes " + std::to_string(g_scenes)).c_str());
    return 1;
}

int l_stop(lua_State*) {
    g_drawing = false;
    const bool present_out = g_present.remove(), scene_out = g_begin_scene.remove();
    if (present_out && scene_out)
        while (g_in_hook) Sleep(1);
    else bootleg::windower::pin_module(&g_present);
    return 0;
}

const luaL_Reg kFunctions[] = {{"start", l_start}, {"status", l_status}, {"stop", l_stop}, {nullptr, nullptr}};

} // namespace

extern "C" __declspec(dllexport) int luaopen_drawtest_native(lua_State* L) {
    luaL_register(L, "drawtest_native", kFunctions);
    return 1;
}
