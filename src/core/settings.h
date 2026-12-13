// Settings, how hosts store them, and the command line both hosts accept after their command prefix.
// README.md, "Options", documents every setting.
#pragma once
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace bootleg {

enum class Mode { Gated, Hold, Manual };

struct Settings {
    Mode mode = Mode::Gated;
    int mode_hold = 30;       // `hold N` mode: frames from the prompt to the press
    int hold = 15;            // gated mode: frames from the gate opening to the press
    std::vector<int> choices; // answers for choice menus, in order, rows counted from 1 (per session, not saved)
    bool stamp = true;
    double pre = 2.0;   // seconds of video kept before an event's start
    double post = 2.0;  // seconds kept after the last event's end
    double grace = 10.0; // seconds within which a following event joins the same run
    std::string out_dir; // where run directories go; empty for the host's default
    std::string ffmpeg;  // path to ffmpeg.exe
    bool lossless = false; // video: near-lossless H.264 (default) or lossless FFV1
    int qp = 6;            // near-lossless H.264 quantizer: 0 (lossless) to 51 (smallest)
    bool audio = true;     // capture the game's audio into audio.flac
    bool timeline = true;  // write timeline.jsonl, the per-frame metadata
    std::optional<int> time;    // Vana'diel minute of the day held while armed; unset: the server's time
    std::optional<int> weather; // weather held while armed (0 to 19); unset: the server's weather
};

std::string mode_text(const Settings& s); // "gated", "hold 30", "manual"

// The settings a host saves, as (key, value) pairs in a fixed order. `choices` is not among them.
using SettingList = std::vector<std::pair<std::string, std::string>>;
const std::vector<std::string>& saved_keys();
SettingList to_list(const Settings& s);
// Applies saved pairs over the defaults. A bad value or unknown key is reported in `problems` and the default kept.
// An empty `out` or `ffmpeg` means unset.
Settings from_list(const SettingList& list, std::vector<std::string>& problems);

// The same pairs as text, one `key = value` per line (`#` starts a comment).
std::string to_text(const SettingList& list);
SettingList from_text(std::string_view text, std::vector<std::string>& problems);

// A setting's current value as the settings file and the `status` command write it.
std::string setting_text(const Settings& s, std::string_view key);

namespace cmd {
struct Arm {};
struct Disarm {};
struct Status {};
struct Help {};
struct Choose {
    int value;
};
// A setting change, applied with apply_setting().
struct Set {
    std::string key, value;
};
} // namespace cmd

using Command = std::variant<cmd::Arm, cmd::Disarm, cmd::Status, cmd::Help, cmd::Choose, cmd::Set>;

// Parses the words after the host's command prefix. On failure returns false and sets `error`.
bool parse_command(std::string_view line, Command& out, std::string& error);

// Applies one setting. Returns false with `error` set when the key or value is invalid.
bool apply_setting(Settings& s, std::string_view key, std::string_view value, std::string& error);

std::string help_text();

} // namespace bootleg
