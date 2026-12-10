// The stamp text drawn on every frame (spec, "The stamp").
#pragma once
#include <string>

#include "core/frame.h"

namespace bootleg {

// `F000344 E0615 c00132 | GATE | tlk0>Nonterene kesu>Player +2`
std::string stamp_text(const FrameRecord& rec);

} // namespace bootleg
