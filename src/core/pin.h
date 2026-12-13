// Holding the Vana'diel time and the weather while armed (README.md, "Time and weather"): the clock arithmetic, the
// weather packet, and which incoming packets a hold keeps out.
#pragma once
#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace bootleg {

// ---- Vana'diel clock ----
// The client's game clock counts Earth seconds; a Vana'diel day is 3456 of them, an hour 144, a minute 2.4.
constexpr uint32_t kVanaDay = 3456;

// "HH:MM" from a minute of the Vana'diel day (0 to 1439).
std::string clock_text(int minute_of_day);
// Reads "HH:MM" or "HH" (hours 0 to 23). False when it is neither.
bool parse_clock(std::string_view text, int& minute_of_day);
// The minute of the day the clock value `clock` shows.
int minute_of_day(uint32_t clock);
// The clock value in the same Vana'diel day as `now` that shows `minute_of_day` (its first second).
uint32_t clock_at(uint32_t now, int minute_of_day);

// ---- Weather ----
constexpr int kWeatherCount = 20; // ids 0 (none) to 19 (darkness)

// The weather's name ("rain", "dust_storm"), or its number when it has none.
std::string weather_text(int weather);
// A name (any case, `-` or `_` between words) or a number from 0 to 19.
bool parse_weather(std::string_view text, int& weather);

// What the weather packet (incoming 0x057) carries: when the change starts, the weather, and how long it takes.
struct WeatherState {
    uint32_t start = 0; // 0: already started
    uint16_t weather = 0;
    uint16_t transition = 0; // 0: at once
    bool operator==(const WeatherState&) const = default;
};
constexpr uint16_t kWeatherPacket = 0x057;
constexpr uint16_t kZoneInPacket = 0x00A;
using WeatherPacket = std::array<uint8_t, 12>;
WeatherPacket weather_packet(const WeatherState& w);
std::optional<WeatherState> read_weather_packet(const uint8_t* data, uint32_t size);

// ---- The hold's packet gate ----
// While weather is held, every weather packet but bootleg's own is kept from the client. A zone-in carries the
// server's time and weather, and ends the hold. Whether holding or not, the gate remembers the server's weather in
// this zone, as far as it has seen it, so it can be put back when a hold ends.
class PinGate {
public:
    // Starts a hold of the time, the weather or both; `weather` is the weather held, if it is.
    void begin(std::optional<WeatherState> weather) { active_ = true, pinned_ = weather, zoned_ = false; }
    void end() { active_ = false, pinned_.reset(), zoned_ = false; }

    // An incoming packet, before the client sees it. True when the client must not see it.
    bool incoming(uint16_t id, const uint8_t* data, uint32_t size, bool injected);

    // A zone-in arrived during the hold.
    bool zoned() const { return zoned_; }
    // The server's weather in this zone: the last weather packet it sent since the last zone-in, or what bootleg
    // put back at the end of a hold. Unknown after a zone-in, until a weather packet comes.
    const std::optional<WeatherState>& server_weather() const { return server_; }
    void put_back(const WeatherState& w) { server_ = w; }

private:
    bool active_ = false;
    std::optional<WeatherState> pinned_;
    std::optional<WeatherState> server_;
    bool zoned_ = false;
};

} // namespace bootleg
