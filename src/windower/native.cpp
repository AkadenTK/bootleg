// bootleg for Windower 4: a Lua C module (`require('bootleg_native')`) loaded by the bootleg addon. Windower gives
// addons commands, packets and chat, but no Direct3D or input hooks, so this module installs its own: it replaces
// Present and BeginScene in the game device's method table and GetDeviceState in the keyboard's
// (docs/INTERNALS.md, "Windower"). Everything else is the shared code in win/host.h.
#include <windows.h>
#include <d3d8.h>
#define DIRECTINPUT_VERSION 0x0800
#include <dinput.h>

#include <atomic>
#include <deque>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

#include "bootleg_version.h"
#include "win/client.h"
#include "win/host.h"
#include "windower/lua_api.h"
#include "windower/method_hook.h"
#include "windower/swap_entry.h"

namespace {

constexpr const char* kImpl = "bootleg-windower " BOOTLEG_VERSION;

using PresentFn = HRESULT(STDMETHODCALLTYPE*)(IDirect3DDevice8*, const RECT*, const RECT*, HWND, const RGNDATA*);
using BeginSceneFn = HRESULT(STDMETHODCALLTYPE*)(IDirect3DDevice8*);
using GetDeviceStateFn = HRESULT(STDMETHODCALLTYPE*)(IDirectInputDevice8A*, DWORD, LPVOID);

constexpr int kPresentSlot = 15;
constexpr int kBeginSceneSlot = 34;
constexpr int kGetDeviceStateSlot = 9;

// Lua runs on its own thread; the game calls the hooks on its render thread. Commands and chat lines cross
// between them through these queues. The shared code runs on the render thread, except at unload (l_stop).
class Host final : public bootleg::win::HostApi {
public:
    void print(const std::string& line) override {
        std::lock_guard<std::mutex> lock(mu_);
        chat_.push_back(line);
    }
    void log(const std::string& line) override { OutputDebugStringA(("[bootleg] " + line + "\n").c_str()); }
    std::string data_dir() override { return data_dir_; }

    // The addon keeps the settings in data\settings.xml with Windower's config library. It hands them over in
    // start() and takes changed ones back from saved_settings().
    std::optional<bootleg::SettingList> load_settings() override {
        std::lock_guard<std::mutex> lock(mu_);
        std::vector<std::string> problems;
        bootleg::SettingList list = bootleg::from_text(settings_text_, problems);
        for (const std::string& p : problems) chat_.push_back("settings: " + p);
        return list;
    }
    void save_settings(const bootleg::SettingList& list) override {
        std::lock_guard<std::mutex> lock(mu_);
        settings_text_ = bootleg::to_text(list);
        saved_ = settings_text_;
    }

    // The addon injects these through Windower each frame (injections()), and at unload those left (stop()).
    void inject_incoming(const uint8_t* data, uint32_t size) override {
        std::lock_guard<std::mutex> lock(mu_);
        injections_.emplace_back(reinterpret_cast<const char*>(data), size);
    }

    std::mutex mu_;
    std::deque<std::string> chat_;
    std::deque<std::string> injections_;
    std::deque<std::string> commands_;
    std::string data_dir_;
    std::string settings_text_;
    std::optional<std::string> saved_; // changed settings the addon hasn't written to settings.xml yet
};

Host g_host;
// Held while the shared code is used (packets aside, below), created or destroyed. Recursive: the stamp's own BeginScene, drawn during
// Present, comes back through hook_begin_scene on the same thread.
std::recursive_mutex g_bootleg_mu;
std::unique_ptr<bootleg::win::Bootleg> g_bootleg; // created on the first Present, on the render thread
// The same, for packets, which don't take g_bootleg_mu: Windower hands the Lua handlers an injected packet from inside
// a BeginScene/EndScene pair, the stamp's among them, and waits for them while the render thread holds g_bootleg_mu.
// Bootleg::packet guards its own state, and the Lua thread that calls it is the one that destroys the shared code.
std::atomic<bootleg::win::Bootleg*> g_packet_sink{nullptr};
std::atomic<bool> g_stopping{true}; // true except from start() to stop(): the hooks only pass calls on
std::atomic<int> g_in_hook{0};
extern bootleg::windower::MethodHook g_present, g_begin_scene, g_get_state;

struct InHook {
    InHook() { ++g_in_hook; }
    ~InHook() { --g_in_hook; }
};

HRESULT STDMETHODCALLTYPE hook_present(IDirect3DDevice8* device, const RECT* a, const RECT* b, HWND w,
                                       const RGNDATA* r) {
    InHook guard;
    std::unique_lock<std::recursive_mutex> lock(g_bootleg_mu);
    if (!g_stopping) {
        if (!g_bootleg) {
            g_bootleg = std::make_unique<bootleg::win::Bootleg>(g_host, device, kImpl);
            g_packet_sink = g_bootleg.get();
        }
        std::deque<std::string> commands;
        {
            std::lock_guard<std::mutex> lock(g_host.mu_);
            commands.swap(g_host.commands_);
        }
        for (const std::string& c : commands) g_bootleg->command(c);
        g_bootleg->present();
    }
    lock.unlock();
    return g_present.original<PresentFn>()(device, a, b, w, r);
}

HRESULT STDMETHODCALLTYPE hook_begin_scene(IDirect3DDevice8* device) {
    InHook guard;
    HRESULT hr = g_begin_scene.original<BeginSceneFn>()(device);
    std::lock_guard<std::recursive_mutex> lock(g_bootleg_mu);
    if (g_bootleg && !g_stopping) g_bootleg->begin_scene();
    return hr;
}

HRESULT STDMETHODCALLTYPE hook_get_state(IDirectInputDevice8A* device, DWORD size, LPVOID data) {
    InHook guard;
    HRESULT hr = g_get_state.original<GetDeviceStateFn>()(device, size, data);
    // Only the keyboard's state is 256 bytes.
    if (SUCCEEDED(hr) && size == 256 && data) {
        std::lock_guard<std::recursive_mutex> lock(g_bootleg_mu);
        if (g_bootleg && !g_stopping) g_bootleg->keyboard_state(static_cast<uint8_t*>(data), size);
    }
    return hr;
}

// After stop() these live on when another addon's hook still calls them; the next start() uses them again.
bootleg::windower::MethodHook g_present(reinterpret_cast<void*>(&hook_present), &bootleg::windower::swap_entry);
bootleg::windower::MethodHook g_begin_scene(reinterpret_cast<void*>(&hook_begin_scene), &bootleg::windower::swap_entry);
bootleg::windower::MethodHook g_get_state(reinterpret_cast<void*>(&hook_get_state), &bootleg::windower::swap_entry);

// The device's methods come from the client's own device (or the host's wrapper of it): patching its method table
// catches the client's presents whatever wraps them. The keyboard's come from a throwaway keyboard of our own, since
// every DirectInput keyboard shares one method table.
bool install(std::string& error) {
    bootleg::win::client::Addresses a;
    std::string missing;
    bootleg::win::client::find(a, missing);
    auto* device = reinterpret_cast<IDirect3DDevice8*>(bootleg::win::client::game_device(a));
    if (!device)
        return error = "the game's Direct3D device was not found" + (missing.empty() ? "" : " (" + missing + ")"),
               false;

    IDirectInput8A* di = nullptr;
    IDirectInputDevice8A* keyboard = nullptr;
    if (SUCCEEDED(DirectInput8Create(GetModuleHandleA(nullptr), DIRECTINPUT_VERSION, IID_IDirectInput8A,
                                     reinterpret_cast<void**>(&di), nullptr)))
        di->CreateDevice(GUID_SysKeyboard, &keyboard, nullptr);
    bool ok = keyboard != nullptr;
    if (ok) {
        void** device_vt = *reinterpret_cast<void***>(device);
        void** keyboard_vt = *reinterpret_cast<void***>(keyboard);
        ok = g_present.install(&device_vt[kPresentSlot]) && g_begin_scene.install(&device_vt[kBeginSceneSlot]) &&
            g_get_state.install(&keyboard_vt[kGetDeviceStateSlot]);
        if (!ok) error = "can't hook the game's drawing or keyboard functions";
    } else {
        error = "no DirectInput keyboard";
    }
    if (keyboard) keyboard->Release();
    if (di) di->Release();
    return ok;
}

// Takes the hooks out. One that another addon has hooked on top of stays, and with it this module: the other addon
// calls it, and it passes the calls on.
void uninstall() {
    g_stopping = true;
    bool all_out = true;
    for (auto* hook : {&g_present, &g_begin_scene, &g_get_state}) all_out &= hook->remove();
    if (all_out) {
        while (g_in_hook.load()) Sleep(1); // the module may be unloaded next
    } else {
        const bool pinned = bootleg::windower::pin_module(&kImpl);
        g_host.log(pinned
                       ? "a hook could not be taken out (another addon's is on top?): staying loaded to pass calls on"
                       : "a hook could not be taken out, and the module can't be kept loaded");
    }
}

// ---- Lua functions ----

// version() -> "0.8.2", the release this module was built as
int l_version(lua_State* L) {
    lua_pushstring(L, BOOTLEG_VERSION);
    return 1;
}

// defaults() -> "key = value" lines of the default settings
int l_defaults(lua_State* L) {
    lua_pushstring(L, bootleg::to_text(bootleg::to_list(bootleg::Settings{})).c_str());
    return 1;
}

// start(data_dir, settings) -> ok, error. `settings` is "key = value" lines.
int l_start(lua_State* L) {
    {
        std::lock_guard<std::mutex> lock(g_host.mu_);
        g_host.data_dir_ = luaL_checklstring(L, 1, nullptr);
        g_host.settings_text_ = luaL_checklstring(L, 2, nullptr);
    }
    std::string error;
    const bool ok = install(error);
    if (ok) g_stopping = false;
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

// packet(incoming, id, data, injected) -> true when the client must not see it
int l_packet(lua_State* L) {
    size_t size = 0;
    const bool incoming = lua_toboolean(L, 1) != 0;
    const auto id = uint16_t(luaL_checkinteger(L, 2));
    const char* data = luaL_checklstring(L, 3, &size);
    const bool injected = lua_toboolean(L, 4) != 0;
    bootleg::win::Bootleg* sink = g_packet_sink;
    lua_pushboolean(L,
                    sink && !g_stopping &&
                        sink->packet(incoming, id, reinterpret_cast<const uint8_t*>(data), uint32_t(size), injected));
    return 1;
}

// injections() -> { packets for windower.packets.inject_incoming }, emptying the queue
int l_injections(lua_State* L) {
    std::deque<std::string> packets;
    {
        std::lock_guard<std::mutex> lock(g_host.mu_);
        packets.swap(g_host.injections_);
    }
    lua_createtable(L, int(packets.size()), 0);
    int i = 0;
    for (const std::string& p : packets) {
        lua_pushlstring(L, p.data(), p.size());
        lua_rawseti(L, -2, ++i);
    }
    return 1;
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

// saved_settings() -> "key = value" lines, or nil when no setting changed since the last call
int l_saved_settings(lua_State* L) {
    std::optional<std::string> saved;
    {
        std::lock_guard<std::mutex> lock(g_host.mu_);
        saved.swap(g_host.saved_);
    }
    if (saved) lua_pushstring(L, saved->c_str());
    else lua_pushnil(L);
    return 1;
}

// stop() -> { packets left to inject }: before the addon unloads, and when the game quits. Takes the hooks out,
// then tears the shared code down on this thread (finishing a run's video first). Windower's game thread waits for
// the addon's unload to return, so it presents no frame meanwhile and nothing else is using Direct3D or the client's
// memory: waiting for a Present here would never end. Tearing down ends a time and weather hold, whose weather
// packet the addon injects.
int l_stop(lua_State* L) {
    uninstall();
    {
        std::lock_guard<std::recursive_mutex> lock(g_bootleg_mu);
        g_packet_sink = nullptr;
        g_bootleg.reset();
    }
    {
        // The module may stay loaded: the next start() begins with nothing queued.
        std::lock_guard<std::mutex> lock(g_host.mu_);
        g_host.commands_.clear();
        g_host.chat_.clear();
        g_host.saved_.reset();
    }
    return l_injections(L);
}

const luaL_Reg kFunctions[] = {
    {"version", l_version},
    {"defaults", l_defaults},
    {"start", l_start},
    {"command", l_command},
    {"packet", l_packet},
    {"messages", l_messages},
    {"saved_settings", l_saved_settings},
    {"injections", l_injections},
    {"stop", l_stop},
    {nullptr, nullptr},
};

} // namespace

extern "C" __declspec(dllexport) int luaopen_bootleg_native(lua_State* L) {
    luaL_register(L, "bootleg_native", kFunctions);
    return 1;
}
