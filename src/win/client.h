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
} // namespace entity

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
    uintptr_t actors = 0;       // table of entity pointers by target index
    uintptr_t zone_obj = 0;     // pointer to the zone object
    uint32_t zone_offset = 0;   // u16 zone id inside it
    uintptr_t dispatch = 0;     // the event VM's opcode dispatcher (hooked)
    uintptr_t operand = 0;      // reads an opcode operand, resolving work variables
};

// Finds every address. On failure `missing` names what wasn't found.
bool find(Addresses& out, std::string& missing);

// One opcode the event VM was about to execute.
struct OpcodeRecord {
    uintptr_t vm = 0;      // the event VM block
    uint32_t owner = 0;    // its entity's server id
    uint16_t opcode = 0;
    uint16_t exec = 0;     // execution pointer
    int32_t message = -1;  // for opcodes that print a message: its number
};

// Watches the event VM's opcode dispatcher. Records accumulate until take().
bool install_opcode_hook(const Addresses& a, std::string& error);
void remove_opcode_hook();
std::vector<OpcodeRecord> take_opcodes();

// Reads memory that may have gone away without faulting.
bool read_bytes(uintptr_t address, void* out, size_t size);
template <class T> T read(uintptr_t address, T fallback = T()) {
    T v;
    return read_bytes(address, &v, sizeof v) ? v : fallback;
}

} // namespace bootleg::win::client
