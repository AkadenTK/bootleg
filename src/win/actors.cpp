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

        // Where the actor is drawn: an event moves and turns the actor, not the entity's server position.
        float pos[7] = {};
        const uintptr_t actor = read<uintptr_t>(e + client::entity::kActor);
        if (actor) client::read_bytes(actor + client::actor::kPosition, pos, sizeof pos);
        bool moved = false;
        for (int k : {0, 1, 2, 4, 5, 6}) moved = moved || std::fabs(pos[k] - a.pose[k]) > kMoveEpsilon;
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

void ActorTracker::update_clip(uint32_t id, Actor& a, uintptr_t entity, bool first, Observation& obs) {
    // The clip: the motion playing on the first skeleton part (client.h, `model`).
    const uintptr_t actor = read<uintptr_t>(entity + client::entity::kActor);
    const uintptr_t model = actor ? read<uintptr_t>(actor + client::actor::kModel) : 0;
    const uintptr_t queue = model ? read<uintptr_t>(model + client::model::kMainSlots + client::model::kSlotQueue) : 0;
    uint8_t raw[0x40] = {};
    if (!queue || !client::read_bytes(queue, raw, sizeof raw)) return;

    Clip now;
    now.name = fourcc(raw + client::motion::kName);
    std::memcpy(&now.time, raw + client::motion::kTime, 4);
    uint32_t mode;
    std::memcpy(&mode, raw + client::motion::kMode, 4);
    now.loops = mode == client::motion::kLooping;
    now.finished = mode == client::motion::kFinished;

    Clip& was = a.clip;
    if (first) {
        was = now; // already playing when it became an event actor: its start is unknown
        return;
    }
    if (now.name != was.name) {
        if (!was.finished) obs.ends.push_back({id, Kind::Clip, was.name, EndWhy::Replaced});
        Start s;
        s.entity = id;
        s.entity_name = a.name;
        s.kind = Kind::Clip;
        s.name = now.name;
        s.routine = a.latest_routine; // the routine running on the actor, if any, played it
        s.loops = now.loops;
        s.length = clip_length(queue, raw, now.loops, now.time);
        obs.starts.push_back(s);
        was = now;
        if (now.finished) obs.ends.push_back({id, Kind::Clip, now.name, EndWhy::Finished});
        return;
    }
    if (now.finished && !was.finished) {
        obs.ends.push_back({id, Kind::Clip, now.name, EndWhy::Finished});
    } else if (now.loops && !now.finished && now.time + 1e-4f < was.time) {
        // The frame position wrapped: a cycle completed.
        ++was.cycles;
        obs.loops.push_back({id, now.name, was.cycles});
    }
    was.time = now.time;
    was.finished = now.finished;
    was.loops = now.loops;
}

void ActorTracker::update_routines(uint32_t id, Actor& a, uintptr_t entity, bool first, Observation& obs) {
    // Routines and effects running on the actor: the scheduler tasks in its task list, each running a schedule that
    // carries its name and whole length (client.h, `actor` and `schedule`). A task whose name the script just
    // started as an effect is that effect; any other one is a routine.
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
        Task t{Kind::Routine, "????", -1};
        if (const uintptr_t schedule = read<uintptr_t>(read<uintptr_t>(task + client::actor::kTaskSchedule))) {
            uint8_t name[4] = {};
            client::read_bytes(schedule + client::schedule::kName, name, 4);
            t.name = fourcc(name);
            const uint32_t frames = read<uint32_t>(schedule + client::schedule::kLength);
            const float speed = read<float>(task + client::actor::kTaskSpeed);
            if (frames > 0 && frames < 1000000 && speed > 0) t.length = int(std::lround(frames / speed));
        }
        for (auto e = effect_names_.begin(); e != effect_names_.end(); ++e)
            if (e->name == t.name) {
                t.kind = Kind::Effect;
                effect_names_.erase(e);
                break;
            }
        now.emplace(task, t);
    }
    if (!first) {
        for (const auto& [task, t] : a.tasks)
            if (!now.count(task)) obs.ends.push_back({id, t.kind, t.name, EndWhy::Finished});
        for (const auto& [task, t] : now) {
            if (a.tasks.count(task)) continue;
            Start s;
            s.entity = id;
            s.entity_name = a.name;
            s.kind = t.kind;
            s.name = t.name;
            if (t.length >= 0) s.length = t.length;
            obs.starts.push_back(s);
            if (t.kind == Kind::Routine) a.latest_routine = t.name;
        }
    }
    bool routine_running = false;
    for (const auto& [task, t] : now) {
        routine_running = routine_running || t.kind == Kind::Routine;
        // A screen fade is an effect; its name says which way (docs/INTERNALS.md, "Fades").
        if (t.kind == Kind::Effect && t.name.compare(0, 3, "fdo") == 0) obs.fade = Fade::Out;
        if (t.kind == Kind::Effect && t.name.compare(0, 3, "fdi") == 0 && obs.fade == Fade::None) obs.fade = Fade::In;
    }
    if (!routine_running) a.latest_routine.clear();
    a.tasks = std::move(now);
}

void ActorTracker::effects_started(const std::vector<std::string>& names) {
    for (const std::string& n : names) effect_names_.push_back({n, frame_});
    // A started effect that never showed up as a task on an event actor is dropped after two seconds.
    while (!effect_names_.empty() && frame_ - effect_names_.front().frame > 60) effect_names_.pop_front();
}

} // namespace bootleg::win
