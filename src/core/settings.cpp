#include "core/settings.h"

#include <cctype>
#include <cstdlib>
#include <sstream>

#include "core/pin.h"

namespace bootleg {
namespace {

std::string_view trim(std::string_view s) {
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front()))) s.remove_prefix(1);
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) s.remove_suffix(1);
    return s;
}

std::string lower(std::string_view s) {
    std::string out(s);
    for (char& c : out) c = char(std::tolower(static_cast<unsigned char>(c)));
    return out;
}

bool parse_int(std::string_view s, int lo, int hi, int& out) {
    std::string str(trim(s));
    if (str.empty()) return false;
    char* end = nullptr;
    long v = std::strtol(str.c_str(), &end, 10);
    if (*end != '\0' || v < lo || v > hi) return false;
    out = int(v);
    return true;
}

bool parse_seconds(std::string_view s, double& out) {
    std::string str(trim(s));
    if (str.empty()) return false;
    char* end = nullptr;
    double v = std::strtod(str.c_str(), &end);
    if (*end != '\0' || !(v >= 0 && v <= 600)) return false;
    out = v;
    return true;
}

bool parse_choices(std::string_view s, std::vector<int>& out) {
    out.clear();
    s = trim(s);
    if (s.empty() || s == "none") return true;
    while (!s.empty()) {
        size_t comma = s.find(',');
        int v;
        if (!parse_int(s.substr(0, comma), 1, 99, v)) return false;
        out.push_back(v);
        if (comma == std::string_view::npos) break;
        s.remove_prefix(comma + 1);
    }
    return true;
}

std::string join_choices(const std::vector<int>& c) {
    std::string out;
    for (size_t i = 0; i < c.size(); ++i) out += (i ? "," : "") + std::to_string(c[i]);
    return out.empty() ? "none" : out;
}

std::string seconds_text(double v) {
    std::ostringstream os;
    os << v;
    return os.str();
}

// A path may be given in double quotes, as Windows shows paths with spaces.
std::string_view unquote(std::string_view s) {
    if (s.size() >= 2 && s.front() == '"' && s.back() == '"') s = trim(s.substr(1, s.size() - 2));
    return s;
}

bool parse_switch(std::string_view value, bool& out) {
    const std::string v = lower(value);
    if (v == "on") out = true;
    else if (v == "off") out = false;
    else return false;
    return true;
}

} // namespace

std::string mode_text(const Settings& s) {
    switch (s.mode) {
    case Mode::Gated: return "gated";
    case Mode::Hold: return "hold " + std::to_string(s.mode_hold);
    case Mode::Manual: return "manual";
    }
    return "gated";
}

bool apply_setting(Settings& s, std::string_view key_in, std::string_view value_in, std::string& error) {
    std::string key = lower(trim(key_in));
    std::string_view value = trim(value_in);
    if (key == "mode") {
        std::string v = lower(value);
        int n = 0;
        if (v == "gated") s.mode = Mode::Gated;
        else if (v == "manual") s.mode = Mode::Manual;
        else if (v.rfind("hold", 0) == 0 && parse_int(std::string_view(v).substr(4), 0, 100000, n)) {
            s.mode = Mode::Hold;
            s.mode_hold = n;
        } else return error = "mode is gated, hold N (N frames, 0 or more) or manual", false;
    } else if (key == "hold") {
        if (!parse_int(value, 1, 100000, s.hold)) return error = "hold is a whole number of frames, 1 or more", false;
    } else if (key == "choices") {
        if (!parse_choices(value, s.choices))
            return error = "choices are row numbers from 1, comma-separated (2,1), or none", false;
    } else if (key == "stamp" || key == "audio" || key == "timeline") {
        bool& target = key == "stamp" ? s.stamp : key == "audio" ? s.audio : s.timeline;
        if (!parse_switch(value, target)) return error = key + " is on or off", false;
    } else if (key == "pre" || key == "post" || key == "grace") {
        double& target = key == "pre" ? s.pre : key == "post" ? s.post : s.grace;
        if (!parse_seconds(value, target)) return error = key + " is a number of seconds from 0 to 600", false;
    } else if (key == "out") {
        value = unquote(value);
        if (value.empty()) return error = "out needs a directory", false;
        s.out_dir = std::string(value);
    } else if (key == "ffmpeg") {
        value = unquote(value);
        if (value.empty()) return error = "ffmpeg needs the path to ffmpeg.exe", false;
        s.ffmpeg = std::string(value);
    } else if (key == "video") {
        std::string v = lower(value);
        if (v == "near" || v == "near-lossless") s.lossless = false;
        else if (v == "lossless") s.lossless = true;
        else return error = "video is near (near-lossless H.264) or lossless (FFV1)", false;
    } else if (key == "time") {
        int minute = 0;
        if (lower(value) == "off") s.time.reset();
        else if (parse_clock(value, minute)) s.time = minute;
        else return error = "time is a Vana'diel time HH:MM or HH (00:00 to 23:59), or off", false;
    } else if (key == "weather") {
        int weather = 0;
        if (lower(value) == "off") s.weather.reset();
        else if (parse_weather(value, weather)) s.weather = weather;
        else
            return error = "weather is a weather's name (rain, snow, dust_storm, ...) or number (0 to 19), or off",
                   false;
    } else if (key == "qp") {
        if (!parse_int(value, 0, 51, s.qp)) return error = "qp is a whole number from 0 (best) to 51 (smallest)", false;
    } else {
        return error = "unknown setting '" + key + "'", false;
    }
    return true;
}

const std::vector<std::string>& saved_keys() {
    static const std::vector<std::string> keys = {"mode",   "hold",  "stamp", "pre",   "post",     "grace", "out",
                                                  "ffmpeg", "video", "qp",    "audio", "timeline", "time",  "weather"};
    return keys;
}

std::string setting_text(const Settings& s, std::string_view key) {
    if (key == "mode") return mode_text(s);
    if (key == "hold") return std::to_string(s.hold);
    if (key == "choices") return join_choices(s.choices);
    if (key == "stamp") return s.stamp ? "on" : "off";
    if (key == "audio") return s.audio ? "on" : "off";
    if (key == "timeline") return s.timeline ? "on" : "off";
    if (key == "pre") return seconds_text(s.pre);
    if (key == "post") return seconds_text(s.post);
    if (key == "grace") return seconds_text(s.grace);
    if (key == "out") return s.out_dir;
    if (key == "ffmpeg") return s.ffmpeg;
    if (key == "video") return s.lossless ? "lossless" : "near";
    if (key == "qp") return std::to_string(s.qp);
    if (key == "time") return s.time ? clock_text(*s.time) : "off";
    if (key == "weather") return s.weather ? weather_text(*s.weather) : "off";
    return {};
}

SettingList to_list(const Settings& s) {
    SettingList out;
    for (const std::string& key : saved_keys()) out.emplace_back(key, setting_text(s, key));
    return out;
}

Settings from_list(const SettingList& list, std::vector<std::string>& problems) {
    Settings s;
    for (const auto& [key, value] : list) {
        const std::string k = lower(trim(key));
        if ((k == "out" || k == "ffmpeg") && trim(value).empty()) continue; // unset paths
        if (k == "choices") {
            problems.push_back("choices are not saved; give them with the choices command");
            continue;
        }
        std::string error;
        if (!apply_setting(s, k, value, error)) problems.push_back(error);
    }
    return s;
}

std::string to_text(const SettingList& list) {
    std::string out;
    for (const auto& [key, value] : list) out += key + " = " + value + "\n";
    return out;
}

SettingList from_text(std::string_view text, std::vector<std::string>& problems) {
    SettingList out;
    int line_no = 0;
    while (!text.empty()) {
        size_t nl = text.find('\n');
        std::string_view line = trim(text.substr(0, nl));
        text = nl == std::string_view::npos ? std::string_view() : text.substr(nl + 1);
        ++line_no;
        if (line.empty() || line.front() == '#') continue;
        size_t eq = line.find('=');
        if (eq == std::string_view::npos) {
            problems.push_back("line " + std::to_string(line_no) + ": no '='");
            continue;
        }
        out.emplace_back(std::string(trim(line.substr(0, eq))), std::string(trim(line.substr(eq + 1))));
    }
    return out;
}

bool parse_command(std::string_view line, Command& out, std::string& error) {
    line = trim(line);
    size_t space = line.find_first_of(" \t");
    std::string verb = lower(line.substr(0, space));
    std::string_view rest = space == std::string_view::npos ? std::string_view() : trim(line.substr(space));

    if (verb.empty() || verb == "status") out = cmd::Status{};
    else if (verb == "arm") out = cmd::Arm{};
    else if (verb == "disarm") out = cmd::Disarm{};
    else if (verb == "help") out = cmd::Help{};
    else if (verb == "choose") {
        int v;
        if (!parse_int(rest, 1, 99, v)) return error = "choose N: N is the row, counted from 1 at the top", false;
        out = cmd::Choose{v};
    } else if (verb == "gated" || verb == "manual") {
        out = cmd::Set{"mode", verb};
    } else {
        // `mode hold 30` and `hold 15` read the same way as the settings file.
        Settings probe;
        std::string probe_error;
        if (!apply_setting(probe, verb, rest, probe_error)) return error = probe_error, false;
        out = cmd::Set{verb, std::string(rest)};
    }
    return true;
}

std::string help_text() {
    return "arm | disarm | status | choose N | choices 2,1|none | mode gated|hold N|manual | hold N | stamp on|off | "
           "pre S | post S | grace S | out DIR | ffmpeg PATH | video near|lossless | qp N | audio on|off | "
           "timeline on|off | time HH:MM|off | weather NAME|off | measure S | debug [trace [FILE]|trace off]";
}

} // namespace bootleg
