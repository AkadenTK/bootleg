#include "core/pin.h"

#include <cctype>
#include <cstring>

namespace bootleg {
namespace {

// The server's names for the weathers (LandSandBoat's xi.weather), lower case.
constexpr const char* kWeatherNames[kWeatherCount] = {
    "none",    "sunshine",      "clouds",     "fog",           "hot_spell", "heat_wave", "rain",
    "squall",  "dust_storm",    "sand_storm", "wind",          "gales",     "snow",      "blizzards",
    "thunder", "thunderstorms", "auroras",    "stellar_glare", "gloom",     "darkness"};

bool parse_number(std::string_view s, int lo, int hi, int& out) {
    if (s.empty() || s.size() > 3) return false;
    int v = 0;
    for (char c : s) {
        if (!std::isdigit(static_cast<unsigned char>(c))) return false;
        v = v * 10 + (c - '0');
    }
    if (v < lo || v > hi) return false;
    out = v;
    return true;
}

} // namespace

std::string clock_text(int minute) {
    const char t[] = {char('0' + minute / 600), char('0' + minute / 60 % 10), ':', char('0' + minute % 60 / 10),
                      char('0' + minute % 10)};
    return std::string(t, sizeof t);
}

bool parse_clock(std::string_view text, int& minute_of_day) {
    const size_t colon = text.find(':');
    int h = 0, m = 0;
    if (!parse_number(text.substr(0, colon), 0, 23, h)) return false;
    if (colon != std::string_view::npos &&
        (text.size() - colon != 3 || !parse_number(text.substr(colon + 1), 0, 59, m)))
        return false;
    minute_of_day = h * 60 + m;
    return true;
}

// A minute is 2.4 clock seconds: minute m starts at ceil(2.4 m) = (12 m + 4) / 5 and second s shows floor(s / 2.4).
int minute_of_day(uint32_t clock) { return int(clock % kVanaDay * 5 / 12); }

uint32_t clock_at(uint32_t now, int minute) { return now - now % kVanaDay + uint32_t(minute * 12 + 4) / 5; }

std::string weather_text(int weather) {
    return weather >= 0 && weather < kWeatherCount ? kWeatherNames[weather] : std::to_string(weather);
}

bool parse_weather(std::string_view text, int& weather) {
    if (parse_number(text, 0, kWeatherCount - 1, weather)) return true;
    std::string name;
    for (char c : text) name += c == '-' ? '_' : char(std::tolower(static_cast<unsigned char>(c)));
    for (int i = 0; i < kWeatherCount; ++i)
        if (name == kWeatherNames[i]) return weather = i, true;
    return false;
}

WeatherPacket weather_packet(const WeatherState& w) {
    // Header: the id's low 8 bits, then its 9th bit and the size in 4-byte words (3) above it; a zero sequence.
    WeatherPacket p{uint8_t(kWeatherPacket & 0xFF), uint8_t((3 << 1) | (kWeatherPacket >> 8)), 0, 0};
    std::memcpy(&p[4], &w.start, 4);
    std::memcpy(&p[8], &w.weather, 2);
    std::memcpy(&p[10], &w.transition, 2);
    return p;
}

std::optional<WeatherState> read_weather_packet(const uint8_t* data, uint32_t size) {
    if (size < 12) return std::nullopt;
    WeatherState w;
    std::memcpy(&w.start, data + 4, 4);
    std::memcpy(&w.weather, data + 8, 2);
    std::memcpy(&w.transition, data + 10, 2);
    return w;
}

bool PinGate::incoming(uint16_t id, const uint8_t* data, uint32_t size, bool injected) {
    if (id == kZoneInPacket && !injected) {
        // The server's own time and weather for the new zone: let it in, and end a hold.
        server_.reset();
        zoned_ = active_;
        return false;
    }
    if (id != kWeatherPacket) return false;
    const std::optional<WeatherState> w = read_weather_packet(data, size);
    if (!injected && w) server_ = w;
    if (!active_ || !pinned_ || zoned_) return false;
    // bootleg's own passes; the server's and another addon's don't (a weather bootleg put back after a hold that
    // arrives during the next is late, and is kept out too).
    return !(injected && w && *w == *pinned_);
}

} // namespace bootleg
