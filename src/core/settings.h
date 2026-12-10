// Settings, their file format, and the command line both hosts accept after their command prefix.
#pragma once
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace bootleg {

enum class Mode { Gated, Hold, Manual };

struct Settings {
    Mode mode = Mode::Gated;
    int mode_hold = 30;      // `hold N` mode: frames from the prompt to the press
    int hold = 15;           // gated mode: frames from the gate opening to the press
    std::vector<int> choices; // answers for choice menus, in order, rows counted from 1
    bool stamp = true;
    double pre = 2.0;
    double post = 2.0;
    double grace = 10.0;
    std::string out_dir;     // where run directories go
    std::string ffmpeg;      // path to ffmpeg.exe
    bool lossless = false;   // video: near-lossless H.264 (default) or lossless FFV1
};

std::string mode_text(const Settings& s); // "gated", "hold 30", "manual"

// The settings file: one `key = value` per line, `#` comments. Unknown keys are reported, not fatal.
std::string serialize(const Settings& s);
Settings parse_settings(std::string_view text, std::vector<std::string>& problems);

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
