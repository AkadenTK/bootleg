// The Windower module's method table hooks (windower/method_hook.h) next to another addon's, on a table of our own.
#include "check.h"
#include "windower/method_hook.h"

#include <string>

using bootleg::windower::MethodHook;

namespace {

using Fn = void (*)();

std::string g_calls; // who was called, in order: b(ootleg), o(ther), g(ame)
bool g_writable = true;

bool swap(void** entry, void* expected, void* value) {
    if (!g_writable || *entry != expected) return false;
    *entry = value;
    return true;
}

extern MethodHook g_bootleg, g_other;

void game() { g_calls += 'g'; }
void hook_bootleg() {
    g_calls += 'b';
    if (g_calls.size() < 10) g_bootleg.original<Fn>()(); // a hook that calls itself ends here
}
void hook_other() {
    g_calls += 'o';
    if (g_calls.size() < 10) g_other.original<Fn>()();
}

MethodHook g_bootleg(reinterpret_cast<void*>(&hook_bootleg), &swap);
MethodHook g_other(reinterpret_cast<void*>(&hook_other), &swap);

// A fresh game: nothing hooked.
struct Table {
    void* entry = reinterpret_cast<void*>(&game);
    Table() {
        g_bootleg = MethodHook(reinterpret_cast<void*>(&hook_bootleg), &swap);
        g_other = MethodHook(reinterpret_cast<void*>(&hook_other), &swap);
        g_writable = true;
    }
    std::string call() {
        g_calls.clear();
        reinterpret_cast<Fn>(entry)();
        return g_calls;
    }
};

} // namespace

TEST(hook_alone_restores_the_original) {
    Table t;
    for (int i = 0; i < 3; ++i) {
        CHECK(g_bootleg.install(&t.entry));
        CHECK_EQ(t.call(), "bg");
        CHECK(g_bootleg.remove());
        CHECK_EQ(t.call(), "g");
    }
    CHECK(g_bootleg.remove()); // not installed: nothing to do
}

TEST(hook_reloaded_under_a_later_one_keeps_both) {
    Table t;
    CHECK(g_bootleg.install(&t.entry));
    CHECK(g_other.install(&t.entry));
    CHECK_EQ(t.call(), "obg");
    for (int i = 0; i < 3; ++i) {
        CHECK(!g_bootleg.remove());
        CHECK_EQ(t.call(), "obg"); // still called: the code has to stay
        CHECK(g_bootleg.install(&t.entry));
        CHECK_EQ(t.call(), "obg"); // once per call, not on top of itself
    }
}

TEST(hook_goes_once_the_later_one_has_gone) {
    Table t;
    CHECK(g_bootleg.install(&t.entry));
    CHECK(g_other.install(&t.entry));
    CHECK(g_other.remove());
    CHECK_EQ(t.call(), "bg");
    CHECK(g_bootleg.remove());
    CHECK_EQ(t.call(), "g");
}

TEST(hook_left_behind_is_taken_over_after_the_later_one_goes) {
    Table t;
    CHECK(g_bootleg.install(&t.entry));
    CHECK(g_other.install(&t.entry));
    CHECK(!g_bootleg.remove());
    CHECK(g_other.remove()); // puts the hook that stayed back in the entry
    CHECK_EQ(t.call(), "bg");
    CHECK(g_bootleg.install(&t.entry));
    CHECK_EQ(t.call(), "bg");
    CHECK(g_bootleg.remove());
    CHECK_EQ(t.call(), "g");
}

TEST(hook_over_an_earlier_one) {
    Table t;
    CHECK(g_other.install(&t.entry));
    CHECK(g_bootleg.install(&t.entry));
    CHECK_EQ(t.call(), "bog");
    CHECK(g_bootleg.remove());
    CHECK_EQ(t.call(), "og");
}

TEST(hook_in_an_entry_that_cannot_be_written) {
    Table t, elsewhere;
    g_writable = false;
    CHECK(!g_bootleg.install(&t.entry));
    CHECK_EQ(t.call(), "g");
    g_writable = true;
    CHECK(g_bootleg.install(&t.entry)); // the next try works
    g_writable = false;
    CHECK(!g_bootleg.remove());
    CHECK_EQ(t.call(), "bg");
    CHECK(!g_bootleg.install(&elsewhere.entry)); // one table at a time
    g_writable = true;
    CHECK(g_bootleg.remove());
}
