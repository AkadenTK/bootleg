// Runs: pre-roll, chained events within grace, post, and frame numbering from arming.
#include "check.h"
#include "sim.h"

using namespace bootleg;

namespace {

// Frames at exactly 30 fps; an event runs from `begin` to `end` (frame of event_end).
void event(Observation& o, int64_t f, int64_t begin, int64_t end, uint32_t id = 615) {
    if (f >= begin && f < end) o.event = EventInfo{id, 0x010E7001, (f - begin) * 2};
    if (f == begin) o.event_begin = id;
    if (f == end) o.event_end = std::make_pair(id, EventEndWhy::Finished);
}

void quiet(Sim& s, int64_t from, int64_t to, const std::function<void(int64_t, Observation&)>& fill) {
    s.run(from, to, [&](int64_t f, Observation& o) {
        o.event.reset();
        fill(f, o);
    });
}

} // namespace

TEST(run_preroll_and_post) {
    Sim s;
    quiet(s, 0, 600, [&](int64_t f, Observation& o) { event(o, f, 100, 200); });
    CHECK_EQ(s.sink.names.size(), size_t(1));
    CHECK_EQ(s.sink.names[0], std::string("20261208_120000_615"));
    CHECK_EQ(s.sink.finished.size(), size_t(1));
    const RunSummary& r = s.sink.finished[0];
    CHECK_EQ(r.first_frame, 40);   // 2 s before tick 0 at frame 100
    CHECK_EQ(r.last_frame, 260);   // 2 s after the end at frame 200
    CHECK_EQ(r.present_us.front(), 0);
    CHECK_EQ(r.present_us.size(), size_t(221));
    CHECK_EQ(r.events.size(), size_t(1));
    CHECK_EQ(*r.events[0].end_frame, 200);
    // header, then one row per frame, the first one numbered from arming
    CHECK_EQ(s.sink.lines.size(), size_t(222));
    CHECK(s.sink.lines[1].rfind("{\"frame\":40,\"present_us\":0,", 0) == 0);
}

TEST(run_without_timeline_writes_no_lines) {
    Sim s;
    std::string err;
    s.session.disarm();
    CHECK(apply_setting(s.session.settings(), "timeline", "off", err));
    s.session.arm(1920, 1080);
    quiet(s, 0, 600, [&](int64_t f, Observation& o) { event(o, f, 100, 200); });
    CHECK(s.sink.lines.empty());
    // The run itself is the same: its frames, present times and events still go to run.json.
    CHECK_EQ(s.sink.finished.size(), size_t(1));
    const RunSummary& r = s.sink.finished[0];
    CHECK_EQ(r.first_frame, 40);
    CHECK_EQ(r.present_us.size(), size_t(221));
    CHECK_EQ(r.events.size(), size_t(1));
}

TEST(run_preroll_shorter_than_pre) {
    Sim s;
    quiet(s, 0, 400, [&](int64_t f, Observation& o) { event(o, f, 20, 50); });
    CHECK_EQ(s.sink.finished.at(0).first_frame, 0);
}

TEST(run_chained_within_grace) {
    Sim s;
    // second event starts 5 s (150 frames) after the first ends: joins the run
    quiet(s, 0, 900, [&](int64_t f, Observation& o) {
        event(o, f, 100, 200, 615);
        event(o, f, 350, 400, 616);
    });
    CHECK_EQ(s.sink.finished.size(), size_t(1));
    const RunSummary& r = s.sink.finished[0];
    CHECK_EQ(r.events.size(), size_t(2));
    CHECK_EQ(r.first_frame, 40);
    CHECK_EQ(r.last_frame, 460);
    CHECK_EQ(r.present_us.size(), size_t(421)); // the frames between the events are part of the run
}

TEST(run_separate_after_grace) {
    Sim s;
    // 11 s gap: two runs
    quiet(s, 0, 1200, [&](int64_t f, Observation& o) {
        event(o, f, 100, 200, 615);
        event(o, f, 530, 560, 616);
    });
    CHECK_EQ(s.sink.finished.size(), size_t(2));
    CHECK_EQ(s.sink.finished[0].last_frame, 260);
    CHECK_EQ(s.sink.finished[1].first_frame, 470);
    CHECK_EQ(s.sink.names[1], std::string("20261208_120000_616"));
}

TEST(run_disarm_mid_event) {
    Sim s;
    quiet(s, 0, 150, [&](int64_t f, Observation& o) { event(o, f, 100, 200); });
    s.session.disarm();
    CHECK_EQ(s.sink.finished.size(), size_t(1));
    CHECK(s.sink.finished[0].disarmed);
    CHECK_EQ(s.sink.finished[0].last_frame, 149);
}

TEST(run_late_frames_listed) {
    Sim s;
    quiet(s, 0, 500, [&](int64_t f, Observation& o) {
        event(o, f, 100, 150);
        if (f == 120) o.step = 3;
    });
    CHECK_EQ(s.sink.finished.at(0).late_frames.size(), size_t(1));
    CHECK_EQ(s.sink.finished[0].late_frames[0], 120);
}
