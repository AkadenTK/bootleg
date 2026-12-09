#include "core/session.h"

#include "core/stamp.h"

namespace bootleg {

void Session::arm(int width, int height) {
    armed_ = true;
    next_frame_ = 0;
    gate_.reset();
    advance_ = Advance();
    advance_.set_answers(settings_.choices);
    recorder_.arm(settings_, width, height);
}

void Session::disarm() {
    if (!armed_) return;
    recorder_.disarm();
    armed_ = false;
}

FrameOutput Session::frame(Observation obs, int64_t present_us, const std::optional<Press>& delivered,
                           const std::string& local_time, std::string problem) {
    FrameRecord rec;
    rec.frame = next_frame_++;
    rec.present_us = present_us;
    rec.press = delivered;
    rec.problem = std::move(problem);

    GateResult gate = gate_.update(obs);
    Advance::Result adv = advance_.update(rec.frame, obs, gate, delivered, settings_);
    rec.gate = std::move(adv.gate);
    rec.pause = adv.pause;
    rec.obs = std::move(obs);
    if (settings_.stamp) rec.stamp = stamp_text(rec);

    last_ = rec;
    recorder_.frame(std::move(rec), local_time);
    return FrameOutput{&last_, adv.intent};
}

} // namespace bootleg
