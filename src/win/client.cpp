#include "win/client.h"

#include <windows.h>

#include <cstring>

namespace bootleg::win::client {
namespace {

// A byte signature: two hex digits per byte, `??` for any byte.
struct Signature {
    std::vector<int> bytes;
    explicit Signature(const char* text) {
        for (const char* p = text; *p;) {
            if (*p == ' ') {
                ++p;
                continue;
            }
            if (p[0] == '?') bytes.push_back(-1);
            else bytes.push_back(int(strtoul(std::string(p, 2).c_str(), nullptr, 16)));
            p += 2;
        }
    }
};

// Every match of `sig` in the module's code.
std::vector<uintptr_t> scan(uintptr_t base, size_t size, const char* text) {
    Signature sig(text);
    std::vector<uintptr_t> hits;
    const uint8_t* p = reinterpret_cast<const uint8_t*>(base);
    const size_t n = sig.bytes.size();
    for (size_t i = 0; i + n <= size; ++i) {
        size_t k = 0;
        while (k < n && (sig.bytes[k] < 0 || p[i + k] == sig.bytes[k])) ++k;
        if (k == n) hits.push_back(base + i);
    }
    return hits;
}

uint32_t u32_at(uintptr_t a) { return *reinterpret_cast<const uint32_t*>(a); }

// The client code section: the module's first section.
bool code_range(uintptr_t module, uintptr_t& start, size_t& size) {
    auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(module);
    auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(module + dos->e_lfanew);
    const IMAGE_SECTION_HEADER* sec = IMAGE_FIRST_SECTION(nt);
    start = module + sec->VirtualAddress;
    size = sec->Misc.VirtualSize;
    return size > 0;
}

// Every signature below was written for bootleg from the client's own code; INTERNALS.md lists what each finds.
struct Find {
    const char* name;
    const char* sig;
    bool unique;
};

} // namespace

bool read_bytes(uintptr_t address, void* out, size_t size) {
    // Hosts install vectored exception handlers that see a fault before any __try here would, so reads that may
    // hit freed memory go through ReadProcessMemory, which fails instead of faulting.
    if (address < 0x10000) return false;
    SIZE_T got = 0;
    return ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<const void*>(address), out, size, &got) &&
        got == size;
}

bool find(Addresses& a, std::string& missing) {
    HMODULE mod = GetModuleHandleA("FFXiMain.dll");
    if (!mod) return missing = "FFXiMain.dll", false;
    a.module = uintptr_t(mod);
    uintptr_t code;
    size_t size;
    if (!code_range(a.module, code, size)) return missing = "code section", false;

    auto one = [&](const char* name, const char* sig, bool must_be_unique = true) -> uintptr_t {
        std::vector<uintptr_t> hits = scan(code, size, sig);
        if (hits.empty() || (must_be_unique && hits.size() != 1)) {
            missing += (missing.empty() ? "" : ", ") + std::string(name);
            return 0;
        }
        return hits.front();
    };

    // Sets the frame rate divisor: loads the timing object pointer.
    if (uintptr_t p = one("timing", "8B 44 24 04 8B 0D ?? ?? ?? ?? 81 EC 00 01 00 00 3B C1 74 21 8B 0D"))
        a.timing = u32_at(p + 0x16);
    // The event start packet handler stores the event's zone, id and owner.
    if (uintptr_t p = one("event globals",
                          "66 8B 46 0A 83 C4 14 66 A3 ?? ?? ?? ?? 66 8B 4E 0C 66 89 0D ?? ?? ?? ?? "
                          "8B 56 04 89 15 ?? ?? ?? ?? 66 8B 46 08 66 A3")) {
        a.event_zone = u32_at(p + 0x09);
        a.event_id = u32_at(p + 0x14);
        a.event_actor = u32_at(p + 0x1D);
    }
    if (uintptr_t p = one("event active", "8B 74 24 14 C6 05 ?? ?? ?? ?? 01 83 C4 04"))
        a.event_active = u32_at(p + 0x06);
    // The wait-for-message opcode: reads the message state, and on a cancel sets the cancel flags.
    if (uintptr_t p = one("message state",
                          "0F BE 05 ?? ?? ?? ?? 56 83 E8 00 8B F1 74 ?? 48 74 ?? 48 0F 85 ?? ?? ?? ?? "
                          "B0 01 A2 ?? ?? ?? ?? A2 ?? ?? ?? ?? A2 ?? ?? ?? ??")) {
        a.mess_open = u32_at(p + 0x03);
        a.event_cancel = u32_at(p + 0x26);
    }
    // The wait-for-choice opcode: reads the choice window flag and object.
    if (uintptr_t p = one("choice window", "A0 ?? ?? ?? ?? 53 56 57 84 C0 8B F1 0F 84 ?? ?? ?? ?? 8B 0D ?? ?? ?? ??")) {
        a.query_open = u32_at(p + 0x01);
        a.query_window = u32_at(p + 0x14);
    }
    if (uintptr_t p = one("actor table", "25 FF FF 00 00 8B 04 85 ?? ?? ?? ?? 85 C0 74", false))
        a.actors = u32_at(p + 0x08);
    if (uintptr_t p = one("zone", "8B 0D ?? ?? ?? ?? 85 C9 75 03 32 C0 C3 33 C0 66 8B 81 ?? ?? ?? ??")) {
        a.zone_obj = u32_at(p + 0x02);
        a.zone_offset = u32_at(p + 0x12);
    }
    a.dispatch = one("opcode dispatcher", "0F BF 44 24 04 3D DA 00 00 00 0F 87");
    // The client's present function, and the stub that loads its Direct3D wrapper and jumps to it.
    if (uintptr_t present =
            one("present", "56 57 8B F9 BE 64 00 00 00 8B 47 08 6A 00 6A 00 6A 00 8B 08 6A 00 50 4E FF 51 3C")) {
        for (uintptr_t stub : scan(code, size, "8B 0D ?? ?? ?? ?? E9"))
            if (stub + 11 + int32_t(u32_at(stub + 7)) == present) a.dx = u32_at(stub + 2);
        if (!a.dx) missing += std::string(missing.empty() ? "" : ", ") + "Direct3D wrapper";
    }
    // The open-choice opcode copies the choice's text from its buffer.
    if (uintptr_t p = one("choice text", "6A 05 8B CD 89 44 24 28 BE ?? ?? ?? ?? 8D 7C 24 2C"))
        a.query_text = u32_at(p + 0x09);
    // The message opcodes look their text up through a table of message files; entry 1, the one they use, loads the
    // pointer to the event message file: `mov eax, [esp+4]; mov ecx, [file]`.
    // Optional: without it every shown message counts as waiting for the player, as before timed text was told apart.
    const std::vector<uintptr_t> lookups = scan(code, size,
                                                "8B 4C 24 04 8B 04 8D ?? ?? ?? ?? 85 C0 74 10 83 F9 0B 7D 0B "
                                                "8B 4C 24 08 51 FF D0 83 C4 04 C3");
    if (lookups.size() == 1) {
        const uintptr_t lookup = read<uint32_t>(u32_at(lookups[0] + 0x07) + 4);
        static const uint8_t kLoad[] = {0x8B, 0x44, 0x24, 0x04, 0x8B, 0x0D};
        if (lookup >= code && lookup + 10 <= code + size &&
            std::memcmp(reinterpret_cast<const void*>(lookup), kLoad, 6) == 0)
            a.event_messages = u32_at(lookup + 6);
    }
    // The wait-for-action opcode reads its operands through the 4-byte operand reader: follow that call.
    if (uintptr_t p = one("code reader", "8D 4C 24 10 50 51 6A 01 8B CE E8 ?? ?? ?? ?? 50 8B CE E8", false))
        a.code = p + 0x0F + int32_t(u32_at(p + 0x0B));
    // The print-message opcode reads its message number through the operand reader: follow that call.
    if (uintptr_t p = one("operand reader", "6A 00 50 6A 00 6A 01 8B CE E8 ?? ?? ?? ?? 50 6A 01 E8"))
        a.operand = p + 0x0E + int32_t(u32_at(p + 0x0A));
    // Optional, like the message file: the client's clock setter, `call earth_clock; mov ecx, [esp+4]; sub ecx, eax;
    // mov al, 1; mov [offset], ecx; ret`, and the code that puts a weather packet's weather into effect.
    if (const auto hits = scan(code, size, "E8 ?? ?? ?? ?? 8B 4C 24 04 2B C8 B0 01 89 0D ?? ?? ?? ?? C3");
        hits.size() == 1) {
        a.earth_clock = hits[0] + 5 + int32_t(u32_at(hits[0] + 1));
        a.clock_offset = u32_at(hits[0] + 0x0F);
    }
    if (const auto hits = scan(code, size,
                               "A1 ?? ?? ?? ?? 66 8B 0D ?? ?? ?? ?? 66 8B 15 ?? ?? ?? ?? A3 ?? ?? ?? ?? 8D 04 40 "
                               "66 89 0D ?? ?? ?? ?? 8D 4C 24 04 66 89 15 ?? ?? ?? ??");
        hits.size() == 1) {
        a.weather_start = u32_at(hits[0] + 0x14);
        a.weather = u32_at(hits[0] + 0x1E);
        a.weather_transition = u32_at(hits[0] + 0x29);
    }
    return missing.empty();
}

// ---- opcode hook ----

namespace {

using OperandFn = uint32_t(__fastcall*)(void* vm, void* unused, uint32_t offset);

uintptr_t g_dispatch = 0;
OperandFn g_operand = nullptr;
OperandFn g_code = nullptr;
uint8_t* g_stub = nullptr;
uint8_t g_saved[5] = {};
std::vector<OpcodeRecord> g_records; // touched only on the game thread

// Where each opcode that prints a message or opens a choice keeps the message number.
int message_operand(uint16_t opcode) {
    switch (opcode) {
    case 0x1D:
    case 0x48: return 1;
    case 0x24: return 1; // the choice: its own message (title and rows)
    case 0x2B:
    case 0x49: return 5;
    case 0xB0: return 10;
    default: return 0;
    }
}

// Where opcodes that start a routine keep its 4cc.
int name_operand(uint16_t opcode) {
    switch (opcode) {
    case 0x2C:
    case 0x2D: return 9; // start an action on an entity, or on the zone
    case 0x45: return 11; // load and start a scheduler on two entities
    case 0x5B:
    case 0x66: return 11; // load an action's motions, then start it
    default: return 0;
    }
}

extern "C" void __cdecl on_opcode(void* vm, uint32_t arg) {
    OpcodeRecord r;
    r.vm = uintptr_t(vm);
    r.opcode = uint16_t(arg);
    r.owner = read<uint32_t>(r.vm + event_vm::kServerId);
    r.exec = read<uint16_t>(r.vm + event_vm::kExecPointer);
    if (int ofs = message_operand(r.opcode); ofs && g_operand)
        r.message = int32_t(g_operand(vm, nullptr, uint32_t(ofs)) & 0xFFFF);
    // Opcodes that start a routine keep its 4cc at a fixed operand.
    if (int ofs = name_operand(r.opcode); ofs && g_code) r.action = g_code(vm, nullptr, uint32_t(ofs));
    // The open-choice opcode's operand 5 is a mask of rows the script hides.
    if (r.opcode == kChoiceOpcode && g_operand) r.hidden_rows = g_operand(vm, nullptr, 5);
    if (g_records.size() < 100000) g_records.push_back(r);
}

bool write_code(uintptr_t at, const void* bytes, size_t n) {
    DWORD old;
    if (!VirtualProtect(reinterpret_cast<void*>(at), n, PAGE_EXECUTE_READWRITE, &old)) return false;
    std::memcpy(reinterpret_cast<void*>(at), bytes, n);
    VirtualProtect(reinterpret_cast<void*>(at), n, old, &old);
    FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<void*>(at), n);
    return true;
}

// Writes the rel32 of a jump or call whose 4-byte field is at `field` when it executes from `field_address`.
void put_rel32(uint8_t* field, uintptr_t field_address, uintptr_t target) {
    int32_t rel = int32_t(target - (field_address + 4));
    std::memcpy(field, &rel, 4);
}
void put_rel32(uint8_t* field, uintptr_t target) { put_rel32(field, uintptr_t(field), target); }

} // namespace

bool install_opcode_hook(const Addresses& a, std::string& error) {
    if (g_stub) return true;
    static const uint8_t expected[5] = {0x0F, 0xBF, 0x44, 0x24, 0x04}; // movsx eax, word ptr [esp+4]
    if (!a.dispatch || std::memcmp(reinterpret_cast<void*>(a.dispatch), expected, 5) != 0)
        return error = "the opcode dispatcher is not what bootleg expects (already hooked?)", false;

    g_stub = static_cast<uint8_t*>(VirtualAlloc(nullptr, 64, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
    if (!g_stub) return error = "VirtualAlloc failed", false;
    uint8_t* s = g_stub;
    *s++ = 0x60; // pushad
    *s++ = 0x9C; // pushfd
    *s++ = 0x8B;
    *s++ = 0x44;
    *s++ = 0x24;
    *s++ = 0x28; // mov eax, [esp+0x28]: the opcode argument
    *s++ = 0x50; // push eax
    *s++ = 0x51; // push ecx: the event VM block
    *s++ = 0xE8;
    put_rel32(s, uintptr_t(&on_opcode));
    s += 4;
    *s++ = 0x83;
    *s++ = 0xC4;
    *s++ = 0x08; // add esp, 8
    *s++ = 0x9D; // popfd
    *s++ = 0x61; // popad
    std::memcpy(s, expected, 5);
    s += 5; // the instruction the jump replaced
    *s++ = 0xE9;
    put_rel32(s, a.dispatch + 5);
    s += 4;

    g_dispatch = a.dispatch;
    g_operand = reinterpret_cast<OperandFn>(a.operand);
    g_code = reinterpret_cast<OperandFn>(a.code);
    std::memcpy(g_saved, expected, 5);
    uint8_t jump[5] = {0xE9};
    put_rel32(jump + 1, a.dispatch + 1, uintptr_t(g_stub));
    if (!write_code(a.dispatch, jump, 5)) {
        VirtualFree(g_stub, 0, MEM_RELEASE);
        g_stub = nullptr;
        return error = "can't patch the opcode dispatcher", false;
    }
    return true;
}

void remove_opcode_hook() {
    if (!g_stub) return;
    write_code(g_dispatch, g_saved, 5);
    // The game thread calls this, so nothing is inside the stub now.
    VirtualFree(g_stub, 0, MEM_RELEASE);
    g_stub = nullptr;
    g_records.clear();
}

namespace {

// An object's first virtual function returns its class descriptor (mov eax, imm32; ret). A descriptor holds a
// pointer to the class name at +0 and the parent class's descriptor at +8.
uintptr_t class_descriptor(uintptr_t object) {
    const uintptr_t vt = read<uintptr_t>(object);
    uint8_t code[6];
    if (!vt || !read_bytes(read<uintptr_t>(vt), code, 6) || code[0] != 0xB8 || code[5] != 0xC3) return 0;
    uintptr_t desc;
    std::memcpy(&desc, code + 1, 4);
    return desc;
}

std::string descriptor_name(uintptr_t desc) {
    char name[48] = {};
    if (!desc || !read_bytes(read<uintptr_t>(desc), name, sizeof name - 1)) return {};
    return name;
}

} // namespace

uintptr_t game_device(const Addresses& a) {
    const uintptr_t dx = read<uintptr_t>(a.dx);
    return dx ? read<uintptr_t>(dx + 8) : 0;
}

bool is_kind_of(uintptr_t object, const char* name) {
    uintptr_t desc = class_descriptor(object);
    for (int depth = 0; desc && depth < 16; ++depth, desc = read<uintptr_t>(desc + 8))
        if (descriptor_name(desc) == name) return true;
    return false;
}

std::vector<OpcodeRecord> take_opcodes() {
    std::vector<OpcodeRecord> out;
    out.swap(g_records);
    return out;
}

} // namespace bootleg::win::client
