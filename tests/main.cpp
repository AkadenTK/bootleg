#include "check.h"

int main() {
    for (auto& c : check::cases()) {
        std::cout << c.name << "..." << std::flush;
        int before = check::failures();
        c.fn();
        std::cout << (check::failures() == before ? "ok   " : "FAIL ") << "\n";
    }
    std::cout << check::cases().size() << " tests, " << check::failures() << " failed checks\n";
    return check::failures() ? 1 : 0;
}
