// bootleg for Windower 4: a Lua C module (`require('bootleg_native')`) loaded by the bootleg addon. Windower gives
// addons commands, packets and chat, but no Direct3D or input hooks, so this module installs its own: it takes the
// Direct3D 8 device and DirectInput keyboard method tables from short-lived objects of its own and replaces Present,
// BeginScene and GetDeviceState (docs/INTERNALS.md, "Windower"). Everything else is the shared code in win/host.h.
#include <windows.h>
#include <d3d8.h>
#define DIRECTINPUT_VERSION 0x0800
#include <dinput.h>

#include <atomic>
#include <deque>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "windower/lua_api.h"
#include "win/host.h"

namespace {

constexpr const char* kImpl = "bootleg-windower 0.1.0";

using PresentFn = HRESULT(STDMETHODCALLTYPE*)(IDirect3DDevice8*, const RECT*, const RECT*, HWND, const RGNDATA*);
using BeginSceneFn = HRESULT(STDMETHODCALLTYPE*)(IDirect3DDevice8*);
using GetDeviceStateFn = HRESULT(STDMETHODCALLTYPE*)(IDirectInputDevice8A*, DWORD, LPVOID);

constexpr int kPresentSlot = 15;
constexpr int kBeginSceneSlot = 34;
constexpr int kGetDeviceStateSlot = 9;

// Lua runs on its own thread; the game calls the hooks on its render thread. Commands and chat lines cross
// between them through these queues, and the shared code only ever runs on the render thread.
class Host final : public bootleg::win::HostApi {
public:
    void print(const std::string& line) override {
        std::lock_guard<std::mutex> lock(mu_);
        chat_.push_back(line);
    }
    void log(const std::string& line) override { OutputDebugStringA(("[bootleg] " + line + "\n").c_str()); }
    std::string config_dir() override { return config_dir_; }

    std::mutex mu_;
    std::deque<std::string> chat_;
    std::deque<std::string> commands_;
    std::string config_dir_;
};

Host g_host;
std::unique_ptr<bootleg::win::Bootleg> g_bootleg; // created on the first Present, on the render thread
std::atomic<bool> g_stopping{false};
std::atomic<bool> g_teardown{false}; // the next Present destroys the shared code (it owns Direct3D objects)
std::atomic<int> g_in_hook{0};
void** g_device_vt = nullptr;
void** g_keyboard_vt = nullptr;
PresentFn g_present = nullptr;
BeginSceneFn g_begin_scene = nullptr;
GetDeviceStateFn g_get_state = nullptr;

struct InHook {
    InHook() { ++g_in_hook; }
    ~InHook() { --g_in_hook; }
};

HRESULT STDMETHODCALLTYPE hook_present(IDirect3DDevice8* device, const RECT* a, const RECT* b, HWND w, const RGNDATA* r) {
    InHook guard;
    if (g_teardown) {
        g_bootleg.reset();
        g_teardown = false;
    } else if (!g_stopping) {
        if (!g_bootleg) g_bootleg = std::make_unique<bootleg::win::Bootleg>(g_host, device, kImpl);
        std::deque<std::string> commands;
        {
            std::lock_guard<std::mutex> lock(g_host.mu_);
            commands.swap(g_host.commands_);
        }
        for (const std::string& c : commands) g_bootleg->command(c);
        g_bootleg->present();
    }
    return g_present(device, a, b, w, r);
}

HRESULT STDMETHODCALLTYPE hook_begin_scene(IDirect3DDevice8* device) {
    InHook guard;
    HRESULT hr = g_begin_scene(device);
    if (g_bootleg && !g_stopping) g_bootleg->begin_scene();
    return hr;
}

HRESULT STDMETHODCALLTYPE hook_get_state(IDirectInputDevice8A* device, DWORD size, LPVOID data) {
    InHook guard;
    HRESULT hr = g_get_state(device, size, data);
    // Only the keyboard's state is 256 bytes.
    if (SUCCEEDED(hr) && size == 256 && data && g_bootleg && !g_stopping)
        g_bootleg->keyboard_state(static_cast<uint8_t*>(data), size);
    return hr;
}

bool patch(void** slot, void* value) {
    DWORD old;
    if (!VirtualProtect(slot, sizeof(void*), PAGE_EXECUTE_READWRITE, &old)) return false;
    *slot = value;
    VirtualProtect(slot, sizeof(void*), old, &old);
    return true;
}

// Every device of one implementation shares its method table, so a throwaway device of our own reaches the game's.
bool install(std::string& error) {
    WNDCLASSA wc{};
    wc.lpfnWndProc = DefWindowProcA;
    wc.hInstance = GetModuleHandleA(nullptr);
    wc.lpszClassName = "bootleg_probe";
    RegisterClassA(&wc);
    HWND window = CreateWindowA(wc.lpszClassName, "", WS_OVERLAPPED, 0, 0, 8, 8, nullptr, nullptr, wc.hInstance, nullptr);

    IDirect3D8* d3d = Direct3DCreate8(D3D_SDK_VERSION);
    IDirect3DDevice8* device = nullptr;
    D3DPRESENT_PARAMETERS pp{};
    pp.Windowed = TRUE;
    pp.SwapEffect = D3DSWAPEFFECT_DISCARD;
    pp.BackBufferFormat = D3DFMT_UNKNOWN;
    pp.hDeviceWindow = window;
    if (d3d) {
        D3DDISPLAYMODE mode;
        d3d->GetAdapterDisplayMode(D3DADAPTER_DEFAULT, &mode);
        pp.BackBufferFormat = mode.Format;
        d3d->CreateDevice(D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, window, D3DCREATE_SOFTWARE_VERTEXPROCESSING, &pp, &device);
    }
    IDirectInput8A* di = nullptr;
    IDirectInputDevice8A* keyboard = nullptr;
    if (SUCCEEDED(DirectInput8Create(GetModuleHandleA(nullptr), DIRECTINPUT_VERSION, IID_IDirectInput8A,
                                     reinterpret_cast<void**>(&di), nullptr)))
        di->CreateDevice(GUID_SysKeyboard, &keyboard, nullptr);

    bool ok = device && keyboard;
    if (ok) {
        g_device_vt = *reinterpret_cast<void***>(device);
        g_keyboard_vt = *reinterpret_cast<void***>(keyboard);
        g_present = reinterpret_cast<PresentFn>(g_device_vt[kPresentSlot]);
        g_begin_scene = reinterpret_cast<BeginSceneFn>(g_device_vt[kBeginSceneSlot]);
        g_get_state = reinterpret_cast<GetDeviceStateFn>(g_keyboard_vt[kGetDeviceStateSlot]);
        ok = patch(&g_device_vt[kPresentSlot], reinterpret_cast<void*>(&hook_present)) &&
             patch(&g_device_vt[kBeginSceneSlot], reinterpret_cast<void*>(&hook_begin_scene)) &&
             patch(&g_keyboard_vt[kGetDeviceStateSlot], reinterpret_cast<void*>(&hook_get_state));
    } else {
        error = device ? "no DirectInput keyboard" : "no Direct3D 8 device";
    }
    if (keyboard) keyboard->Release();
    if (di) di->Release();
    if (device) device->Release();
    if (d3d) d3d->Release();
    DestroyWindow(window);
    return ok;
}

void uninstall() {
    g_stopping = true;
    if (g_device_vt) {
        patch(&g_device_vt[kPresentSlot], reinterpret_cast<void*>(g_present));
        patch(&g_device_vt[kBeginSceneSlot], reinterpret_cast<void*>(g_begin_scene));
    }
    if (g_keyboard_vt) patch(&g_keyboard_vt[kGetDeviceStateSlot], reinterpret_cast<void*>(g_get_state));
    while (g_in_hook.load()) Sleep(1);
    g_device_vt = g_keyboard_vt = nullptr;
}

// ---- Lua functions ----

// start(config_dir) -> ok, error
int l_start(lua_State* L) {
    g_host.config_dir_ = luaL_checklstring(L, 1, nullptr);
    std::string error;
    const bool ok = g_device_vt || install(error);
    lua_pushboolean(L, ok);
    lua_pushstring(L, error.c_str());
    return 2;
}

// command(line): runs on the next frame
int l_command(lua_State* L) {
    std::lock_guard<std::mutex> lock(g_host.mu_);
    g_host.commands_.push_back(luaL_checklstring(L, 1, nullptr));
    return 0;
}

// packet(incoming, id, data)
int l_packet(lua_State* L) {
    size_t size = 0;
    const bool incoming = lua_toboolean(L, 1) != 0;
    const auto id = uint16_t(luaL_checkinteger(L, 2));
    const char* data = luaL_checklstring(L, 3, &size);
    if (g_bootleg && !g_stopping) g_bootleg->packet(incoming, id, reinterpret_cast<const uint8_t*>(data), uint32_t(size));
    return 0;
}

// messages() -> { lines for the chat log }
int l_messages(lua_State* L) {
    std::deque<std::string> lines;
    {
        std::lock_guard<std::mutex> lock(g_host.mu_);
        lines.swap(g_host.chat_);
    }
    lua_createtable(L, int(lines.size()), 0);
    int i = 0;
    for (const std::string& l : lines) {
        lua_pushstring(L, l.c_str());
        lua_rawseti(L, -2, ++i);
    }
    return 1;
}

// stop(): before the addon unloads. The render thread tears the shared code down at its next Present (finishing a
// run's video first), then the methods are put back.
int l_stop(lua_State* L) {
    (void)L;
    if (g_bootleg) {
        g_teardown = true;
        for (int waited = 0; g_teardown && waited < 600000; waited += 10) Sleep(10);
    }
    uninstall();
    return 0;
}

const luaL_Reg kFunctions[] = {
    {"start", l_start}, {"command", l_command}, {"packet", l_packet}, {"messages", l_messages}, {"stop", l_stop},
    {nullptr, nullptr},
};

} // namespace

extern "C" __declspec(dllexport) int luaopen_bootleg_native(lua_State* L) {
    luaL_register(L, "bootleg_native", kFunctions);
    return 1;
}
