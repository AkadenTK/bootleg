// Follows the event actors frame by frame: the clip each one plays, the routines running on it, and whether it
// moves. Turns what changed since the last frame into the timeline's starts, ends, loops and moving lists.
#pragma once
#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "core/frame.h"

namespace bootleg::win {

class ActorTracker {
public:
    // `entities` are the client's entity objects of this frame's event actors (empty outside an event).
    void update(const std::vector<uintptr_t>& entities, Observation& obs);
    void clear() { actors_.clear(); }

private:
    // A motion step of a routine's schedule: the clip it plays, from `start` frames into the routine.
    struct Step {
        std::string clip; // part-0 name
        int start = 0;     // 60 Hz frames into the routine
        int duration = 0;  // 60 Hz frames
        int blend_in = -1;
        int blend_out = 0;
        bool once = true;
    };
    struct Task {
        std::string name;
        int length = -1; // 60 Hz frames, -1 if unknown
        std::vector<Step> steps;
        int idle_blend = -1;     // the blend into the idle after the last step, when the schedule gives one
        double start_tick = 0;   // the tick the routine started on, in the tracker's ticks
        double speed = 1;
        size_t next_step = 0;    // the first step not reported yet
        bool schedule_read = false;
        // Plays motions, or might: scene sequences and fades, whose schedules have no motion step, don't.
        bool moves_body() const { return !steps.empty() || !schedule_read; }
        bool idle_started = false;
    };
    struct Clip {
        std::string name;
        uintptr_t entry = 0;     // the slot's motion entry: its own once seen, before that the one it replaces
        float time = 0;
        bool loops = false;
        bool finished = false;
        int cycles = 0;
        bool seen = true;        // false while a clip reported from its routine's schedule is still blending in
        int64_t started = 0;     // tick it was reported
        uint32_t started_update = 0; // update it was reported in
        int64_t end_tick = -1;   // for a step that plays once: the tick its duration is reached
        int blend_in = -1;
        std::string routine;     // the routine that played it, if any
        bool seen_late = false;  // first seen once its blend-in was over
    };
    struct Actor {
        std::string name;
        Clip clip;
        std::map<uintptr_t, Task> tasks; // running routines
        std::string latest_routine;      // the last routine that started and is still running
        std::string idle;                // the clip it loops with no routine, as first seen
        int idle_length = -1;            // its cycle, read from the slot (never a routine step's duration)
        float pose[7] = {};       // position and rotation
        float drawn_heading = 0;  // the heading drawn, easing toward rotation y during a turn
        uint32_t seen = 0;
    };

    void update_clip(uint32_t id, Actor& a, uintptr_t entity, bool first, Observation& obs);
    void update_routines(uint32_t id, Actor& a, uintptr_t entity, bool first, Observation& obs);
    // Reads the schedule's steps into `t`; false when its records can't be read.
    bool read_schedule(uintptr_t schedule, Task& t);
    bool is_skeleton(uintptr_t actor);
    // Reports `c` as the actor's clip from this frame on, ending the one before it.
    void start_clip(uint32_t id, Actor& a, Clip c, const std::string& routine, int length, Observation& obs);

    std::map<uint32_t, Actor> actors_;
    uint32_t frame_ = 0;
    int64_t tick_ = 0; // 60 Hz frames, the sum of each update's step
    std::map<uintptr_t, bool> scheduler_vtables_;
    std::map<uintptr_t, bool> skeleton_vtables_;
};

} // namespace bootleg::win
