// What one game update showed, as the host reads it from the client, and what the core makes of it.
#pragma once
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace bootleg {

enum class Kind { Routine, Clip, Effect }; // Effect: in the spec, but no host reports one (README, "Limits")
enum class EndWhy { Finished, Replaced, Stopped };
enum class EventEndWhy { Finished, Server, Player };
enum class DialogState { None, Showing, Prompt, Choice };
enum class Fade { None, Out, In };

const char* to_string(Kind k);
const char* to_string(EndWhy w);
const char* to_string(EventEndWhy w);
const char* to_string(DialogState s);

// A routine, clip or effect that started on an event actor (spec, "Terms").
struct Start {
    uint32_t entity = 0;
    std::string entity_name; // as the stamp shows it
    Kind kind = Kind::Clip;
    std::string name;    // four characters, exactly as spelled
    std::string routine; // for a clip: the routine that played it, empty when none did
    bool loops = false;  // clips only
    int length = -1;     // 60 Hz frames, -1 when the DAT gives none
    int blend_in = -1;   // clips: 60 Hz frames, -1 when the DAT gives none
    bool seen_late = false; // clips: reported once its blend-in was over, `blend_in` after it began
};

struct End {
    uint32_t entity = 0;
    Kind kind = Kind::Clip;
    std::string name;
    EndWhy why = EndWhy::Finished;
    // Ends the one that started in this same update (it started and ended within one update), not one running
    // before it. Not written to the timeline.
    bool same_update = false;
};

struct Loop {
    uint32_t entity = 0;
    std::string name;
    int count = 0; // cycles completed since the clip started
};

// A routine or effect the event asked for that hasn't started yet. Holds the gate.
struct Pending {
    uint32_t entity = 0;
    Kind kind = Kind::Routine;
    std::string name;
};

struct Packet {
    bool incoming = true;
    uint16_t id = 0;
};

struct EventInfo {
    uint32_t id = 0;
    uint32_t actor = 0; // server id of the entity that owns the event
    int64_t clock = 0;  // 60 Hz frames since tick 0, as the client's script counted them
};

struct Dialog {
    DialogState state = DialogState::None;
    int64_t message = -1; // -1 when unknown
    std::vector<std::string> options;
};

// One update, as observed by the host. Lists hold only what happened during this update.
struct Observation {
    uint32_t zone = 0;
    int step = 2; // 60 Hz frames this update advanced the game by
    std::optional<EventInfo> event; // while an event runs
    std::optional<uint32_t> event_begin; // event id, on the frame of tick 0
    std::optional<std::pair<uint32_t, EventEndWhy>> event_end;
    std::vector<Packet> packets;
    std::vector<Start> starts;
    std::vector<End> ends;
    std::vector<Loop> loops;
    std::vector<Pending> pending; // everything pending right now, not only what became pending
    bool camera_moving = false;
    std::vector<uint32_t> moving;
    Fade fade = Fade::None;
    Dialog dialog;
};

enum class GateState { Closed, Open, Waiting };
const char* to_string(GateState s);

struct GateResult {
    GateState state = GateState::Closed;
    std::vector<std::string> held_by;
};

enum class PressKind { Advance, Choice };

struct Press {
    PressKind kind = PressKind::Advance;
    int value = 0; // choice row, from 1, for PressKind::Choice
    bool forced = false;
};

// One timeline row: the observation plus what the core decided for that frame.
struct FrameRecord {
    int64_t frame = 0;
    int64_t present_us = 0; // since arming; rows are rebased to the run's first frame when written
    Observation obs;
    std::optional<GateResult> gate; // while the dialog is in prompt or choice
    std::optional<Press> press;
    bool pause = false; // waiting for an outside answer to a choice
    std::string stamp;  // empty when the stamp is off
    std::string problem; // why this frame is known to be wrong, if it is
};

} // namespace bootleg
