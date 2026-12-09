#include "win/actors.h"

#include <cmath>
#include <cstring>

#include "win/client.h"
#include "win/util.h"

namespace bootleg::win {

using client::read;

namespace {

std::string fourcc(const uint8_t* p) {
    std::string s(reinterpret_cast<const char*>(p), 4);
    for (char& c : s)
        if (static_cast<unsigned char>(c) < 0x20 || static_cast<unsigned char>(c) > 0x7E) c = '?';
    return s;
}

constexpr float kMoveEpsilon = 0.0005f;
// A turn eases the drawn heading toward the new one; the actor is turning while the two differ by more than this
// (2 degrees: a quarter turn takes about 13 frames to get there at 30 fps).
constexpr float kTurnEpsilon = 0.035f;
// ... and while it still eases: at 2 degrees off it moves about half a degree a frame.
constexpr float kTurnStepEpsilon = 0.0005f;

// The difference between two headings in radians, wrapped to [-pi, pi].
float heading_gap(float a, float b) {
    constexpr float kPi = 3.14159265f;
    float d = std::fmod(a - b, 2 * kPi);
    if (d > kPi) d -= 2 * kPi;
    if (d < -kPi) d += 2 * kPi;
    return d;
}

// A clip's length in 60 Hz frames (client.h, `motion`): for a looping clip one cycle, its frame count over the
// frames it advances per 60 Hz frame; for a clip that plays once, the time from the frame it started to its end (it
// starts a little way in). -1 when it can't be read.
int clip_length(uintptr_t queue, const uint8_t* raw, bool loops, float now) {
    const uintptr_t header = read<uintptr_t>(read<uintptr_t>(queue + client::motion::kResource));
    if (!header) return -1;
    float frames = float(read<int16_t>(header + client::motion::kFrameCount));
    float end_frame, speed;
    std::memcpy(&end_frame, raw + client::motion::kEndFrame, 4);
    std::memcpy(&speed, raw + client::motion::kSpeed, 4);
    if (end_frame > 0) frames = end_frame;
    const float per_tick = read<float>(header + client::motion::kRate) * client::motion::kRateScale * speed;
    if (!(per_tick > 0) || !(frames > 0)) return -1;
    return int(std::lround((loops ? frames : frames - now) / per_tick));
}

} // namespace

void ActorTracker::update(const std::vector<uintptr_t>& entities, Observation& obs) {
    ++frame_;
    tick_ += obs.step;
    for (uintptr_t e : entities) {
        const uint32_t id = read<uint32_t>(e + client::entity::kServerId);
        auto [it, inserted] = actors_.try_emplace(id);
        Actor& a = it->second;
        if (inserted) {
            char name[29] = {};
            client::read_bytes(e + client::entity::kName, name, 28);
            a.name = game_text(name);
        }
        update_routines(id, a, e, inserted, obs);
        update_clip(id, a, e, inserted, obs);

        // Where the actor is: an event moves and turns the actor, not the entity's server position. A turn sets the
        // heading at once and then eases the drawn heading toward it, so the actor turns until the two meet.
        float pos[7] = {};
        const uintptr_t actor = read<uintptr_t>(e + client::entity::kActor);
        if (actor) client::read_bytes(actor + client::actor::kPosition, pos, sizeof pos);
        bool moved = false;
        for (int k : {0, 1, 2, 4, 5, 6}) moved = moved || std::fabs(pos[k] - a.pose[k]) > kMoveEpsilon;
        // An actor the client stops drawing (out of view) stops easing: only a heading that is still easing counts.
        if (actor && is_skeleton(actor)) {
            const float drawn = read<float>(actor + client::actor::kDrawnHeading);
            const bool easing = std::fabs(heading_gap(drawn, a.drawn_heading)) > kTurnStepEpsilon;
            if (std::isfinite(drawn) && std::isfinite(pos[5]) && easing && std::fabs(heading_gap(drawn, pos[5])) > kTurnEpsilon)
                moved = true;
            a.drawn_heading = drawn;
        }
        if (!inserted && moved) obs.moving.push_back(id);
        std::memcpy(a.pose, pos, sizeof pos);
        a.seen = frame_;
    }
    // Actors that are no longer event actors stop being followed.
    for (auto it = actors_.begin(); it != actors_.end();) {
        if (it->second.seen != frame_) it = actors_.erase(it);
        else ++it;
    }
}

bool ActorTracker::is_skeleton(uintptr_t actor) {
    const uintptr_t vt = read<uintptr_t>(actor);
    auto [it, inserted] = skeleton_vtables_.try_emplace(vt, false);
    if (inserted) it->second = client::is_kind_of(actor, client::actor::kSkeletonClass);
    return it->second;
}

void ActorTracker::start_clip(uint32_t id, Actor& a, Clip c, const std::string& routine, int length, Observation& obs) {
    const Clip& was = a.clip;
    if (!was.name.empty() && !was.finished) {
        // A step that played its whole length finished, even when the next one takes over on the same frame.
        const bool done = was.end_tick >= 0 && tick_ >= was.end_tick;
        obs.ends.push_back({id, Kind::Clip, was.name, done ? EndWhy::Finished : EndWhy::Replaced});
    }
    Start s;
    s.entity = id;
    s.entity_name = a.name;
    s.kind = Kind::Clip;
    s.name = c.name;
    s.routine = routine;
    s.loops = c.loops;
    s.length = length;
    s.blend_in = c.blend_in;
    s.seen_late = c.seen_late;
    obs.starts.push_back(s);
    c.started = tick_;
    c.routine = routine;
    // A clip reported before it reaches the slot replaces the entry the slot holds now; it has reached the slot
    // once the slot holds another entry under its name, or that entry starts over (an idle restarting after a step
    // that played the same clip has the same name as the entry it replaces). Until then `time` is the old entry's.
    if (!c.seen) {
        c.entry = was.entry;
        c.time = was.time;
    }
    a.clip = c;
}

void ActorTracker::update_clip(uint32_t id, Actor& a, uintptr_t entity, bool first, Observation& obs) {
    // The clip: the motion playing on the first skeleton part (client.h, `model`). A clip reported from its
    // routine's schedule reaches this slot only once its blend-in is over; until then the slot still shows the clip
    // before it.
    const uintptr_t actor = read<uintptr_t>(entity + client::entity::kActor);
    const uintptr_t model = actor ? read<uintptr_t>(actor + client::actor::kModel) : 0;
    const uintptr_t queue = model ? read<uintptr_t>(model + client::model::kMainSlots + client::model::kSlotQueue) : 0;
    uint8_t raw[0x40] = {};
    if (!queue || !client::read_bytes(queue, raw, sizeof raw)) return;

    Clip now;
    now.entry = queue;
    now.name = fourcc(raw + client::motion::kName);
    std::memcpy(&now.time, raw + client::motion::kTime, 4);
    uint32_t mode;
    std::memcpy(&mode, raw + client::motion::kMode, 4);
    now.loops = mode == client::motion::kLooping;
    now.finished = mode == client::motion::kFinished;

    Clip& was = a.clip;
    if (first) {
        was = now; // already playing when it became an event actor: its start is unknown
        if (now.loops) {
            a.idle = now.name;
            a.idle_length = clip_length(queue, raw, true, now.time);
        }
        return;
    }
    if (!was.seen) {
        // Still blending in, unless it has been far too long: then the slot is right after all.
        const bool overdue = tick_ - was.started > std::max(was.blend_in, 10) + 20;
        // A new entry, or the same entry starting over (the client may reuse the replaced entry's memory).
        const bool arrived = queue != was.entry || now.time + 1e-4f < was.time;
        if (now.name == was.name && (arrived || overdue)) {
            was.seen = true; // its blend-in is over
            was.entry = queue;
            was.time = now.time;
            was.finished = now.finished;
            // The idle's cycle, when it wasn't known: a routine's steps give only how long they play it.
            if (now.loops && was.name == a.idle && a.idle_length < 0) a.idle_length = clip_length(queue, raw, true, now.time);
            if (was.finished) obs.ends.push_back({id, Kind::Clip, was.name, EndWhy::Finished});
            return;
        }
        if (!overdue) return;
    }
    if (now.name != was.name) {
        // A clip no schedule reported (or one that never came): reported now, after its blend-in.
        Clip c = now;
        float rate;
        std::memcpy(&rate, raw + client::motion::kBlendRate, 4);
        if (rate > 0 && rate <= 1) c.blend_in = int(std::lround(1 / rate));
        c.seen_late = true; // its blend-in is over by now: it began `blend_in` earlier
        const int length = clip_length(queue, raw, now.loops, now.time);
        start_clip(id, a, c, a.latest_routine, length, obs);
        // The actor's idle: the clip it loops with no routine, as first seen. Later ones (a different idle after a
        // talk) don't replace it.
        if (now.loops && a.latest_routine.empty() && a.idle.empty()) {
            a.idle = now.name;
            a.idle_length = length;
        }
        if (now.finished) obs.ends.push_back({id, Kind::Clip, now.name, EndWhy::Finished});
        return;
    }
    if (now.finished && !was.finished) {
        obs.ends.push_back({id, Kind::Clip, now.name, EndWhy::Finished});
        was.finished = true;
        // A routine's clip that played to its end with no step of a routine left to come: the actor blends back
        // into its idle from this frame, as after a gesture's last step.
        bool step_pending = false;
        for (const auto& [task, t] : a.tasks) step_pending = step_pending || t.next_step < t.steps.size();
        if (!was.routine.empty() && !step_pending && !a.idle.empty() && a.idle != now.name) {
            Clip c;
            c.name = a.idle;
            c.loops = true;
            c.seen = false;
            start_clip(id, a, c, "", a.idle_length, obs);
        }
        return;
    } else if (now.loops && !now.finished && now.time + 1e-4f < was.time) {
        // The frame position wrapped: a cycle completed.
        ++was.cycles;
        obs.loops.push_back({id, now.name, was.cycles});
    }
    was.entry = queue;
    was.time = now.time;
    was.finished = now.finished;
    was.loops = now.loops;
}

void ActorTracker::read_schedule(uintptr_t schedule, Task& t) {
    // The schedule's records (client.h, `schedule`): its motion steps, played one after another, and the blend into
    // the idle after the last one.
    const uintptr_t first = read<uintptr_t>(schedule + client::schedule::kFirstRecord);
    const uintptr_t end = read<uintptr_t>(schedule + client::schedule::kEndRecord);
    if (!first || end < first || end - first > 0x4000) return;
    std::vector<uint8_t> data(end - first + 4); // the last record is one word
    if (!client::read_bytes(first, data.data(), data.size())) return;
    int at = 0;
    for (size_t off = 0; off + 4 <= data.size();) {
        const uint8_t type = data[off], words = data[off + 1];
        if (words == 0) {
            off += 4; // padding
            continue;
        }
        const size_t size = size_t(words) * 4;
        if (off + size > data.size()) break;
        const uint8_t* r = data.data() + off;
        if (type == client::schedule::kStepRecord && size >= 0x20) {
            Step st;
            uint16_t duration, blend_out, once;
            uint32_t blend_in;
            std::memcpy(&duration, r + client::schedule::kStepDuration, 2);
            std::memcpy(&blend_in, r + client::schedule::kStepBlendIn, 4);
            std::memcpy(&blend_out, r + client::schedule::kStepBlendOut, 2);
            std::memcpy(&once, r + client::schedule::kStepOnce, 2);
            st.clip = fourcc(r + client::schedule::kStepMotion);
            for (char& c : st.clip)
                if (c == '?') c = '0'; // the first skeleton part
            st.start = at;
            st.duration = duration;
            st.blend_in = blend_in < 1000 ? int(blend_in) : -1;
            st.blend_out = blend_out;
            st.once = once != 0;
            at += duration;
            t.steps.push_back(st);
        } else if (type == client::schedule::kIdleBlendRecord && size >= 0x0C) {
            float blend;
            std::memcpy(&blend, r + 8, 4);
            if (blend > 0 && blend < 1000) t.idle_blend = int(std::lround(blend));
        }
        off += size;
    }
}

void ActorTracker::update_routines(uint32_t id, Actor& a, uintptr_t entity, bool first, Observation& obs) {
    // Routines running on the actor: the scheduler tasks in its task list, each running a schedule that carries its
    // name and whole length (client.h, `actor` and `schedule`). Every one is a routine, the ones the script starts by
    // name included (scene schedules, fades): the spec's routine is the named sequence the script asks for.
    std::map<uintptr_t, Task> now;
    const uintptr_t actor = read<uintptr_t>(entity + client::entity::kActor);
    uintptr_t node = actor ? read<uintptr_t>(actor + client::actor::kTasks) : 0;
    for (int n = 0; node && n < 32; ++n, node = read<uintptr_t>(node + client::actor::kTaskNext)) {
        const uintptr_t task = node - client::actor::kTaskNode;
        const uintptr_t vt = read<uintptr_t>(task);
        auto [it, inserted] = scheduler_vtables_.try_emplace(vt, false);
        if (inserted) it->second = client::is_kind_of(task, client::actor::kSchedulerClass);
        if (!it->second) continue;
        auto known = a.tasks.find(task);
        if (known != a.tasks.end()) {
            now.emplace(task, known->second);
            continue;
        }
        Task t;
        t.name = "????";
        const float speed = read<float>(task + client::actor::kTaskSpeed);
        if (speed > 0 && speed < 100) t.speed = speed;
        t.start_tick = double(tick_); // steps count from the frame the routine is reported on
        if (const uintptr_t schedule = read<uintptr_t>(read<uintptr_t>(task + client::actor::kTaskSchedule))) {
            uint8_t name[4] = {};
            client::read_bytes(schedule + client::schedule::kName, name, 4);
            t.name = fourcc(name);
            const uint32_t frames = read<uint32_t>(schedule + client::schedule::kLength);
            if (frames > 0 && frames < 1000000) t.length = int(std::lround(frames / t.speed));
            read_schedule(schedule, t);
        }
        // A routine already running when the actor became an event actor: where it is is unknown, so none of its
        // steps are reported.
        if (first) {
            t.next_step = t.steps.size();
            t.idle_started = true;
        }
        now.emplace(task, t);
    }
    std::vector<Task> ended;
    if (!first) {
        for (const auto& [task, t] : a.tasks)
            if (!now.count(task)) {
                obs.ends.push_back({id, Kind::Routine, t.name, EndWhy::Finished});
                ended.push_back(t);
            }
        for (const auto& [task, t] : now) {
            if (a.tasks.count(task)) continue;
            Start s;
            s.entity = id;
            s.entity_name = a.name;
            s.kind = Kind::Routine;
            s.name = t.name;
            if (t.length >= 0) s.length = t.length;
            obs.starts.push_back(s);
            // Clips no schedule announces are put down to the last routine that moves the body: scene sequences
            // and fades running on the actor play no motion.
            if (!t.steps.empty()) a.latest_routine = t.name;
        }
    }

    // A routine's clips start when their steps start: the frame the blend into them begins.
    bool clip_started = false;
    for (auto& [task, t] : now) {
        const double into = (double(tick_) - t.start_tick) * t.speed;
        while (t.next_step < t.steps.size() && t.steps[t.next_step].start <= into + 0.5) {
            const Step& st = t.steps[t.next_step++];
            Clip c;
            c.name = st.clip;
            c.loops = !st.once;
            c.seen = false;
            c.blend_in = st.blend_in >= 0 ? int(std::lround(st.blend_in / t.speed)) : -1;
            const int length = int(std::lround(st.duration / t.speed));
            if (st.once) c.end_tick = int64_t(std::llround(t.start_tick + (st.start + st.duration) / t.speed));
            start_clip(id, a, c, t.name, length, obs);
            clip_started = true;
        }
    }
    // When a gesture's last step has played its whole length, the actor blends back into its idle: from that frame.
    auto back_to_idle = [&](Task& t) {
        if (clip_started || t.idle_started || t.steps.empty() || t.next_step < t.steps.size()) return;
        const Step& last = t.steps.back();
        if (!last.once || a.clip.name != last.clip || a.idle.empty() || a.clip.end_tick < 0 || tick_ < a.clip.end_tick) return;
        t.idle_started = true;
        Clip c;
        c.name = a.idle;
        c.loops = true;
        c.seen = false;
        c.blend_in = last.blend_out > 0 ? last.blend_out : t.idle_blend;
        start_clip(id, a, c, "", a.idle_length, obs);
        clip_started = true;
    };
    for (auto& [task, t] : now) back_to_idle(t);
    for (Task& t : ended) back_to_idle(t);

    bool moves_body = false;
    for (const auto& [task, t] : now) {
        moves_body = moves_body || !t.steps.empty();
        // A screen fade is a routine the script starts; its name says which way (docs/INTERNALS.md, "Fades").
        if (t.name.compare(0, 3, "fdo") == 0) obs.fade = Fade::Out;
        if (t.name.compare(0, 3, "fdi") == 0 && obs.fade == Fade::None) obs.fade = Fade::In;
    }
    if (!moves_body) a.latest_routine.clear();
    a.tasks = std::move(now);
}

} // namespace bootleg::win
