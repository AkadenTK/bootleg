// Per-frame glue of the core: numbers frames, runs the gate and the press logic, builds the stamp, and feeds
// the recorder. Hosts call frame() once per presented frame while armed.
#pragma once
#include <optional>
#include <string>

#include "core/gate.h"
#include "core/recorder.h"
#include "core/settings.h"

namespace bootleg {

struct FrameOutput {
    const FrameRecord* rec = nullptr; // valid until the next call
    PressIntent intent;
};

class Session {
public:
    Session(RunSink& sink, std::string impl) : recorder_(sink, std::move(impl)) {}

    Settings& settings() { return settings_; }
    const Settings& settings() const { return settings_; }
    Advance& advance() { return advance_; }
    const Recorder& recorder() const { return recorder_; }
    void mark_wrong(int64_t frame, std::string why) { recorder_.mark_wrong(frame, std::move(why)); }

    void arm(int width, int height);
    void disarm();
    bool armed() const { return armed_; }
    int64_t frames() const { return next_frame_; }

    // `present_us` counts from arming. `delivered` is the press the host put into this update.
    // `problem` marks a frame the host knows is wrong (for example, its pixels could not be read back).
    FrameOutput frame(Observation obs, int64_t present_us, const std::optional<Press>& delivered,
                      const std::string& local_time, std::string problem = {});

private:
    Settings settings_;
    Gate gate_;
    Advance advance_;
    Recorder recorder_;
    FrameRecord last_;
    bool armed_ = false;
    int64_t next_frame_ = 0;
};

} // namespace bootleg
