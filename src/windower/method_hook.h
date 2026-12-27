// One replaced entry of a method table (a COM object's vtable) that other addons may replace too. Each one saves what
// it found and calls that, so the entry holds the newest function and the older ones are reached through it. Taking an
// older one out by writing its saved function back would cut off every newer one. Plain C++, unit-tested on the build
// host (tests/method_hook_tests.cpp).
#pragma once

namespace bootleg::windower {

class MethodHook {
public:
    // Atomically writes `value` to the entry if it still holds `expected`. False: it doesn't, or can't be written.
    using Swap = bool (*)(void** entry, void* expected, void* value);

    MethodHook(void* hook, Swap swap) : hook_(hook), swap_(swap) {}

    // Puts the hook in the entry. A hook remove() had to leave in the same entry is used again as it is: one more on
    // top would call itself. False: the entry can't be written, or the hook is still in another table.
    bool install(void** entry) {
        if (entry_) return entry_ == entry;
        original_ = *entry; // before the hook can be called
        if (!swap_(entry, original_, hook_)) return false;
        entry_ = entry;
        return true;
    }

    // Puts the original back if the entry still holds the hook. False: it holds something else, which may still call
    // the hook, so the entry is left alone and the hook's code must stay loaded and pass every call on.
    bool remove() {
        if (!entry_) return true;
        if (!swap_(entry_, hook_, original_)) return false;
        entry_ = nullptr;
        return true;
    }

    // The function the hook replaced, which it must call.
    template <class Fn>
    Fn original() const {
        return reinterpret_cast<Fn>(original_);
    }

private:
    void* hook_;
    Swap swap_;
    void** entry_ = nullptr; // null while the hook isn't installed
    void* original_ = nullptr;
};

} // namespace bootleg::windower
