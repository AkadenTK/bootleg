// Everything both hosts share on the Windows side: commands, settings file, the per-frame pipeline
// (observe, decide, stamp, capture), run files and video export. An adapter forwards its host's callbacks here.
#pragma once
#include <windows.h>
#include <d3d8.h>

#include <cstdint>
#include <deque>
#include <fstream>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

#include "core/session.h"
#include "win/audio.h"
#include "win/capture.h"
#include "win/encoder.h"
#include "win/game.h"
#include "win/stamp_draw.h"

namespace bootleg::win {

// What an adapter gives the shared code.
class HostApi {
public:
    virtual ~HostApi() = default;
    virtual void print(const std::string& line) = 0; // to the player's chat log
    virtual void log(const std::string& line) = 0;   // to the host's log file
    // bootleg's own directory: default runs directory, `measure` and `debug trace` files.
    virtual std::string data_dir() = 0;
    // The settings, stored the host's usual way (Ashita: an INI file; Windower: the config library's XML).
    // nullopt when nothing is saved yet.
    virtual std::optional<SettingList> load_settings() = 0;
    virtual void save_settings(const SettingList& settings) = 0;
    // Hands the client a packet as if the server had sent it.
    virtual void inject_incoming(const uint8_t* data, uint32_t size) = 0;
};

class Bootleg : private RunSink {
public:
    Bootleg(HostApi& host, IDirect3DDevice8* device, std::string impl);
    ~Bootleg() override;

    // A command line after the host's prefix ("arm", "mode hold 30", ...).
    void command(const std::string& line);

    // Once per frame, just before the real Present: observe the update, decide, stamp, capture.
    void present();

    // When the game begins a scene on the back buffer: the first one after a Present downloads that frame.
    void begin_scene();

    // Every packet, from the host's packet hooks, before the client sees it; `injected` when an addon or plugin
    // (bootleg among them) made it. True when the client must not see it.
    bool packet(bool incoming, uint16_t id, const uint8_t* data, uint32_t size, bool injected);

    // The host's keyboard hook, before the game reads the keyboard state. Adds bootleg's press when one is
    // due; never touches any other key.
    void keyboard_state(uint8_t* keys, uint32_t size);

private:
    void arm();
    void disarm();
    void status();
    void load_settings();
    void save_settings();
    std::string runs_dir() const;
    // The settings a run uses: the recording ones as they were at arming, the advance ones as they are now.
    Settings run_settings() const;
    void measure_tick(int64_t now);

    // Holding the time and weather from arming to disarming (README.md, "Time and weather").
    void hold_begin();
    void hold_frame();
    void hold_end(bool zoned);
    struct Hold {
        std::optional<int> time;    // the minute of the day held
        std::optional<int> weather; // the weather held
        uint32_t clock = 0;         // the clock value held
        // The server's weather when the hold began, or the client's when bootleg hadn't seen the server's.
        std::optional<WeatherState> weather_before;
        bool active = false;
        std::optional<int64_t> zoned_frame; // a zone-in ended the hold: the first frame not held
    } hold_;
    std::mutex gate_mu_; // the packet hooks may call from another thread
    PinGate gate_;
    bool camera_moved();

    // RunSink
    void run_started(const std::string& name) override;
    void timeline_line(const std::string& line) override;
    void run_finished(const RunSummary& summary) override;

    HostApi& host_;
    IDirect3DDevice8* device_;
    std::string impl_;
    Session session_;
    Settings armed_settings_; // as they were at arming
    Game game_;
    Capture capture_;
    StampRenderer stamp_;
    AudioTap audio_;
    std::unique_ptr<Encoder> encoder_;
    std::vector<std::unique_ptr<Encoder>> retired_; // disarmed, still exporting
    int64_t arm_us_ = 0;
    bool in_present_ = false;
    D3DMATRIX last_view_{};
    std::string buffer_dir_;

    std::string run_dir_;
    std::ofstream timeline_;

    // Input: the key the next update reads as down, the press it makes (a confirm or an advance), the press the
    // last update took, and the choice row the cursor goes to (from 0).
    void plan_input(const FrameRecord& rec, const PressIntent& intent, bool in_event);
    std::mutex input_mu_;
    std::optional<uint8_t> key_next_;
    std::optional<Press> press_next_;
    std::optional<Press> press_taken_;
    std::optional<int> choice_row_;
    bool key_was_down_ = false;

    // `measure N`: present intervals for N seconds, armed or not.
    int64_t measure_until_ = 0;
    int64_t last_present_ = 0;
    std::vector<int64_t> intervals_;
};

} // namespace bootleg::win
