// A simulated host for the gate tests: feeds a Session frame by frame at 30 fps (step 2) and delivers each
// press on the frame after it was asked for, as a real host's input would.
#pragma once
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "core/session.h"

struct NullSink : bootleg::RunSink {
    std::vector<std::string> names, lines;
    std::vector<bootleg::RunSummary> finished;
    void run_started(const std::string& name) override { names.push_back(name); }
    void timeline_line(const std::string& line) override { lines.push_back(line); }
    void run_finished(const bootleg::RunSummary& s) override { finished.push_back(s); }
};

struct Sim {
    NullSink sink;
    bootleg::Session session{sink, "test 0"};
    std::optional<bootleg::Press> pending;
    std::vector<std::pair<int64_t, bootleg::Press>> presses;
    std::vector<int64_t> open_frames;
    std::vector<bootleg::FrameRecord> rows;
    std::vector<std::optional<int>> prepared;

    Sim() { session.arm(1920, 1080); }

    // Runs frames [from, to). `fill` describes frame f's update; it sees the frame number relative to `origin`.
    void run(int64_t from, int64_t to, const std::function<void(int64_t, bootleg::Observation&)>& fill) {
        for (int64_t f = from; f < to; ++f) {
            bootleg::Observation obs;
            obs.zone = 230;
            obs.event = bootleg::EventInfo{615, 0x010E7001, 0};
            fill(f, obs);
            std::optional<bootleg::Press> delivered = pending;
            pending.reset();
            bootleg::FrameOutput out = session.frame(obs, f * 33333, delivered, "20261208_120000");
            rows.push_back(*out.rec);
            if (delivered) presses.emplace_back(f, *delivered);
            if (out.rec->gate && out.rec->gate->state == bootleg::GateState::Open) open_frames.push_back(f);
            prepared.push_back(out.intent.prepare_choice);
            pending = out.intent.press_next;
        }
    }

    int64_t first_open() const { return open_frames.empty() ? -1 : open_frames.front(); }
    int64_t first_press() const { return presses.empty() ? -1 : presses.front().first; }
};
