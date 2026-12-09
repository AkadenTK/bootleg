#include "core/gate.h"

#include <algorithm>
#include <set>
#include <vector>

#include "core/json.h"

namespace bootleg {

void Gate::reset() {
    tick_ = 0;
    items_.clear();
}

GateResult Gate::update(const Observation& obs) {
    tick_ += obs.step;
    const bool in_event = obs.event.has_value();
    // Actors are followed only while an event runs, so something still running when an event ends never reports its
    // end or its loops. Forget it, or it would hold every prompt of the next event.
    if (!in_event) items_.clear();

    // Ends apply before this frame's starts (a routine replaced by another is gone before it starts; a step that
    // ends as a clip of the same name restarts, like an idle after a step that played it, ends the step), except an
    // end of something that also started this frame when there is no older one for it to end (none followed, and the
    // end isn't a replacement of one the gate never saw start): it started and finished within one update, so that
    // end applies after the start.
    std::vector<bool> after(obs.ends.size(), false);
    std::set<Key> ended_before;
    for (size_t i = 0; i < obs.ends.size(); ++i) {
        const End& e = obs.ends[i];
        const Key key{e.entity, int(e.kind), e.name};
        bool started = false;
        for (const Start& s : obs.starts) started = started || (s.entity == e.entity && s.kind == e.kind && s.name == e.name);
        if (!started) continue;
        const bool older = items_.count(key) || e.why == EndWhy::Replaced;
        if (older && !ended_before.count(key)) ended_before.insert(key);
        else after[i] = true;
    }
    for (size_t i = 0; i < obs.ends.size(); ++i)
        if (!after[i]) items_.erase(Key{obs.ends[i].entity, int(obs.ends[i].kind), obs.ends[i].name});
    for (const Start& s : obs.starts) {
        Item item;
        item.kind = s.kind;
        item.loops = s.loops;
        item.length = s.length;
        item.start_tick = tick_;
        item.in_event = in_event;
        items_[Key{s.entity, int(s.kind), s.name}] = item;
    }
    for (size_t i = 0; i < obs.ends.size(); ++i)
        if (after[i]) items_.erase(Key{obs.ends[i].entity, int(obs.ends[i].kind), obs.ends[i].name});
    for (const Loop& l : obs.loops) {
        auto it = items_.find(Key{l.entity, int(Kind::Clip), l.name});
        if (it == items_.end()) continue;
        Item& item = it->second;
        // Settled at the first loop end at or after max(one cycle, 2 s) from the start. With the DAT's
        // length the cycle ends are exact multiples of it; without one, measure the elapsed game time.
        int64_t elapsed = item.length > 0 ? int64_t(l.count) * item.length : tick_ - item.start_tick;
        int64_t cycle = item.length > 0 ? item.length : elapsed / std::max(l.count, 1);
        if (elapsed >= std::max(cycle, kSettleTicks)) item.settled = true;
    }

    GateResult r;
    for (const auto& [key, item] : items_) {
        const auto& [entity, kind, name] = key;
        bool settled;
        switch (item.kind) {
        case Kind::Routine: settled = false; break;      // settled when it ends
        case Kind::Clip: settled = item.settled; break;  // a clip that doesn't loop settles when it ends
        case Kind::Effect: settled = !item.in_event || tick_ - item.start_tick >= kSettleTicks; break;
        }
        if (!settled) r.held_by.push_back(std::string(to_string(item.kind)) + " " + hex_id(entity) + " " + name);
    }
    for (const Pending& p : obs.pending)
        r.held_by.push_back(std::string("pending ") + to_string(p.kind) + " " + hex_id(p.entity) + " " + p.name);
    if (obs.camera_moving) r.held_by.push_back("camera");
    for (uint32_t id : obs.moving) r.held_by.push_back("moving " + hex_id(id));
    if (obs.fade != Fade::None) r.held_by.push_back("fade");

    r.state = r.held_by.empty() ? GateState::Open : GateState::Closed;
    return r;
}

void Advance::new_prompt(int64_t frame, const Observation& obs) {
    in_prompt_ = true;
    prompt_state_ = obs.dialog.state;
    prompt_message_ = obs.dialog.message;
    prompt_frame_ = frame;
    open_since_.reset();
    chosen_.reset();
    pressed_at_.reset();
    scheduled_for_.reset();
    waiting_ = false;
}

Advance::Result Advance::update(int64_t frame, const Observation& obs, const GateResult& gate,
                                const std::optional<Press>& delivered, const Settings& settings) {
    Result r;
    // A press is delivered on the frame it was scheduled for, or the host dropped it.
    if (scheduled_for_ && frame >= *scheduled_for_) scheduled_for_.reset();

    const DialogState state = obs.dialog.state;
    if (state != DialogState::Prompt && state != DialogState::Choice) {
        // The update that takes a press may already have closed the prompt. The press row still carries the
        // gate, so a forced press shows what never settled.
        if (delivered && in_prompt_) r.gate = gate;
        in_prompt_ = false;
        waiting_ = false;
        return r;
    }
    const bool message_changed =
        prompt_message_ >= 0 && obs.dialog.message >= 0 && obs.dialog.message != prompt_message_;
    if (!in_prompt_ || state != prompt_state_ || message_changed) new_prompt(frame, obs);
    if (delivered) pressed_at_ = frame;

    // Anything that starts before the press closes the gate again; when it reopens, the hold starts over.
    r.gate = gate;
    if (gate.state == GateState::Open) {
        if (!open_since_) open_since_ = frame;
    } else {
        open_since_.reset();
    }

    const bool is_choice = state == DialogState::Choice;
    // Takes the next answer for this choice, or reports that none is left.
    auto take_answer = [&]() -> bool {
        if (!is_choice || chosen_) return true;
        if (answers_.empty()) return false;
        chosen_ = answers_.front();
        answers_.pop_front();
        return true;
    };
    auto press = [&](bool forced) {
        Press p;
        p.kind = is_choice ? PressKind::Choice : PressKind::Advance;
        p.value = is_choice ? *chosen_ : 0;
        p.forced = forced;
        return p;
    };

    // After a press, give the dialog time to move on before pressing again.
    const bool recently_pressed = pressed_at_ && frame + 1 - *pressed_at_ < kRetryFrames;
    std::optional<Press> next;
    waiting_ = false;

    const bool open = r.gate->state == GateState::Open;
    if (settings.mode == Mode::Hold) {
        if (!take_answer()) waiting_ = true;
        else if (frame + 1 >= prompt_frame_ + std::max(settings.mode_hold, 1)) next = press(false);
    } else if (settings.mode == Mode::Gated) {
        if (open) {
            if (!take_answer()) waiting_ = true;
            else if (frame + 1 >= *open_since_ + settings.hold) next = press(false);
        } else if (frame + 1 >= prompt_frame_ + kTimeoutFrames) {
            if (!take_answer()) waiting_ = true;
            else next = press(true);
        }
    }

    if (waiting_) {
        r.pause = true;
        if (r.gate->state == GateState::Open || settings.mode != Mode::Gated) r.gate->state = GateState::Waiting;
    }
    if (chosen_ && !pressed_at_) r.intent.prepare_choice = chosen_;
    if (next && !recently_pressed && !scheduled_for_) {
        r.intent.press_next = next;
        scheduled_for_ = frame + 1;
    }
    return r;
}

} // namespace bootleg
