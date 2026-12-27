// MethodHook's write on Windows: method tables are in read-only memory.
#pragma once
#include <windows.h>

namespace bootleg::windower {

inline bool swap_entry(void** entry, void* expected, void* value) {
    DWORD old;
    if (!VirtualProtect(entry, sizeof(void*), PAGE_EXECUTE_READWRITE, &old)) return false;
    const bool swapped = InterlockedCompareExchangePointer(entry, value, expected) == expected;
    VirtualProtect(entry, sizeof(void*), old, &old);
    return swapped;
}

// Keeps the module holding `address` loaded until the process ends, for a hook that had to stay.
inline bool pin_module(const void* address) {
    HMODULE module;
    return GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
                              static_cast<const char*>(address), &module) != 0;
}

} // namespace bootleg::windower
