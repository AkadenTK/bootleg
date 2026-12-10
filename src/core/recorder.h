// Runs: which frames belong to one, and the files that describe it (spec, "Recording").
#pragma once
#include <cstdint>
#include <deque>
#include <optional>
#include <string>
#include <vector>

#include "core/frame.h"
#include "core/settings.h"

namespace bootleg {

struct EventSpan {
    uint32_t id = 0;
    uint32_t actor = 0;
    int64_t begin_frame = 0;
    std::optional<int64_t> end_frame;
    std::optional<EventEndWhy> why;
};

struct RunSummary {
    std::string name; // <YYYYMMDD>_<HHMMSS>_<first event id>
    int64_t start_us = 0; // present time of the first frame, since arming
    int64_t first_frame = 0;
    int64_t last_frame = 0;
    std::vector<int64_t> present_us; // per frame, relative to the run's first frame
    std::vector<EventSpan> events;
    std::vector<int64_t> late_frames;                             // updates that stepped more than 2
    std::vector<std::pair<int64_t, std::string>> wrong_frames;   // frames the implementation knows are wrong
    bool disarmed = false;                                       // cut short by disarming
};

// Where a run's files go. The host creates the directory, writes the lines, and on finish writes run.json
// and the video. With the `timeline` setting off, no lines come.
class RunSink {
public:
    virtual ~RunSink() = default;
    virtual void run_started(const std::string& name) = 0;
    virtual void timeline_line(const std::string& line) = 0;
    virtual void run_finished(const RunSummary& summary) = 0;
};

class Recorder {
public:
    Recorder(RunSink& sink, std::string impl) : sink_(sink), impl_(std::move(impl)) {}

    // `local_time` is "YYYYMMDD_HHMMSS", used to name a run that starts on a later frame.
    void arm(const Settings& settings, int width, int height);
    void frame(FrameRecord rec, const std::string& local_time);
    void disarm();
    // A frame found to be wrong after its row was written (for example, its pixels failed to read back).
    void mark_wrong(int64_t frame, std::string why) { late_wrong_.emplace_back(frame, std::move(why)); }

    bool in_run() const { return state_ != State::Idle; }
    int64_t run_frames() const { return run_ ? int64_t(run_->present_us.size()) : 0; }
    std::optional<uint32_t> last_event() const { return last_event_; }
    // Oldest frame a run may still need: the host keeps video from this frame on.
    int64_t oldest_needed_frame() const;

private:
    enum class State { Idle, InEvent, AfterEvent };

    void start_run(const FrameRecord& begin, const std::string& local_time);
    void write(const FrameRecord& rec);
    void finish(bool disarmed);

    RunSink& sink_;
    std::string impl_;
    Settings settings_;
    int width_ = 0, height_ = 0;
    State state_ = State::Idle;
    std::deque<FrameRecord> preroll_; // the last `pre` seconds of frames
    std::deque<FrameRecord> held_;    // after an event's end, frames past `post` that a joining event would keep
    std::optional<RunSummary> run_;
    int64_t run_start_us_ = 0;
    int64_t end_us_ = 0;
    std::optional<uint32_t> last_event_;
    std::vector<std::pair<int64_t, std::string>> late_wrong_;
};

} // namespace bootleg
