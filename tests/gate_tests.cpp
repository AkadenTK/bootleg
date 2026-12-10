// The spec's gate cases (spec, "Gate cases"), plus the modes and choices.
#include "check.h"
#include "sim.h"

using namespace bootleg;

namespace {

// The prompt shows from frame `at` until the press is delivered (the update that takes the press closes it).
void prompt(Sim& s, int64_t f, Observation& o, int64_t at = 0, DialogState state = DialogState::Prompt) {
    bool pressed = s.pending.has_value() || !s.presses.empty();
    o.dialog.state = f >= at && !pressed ? state : DialogState::Showing;
    o.dialog.message = 6833;
}

Start clip(const char* name, bool loops, int length) {
    Start st;
    st.entity = 0x010E7001;
    st.entity_name = "Nonterene";
    st.kind = Kind::Clip;
    st.name = name;
    st.loops = loops;
    st.length = length;
    return st;
}

// A looping clip with a `cycle`-tick cycle started at frame `start`: reports its loops at 30 fps.
void looping(Observation& o, int64_t f, int64_t start, int cycle, const char* name = "idl1") {
    if (f == start) o.starts.push_back(clip(name, true, cycle));
    int64_t ticks = (f - start) * 2;
    if (f > start && ticks / cycle > (ticks - 2) / cycle) o.loops.push_back({0x010E7001, name, int(ticks / cycle)});
}

} // namespace

TEST(gate_nothing_running) {
    Sim s;
    s.run(0, 40, [&](int64_t f, Observation& o) { prompt(s, f, o); });
    CHECK_EQ(s.first_open(), 0);
    CHECK_EQ(s.first_press(), 15);
    CHECK(s.rows[0].stamp.find("| GATE") != std::string::npos);
    CHECK(s.rows[15].stamp.find("ADV") != std::string::npos);
}

TEST(gate_motion_40) {
    Sim s;
    s.run(0, 60, [&](int64_t f, Observation& o) {
        prompt(s, f, o);
        if (f == 0) o.starts.push_back(clip("tlk0", false, 40));
        if (f == 20) o.ends.push_back({0x010E7001, Kind::Clip, "tlk0", EndWhy::Finished});
    });
    CHECK_EQ(s.first_open(), 20);
    CHECK_EQ(s.first_press(), 35);
    CHECK_EQ(s.rows[5].gate->held_by.size(), size_t(1));
    CHECK_EQ(s.rows[5].gate->held_by[0], std::string("clip 0x010E7001 tlk0"));
}

TEST(gate_loop_30) {
    Sim s;
    s.run(0, 100, [&](int64_t f, Observation& o) {
        prompt(s, f, o);
        looping(o, f, 0, 30);
    });
    CHECK_EQ(s.first_open(), 60);
    CHECK_EQ(s.first_press(), 75);
}

TEST(gate_loop_42) {
    Sim s;
    s.run(0, 100, [&](int64_t f, Observation& o) {
        prompt(s, f, o);
        looping(o, f, 0, 42);
    });
    CHECK_EQ(s.first_open(), 63);
    CHECK_EQ(s.first_press(), 78);
}

TEST(gate_loop_180) {
    Sim s;
    s.run(0, 120, [&](int64_t f, Observation& o) {
        prompt(s, f, o);
        looping(o, f, 0, 180);
    });
    CHECK_EQ(s.first_open(), 90);
    CHECK_EQ(s.first_press(), 105);
}

TEST(gate_loop_without_length) {
    // Without a DAT length the cycle is measured; the 42-tick loop still settles at its third end.
    Sim s;
    s.run(0, 100, [&](int64_t f, Observation& o) {
        prompt(s, f, o);
        looping(o, f, 0, 42);
        for (Start& st : o.starts) st.length = -1;
    });
    CHECK_EQ(s.first_open(), 63);
}

TEST(gate_old_idle_loop) {
    Sim s;
    s.run(0, 340, [&](int64_t f, Observation& o) {
        prompt(s, f, o, 300);
        looping(o, f, 0, 60, "idl0");
    });
    CHECK_EQ(s.first_open(), 300);
    CHECK_EQ(s.first_press(), 315);
}

TEST(gate_motion_and_camera) {
    Sim s;
    s.run(0, 60, [&](int64_t f, Observation& o) {
        prompt(s, f, o);
        if (f == 0) o.starts.push_back(clip("tlk0", false, 40));
        if (f == 20) o.ends.push_back({0x010E7001, Kind::Clip, "tlk0", EndWhy::Finished});
        o.camera_moving = f < 35;
    });
    CHECK_EQ(s.first_open(), 35);
    CHECK_EQ(s.first_press(), 50);
    CHECK_EQ(s.rows[25].gate->held_by[0], std::string("camera"));
}

TEST(gate_effect_running) {
    Sim s;
    s.run(0, 90, [&](int64_t f, Observation& o) {
        prompt(s, f, o);
        if (f == 0) {
            Start st = clip("efx1", false, -1);
            st.kind = Kind::Effect;
            o.starts.push_back(st);
        }
    });
    CHECK_EQ(s.first_open(), 60);
    CHECK_EQ(s.first_press(), 75);
}

TEST(gate_effect_before_event_ignored) {
    Sim s;
    s.run(0, 30, [&](int64_t f, Observation& o) {
        prompt(s, f, o, 10);
        if (f < 5) o.event.reset();
        if (f == 0) {
            Start st = clip("efx1", false, -1);
            st.kind = Kind::Effect;
            o.starts.push_back(st);
        }
    });
    CHECK_EQ(s.first_open(), 10);
}

TEST(gate_never_settles_forced) {
    Sim s;
    s.run(0, 960, [&](int64_t f, Observation& o) {
        prompt(s, f, o);
        if (f == 0) o.starts.push_back(clip("stck", false, -1));
    });
    CHECK_EQ(s.first_open(), -1);
    CHECK_EQ(s.first_press(), 900);
    CHECK(s.presses.front().second.forced);
    CHECK(s.rows[900].stamp.find("ADV FORCED") != std::string::npos);
    CHECK_EQ(s.rows[900].gate->held_by[0], std::string("clip 0x010E7001 stck"));
}

TEST(gate_pending_holds) {
    Sim s;
    s.run(0, 60, [&](int64_t f, Observation& o) {
        prompt(s, f, o);
        if (f < 12) o.pending.push_back({0x010E7001, Kind::Routine, "oro1"});
    });
    CHECK_EQ(s.first_open(), 12);
    CHECK_EQ(s.rows[3].gate->held_by[0], std::string("pending routine 0x010E7001 oro1"));
}

TEST(gate_routine_holds_until_it_ends) {
    // A routine holds the gate until it ends, however long it runs; its clip settles separately.
    Sim s;
    s.run(0, 200, [&](int64_t f, Observation& o) {
        prompt(s, f, o);
        if (f == 0) {
            Start r = clip("oro1", false, -1);
            r.kind = Kind::Routine;
            o.starts.push_back(r);
            Start c = clip("or20", false, 86);
            c.routine = "oro1";
            o.starts.push_back(c);
        }
        if (f == 43) o.ends.push_back({0x010E7001, Kind::Clip, "or20", EndWhy::Finished});
        if (f == 120) o.ends.push_back({0x010E7001, Kind::Routine, "oro1", EndWhy::Finished});
    });
    CHECK_EQ(s.first_open(), 120);
    CHECK_EQ(s.rows[50].gate->held_by[0], std::string("routine 0x010E7001 oro1"));
}

TEST(gate_reopens_restarts_hold) {
    // The gate opens at 0, closes at 5 for a fade, reopens at 10: the hold counts from 10.
    Sim s;
    s.run(0, 40, [&](int64_t f, Observation& o) {
        prompt(s, f, o);
        if (f >= 5 && f < 10) o.fade = Fade::Out;
    });
    CHECK_EQ(s.first_press(), 25);
}

TEST(gate_idle_restart_during_hold) {
    // The gate opens at 0; an idle restarts at 3 and holds under the loop rule (93-tick cycle: settled at its second
    // loop end, 186 ticks = frame 96), then the hold starts over.
    Sim s;
    s.run(0, 150, [&](int64_t f, Observation& o) {
        prompt(s, f, o);
        looping(o, f, 3, 93, "idl0");
    });
    CHECK(s.rows[3].gate->state == GateState::Closed);
    CHECK_EQ(s.first_press(), 96 + 15);
}

TEST(gate_idle_restart_counts_from_restart) {
    // Event 3504 from the side: a turn played idl0 as a 240-tick step earlier in the event; after a gesture the idle
    // restarts at frame 0 with its own 93-tick cycle. It settles at its second loop end (186 ticks, frame 93), not
    // its first. This guards the gate's side only: the reported bug was the tracker giving the restart the step's
    // 240 as its cycle (src/win, checked in game: docs/verification.md).
    Sim s;
    s.run(-200, 150, [&](int64_t f, Observation& o) {
        if (f >= 0) prompt(s, f, o);
        if (f == -200) o.starts.push_back(clip("idl0", false, 240));
        if (f == -80) o.ends.push_back({0x010E7001, Kind::Clip, "idl0", EndWhy::Finished});
        looping(o, f, 0, 93, "idl0");
    });
    CHECK_EQ(s.first_open(), 93);
    CHECK_EQ(s.first_press(), 93 + 15);
}

TEST(gate_idle_restart_as_its_step_ends) {
    // The player's turn played idl0 as a 240-tick step; on the frame that step finishes, the idle restarts under the
    // same name (128-tick cycle). The end is the step's: the restart holds until its first loop end (frame 64).
    Sim s;
    s.run(-120, 120, [&](int64_t f, Observation& o) {
        if (f >= 0) prompt(s, f, o);
        if (f == -120) o.starts.push_back(clip("idl0", false, 240));
        if (f == 0) o.ends.push_back({0x010E7001, Kind::Clip, "idl0", EndWhy::Finished});
        looping(o, f, 0, 128, "idl0");
    });
    CHECK(s.rows[120].gate->state == GateState::Closed);
    CHECK_EQ(s.first_open(), 64);
}

TEST(gate_restart_and_finish_in_one_update) {
    // A running clip ends, and a new one of the same name starts and finishes, all in one update: the first end is
    // the old one's, the second the new one's, and nothing is left holding the gate.
    Sim s;
    s.run(-10, 30, [&](int64_t f, Observation& o) {
        if (f >= 0) prompt(s, f, o);
        if (f == -10) o.starts.push_back(clip("ta00", false, 40));
        if (f == 0) {
            o.ends.push_back({0x010E7001, Kind::Clip, "ta00", EndWhy::Replaced});
            o.starts.push_back(clip("ta00", false, 2));
            o.ends.push_back({0x010E7001, Kind::Clip, "ta00", EndWhy::Finished, true});
        }
    });
    CHECK_EQ(s.first_open(), 0);
}

TEST(gate_step_replaces_a_clip_it_never_saw_start) {
    // The NPC's idle was playing before the event (the gate never saw it start); a turn's idl0 step replaces it in
    // the same update. The end is the old idle's: the step holds the gate until it finishes.
    Sim s;
    s.run(0, 60, [&](int64_t f, Observation& o) {
        prompt(s, f, o);
        if (f == 0) {
            o.ends.push_back({0x010E7001, Kind::Clip, "idl0", EndWhy::Replaced});
            o.starts.push_back(clip("idl0", false, 40));
        }
        if (f == 20) o.ends.push_back({0x010E7001, Kind::Clip, "idl0", EndWhy::Finished});
    });
    CHECK_EQ(s.first_open(), 20);
}

TEST(gate_two_steps_in_one_update) {
    // Two steps start in one update: the first is replaced by the second at once. Only the second holds the gate.
    Sim s;
    s.run(0, 60, [&](int64_t f, Observation& o) {
        prompt(s, f, o);
        if (f == 0) {
            o.starts.push_back(clip("ta00", true, 30));
            o.starts.push_back(clip("tlk0", false, 40));
            o.ends.push_back({0x010E7001, Kind::Clip, "ta00", EndWhy::Replaced, true});
        }
        if (f == 20) o.ends.push_back({0x010E7001, Kind::Clip, "tlk0", EndWhy::Finished});
    });
    CHECK_EQ(s.first_open(), 20);
}

TEST(gate_text_that_closes_by_itself) {
    // A message that closes by itself shows as `showing`: no gate, no press, whatever runs.
    Sim s;
    s.run(0, 200, [&](int64_t, Observation& o) {
        o.dialog.state = DialogState::Showing;
        o.dialog.message = 7416;
    });
    CHECK(s.presses.empty());
    for (const FrameRecord& r : s.rows) CHECK(!r.gate.has_value());
}

TEST(gate_new_message_is_a_new_prompt) {
    // The gate opened for message 1 at 0; message 2 appears at 5 while a clip runs, so the gate closes and the hold
    // counts again from when it settles.
    Sim s;
    std::string err;
    apply_setting(s.session.settings(), "hold", "30", err);
    s.run(0, 80, [&](int64_t f, Observation& o) {
        prompt(s, f, o);
        if (f >= 5) o.dialog.message = 2;
        if (f == 5) o.starts.push_back(clip("gest", false, 40));
        if (f == 25) o.ends.push_back({0x010E7001, Kind::Clip, "gest", EndWhy::Finished});
    });
    CHECK(s.rows[5].gate->state == GateState::Closed);
    CHECK_EQ(s.first_press(), 55);
}

TEST(mode_hold_n) {
    Sim s;
    std::string err;
    apply_setting(s.session.settings(), "mode", "hold 40", err);
    s.run(0, 60, [&](int64_t f, Observation& o) {
        prompt(s, f, o, 3);
        if (f == 0) o.starts.push_back(clip("stck", false, -1));
    });
    CHECK_EQ(s.first_press(), 43);
    CHECK(s.rows[10].gate.has_value()); // still computed and stamped
}

TEST(mode_manual) {
    Sim s;
    s.session.settings().mode = Mode::Manual;
    s.run(0, 1000, [&](int64_t f, Observation& o) { prompt(s, f, o); });
    CHECK_EQ(s.first_press(), -1);
    CHECK_EQ(s.first_open(), 0);
}

TEST(choice_answers_in_order) {
    Sim s;
    s.session.settings().choices = {2, 1};
    s.session.arm(1920, 1080); // answers are taken at arming
    s.run(0, 40, [&](int64_t f, Observation& o) { prompt(s, f, o, 0, DialogState::Choice); });
    CHECK_EQ(s.first_press(), 15);
    CHECK(s.presses.front().second.kind == PressKind::Choice);
    CHECK_EQ(s.presses.front().second.value, 2);
    CHECK(s.prepared[1].has_value() && *s.prepared[1] == 2); // cursor moves start before the confirm
    CHECK_EQ(s.session.advance().answers().size(), size_t(1));
}

TEST(choice_waits_then_choose) {
    Sim s;
    s.run(0, 30, [&](int64_t f, Observation& o) { prompt(s, f, o, 0, DialogState::Choice); });
    CHECK_EQ(s.first_press(), -1);
    CHECK(s.rows[20].gate->state == GateState::Waiting);
    CHECK(s.rows[20].pause);
    CHECK(s.rows[20].stamp.find("CHOICE") != std::string::npos);
    s.session.advance().choose(3);
    s.run(30, 40, [&](int64_t f, Observation& o) { prompt(s, f, o, 0, DialogState::Choice); });
    CHECK_EQ(s.first_press(), 31);
    CHECK_EQ(s.presses.front().second.value, 3);
    CHECK(!s.rows[31].pause);
}

TEST(press_retried_when_ignored) {
    // The dialog stays in the same prompt after the press: press again after the retry delay.
    Sim s;
    s.run(0, 100, [&](int64_t, Observation& o) {
        o.dialog.state = DialogState::Prompt;
        o.dialog.message = 1;
    });
    CHECK_EQ(s.presses.size(), size_t(2));
    CHECK_EQ(s.presses[1].first, 15 + 60);
}

TEST(gate_start_and_finish_same_frame) {
    // A motion that started and finished within one update does not hold the gate.
    Sim s;
    s.run(0, 30, [&](int64_t f, Observation& o) {
        prompt(s, f, o);
        if (f == 2) {
            o.starts.push_back(clip("wlk0", false, -1));
            o.ends.push_back({0x010E7001, Kind::Clip, "wlk0", EndWhy::Finished, true});
        }
    });
    CHECK_EQ(s.first_press(), 15);
    CHECK(s.rows[3].gate->state == GateState::Open);
}

TEST(gate_forgets_motions_after_the_event) {
    // An idle restarts just before the event ends and is never seen again; the next event's prompt isn't held by it.
    Sim s;
    s.run(0, 10, [&](int64_t f, Observation& o) {
        if (f == 5) o.starts.push_back(clip("idl0", true, 93));
    });
    s.run(10, 20, [&](int64_t, Observation& o) { o.event.reset(); });
    s.run(20, 60, [&](int64_t f, Observation& o) { prompt(s, f, o, 20); });
    CHECK_EQ(s.first_open(), 20);
    CHECK_EQ(s.first_press(), 35);
}
