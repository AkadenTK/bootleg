#include "core/stamp.h"

#include <cstdio>
#include <vector>

namespace bootleg {

std::string stamp_text(const FrameRecord& rec) {
    char buf[64];
    std::snprintf(buf, sizeof buf, "F%06lld", static_cast<long long>(rec.frame));
    std::string out = buf;
    if (rec.obs.event) {
        std::snprintf(buf, sizeof buf, " E%04u c%05lld", rec.obs.event->id,
                      static_cast<long long>(rec.obs.event->clock));
        out += buf;
    } else {
        out += " E---- c----";
    }

    std::string flags;
    auto flag = [&](const char* f) { flags += (flags.empty() ? "" : " ") + std::string(f); };
    if (rec.gate && rec.gate->state == GateState::Open) flag("GATE");
    if (rec.press) flag("ADV");
    if (rec.gate && rec.gate->state == GateState::Waiting) flag("CHOICE");
    if (rec.press && rec.press->forced) flag("FORCED");
    if (!flags.empty()) out += " | " + flags;

    // Routines first, then clips no routine started (an idle restarting), then the rest.
    std::vector<const Start*> starts;
    for (const Start& s : rec.obs.starts)
        if (s.kind == Kind::Routine) starts.push_back(&s);
    for (const Start& s : rec.obs.starts)
        if (s.kind == Kind::Clip && s.routine.empty()) starts.push_back(&s);
    for (const Start& s : rec.obs.starts)
        if (!(s.kind == Kind::Routine || (s.kind == Kind::Clip && s.routine.empty()))) starts.push_back(&s);
    if (!starts.empty()) {
        out += " |";
        size_t shown = starts.size() > 3 ? 3 : starts.size();
        for (size_t i = 0; i < shown; ++i) out += " " + starts[i]->name + ">" + starts[i]->entity_name;
        if (starts.size() > shown) out += " +" + std::to_string(starts.size() - shown);
    }
    return out;
}

} // namespace bootleg
