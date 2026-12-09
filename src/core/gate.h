// The advance gate (spec, "The advance gate") and the press logic that follows it.
#pragma once
#include <cstdint>
#include <deque>
#include <map>
#include <optional>
#include <string>
#include <tuple>

#include "core/frame.h"
#include "core/settings.h"

namespace bootleg {

// Tracks the routines, clips and effects running on event actors and says, each frame, whether all of it has
// settled.
// Time is counted in 60 Hz game ticks (the sum of each update's step), so a late frame counts as the
// game time it covered.
class Gate {
public:
    static constexpr int64_t kSettleTicks = 120; // 2 s at 60 Hz

    // Feeds one update. Call for every frame while armed, so motions started before a prompt are known.
    GateResult update(const Observation& obs);

    void reset();

private:
    struct Item {
        Kind kind = Kind::Clip;
        bool loops = false;
        int length = -1;
        int64_t start_tick = 0;
        bool in_event = false; // started while an event ran
        bool settled = false;
    };
    using Key = std::tuple<uint32_t, int, std::string>;

    int64_t tick_ = 0;
    std::map<Key, Item> items_;
};

// What the press logic asks the host to do before the next update.
struct PressIntent {
    // Move the choice cursor to this row (from 1) now; cursor moves are not presses.
    std::optional<int> prepare_choice;
    // Deliver this press in the next update's input.
    std::optional<Press> press_next;
};

// Decides presses from the gate, the mode and the choice answers. One instance per arming.
class Advance {
public:
    static constexpr int64_t kTimeoutFrames = 900; // 30 s at 30 fps
    static constexpr int64_t kRetryFrames = 60;    // re-press when a press didn't move the dialog

    struct Result {
        std::optional<GateResult> gate; // set while the dialog is in prompt or choice
        bool pause = false;
        PressIntent intent;
    };

    // `delivered` is the press the host put into this frame's update, if any.
    Result update(int64_t frame, const Observation& obs, const GateResult& gate, const std::optional<Press>& delivered,
                  const Settings& settings);

    void set_answers(const std::vector<int>& answers) { answers_.assign(answers.begin(), answers.end()); }
    // `choose N`: answers a waiting choice at once, otherwise becomes the next answer.
    void choose(int value) { answers_.push_front(value); }
    const std::deque<int>& answers() const { return answers_; }
    bool waiting() const { return waiting_; }

private:
    void new_prompt(int64_t frame, const Observation& obs);

    std::deque<int> answers_;
    bool in_prompt_ = false;
    DialogState prompt_state_ = DialogState::None;
    int64_t prompt_message_ = -1;
    int64_t prompt_frame_ = 0;
    std::optional<int64_t> open_since_;
    std::optional<int> chosen_;          // the answer taken for this choice prompt
    std::optional<int64_t> pressed_at_;  // frame of the last delivered press in this prompt
    std::optional<int64_t> scheduled_for_; // frame a press is on its way to
    bool waiting_ = false;
};

} // namespace bootleg
