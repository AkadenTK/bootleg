#include "core/timeline.h"

#include <cstdio>

#include "core/json.h"

namespace bootleg {

std::string timeline_header(const std::string& impl, int width, int height) {
    Json j;
    j.begin_object()
        .field("type", "header")
        .field("spec", 0)
        .field("impl", impl)
        .field("fps", 30)
        .field("width", width)
        .field("height", height)
        .end_object();
    return j.take();
}

std::string timeline_row(const FrameRecord& rec, int64_t run_start_us) {
    const Observation& o = rec.obs;
    Json j;
    j.begin_object().field("frame", rec.frame).field("present_us", rec.present_us - run_start_us).field("zone", o.zone);

    if (o.event) {
        j.key("event")
            .begin_object()
            .field("id", o.event->id)
            .field("actor", hex_id(o.event->actor))
            .field("clock", o.event->clock)
            .end_object();
    }
    if (o.event_begin) j.key("event_begin").begin_object().field("id", *o.event_begin).end_object();
    if (o.event_end) {
        j.key("event_end")
            .begin_object()
            .field("id", o.event_end->first)
            .field("why", to_string(o.event_end->second))
            .end_object();
    }
    if (!o.packets.empty()) {
        j.key("packets").begin_array();
        for (const Packet& p : o.packets) {
            char id[8];
            std::snprintf(id, sizeof id, "0x%03X", p.id);
            j.begin_object().field("dir", p.incoming ? "in" : "out").field("id", id).end_object();
        }
        j.end_array();
    }
    if (!o.starts.empty()) {
        j.key("starts").begin_array();
        for (const Start& s : o.starts) {
            j.begin_object()
                .field("entity", hex_id(s.entity))
                .field("entity_name", s.entity_name)
                .field("kind", to_string(s.kind))
                .field("name", s.name);
            if (s.kind == Kind::Clip) {
                if (!s.routine.empty()) j.field("routine", s.routine);
                j.field("loops", s.loops);
            }
            if (s.length >= 0) j.field("length", s.length);
            if (s.kind == Kind::Clip && s.blend_in >= 0) j.field("blend_in", s.blend_in);
            if (s.kind == Kind::Clip && s.seen_late) j.field("seen_late", true);
            j.end_object();
        }
        j.end_array();
    }
    if (!o.ends.empty()) {
        j.key("ends").begin_array();
        for (const End& e : o.ends) {
            j.begin_object()
                .field("entity", hex_id(e.entity))
                .field("kind", to_string(e.kind))
                .field("name", e.name)
                .field("why", to_string(e.why))
                .end_object();
        }
        j.end_array();
    }
    if (!o.loops.empty()) {
        j.key("loops").begin_array();
        for (const Loop& l : o.loops)
            j.begin_object()
                .field("entity", hex_id(l.entity))
                .field("name", l.name)
                .field("count", l.count)
                .end_object();
        j.end_array();
    }
    if (o.event) j.field("camera", o.camera_moving ? "moving" : "still");
    if (!o.moving.empty()) {
        j.key("moving").begin_array();
        for (uint32_t id : o.moving) j.value(hex_id(id));
        j.end_array();
    }
    if (o.fade != Fade::None) j.field("fade", o.fade == Fade::Out ? "out" : "in");
    if (o.event) {
        j.key("dialog").begin_object().field("state", to_string(o.dialog.state));
        if (o.dialog.message >= 0) j.field("message", o.dialog.message);
        if (!o.dialog.options.empty()) {
            j.key("options").begin_array();
            for (const std::string& opt : o.dialog.options) j.value(opt);
            j.end_array();
        }
        j.end_object();
    }
    if (rec.gate) {
        j.key("gate").begin_object().field("state", to_string(rec.gate->state));
        if (rec.gate->state == GateState::Closed) {
            j.key("held_by").begin_array();
            for (const std::string& h : rec.gate->held_by) j.value(h);
            j.end_array();
        }
        j.end_object();
    }
    if (rec.press) {
        j.key("press").begin_object().field("kind", rec.press->kind == PressKind::Choice ? "choice" : "advance");
        if (rec.press->kind == PressKind::Choice) j.field("value", rec.press->value);
        j.field("forced", rec.press->forced).end_object();
    }
    if (rec.pause) j.key("pause").begin_object().field("reason", "choice").end_object();
    if (!rec.stamp.empty()) j.field("stamp", rec.stamp);
    j.end_object();
    return j.take();
}

} // namespace bootleg
