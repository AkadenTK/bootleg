// Follows the event actors frame by frame: the motion each one plays, the actions (schedulers) running on it,
// and whether it moves. Turns what changed since the last frame into the timeline's starts, ends, loops and
// moving lists.
#pragma once
#include <cstdint>
#include <map>
#include <set>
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
    struct Motion {
        std::string routine;
        float time = 0;
        bool loops = false;
        bool finished = false;
        int cycles = 0;
    };
    struct Actor {
        std::string name;
        Motion motion;
        std::map<uintptr_t, std::string> actions; // scheduler task -> its action name
        float x = 0, y = 0, z = 0, yaw = 0;
        uint32_t seen = 0;
    };

    void update_motion(uint32_t id, Actor& a, uintptr_t entity, bool first, Observation& obs);
    void update_actions(uint32_t id, Actor& a, uintptr_t entity, bool first, Observation& obs);

    std::map<uint32_t, Actor> actors_;
    uint32_t frame_ = 0;
    std::map<uintptr_t, bool> scheduler_vtables_;
};

} // namespace bootleg::win
