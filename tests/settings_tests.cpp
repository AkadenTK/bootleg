#include "check.h"
#include "core/settings.h"

using namespace bootleg;

namespace {

Settings round_trip(const Settings& s, std::vector<std::string>& problems) {
    return from_list(from_text(to_text(to_list(s)), problems), problems);
}

} // namespace

TEST(settings_defaults) {
    Settings s;
    CHECK(s.mode == Mode::Gated);
    CHECK_EQ(s.hold, 15);
    CHECK(s.stamp);
    CHECK_EQ(s.pre, 2.0);
    CHECK_EQ(s.post, 2.0);
    CHECK_EQ(s.grace, 10.0);
    CHECK(!s.lossless);
    CHECK_EQ(s.qp, 6);
    CHECK(s.audio);
    CHECK(s.timeline);
    CHECK(s.out_dir.empty());
    CHECK(s.ffmpeg.empty());
}

TEST(settings_round_trip) {
    Settings s;
    std::string err;
    CHECK(apply_setting(s, "mode", "hold 45", err));
    CHECK(apply_setting(s, "stamp", "off", err));
    CHECK(apply_setting(s, "pre", "3.5", err));
    CHECK(apply_setting(s, "out", "C:\\runs with space", err));
    CHECK(apply_setting(s, "ffmpeg", "D:\\tools\\ffmpeg.exe", err));
    CHECK(apply_setting(s, "video", "lossless", err));
    CHECK(apply_setting(s, "qp", "0", err));
    CHECK(apply_setting(s, "audio", "OFF", err));
    CHECK(apply_setting(s, "timeline", "off", err));
    std::vector<std::string> problems;
    Settings t = round_trip(s, problems);
    CHECK(problems.empty());
    CHECK(t.mode == Mode::Hold);
    CHECK_EQ(t.mode_hold, 45);
    CHECK(!t.stamp);
    CHECK_EQ(t.pre, 3.5);
    CHECK_EQ(t.out_dir, std::string("C:\\runs with space"));
    CHECK_EQ(t.ffmpeg, std::string("D:\\tools\\ffmpeg.exe"));
    CHECK(t.lossless);
    CHECK_EQ(t.qp, 0);
    CHECK(!t.audio);
    CHECK(!t.timeline);
}

TEST(settings_list_has_every_saved_key_and_no_choices) {
    Settings s;
    s.choices = {2, 1};
    SettingList list = to_list(s);
    CHECK_EQ(list.size(), saved_keys().size());
    for (const auto& [key, value] : list) CHECK(key != "choices");
}

TEST(settings_choices_are_not_loaded) {
    std::vector<std::string> problems;
    Settings s = from_list({{"choices", "2,1"}}, problems);
    CHECK(s.choices.empty());
    CHECK_EQ(problems.size(), size_t(1));
}

TEST(settings_paths_may_be_quoted) {
    Settings s;
    std::string err;
    CHECK(apply_setting(s, "ffmpeg", "\"C:\\Program Files\\ffmpeg\\bin\\ffmpeg.exe\"", err));
    CHECK_EQ(s.ffmpeg, std::string("C:\\Program Files\\ffmpeg\\bin\\ffmpeg.exe"));
    CHECK(!apply_setting(s, "out", "\"\"", err));
}

TEST(settings_empty_paths_mean_unset) {
    std::vector<std::string> problems;
    Settings s = from_list({{"out", ""}, {"ffmpeg", " "}}, problems);
    CHECK(problems.empty());
    CHECK(s.out_dir.empty());
    CHECK(s.ffmpeg.empty());
}

TEST(settings_rejects_bad_values) {
    Settings s;
    std::string err;
    CHECK(!apply_setting(s, "hold", "0", err));
    CHECK(!apply_setting(s, "hold", "1.5", err));
    CHECK(!apply_setting(s, "choices", "0,1", err));
    CHECK(!apply_setting(s, "mode", "fast", err));
    CHECK(!apply_setting(s, "mode", "hold -1", err));
    CHECK(!apply_setting(s, "pre", "-1", err));
    CHECK(!apply_setting(s, "grace", "601", err));
    CHECK(!apply_setting(s, "post", "soon", err));
    CHECK(!apply_setting(s, "qp", "52", err));
    CHECK(!apply_setting(s, "qp", "-1", err));
    CHECK(!apply_setting(s, "audio", "yes", err));
    CHECK(!apply_setting(s, "video", "h265", err));
    CHECK(!apply_setting(s, "out", "", err));
    CHECK(!apply_setting(s, "colour", "red", err));
    // Nothing above changed anything.
    Settings d;
    CHECK_EQ(s.hold, d.hold);
    CHECK(s.mode == d.mode);
    CHECK_EQ(s.qp, d.qp);
    CHECK_EQ(s.pre, d.pre);
}

TEST(settings_bad_saved_values_keep_their_defaults) {
    std::vector<std::string> problems;
    Settings s = from_list(from_text("hold = x\nnonsense\n# comment\nqp = 99\npost = 4\n", problems), problems);
    CHECK_EQ(problems.size(), size_t(3));
    CHECK_EQ(s.hold, 15);
    CHECK_EQ(s.qp, 6);
    CHECK_EQ(s.post, 4.0);
}

TEST(settings_text_echoes_values) {
    Settings s;
    std::string err;
    CHECK(apply_setting(s, "mode", "HOLD 20", err));
    CHECK_EQ(setting_text(s, "mode"), std::string("hold 20"));
    CHECK(apply_setting(s, "choices", "2, 1", err));
    CHECK_EQ(setting_text(s, "choices"), std::string("2,1"));
    CHECK(apply_setting(s, "choices", "none", err));
    CHECK_EQ(setting_text(s, "choices"), std::string("none"));
    CHECK(apply_setting(s, "video", "near-lossless", err));
    CHECK_EQ(setting_text(s, "video"), std::string("near"));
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
    CHECK(parse_command("qp 12", c, err) && std::get<cmd::Set>(c).key == "qp");
    CHECK(parse_command("audio off", c, err) && std::get<cmd::Set>(c).value == "off");
    CHECK(!parse_command("hold banana", c, err));
    CHECK(!parse_command("qp", c, err));
}
