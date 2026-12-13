#include "check.h"
#include "core/pin.h"
#include "core/settings.h"

using namespace bootleg;

TEST(pin_clock_text_and_parse) {
    int m = -1;
    CHECK(parse_clock("18:30", m));
    CHECK_EQ(m, 18 * 60 + 30);
    CHECK(parse_clock("6", m));
    CHECK_EQ(m, 360);
    CHECK(parse_clock("00:00", m));
    CHECK_EQ(m, 0);
    CHECK(parse_clock("23:59", m));
    CHECK_EQ(clock_text(m), std::string("23:59"));
    CHECK_EQ(clock_text(65), std::string("01:05"));
    for (const char* bad : {"24", "12:60", "12:5", "", ":30", "-1", "noon", "12:30:00"}) CHECK(!parse_clock(bad, m));
}

TEST(pin_clock_lands_in_the_same_day_on_the_minute) {
    // 787322817 is 07:33 on its Vana'diel day (seen in game next to the client's own clock).
    const uint32_t now = 787322817;
    CHECK_EQ(minute_of_day(now), 7 * 60 + 33);
    for (int minute = 0; minute < 24 * 60; ++minute) {
        const uint32_t t = clock_at(now, minute);
        CHECK_EQ(t / kVanaDay, now / kVanaDay);
        CHECK_EQ(minute_of_day(t), minute);
        if (t % kVanaDay) CHECK_EQ(minute_of_day(t - 1), minute - 1); // the minute's first second
    }
}

TEST(pin_weather_names) {
    int w = -1;
    CHECK(parse_weather("rain", w));
    CHECK_EQ(w, 6);
    CHECK(parse_weather("Dust-Storm", w));
    CHECK_EQ(w, 8);
    CHECK(parse_weather("19", w));
    CHECK_EQ(weather_text(w), std::string("darkness"));
    CHECK(parse_weather("none", w));
    CHECK_EQ(w, 0);
    CHECK(!parse_weather("20", w));
    CHECK(!parse_weather("drizzle", w));
    CHECK(!parse_weather("", w));
}

TEST(pin_weather_packet_round_trip) {
    const WeatherState w{0x163DDE, 6, 8};
    const WeatherPacket p = weather_packet(w);
    // As the server sends it (captured from LSB's !setweather rain), sequence number aside.
    const WeatherPacket seen = {0x57, 0x06, 0x00, 0x00, 0xDE, 0x3D, 0x16, 0x00, 0x06, 0x00, 0x08, 0x00};
    CHECK(p == seen);
    CHECK(read_weather_packet(p.data(), uint32_t(p.size())) == std::optional<WeatherState>(w));
    CHECK(!read_weather_packet(p.data(), 8));
}

TEST(pin_gate_keeps_the_servers_weather_out) {
    PinGate gate;
    const WeatherPacket ours = weather_packet({0, 12, 0});
    const WeatherPacket server = weather_packet({1457630, 6, 8});
    CHECK(!gate.incoming(kWeatherPacket, server.data(), 12, false)); // no hold: everything passes

    gate.begin(WeatherState{0, 12, 0});
    CHECK(!gate.incoming(kWeatherPacket, ours.data(), 12, true)); // bootleg's own
    CHECK(gate.incoming(kWeatherPacket, server.data(), 12, false));
    CHECK(gate.server_weather() == std::optional<WeatherState>(WeatherState{1457630, 6, 8}));
    CHECK(gate.incoming(kWeatherPacket, server.data(), 12, true)); // another addon's
    CHECK(gate.server_weather() == std::optional<WeatherState>(WeatherState{1457630, 6, 8}));
    CHECK(!gate.incoming(0x037, server.data(), 12, false));

    // A zone-in passes and ends the hold's blocking.
    CHECK(!gate.incoming(kZoneInPacket, server.data(), 12, false));
    CHECK(gate.zoned());
    CHECK(!gate.incoming(kWeatherPacket, server.data(), 12, false));

    gate.end();
    CHECK(!gate.active());
    CHECK(!gate.zoned());
    CHECK(!gate.server_weather());
}

TEST(pin_gate_time_only_lets_weather_through) {
    PinGate gate;
    gate.begin(std::nullopt);
    const WeatherPacket server = weather_packet({1457630, 6, 8});
    CHECK(!gate.incoming(kWeatherPacket, server.data(), 12, false));
    CHECK(!gate.server_weather());
    CHECK(!gate.incoming(kZoneInPacket, server.data(), 12, false));
    CHECK(gate.zoned());
}

TEST(pin_settings) {
    Settings s;
    std::string err;
    CHECK(!s.time && !s.weather);
    CHECK_EQ(setting_text(s, "time"), std::string("off"));
    CHECK_EQ(setting_text(s, "weather"), std::string("off"));
    CHECK(apply_setting(s, "time", "18:05", err));
    CHECK(apply_setting(s, "weather", "Rain", err));
    CHECK_EQ(setting_text(s, "time"), std::string("18:05"));
    CHECK_EQ(setting_text(s, "weather"), std::string("rain"));
    std::vector<std::string> problems;
    Settings t = from_list(from_text(to_text(to_list(s)), problems), problems);
    CHECK(problems.empty());
    CHECK(t.time == std::optional<int>(18 * 60 + 5));
    CHECK(t.weather == std::optional<int>(6));
    CHECK(apply_setting(t, "time", "OFF", err));
    CHECK(apply_setting(t, "weather", "off", err));
    CHECK(!t.time && !t.weather);
    CHECK(!apply_setting(t, "time", "25:00", err));
    CHECK(!apply_setting(t, "weather", "fair", err));
    Command c;
    CHECK(parse_command("weather snow", c, err));
    CHECK(!parse_command("time 7:61", c, err));
}
