#include "check.h"
#include "core/stamp.h"
#include "core/timeline.h"

using namespace bootleg;

TEST(stamp_spec_example) {
    FrameRecord r;
    r.frame = 344;
    r.obs.event = EventInfo{615, 0x010E7001, 132};
    r.gate = GateResult{GateState::Open, {}};
    for (const char* who : {"Nonterene", "Akaden", "A", "B"}) {
        Start s;
        s.routine = r.obs.starts.empty() ? "tlk0" : "kesu";
        s.name = who;
        r.obs.starts.push_back(s);
    }
    r.obs.starts.push_back(r.obs.starts.back());
    CHECK_EQ(stamp_text(r), std::string("F000344 E0615 c00132 | GATE | tlk0>Nonterene kesu>Akaden kesu>A +2"));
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
    s.name = "Nonterene";
    s.routine = "tlk0";
    s.length = 57;
    r.obs.starts.push_back(s);
    r.obs.camera_moving = true;
    r.obs.dialog.state = DialogState::Prompt;
    r.obs.dialog.message = 6833;
    r.gate = GateResult{GateState::Closed, {"motion 0x010E7001 tlk0", "camera"}};
    std::string row = timeline_row(r, 1000);
    CHECK_EQ(row, std::string(
        "{\"frame\":344,\"present_us\":11466666,\"zone\":230,"
        "\"event\":{\"id\":615,\"actor\":\"0x010E7001\",\"clock\":132},"
        "\"packets\":[{\"dir\":\"in\",\"id\":\"0x034\"}],"
        "\"starts\":[{\"entity\":\"0x010E7001\",\"name\":\"Nonterene\",\"kind\":\"motion\",\"routine\":\"tlk0\",\"loops\":false,\"length\":57}],"
        "\"camera\":\"moving\",\"dialog\":{\"state\":\"prompt\",\"message\":6833},"
        "\"gate\":{\"state\":\"closed\",\"held_by\":[\"motion 0x010E7001 tlk0\",\"camera\"]}}"));
}

TEST(timeline_escapes_names) {
    FrameRecord r;
    Start s;
    s.name = "Bad\"Name\x01\xff";
    s.routine = "a\\b";
    r.obs.starts.push_back(s);
    std::string row = timeline_row(r, 0);
    CHECK(row.find("Bad\\\"Name\\u0001\\u00ff") != std::string::npos);
    CHECK(row.find("a\\\\b") != std::string::npos);
}
