#include "core/turn.h"

#include <cmath>

namespace bootleg {
namespace {
// 2 degrees: a quarter turn gets there in about 13 frames at 30 fps.
constexpr float kTurnEpsilon = 0.035f;
// At 2 degrees off the drawn heading still moves about half a degree a frame.
constexpr float kTurnStepEpsilon = 0.0005f;
} // namespace

float heading_gap(float a, float b) {
    constexpr float kPi = 3.14159265f;
    float d = std::fmod(a - b, 2 * kPi);
    if (d > kPi) d -= 2 * kPi;
    if (d < -kPi) d += 2 * kPi;
    return d;
}

bool turning(float drawn, float last_drawn, float heading) {
    if (!std::isfinite(drawn) || !std::isfinite(heading)) return false;
    const bool easing = !std::isfinite(last_drawn) || std::fabs(heading_gap(drawn, last_drawn)) > kTurnStepEpsilon;
    return easing && std::fabs(heading_gap(drawn, heading)) > kTurnEpsilon;
}

} // namespace bootleg
