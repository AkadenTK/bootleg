#include "check.h"
#include "core/stamp.h"
#include "core/timeline.h"

using namespace bootleg;

TEST(stamp_spec_example) {
    FrameRecord r;
    r.frame = 344;
    r.obs.event = EventInfo{615, 0x010E7001, 132};
    r.gate = GateResult{GateState::Open, {}};
    auto start = [&](Kind kind, const char* name, const char* who, const char* routine = "") {
        Start s;
        s.kind = kind;
        s.name = name;
        s.entity_name = who;
        s.routine = routine;
        r.obs.starts.push_back(s);
    };
    // listed out of order: the stamp puts routines first, then clips no routine started, then the rest
    start(Kind::Clip, "or20", "Nonterene", "oro1");
    start(Kind::Clip, "idl0", "Akaden");
    start(Kind::Routine, "oro1", "Nonterene");
    start(Kind::Effect, "kesu", "A");
    start(Kind::Routine, "tlk0", "B");
    CHECK_EQ(stamp_text(r), std::string("F000344 E0615 c00132 | GATE | oro1>Nonterene tlk0>B idl0>Akaden +2"));
}

TEST(stamp_outside_event) {
    FrameRecord r;
    r.frame = 7;
    CHECK_EQ(stamp_text(r), std::string("F000007 E---- c----"));
}

TEST(stamp_flags_order) {
    FrameRecord r;
    r.frame = 900;
    r.obs.event = EventInfo{615, 1, 1800};
    r.gate = GateResult{GateState::Closed, {"camera"}};
    r.press = Press{PressKind::Advance, 0, true};
    CHECK_EQ(stamp_text(r), std::string("F000900 E0615 c01800 | ADV FORCED"));
}

TEST(timeline_row_fields) {
    FrameRecord r;
    r.frame = 344;
    r.present_us = 11466666 + 1000;
    r.obs.zone = 230;
    r.obs.event = EventInfo{615, 0x010E7001, 132};
    r.obs.packets.push_back({true, 0x34});
    Start s;
    s.entity = 0x010E7001;
    s.entity_name = "Nonterene";
    s.kind = Kind::Clip;
    s.name = "or20";
    s.routine = "oro1";
    s.length = 86;
    r.obs.starts.push_back(s);
    r.obs.camera_moving = true;
    r.obs.dialog.state = DialogState::Prompt;
    r.obs.dialog.message = 6833;
    r.gate = GateResult{GateState::Closed, {"clip 0x010E7001 or20", "camera"}};
    std::string row = timeline_row(r, 1000);
    CHECK_EQ(row,
             std::string("{\"frame\":344,\"present_us\":11466666,\"zone\":230,"
                         "\"event\":{\"id\":615,\"actor\":\"0x010E7001\",\"clock\":132},"
                         "\"packets\":[{\"dir\":\"in\",\"id\":\"0x034\"}],"
                         "\"starts\":[{\"entity\":\"0x010E7001\",\"entity_name\":\"Nonterene\",\"kind\":\"clip\","
                         "\"name\":\"or20\",\"routine\":\"oro1\",\"loops\":false,\"length\":86}],"
                         "\"camera\":\"moving\",\"dialog\":{\"state\":\"prompt\",\"message\":6833},"
                         "\"gate\":{\"state\":\"closed\",\"held_by\":[\"clip 0x010E7001 or20\",\"camera\"]}}"));
}

TEST(timeline_escapes_names) {
    FrameRecord r;
    Start s;
    s.entity_name = "Bad\"Name\x01\xff";
    s.name = "a\\b";
    r.obs.starts.push_back(s);
    std::string row = timeline_row(r, 0);
    CHECK(row.find("Bad\\\"Name\\u0001\\u00ff") != std::string::npos);
    CHECK(row.find("a\\\\b") != std::string::npos);
}

TEST(timeline_clip_seen_late) {
    FrameRecord r;
    r.frame = 10;
    Start s;
    s.entity = 0x010EB006;
    s.entity_name = "Arawn";
    s.kind = Kind::Clip;
    s.name = "wlk0";
    s.loops = true;
    s.blend_in = 16;
    s.seen_late = true;
    r.obs.starts.push_back(s);
    const std::string row = timeline_row(r, 0);
    CHECK(row.find("\"blend_in\":16,\"seen_late\":true") != std::string::npos);
    r.obs.starts[0].seen_late = false;
    CHECK(timeline_row(r, 0).find("seen_late") == std::string::npos);
}
