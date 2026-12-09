// When an actor counts as turning, on the drawn headings measured through Gondebaud's turn at the start of event 3504
// (every third frame: -0.466 at the start, toward -1.571).
#include <cmath>

#include "check.h"
#include "core/turn.h"

using namespace bootleg;

TEST(turn_heading_gap_wraps) {
    CHECK(std::abs(heading_gap(3.1f, -3.1f) - (6.2f - 2 * 3.14159265f)) < 1e-4f);
    CHECK(std::abs(heading_gap(-3.1f, 3.1f) + (6.2f - 2 * 3.14159265f)) < 1e-4f);
    CHECK(std::abs(heading_gap(0.5f, 0.2f) - 0.3f) < 1e-6f);
}

TEST(turn_eases_to_its_heading) {
    const float heading = -1.5708f;
    const float drawn[] = {-0.466f, -0.923f, -1.28f, -1.44f, -1.512f, -1.545f, -1.559f, -1.566f, -1.568f, -1.57f};
    bool listed[10] = {};
    for (int i = 1; i < 10; ++i) listed[i] = turning(drawn[i], drawn[i - 1], heading);
    CHECK(listed[1] && listed[2] && listed[3] && listed[4]); // 1.105 rad to 0.059 rad away
    CHECK(!listed[5]);                                       // 0.026 rad: within 2 degrees
    CHECK(!listed[9]);
}

TEST(turn_wraps_across_pi) {
    // Turning from 170 degrees to -170 degrees the short way, across +-pi.
    CHECK(turning(3.0f, 2.97f, -2.967f));
    CHECK(!turning(-2.96f, -2.95f, -2.967f));
}

TEST(turn_needs_the_heading_to_ease) {
    // Far from its heading but not moving (the client stopped drawing it): not turning.
    CHECK(!turning(-0.466f, -0.466f, -1.5708f));
    CHECK(!turning(std::nanf(""), 0.0f, 1.0f)); // an unreadable heading
}
