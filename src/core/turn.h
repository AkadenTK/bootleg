// When an actor counts as turning (spec, `moving`): a turn sets the actor's heading to where it ends at once, and the
// heading drawn eases toward it (docs/INTERNALS.md, "Movement").
#pragma once

namespace bootleg {

// The difference between two headings in radians, wrapped to [-pi, pi].
float heading_gap(float a, float b);

// Whether an actor whose drawn heading went from `last_drawn` to `drawn` this update is still turning toward
// `heading`: more than 2 degrees from it, and still easing (an actor the client stops drawing stops easing).
bool turning(float drawn, float last_drawn, float heading);

} // namespace bootleg
