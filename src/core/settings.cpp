#include "core/settings.h"

#include <cctype>
#include <cstdlib>
#include <sstream>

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
        if (v == "gated") s.mode = Mode::Gated;
        else if (v == "manual") s.mode = Mode::Manual;
        else if (v.rfind("hold", 0) == 0 && parse_int(std::string_view(v).substr(4), 0, 100000, s.mode_hold))
            s.mode = Mode::Hold;
        else return error = "mode is gated, hold N or manual", false;
    } else if (key == "hold") {
        if (!parse_int(value, 1, 100000, s.hold)) return error = "hold is a whole number of frames, 1 or more", false;
    } else if (key == "choices") {
        if (!parse_choices(value, s.choices))
            return error = "choices are row numbers from 1, comma-separated (2,1), or none", false;
    } else if (key == "stamp") {
        std::string v = lower(value);
        if (v == "on") s.stamp = true;
        else if (v == "off") s.stamp = false;
        else return error = "stamp is on or off", false;
    } else if (key == "pre" || key == "post" || key == "grace") {
        double& target = key == "pre" ? s.pre : key == "post" ? s.post : s.grace;
        if (!parse_seconds(value, target)) return error = key + " is a number of seconds from 0 to 600", false;
    } else if (key == "out") {
        if (value.empty()) return error = "out needs a directory", false;
        s.out_dir = std::string(value);
    } else if (key == "ffmpeg") {
        if (value.empty()) return error = "ffmpeg needs the path to ffmpeg.exe", false;
        s.ffmpeg = std::string(value);
    } else if (key == "video") {
        std::string v = lower(value);
        if (v == "near" || v == "near-lossless") s.lossless = false;
        else if (v == "lossless") s.lossless = true;
        else return error = "video is near (near-lossless H.264) or lossless (FFV1)", false;
    } else {
        return error = "unknown setting '" + key + "'", false;
    }
    return true;
}

std::string serialize(const Settings& s) {
    std::ostringstream os;
    os << "# bootleg settings\n"
       << "mode = " << mode_text(s) << "\n"
       << "hold = " << s.hold << "\n"
       << "choices = " << join_choices(s.choices) << "\n"
       << "stamp = " << (s.stamp ? "on" : "off") << "\n"
       << "pre = " << seconds_text(s.pre) << "\n"
       << "post = " << seconds_text(s.post) << "\n"
       << "grace = " << seconds_text(s.grace) << "\n"
       << "out = " << s.out_dir << "\n"
       << "ffmpeg = " << s.ffmpeg << "\n"
       << "video = " << (s.lossless ? "lossless" : "near") << "\n";
    return os.str();
}

Settings parse_settings(std::string_view text, std::vector<std::string>& problems) {
    Settings s;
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
        std::string_view key = trim(line.substr(0, eq)), value = trim(line.substr(eq + 1));
        if ((key == "out" || key == "ffmpeg") && value.empty()) continue; // unset paths
        std::string error;
        if (!apply_setting(s, key, value, error)) problems.push_back("line " + std::to_string(line_no) + ": " + error);
    }
    return s;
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
    return "arm | disarm | status | choose N | mode gated|hold N|manual | hold N | choices 2,1|none | "
           "stamp on|off | pre S | post S | grace S | out DIR | ffmpeg PATH | video near|lossless";
}

} // namespace bootleg
