// Where things are inside the running game client (FFXiMain.dll): found at load time by byte signatures, so a
// client update that moves them is detected instead of misread. docs/INTERNALS.md explains each one.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace bootleg::win::client {

// Offsets inside the client's objects.
namespace entity {
constexpr uint32_t kServerId = 0x78;
constexpr uint32_t kName = 0x7C; // 28 bytes
constexpr uint32_t kActor = 0xA0;
constexpr uint32_t kEvent = 0xD4; // the entity's event VM block, or 0
constexpr uint32_t kLastAction = 0x1EC; // 4cc of the action (scheduler) last started on it
constexpr uint32_t kSpawnFlags = 0x1D0;
constexpr uint32_t kLocalPlayer = 0x0D; // spawn flags of the local player
} // namespace entity

namespace actor {
constexpr uint32_t kModel = 0x6B8;   // the skeleton actor's model
constexpr uint32_t kPosition = 0x34; // floats: x, y, z, w, then rotation x, y, z (scripted moves change it); a turn
                                     // sets the heading (rotation y) to where it ends at once
constexpr uint32_t kDrawnHeading = 0x620; // skeleton actor: float, the heading drawn, easing toward rotation y
constexpr const char* kSkeletonClass = "CXiSkeletonActor";
constexpr uint32_t kTasks = 0x68;    // list of tasks running on the actor
constexpr uint32_t kTaskNext = 0x2C; // next node in that list
constexpr uint32_t kTaskNode = 0x34; // where the list node sits inside its task object
constexpr const char* kSchedulerClass = "CMoSchedularTask";
constexpr uint32_t kTaskSchedule = 0x80; // scheduler task: -> pointer to the schedule it runs
constexpr uint32_t kTaskSpeed = 0x9C;    // scheduler task: float, schedule frames per 60 Hz frame (1 unless scaled)
} // namespace actor

namespace schedule {
// A schedule resource from the game data: what a routine plays, start to end.
constexpr uint32_t kName = 0x20;   // 4 characters
constexpr uint32_t kLength = 0x7C; // uint32, its whole length in 60 Hz frames
constexpr uint32_t kFirstRecord = 0x70; // -> its first record
constexpr uint32_t kEndRecord = 0x78;   // -> its last record
// Records: a type byte, then the record's length in 4-byte words; zero words pad between records.
constexpr uint8_t kStepRecord = 0x05;   // a motion step, played after the step before it
constexpr uint32_t kStepDuration = 0x04; // u16, 60 Hz frames
constexpr uint32_t kStepMotion = 0x08;   // 4 characters, '?' standing for the skeleton part
constexpr uint32_t kStepBlendIn = 0x18;  // u32, 60 Hz frames
constexpr uint32_t kStepBlendOut = 0x1C; // u16, 60 Hz frames, 0 for none
constexpr uint32_t kStepOnce = 0x1E;     // u16, 1 plays once, 0 loops
constexpr uint8_t kIdleBlendRecord = 0x28; // float at +0x08: blend into the idle after the last step
} // namespace schedule

namespace model {
// Motion slots: one per skeleton part, 0x14 apart; each holds its current motion queue entry at +8.
constexpr uint32_t kMainSlots = 0x20;
constexpr uint32_t kSubSlots = 0x300;
constexpr uint32_t kSlotStride = 0x14;
constexpr uint32_t kSlotQueue = 0x08;
} // namespace model

namespace motion {
constexpr uint32_t kBlendRate = 0x18; // float: the share of its blend-in done per 60 Hz frame
constexpr uint32_t kLayer = 0x08; // the next motion layered on the same part (blinks, mouth)
constexpr uint32_t kName = 0x30;  // 4 characters
constexpr uint32_t kTime = 0x24;  // float frame position
constexpr uint32_t kSpeed = 0x28; // float
constexpr uint32_t kMode = 0x2C;  // plays left: 0 looping forever, N more times, kFinished once the last one ended
constexpr uint32_t kResource = 0x34; // -> pointer to the motion's header
constexpr uint32_t kEndFrame = 0x38; // float: when above 0, the frame it stops at instead of the last one
constexpr uint32_t kFrameCount = 0x34; // in the header: i16 frames
constexpr uint32_t kRate = 0x36;       // in the header: float frames per 30 fps frame
constexpr float kRateScale = 0.5f;     // ... so frames per 60 Hz frame = rate * 0.5 * speed
constexpr uint32_t kLooping = 0;
constexpr uint32_t kFinished = 0xFFFFFFFF;
} // namespace motion

namespace choice {
constexpr uint32_t kRows = 0x24;   // rows shown
constexpr uint32_t kCursor = 0x30; // cursor row, from 0, counting shown rows
} // namespace choice

namespace event_vm {
constexpr uint32_t kServerId = 0x04;
constexpr uint32_t kExecPointer = 0x256;
} // namespace event_vm

namespace timing {
constexpr uint32_t kStep = 0x28;    // float: 60 Hz frames this update advanced the game by
constexpr uint32_t kDivisor = 0x30; // frame rate divisor: 1 = 60 fps, 2 = 30 fps
constexpr uint32_t kUpdates = 0x34; // updates since start
} // namespace timing

struct Addresses {
    uintptr_t module = 0, module_size = 0;
    uintptr_t timing = 0;       // pointer to the timing object
    uintptr_t event_zone = 0;   // u16
    uintptr_t event_id = 0;     // u16
    uintptr_t event_actor = 0;  // u32 server id of the entity that owns the event
    uintptr_t event_active = 0; // u8
    uintptr_t event_cancel = 0; // u8, set when the player cancels
    uintptr_t mess_open = 0;    // u8, message window state
    uintptr_t query_open = 0;   // u8, choice window open
    uintptr_t query_window = 0; // pointer to the choice window object
    uintptr_t query_text = 0;   // the choice's text: title, 0x0B, rows separated by 0x07
    uintptr_t event_messages = 0; // pointer to the loaded event message file the message opcodes print from
    uintptr_t actors = 0;       // table of entity pointers by target index
    uintptr_t zone_obj = 0;     // pointer to the zone object
    uint32_t zone_offset = 0;   // u16 zone id inside it
    uintptr_t dispatch = 0;     // the event VM's opcode dispatcher (hooked)
    uintptr_t operand = 0;      // reads an opcode operand, resolving work variables
    uintptr_t code = 0;         // reads a 4-byte opcode operand
    uintptr_t dx = 0; // pointer to the client's Direct3D wrapper; its +8 is the device the client presents with
    // Optional: without them time and weather can't be held (README.md, "Time and weather").
    uintptr_t earth_clock = 0;  // function returning the client's Earth clock (seconds)
    uintptr_t clock_offset = 0; // u32 added to the Earth clock to make the Vana'diel clock
    uintptr_t weather = 0;      // u16 the weather in effect
    uintptr_t weather_start = 0;      // u32 when it started, as the weather packet gives it
    uintptr_t weather_transition = 0; // u16 how long it took, as the weather packet gives it
};

// The Direct3D 8 device the client renders with (the host's wrapper of it, when the host wraps it), or 0.
uintptr_t game_device(const Addresses& a);

// Finds every address. On failure `missing` names what wasn't found.
bool find(Addresses& out, std::string& missing);

// The opcode that opens a choice.
constexpr uint16_t kChoiceOpcode = 0x24;

// One opcode the event VM was about to execute.
struct OpcodeRecord {
    uintptr_t vm = 0; // the event VM block
    uint32_t owner = 0; // its entity's server id
    uint16_t opcode = 0;
    uint16_t exec = 0; // execution pointer
    int32_t message = -1; // for opcodes that print a message: its number
    uint32_t action = 0; // for opcodes that start a routine: its 4cc
    int64_t hidden_rows = -1; // for the open-choice opcode: bit N set hides row N
};

// Whether the object's class is `name` or derives from it.
bool is_kind_of(uintptr_t object, const char* name);

// Watches the event VM's opcode dispatcher. Records accumulate until take().
bool install_opcode_hook(const Addresses& a, std::string& error);
void remove_opcode_hook();
std::vector<OpcodeRecord> take_opcodes();

// Reads memory that may have gone away without faulting.
bool read_bytes(uintptr_t address, void* out, size_t size);
template <class T>
T read(uintptr_t address, T fallback = T()) {
    T v;
    return read_bytes(address, &v, sizeof v) ? v : fallback;
}

} // namespace bootleg::win::client
