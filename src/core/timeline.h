// Timeline rows and the header line (spec, "Timeline").
#pragma once
#include <string>

#include "core/frame.h"

namespace bootleg {

std::string timeline_header(const std::string& impl, int width, int height);

// One row. `run_start_us` is the present time of the run's first frame.
std::string timeline_row(const FrameRecord& rec, int64_t run_start_us);

} // namespace bootleg
