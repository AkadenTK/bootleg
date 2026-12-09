#include "check.h"
#include "core/settings.h"

using namespace bootleg;

TEST(settings_round_trip) {
    Settings s;
    std::string err;
    CHECK(apply_setting(s, "mode", "hold 45", err));
    CHECK(apply_setting(s, "choices", "2,1", err));
    CHECK(apply_setting(s, "stamp", "off", err));
    CHECK(apply_setting(s, "pre", "3.5", err));
    CHECK(apply_setting(s, "out", "C:\\runs with space", err));
    std::vector<std::string> problems;
    Settings t = parse_settings(serialize(s), problems);
    CHECK(problems.empty());
    CHECK(t.mode == Mode::Hold);
    CHECK_EQ(t.mode_hold, 45);
    CHECK_EQ(t.choices.size(), size_t(2));
    CHECK(!t.stamp);
    CHECK_EQ(t.pre, 3.5);
    CHECK_EQ(t.out_dir, std::string("C:\\runs with space"));
}

TEST(settings_rejects_bad_values) {
    Settings s;
    std::string err;
    CHECK(!apply_setting(s, "hold", "0", err));
    CHECK(!apply_setting(s, "choices", "0,1", err));
    CHECK(!apply_setting(s, "mode", "fast", err));
    CHECK(!apply_setting(s, "colour", "red", err));
    std::vector<std::string> problems;
    parse_settings("hold = x\nnonsense\n", problems);
    CHECK_EQ(problems.size(), size_t(2));
}

TEST(commands_parse) {
    Command c;
    std::string err;
    CHECK(parse_command("arm", c, err) && std::holds_alternative<cmd::Arm>(c));
    CHECK(parse_command("", c, err) && std::holds_alternative<cmd::Status>(c));
    CHECK(parse_command("choose 2", c, err) && std::get<cmd::Choose>(c).value == 2);
    CHECK(!parse_command("choose 0", c, err));
    CHECK(parse_command("mode hold 20", c, err) && std::get<cmd::Set>(c).key == "mode");
    CHECK(parse_command("manual", c, err) && std::get<cmd::Set>(c).value == "manual");
    CHECK(!parse_command("hold banana", c, err));
}
