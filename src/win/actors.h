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
    struct Clip {
        std::string name;
        float time = 0;
        bool loops = false;
        bool finished = false;
        int cycles = 0;
    };
    struct Actor {
        std::string name;
        Clip clip;
        std::map<uintptr_t, std::string> actions; // routine task -> its name
        std::string latest_routine;               // the last routine that started and is still running
        float pose[7] = {}; // drawn position and rotation
        uint32_t seen = 0;
    };

    void update_clip(uint32_t id, Actor& a, uintptr_t entity, bool first, Observation& obs);
    void update_routines(uint32_t id, Actor& a, uintptr_t entity, bool first, Observation& obs);

    std::map<uint32_t, Actor> actors_;
    uint32_t frame_ = 0;
    std::map<uintptr_t, bool> scheduler_vtables_;
};

} // namespace bootleg::win
