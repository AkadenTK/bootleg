// bootleg for Ashita v4: forwards Ashita's callbacks to the shared Windows-side code (win/host.h).
#include "Ashita.h"

#include <memory>
#include <optional>
#include <string>

#include "bootleg_version.h"
#include "win/host.h"

namespace {

class Plugin;
Plugin* g_plugin = nullptr; // for Ashita's plain-function input callbacks

class Plugin final : public IPlugin, public bootleg::win::HostApi {
public:
    const char* GetName() const override { return "bootleg"; }
    const char* GetAuthor() const override { return "Akaden"; }
    const char* GetDescription() const override { return "Frame-accurate cutscene capture."; }
    const char* GetLink() const override { return "https://github.com/AkadenTK/bootleg"; }
    // Ashita shows a plugin's version as a number: 0.8.1 reads 0.81. run.json carries the full version.
    double GetVersion() const override {
        return BOOTLEG_VERSION_MAJOR + BOOTLEG_VERSION_MINOR / 10.0 + BOOTLEG_VERSION_PATCH / 100.0;
    }
    int32_t GetPriority() const override { return 0; }
    uint32_t GetFlags() const override {
        return uint32_t(Ashita::PluginFlags::UseCommands | Ashita::PluginFlags::UsePackets |
                        Ashita::PluginFlags::UseDirect3D);
    }

    bool Initialize(IAshitaCore* core, ILogManager* log, uint32_t /*id*/) override {
        core_ = core;
        log_ = log;
        g_plugin = this;
        return true;
    }

    void Release() override {
        if (auto* kb = core_->GetInputManager()->GetKeyboard()) kb->RemoveCallback("bootleg");
        bootleg_.reset();
        core_->GetConfigurationManager()->Delete(kConfigAlias);
        g_plugin = nullptr;
    }

    bool Direct3DInitialize(IDirect3DDevice8* device) override {
        bootleg_ = std::make_unique<bootleg::win::Bootleg>(*this, device, "bootleg-ashita " BOOTLEG_VERSION);
        core_->GetInputManager()->GetKeyboard()->AddCallback("bootleg", nullptr, &Plugin::on_device_state, nullptr);
        return true;
    }

    bool HandleCommand(int32_t mode, const char* command, bool injected) override {
        (void)mode;
        (void)injected;
        std::string line(command ? command : "");
        const std::string prefix = "/bootleg";
        if (line.compare(0, prefix.size(), prefix) != 0 || (line.size() > prefix.size() && line[prefix.size()] != ' '))
            return false;
        if (bootleg_) bootleg_->command(line.substr(prefix.size()));
        return true;
    }

    bool HandleIncomingPacket(uint16_t id, uint32_t size, const uint8_t* data, uint8_t* modified, uint32_t sizeChunk,
                              const uint8_t* dataChunk, bool injected, bool blocked) override {
        (void)modified, (void)sizeChunk, (void)dataChunk, (void)blocked;
        return bootleg_ && bootleg_->packet(true, id, data, size, injected);
    }

    bool HandleOutgoingPacket(uint16_t id, uint32_t size, const uint8_t* data, uint8_t* modified, uint32_t sizeChunk,
                              const uint8_t* dataChunk, bool injected, bool blocked) override {
        (void)modified, (void)sizeChunk, (void)dataChunk, (void)blocked;
        return bootleg_ && bootleg_->packet(false, id, data, size, injected);
    }

    void Direct3DPresent(const RECT*, const RECT*, HWND, const RGNDATA*) override {
        if (bootleg_) bootleg_->present();
    }

    void Direct3DBeginScene(bool isRenderingBackBuffer) override {
        if (bootleg_ && isRenderingBackBuffer) bootleg_->begin_scene();
    }

private:
    static HRESULT __stdcall on_device_state(LPDIRECTINPUTDEVICE8A device, DWORD size, LPVOID data) {
        (void)device;
        if (g_plugin && g_plugin->bootleg_ && data)
            g_plugin->bootleg_->keyboard_state(static_cast<uint8_t*>(data), size);
        return DI_OK;
    }

    // HostApi
    void print(const std::string& line) override {
        core_->GetChatManager()->Write(1, false, ("[bootleg] " + line).c_str());
    }
    void log(const std::string& line) override { log_->Log(uint32_t(Ashita::LogLevel::Info), "bootleg", line.c_str()); }
    std::string data_dir() override {
        std::string base = core_->GetInstallPath();
        if (!base.empty() && base.back() != '\\') base += '\\';
        return base + "config\\bootleg";
    }

    // Settings live in config\bootleg\bootleg.ini, section [settings], read and written through Ashita's
    // configuration manager like Ashita's own plugins do.
    std::optional<bootleg::SettingList> load_settings() override {
        IConfigurationManager* config = core_->GetConfigurationManager();
        if (!config->Load(kConfigAlias, kConfigFile)) return std::nullopt;
        bootleg::SettingList list;
        for (const std::string& key : bootleg::saved_keys())
            if (const char* value = config->GetString(kConfigAlias, kConfigSection, key.c_str()))
                list.emplace_back(key, value);
        return list;
    }

    void save_settings(const bootleg::SettingList& list) override {
        IConfigurationManager* config = core_->GetConfigurationManager();
        for (const auto& [key, value] : list)
            config->SetValue(kConfigAlias, kConfigSection, key.c_str(), value.c_str());
        if (!config->Save(kConfigAlias, kConfigFile)) print("can't save the settings to config\\bootleg\\bootleg.ini");
    }

    void inject_incoming(const uint8_t* data, uint32_t size) override {
        // The id is the header's low 9 bits; Ashita copies the packet.
        core_->GetPacketManager()->AddIncomingPacket(uint16_t((data[0] | data[1] << 8) & 0x1FF), size,
                                                     const_cast<uint8_t*>(data));
    }

    static constexpr const char* kConfigAlias = "bootleg";
    static constexpr const char* kConfigFile = "\\bootleg\\bootleg.ini"; // under Ashita's config directory
    static constexpr const char* kConfigSection = "settings";

    IAshitaCore* core_ = nullptr;
    ILogManager* log_ = nullptr;
    std::unique_ptr<bootleg::win::Bootleg> bootleg_;
};

} // namespace

extern "C" {
IPlugin* __stdcall expCreatePlugin(const char* args) {
    (void)args;
    return new Plugin();
}
void __stdcall expDestroyPlugin(void* instance) { delete static_cast<Plugin*>(instance); }
double __stdcall expGetInterfaceVersion() { return ASHITA_INTERFACE_VERSION; }
}
