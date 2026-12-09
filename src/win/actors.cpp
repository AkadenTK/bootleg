#include "win/actors.h"

#include <cmath>
#include <cstring>

#include "win/client.h"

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
            a.name = name;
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
    // Routines running on the actor: the scheduler tasks in its task list (client.h, `actor`). A task carries no
    // name of its own; it takes the routine name the entity holds when the task appears.
    std::map<uintptr_t, std::string> now;
    const uintptr_t actor = read<uintptr_t>(entity + client::entity::kActor);
    uintptr_t node = actor ? read<uintptr_t>(actor + client::actor::kTasks) : 0;
    for (int n = 0; node && n < 32; ++n, node = read<uintptr_t>(node + client::actor::kTaskNext)) {
        const uintptr_t task = node - client::actor::kTaskNode;
        const uintptr_t vt = read<uintptr_t>(task);
        auto [it, inserted] = scheduler_vtables_.try_emplace(vt, false);
        if (inserted) it->second = client::is_kind_of(task, client::actor::kSchedulerClass);
        if (!it->second) continue;
        auto known = a.actions.find(task);
        if (known != a.actions.end()) {
            now.emplace(task, known->second);
        } else {
            uint8_t code[4];
            client::read_bytes(entity + client::entity::kLastAction, code, 4);
            now.emplace(task, fourcc(code));
        }
    }
    if (!first) {
        for (const auto& [task, r] : a.actions)
            if (!now.count(task)) obs.ends.push_back({id, Kind::Routine, r, EndWhy::Finished});
        for (const auto& [task, r] : now) {
            if (a.actions.count(task)) continue;
            Start s;
            s.entity = id;
            s.entity_name = a.name;
            s.kind = Kind::Routine;
            s.name = r;
            obs.starts.push_back(s);
            a.latest_routine = r;
        }
    }
    if (now.empty()) a.latest_routine.clear();
    a.actions = std::move(now);
}

} // namespace bootleg::win
