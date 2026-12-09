#include "core/frame.h"

namespace bootleg {

const char* to_string(Kind k) {
    switch (k) {
    case Kind::Motion: return "motion";
    case Kind::Scheduler: return "scheduler";
    case Kind::Effect: return "effect";
    }
    return "motion";
}

const char* to_string(EndWhy w) {
    switch (w) {
    case EndWhy::Finished: return "finished";
    case EndWhy::Replaced: return "replaced";
    case EndWhy::Stopped: return "stopped";
    }
    return "finished";
}

const char* to_string(EventEndWhy w) {
    switch (w) {
    case EventEndWhy::Finished: return "finished";
    case EventEndWhy::Server: return "server";
    case EventEndWhy::Player: return "player";
    }
    return "finished";
}

const char* to_string(DialogState s) {
    switch (s) {
    case DialogState::None: return "none";
    case DialogState::Showing: return "showing";
    case DialogState::Prompt: return "prompt";
    case DialogState::Choice: return "choice";
    }
    return "none";
}

const char* to_string(GateState s) {
    switch (s) {
    case GateState::Closed: return "closed";
    case GateState::Open: return "open";
    case GateState::Waiting: return "waiting";
    }
    return "closed";
}

} // namespace bootleg
