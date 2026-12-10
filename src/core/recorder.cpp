#include "core/recorder.h"

#include <algorithm>

#include "core/timeline.h"

namespace bootleg {
namespace {

int64_t us(double seconds) { return int64_t(seconds * 1e6 + 0.5); }

} // namespace

void Recorder::arm(const Settings& settings, int width, int height) {
    settings_ = settings;
    width_ = width;
    height_ = height;
    state_ = State::Idle;
    preroll_.clear();
    held_.clear();
    run_.reset();
}

int64_t Recorder::oldest_needed_frame() const {
    if (run_) return run_->first_frame;
    return preroll_.empty() ? INT64_MAX : preroll_.front().frame;
}

void Recorder::frame(FrameRecord rec, const std::string& local_time) {
    // Keep the pre-roll window filled in every state, so a run that ends can be followed by one whose
    // pre-roll overlaps it.
    preroll_.push_back(rec);
    while (!preroll_.empty() && preroll_.front().present_us < rec.present_us - us(settings_.pre)) preroll_.pop_front();

    switch (state_) {
    case State::Idle:
        if (rec.obs.event_begin) start_run(rec, local_time);
        break;
    case State::InEvent: write(rec); break;
    case State::AfterEvent:
        if (rec.obs.event_begin && rec.present_us <= end_us_ + us(settings_.grace)) {
            for (const FrameRecord& h : held_) write(h);
            held_.clear();
            write(rec);
            state_ = State::InEvent;
        } else if (rec.obs.event_begin) {
            held_.clear();
            finish(false);
            start_run(rec, local_time);
        } else if (rec.present_us <= end_us_ + us(settings_.post)) {
            write(rec);
        } else {
            held_.push_back(rec);
        }
        break;
    }

    if (state_ == State::InEvent && rec.obs.event_end && !rec.obs.event) {
        state_ = State::AfterEvent;
        end_us_ = rec.present_us;
    }
    if (state_ == State::AfterEvent && rec.present_us > end_us_ + us(std::max(settings_.post, settings_.grace))) {
        held_.clear();
        finish(false);
    }
}

void Recorder::start_run(const FrameRecord& begin, const std::string& local_time) {
    run_.emplace();
    run_->name = local_time + "_" + std::to_string(*begin.obs.event_begin);
    sink_.run_started(run_->name);
    if (settings_.timeline) sink_.timeline_line(timeline_header(impl_, width_, height_));

    // preroll_ already ends with `begin` and holds exactly the frames within `pre` seconds of it.
    run_->first_frame = preroll_.front().frame;
    run_start_us_ = preroll_.front().present_us;
    run_->start_us = run_start_us_;
    for (const FrameRecord& r : preroll_) write(r);
    state_ = State::InEvent;
}

void Recorder::write(const FrameRecord& rec) {
    RunSummary& run = *run_;
    if (settings_.timeline) sink_.timeline_line(timeline_row(rec, run_start_us_));
    run.present_us.push_back(rec.present_us - run_start_us_);
    run.last_frame = rec.frame;
    if (rec.obs.step > 2) run.late_frames.push_back(rec.frame);
    if (!rec.problem.empty()) run.wrong_frames.emplace_back(rec.frame, rec.problem);

    if (rec.obs.event_begin) {
        EventSpan span;
        span.id = *rec.obs.event_begin;
        span.actor = rec.obs.event ? rec.obs.event->actor : 0;
        span.begin_frame = rec.frame;
        run.events.push_back(span);
        last_event_ = span.id;
    }
    if (rec.obs.event_end) {
        for (auto it = run.events.rbegin(); it != run.events.rend(); ++it) {
            if (it->id == rec.obs.event_end->first && !it->end_frame) {
                it->end_frame = rec.frame;
                it->why = rec.obs.event_end->second;
                break;
            }
        }
    }
}

void Recorder::finish(bool disarmed) {
    run_->disarmed = disarmed;
    for (auto& [frame, why] : late_wrong_)
        if (frame >= run_->first_frame && frame <= run_->last_frame) run_->wrong_frames.emplace_back(frame, why);
    std::erase_if(late_wrong_, [&](const auto& w) { return w.first <= run_->last_frame; });
    std::sort(run_->wrong_frames.begin(), run_->wrong_frames.end());
    sink_.run_finished(*run_);
    run_.reset();
    state_ = State::Idle;
}

void Recorder::disarm() {
    if (run_) finish(true);
    held_.clear();
    preroll_.clear();
}

} // namespace bootleg
