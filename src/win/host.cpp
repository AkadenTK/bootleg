#include "win/host.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <sstream>

#include "core/json.h"
#include "win/util.h"

namespace bootleg::win {
namespace {

// DirectInput key codes: the only keys bootleg ever presses (spec, "Limits").
constexpr uint8_t kDikReturn = 0x1C;
constexpr uint8_t kDikUp = 0xC8;
constexpr uint8_t kDikDown = 0xD0;

// What was held of the time and weather during a run.
struct PinMeta {
    std::optional<int> time, weather;
    std::optional<int64_t> until_frame; // a zone-in ended the hold during the run: the first frame not held
};

struct RunMeta {
    std::string impl;
    std::optional<PinMeta> pin;
    Settings settings;
    int width = 0, height = 0;
    std::string audio = "none";
    std::string audio_file;
};

std::string make_run_json(const RunMeta& m, const RunSummary& s, const std::string& video_error) {
    Json j;
    j.begin_object()
        .field("impl", m.impl)
        .field("spec", 0)
        .field("width", m.width)
        .field("height", m.height)
        .field("first_frame", s.first_frame)
        .field("frame_count", int64_t(s.present_us.size()));
    j.key("events").begin_array();
    for (const EventSpan& e : s.events) {
        j.begin_object().field("id", e.id).field("actor", hex_id(e.actor)).field("begin_frame", e.begin_frame);
        if (e.end_frame) j.field("end_frame", *e.end_frame).field("why", to_string(*e.why));
        j.end_object();
    }
    j.end_array();
    const Settings& st = m.settings;
    j.key("settings")
        .begin_object()
        .field("mode", mode_text(st))
        .field("hold", st.hold)
        .field("stamp", st.stamp)
        .field("pre", st.pre)
        .field("post", st.post)
        .field("grace", st.grace)
        .field("video", st.lossless ? "lossless" : "near-lossless")
        .field("qp", st.qp)
        .field("audio", st.audio)
        .field("timeline", st.timeline);
    j.key("choices").begin_array();
    for (int c : st.choices) j.value(c);
    j.end_array().end_object();
    if (m.pin) {
        j.key("pin").begin_object();
        if (m.pin->time) j.field("time", clock_text(*m.pin->time));
        else j.key("time").null();
        if (m.pin->weather) j.field("weather", weather_text(*m.pin->weather));
        else j.key("weather").null();
        if (m.pin->until_frame) j.field("until_frame", *m.pin->until_frame).field("released", "zone");
        j.end_object();
    } else {
        j.key("pin").null();
    }
    j.field("audio", m.audio);
    if (!m.audio_file.empty()) {
        // Measured once against an outside recording (docs/verification.md, "Audio"): a sound sits this much later
        // in audio.flac than the frame it belongs to.
        j.field("audio_file", m.audio_file).field("audio_offset_ms", 35);
    } else {
        j.key("audio_offset_ms").null();
    }
    j.key("late_frames").begin_array();
    for (int64_t f : s.late_frames) j.value(f);
    j.end_array();
    j.key("wrong_frames").begin_array();
    for (const auto& [f, why] : s.wrong_frames) j.begin_object().field("frame", f).field("why", why).end_object();
    j.end_array();
    j.field("disarmed", s.disarmed);
    if (video_error.empty()) j.field("video", "video.mkv");
    else j.field("video_error", video_error);
    j.end_object();
    return j.take();
}

void write_file(const std::string& path, const std::string& text) {
    std::ofstream out(std::filesystem::path(widen(path)), std::ios::binary | std::ios::trunc);
    out << text << "\n";
}

} // namespace

Bootleg::Bootleg(HostApi& host, IDirect3DDevice8* device, std::string impl)
    : host_(host), device_(device), impl_(std::move(impl)), session_(*this, impl_) {
    load_settings();
    std::string error;
    if (!game_.init(error)) host_.print("game client not recognised: " + error);
}

Bootleg::~Bootleg() {
    disarm();
    retired_.clear(); // waits for exports to finish
    uninstall_audio_hook();
}

void Bootleg::load_settings() {
    std::optional<SettingList> saved = host_.load_settings();
    if (!saved) return save_settings(); // first start: write the defaults so there is a file to edit
    std::vector<std::string> problems;
    session_.settings() = from_list(*saved, problems);
    for (const std::string& p : problems) host_.print("settings: " + p + " (using the default)");
}

void Bootleg::save_settings() {
    make_dirs(host_.data_dir());
    host_.save_settings(to_list(session_.settings()));
}

std::string Bootleg::runs_dir() const {
    return armed_settings_.out_dir.empty() ? host_.data_dir() + "\\runs" : armed_settings_.out_dir;
}

Settings Bootleg::run_settings() const {
    Settings s = armed_settings_;
    const Settings& now = session_.settings();
    s.mode = now.mode;
    s.mode_hold = now.mode_hold;
    s.hold = now.hold;
    s.choices = now.choices;
    s.stamp = now.stamp;
    return s;
}

void Bootleg::command(const std::string& line) {
    std::istringstream words(line);
    std::string verb;
    words >> verb;
    if (verb == "measure") {
        double seconds = 10;
        words >> seconds;
        measure_until_ = now_us() + int64_t(seconds * 1e6);
        intervals_.clear();
        host_.print("measuring present intervals for " + std::to_string(int(seconds)) + " s");
        return;
    }
    if (verb == "debug") {
        std::string sub, path;
        words >> sub;
        if (sub == "trace") {
            std::getline(words >> std::ws, path);
            if (path.empty()) path = host_.data_dir() + "\\trace_" + local_stamp() + ".jsonl";
            make_dirs(host_.data_dir());
            host_.print(game_.trace(path) ? "trace: " + path : "can't write " + path);
            return;
        }
        for (const std::string& l : game_.debug_lines()) host_.print(l);
        D3DMATRIX v{};
        device_->GetTransform(D3DTS_VIEW, &v);
        char buf[160];
        std::snprintf(buf, sizeof buf, "view %.3f %.3f %.3f | %.3f %.3f %.3f | %.2f %.2f %.2f", v._11, v._12, v._13,
                      v._21, v._22, v._23, v._41, v._42, v._43);
        host_.print(buf);
        auto cursor = game_.choice_cursor();
        std::lock_guard<std::mutex> lock(input_mu_);
        host_.print("input: choice row " + (choice_row_ ? std::to_string(*choice_row_) : "-") + ", cursor " +
                    (cursor ? std::to_string(cursor->first) + "/" + std::to_string(cursor->second) : "-") + ", key " +
                    (key_next_ ? std::to_string(*key_next_) : "-") + ", answers " +
                    std::to_string(session_.advance().answers().size()) +
                    (session_.advance().waiting() ? ", waiting" : ""));
        return;
    }

    Command c;
    std::string error;
    if (!parse_command(line, c, error)) {
        host_.print(error + ". Commands: " + help_text());
        return;
    }
    if (std::holds_alternative<cmd::Arm>(c)) arm();
    else if (std::holds_alternative<cmd::Disarm>(c)) disarm();
    else if (std::holds_alternative<cmd::Status>(c)) status();
    else if (std::holds_alternative<cmd::Help>(c)) host_.print(help_text());
    else if (auto* ch = std::get_if<cmd::Choose>(&c)) {
        session_.advance().choose(ch->value);
        host_.print("choose " + std::to_string(ch->value) +
                    (session_.advance().waiting() ? "" : " (queued as the next answer)"));
    } else if (auto* set = std::get_if<cmd::Set>(&c)) {
        Settings next = session_.settings();
        if (!apply_setting(next, set->key, set->value, error)) return host_.print(error);
        if (set->key == "ffmpeg") {
            const DWORD attributes = GetFileAttributesW(widen(next.ffmpeg).c_str());
            if (attributes == INVALID_FILE_ATTRIBUTES || (attributes & FILE_ATTRIBUTE_DIRECTORY))
                return host_.print("no file at " + next.ffmpeg + "; give the full path to ffmpeg.exe");
        }
        session_.settings() = next;
        std::string note;
        if (set->key == "choices") {
            // Answers belong to this session: they go to the press logic now and are not saved.
            session_.advance().set_answers(session_.settings().choices);
        } else {
            save_settings();
            static const std::vector<std::string> live = {"mode", "hold", "stamp"};
            if (session_.armed() && std::find(live.begin(), live.end(), set->key) == live.end())
                note = " (from the next arm)";
        }
        host_.print(set->key + " = " + setting_text(session_.settings(), set->key) + note);
    }
}

void Bootleg::status() {
    const Settings& s = session_.settings();
    std::ostringstream os;
    os << (session_.armed() ? "armed" : "disarmed") << ", mode " << mode_text(s) << ", hold " << s.hold << ", stamp "
       << (s.stamp ? "on" : "off");
    if (session_.armed()) {
        os << ", frame " << session_.frames() << ", " << (session_.recorder().in_run() ? "run in progress" : "no run");
        if (session_.recorder().in_run()) os << " (" << session_.recorder().run_frames() << " frames)";
    }
    if (auto e = session_.recorder().last_event()) os << ", last event " << *e;
    host_.print(os.str());
    if (encoder_) {
        Encoder::Stats es = encoder_->stats();
        const Capture::Stats& cs = capture_.stats();
        std::ostringstream os2;
        os2 << "encoder: " << es.submitted << " frames in, " << es.segment_frames << " encoded, " << es.stalls
            << " stalls (" << es.stall_us / 1000 << " ms)" << (es.failed ? ", FAILED" : "") << "; readback avg "
            << (cs.frames ? cs.total_us / cs.frames : 0) << " us (copy " << (cs.frames ? cs.copy_us / cs.frames : 0)
            << ", download " << (cs.frames ? cs.download_us / cs.frames : 0) << ", to encoder "
            << (cs.frames ? cs.submit_us / cs.frames : 0) << " incl. lock " << (cs.frames ? cs.lock_us / cs.frames : 0)
            << "), max " << cs.max_us << " us";
        host_.print(os2.str());
    }
    host_.print("video " + setting_text(s, "video") + (s.lossless ? "" : ", qp " + std::to_string(s.qp)) + ", audio " +
                setting_text(s, "audio") + ", timeline " + setting_text(s, "timeline") + ", pre " +
                setting_text(s, "pre") + " s, post " + setting_text(s, "post") + " s, grace " +
                setting_text(s, "grace") + " s");
    host_.print("time " + setting_text(s, "time") + ", weather " + setting_text(s, "weather") +
                (hold_.active ? " (holding " + (hold_.time ? clock_text(*hold_.time) : "the server's time") + ", " +
                         (hold_.weather ? weather_text(*hold_.weather) : "the server's weather") + ")"
                              : ""));
    host_.print("out " + (s.out_dir.empty() ? host_.data_dir() + "\\runs" : s.out_dir) + ", ffmpeg " +
                (s.ffmpeg.empty() ? "(not set)" : s.ffmpeg));
}

void Bootleg::arm() {
    if (session_.armed()) return host_.print("already armed");
    const Settings& s = session_.settings();
    if (s.ffmpeg.empty()) return host_.print("set the path to ffmpeg.exe first: ffmpeg C:\\path\\to\\ffmpeg.exe");
    armed_settings_ = s;
    const std::string out = runs_dir();
    std::string error;
    if (!make_dirs(out)) return host_.print("can't create the output directory " + out);
    if (!capture_.begin(device_, error)) return host_.print("can't capture: " + error);
    // The stamp renderer is made even with the stamp off, so `stamp on` works while armed.
    if (!stamp_.init(device_, capture_.height(), error)) {
        if (s.stamp) {
            capture_.release();
            return host_.print("can't draw the stamp: " + error);
        }
        host_.log("stamp renderer unavailable: " + error);
    }
    buffer_dir_ = out + "\\.buffer_" + local_stamp();
    encoder_ = std::make_unique<Encoder>();
    Encoder::Config cfg{s.ffmpeg, buffer_dir_, s.lossless, s.qp, capture_.width(), capture_.height()};
    if (!encoder_->start(cfg, error)) {
        encoder_.reset();
        capture_.release();
        stamp_.release();
        return host_.print("can't start the encoder: " + error);
    }
    if (!game_.set_30fps(true)) host_.print("warning: could not set the client to 30 fps");
    if (s.audio && !audio_.start(buffer_dir_ + "\\audio.raw", error)) host_.print("no audio capture: " + error);
    {
        std::lock_guard<std::mutex> lock(input_mu_);
        key_next_.reset();
        press_next_.reset();
        press_taken_.reset();
    }
    session_.arm(capture_.width(), capture_.height());
    arm_us_ = now_us();
    host_.print("armed: " + std::to_string(capture_.width()) + "x" + std::to_string(capture_.height()) + ", " +
                mode_text(s) + ", runs go to " + out);
    host_.log("armed, buffer " + buffer_dir_);
    hold_begin();
}

void Bootleg::disarm() {
    if (!session_.armed()) return;
    capture_.drain(*encoder_);
    hold_frame(); // a zone-in since the last frame ends the hold first, for the run's metadata
    session_.disarm(); // finishes a run in progress and queues its export
    hold_end(false);
    audio_.stop();
    encoder_->finish_input();
    retired_.push_back(std::move(encoder_));
    capture_.release();
    stamp_.release();
    game_.set_30fps(false);
    {
        std::lock_guard<std::mutex> lock(input_mu_);
        key_next_.reset();
        press_next_.reset();
    }
    host_.print("disarmed");
}

void Bootleg::present() {
    const int64_t now = now_us();
    measure_tick(now);
    // A disarmed encoder goes once its exports are written and its buffer directory is deleted.
    for (auto it = retired_.begin(); it != retired_.end();) {
        const bool finished = (*it)->finished(); // before its last messages are taken
        for (const std::string& m : (*it)->take_messages()) host_.print(m);
        it = finished ? retired_.erase(it) : it + 1;
    }
    // Observe every frame, armed or not, so an event that starts while arming is followed from its start.
    Observation obs = game_.observe();
    if (!session_.armed()) return;
    hold_frame();

    std::optional<Press> delivered;
    {
        std::lock_guard<std::mutex> lock(input_mu_);
        delivered = std::move(press_taken_);
        press_taken_.reset();
    }
    const bool in_event = obs.event.has_value();
    obs.camera_moving = in_event && camera_moved();
    FrameOutput out = session_.frame(std::move(obs), now - arm_us_, delivered, local_stamp());
    const FrameRecord& rec = *out.rec;

    in_present_ = true;
    if (!rec.stamp.empty() && stamp_.ready()) stamp_.draw(rec.stamp);
    capture_.grab(*encoder_, rec.frame, rec.present_us);
    in_present_ = false;
    for (int64_t f : capture_.take_failed()) session_.mark_wrong(f, "read back failed (black frame)");
    encoder_->keep_from(session_.recorder().oldest_needed_frame());

    plan_input(rec, out.intent, in_event);
    for (const std::string& m : encoder_->take_messages()) host_.print(m);
}

bool Bootleg::camera_moved() {
    // The view transform the game last set is its camera; a change between frames is camera movement.
    D3DMATRIX v{};
    if (FAILED(device_->GetTransform(D3DTS_VIEW, &v))) return false;
    bool moved = false;
    const float* a = &v._11;
    const float* b = &last_view_._11;
    for (int i = 0; i < 16; ++i) moved = moved || std::fabs(a[i] - b[i]) > 1e-4f;
    last_view_ = v;
    return moved;
}

void Bootleg::begin_scene() {
    if (!session_.armed() || in_present_) return;
    capture_.collect(*encoder_);
}

void Bootleg::plan_input(const FrameRecord& rec, const PressIntent& intent, bool in_event) {
    std::optional<uint8_t> key;
    std::optional<Press> press;
    const bool choice_open = rec.obs.dialog.state == DialogState::Choice;
    if (!choice_open) choice_row_.reset();
    if (intent.prepare_choice) choice_row_ = *intent.prepare_choice - 1;

    // Input only while an event runs (spec, "Limits"), and never a key down on two frames in a row: the game
    // reacts to a key going down.
    if (in_event && !key_was_down_) {
        std::optional<std::pair<int, int>> cursor = choice_open ? game_.choice_cursor() : std::nullopt;
        if (cursor && choice_row_) *choice_row_ = std::clamp(*choice_row_, 0, std::max(cursor->second - 1, 0));
        if (cursor && choice_row_ && cursor->first != *choice_row_) {
            key = *choice_row_ > cursor->first ? kDikDown : kDikUp; // a cursor move, not a press
        } else if (intent.press_next) {
            const bool choice = intent.press_next->kind == PressKind::Choice;
            if (!choice || (cursor && choice_row_ && cursor->first == *choice_row_)) {
                key = kDikReturn;
                press = intent.press_next;
            }
            // Otherwise the confirm waits for the cursor; the press logic asks again next frame.
        }
    }
    key_was_down_ = key.has_value();
    std::lock_guard<std::mutex> lock(input_mu_);
    key_next_ = key;
    press_next_ = press;
}

void Bootleg::keyboard_state(uint8_t* keys, uint32_t size) {
    std::lock_guard<std::mutex> lock(input_mu_);
    if (!key_next_ || size <= *key_next_) return;
    keys[*key_next_] = 0x80;
    if (press_next_) press_taken_ = press_next_;
    key_next_.reset();
    press_next_.reset();
}

bool Bootleg::packet(bool incoming, uint16_t id, const uint8_t* data, uint32_t size, bool injected) {
    game_.packet(incoming, id, data, size);
    if (!incoming) return false;
    std::lock_guard<std::mutex> lock(gate_mu_);
    return gate_.incoming(id, data, size, injected);
}

void Bootleg::hold_begin() {
    const Settings& s = armed_settings_;
    hold_ = Hold{};
    if (s.time) {
        if (const std::optional<uint32_t> now = game_.clock()) {
            hold_.time = s.time;
            hold_.clock = clock_at(*now, *s.time);
            game_.hold_clock(hold_.clock);
        } else {
            host_.print("can't hold the time: the client's clock was not found");
        }
    }
    if (s.weather) {
        // The server's weather as far as bootleg has seen it, else what the client shows (bootleg loaded after the
        // last zone-in and no weather packet since).
        {
            std::lock_guard<std::mutex> lock(gate_mu_);
            hold_.weather_before = gate_.server_weather();
        }
        if (!hold_.weather_before) hold_.weather_before = game_.weather();
        if (hold_.weather_before) hold_.weather = s.weather;
        else host_.print("can't hold the weather: the client's weather was not found");
    }
    if (!hold_.time && !hold_.weather) return;
    const std::optional<WeatherState> held =
        hold_.weather ? std::optional<WeatherState>(WeatherState{0, uint16_t(*hold_.weather), 0}) : std::nullopt;
    {
        std::lock_guard<std::mutex> lock(gate_mu_);
        gate_.begin(held);
    }
    if (held) {
        const WeatherPacket p = weather_packet(*held);
        host_.inject_incoming(p.data(), uint32_t(p.size()));
    }
    hold_.active = true;
    host_.print(
        "holding " + (hold_.time ? "Vana'diel time " + clock_text(*hold_.time) : std::string("the server's time")) +
        " and " + (hold_.weather ? "weather " + weather_text(*hold_.weather) : std::string("the server's weather")) +
        " until disarm");
}

void Bootleg::hold_frame() {
    if (!hold_.active) return;
    bool zoned;
    {
        std::lock_guard<std::mutex> lock(gate_mu_);
        zoned = gate_.zoned();
    }
    // A zone-in sets the clock, so a clock that changed under the hold is a zone-in too.
    if (zoned || (hold_.time && !game_.hold_clock(hold_.clock))) hold_end(true);
}

void Bootleg::hold_end(bool zoned) {
    if (!hold_.active) return;
    std::optional<WeatherState> back;
    {
        std::lock_guard<std::mutex> lock(gate_mu_);
        zoned = zoned || gate_.zoned();
        gate_.end();
        // After a zone-in the client has the new zone's weather from the server; otherwise put back the server's last.
        if (hold_.weather && !zoned) {
            back = gate_.server_weather() ? *gate_.server_weather() : *hold_.weather_before;
            gate_.put_back(*back);
        }
    }
    if (hold_.time) game_.release_clock();
    if (back) {
        const WeatherPacket p = weather_packet(*back);
        host_.inject_incoming(p.data(), uint32_t(p.size()));
    }
    hold_.active = false;
    if (zoned) hold_.zoned_frame = session_.frames();
    host_.print("released the " +
                std::string(hold_.time && hold_.weather ? "time and weather"
                                : hold_.time            ? "time"
                                                        : "weather") +
                (zoned ? " at the zone change" : "") + ": the server's again");
}

void Bootleg::measure_tick(int64_t now) {
    if (measure_until_ == 0) return;
    if (last_present_) intervals_.push_back(now - last_present_);
    last_present_ = now;
    if (now < measure_until_) return;
    measure_until_ = 0;
    last_present_ = 0;
    if (intervals_.empty()) return;
    std::vector<int64_t> v = intervals_;
    std::sort(v.begin(), v.end());
    int64_t sum = 0, late = 0;
    for (int64_t x : v) {
        sum += x;
        if (x > 50000) ++late;
    }
    std::ostringstream os;
    os << "present intervals (" << (session_.armed() ? "armed" : "not armed") << "): " << v.size() << " frames, mean "
       << sum / int64_t(v.size()) << " us, median " << v[v.size() / 2] << ", p95 " << v[v.size() * 95 / 100] << ", max "
       << v.back() << ", over 50 ms " << late;
    host_.print(os.str());
    const std::string path = host_.data_dir() + "\\measure_" + local_stamp() + ".txt";
    std::ostringstream all;
    all << "# " << os.str() << "\n";
    for (int64_t x : intervals_) all << x << "\n";
    make_dirs(host_.data_dir());
    write_file(path, all.str());
    host_.print("intervals written to " + path);
}

void Bootleg::run_started(const std::string& name) {
    run_dir_ = runs_dir() + "\\" + name;
    make_dirs(run_dir_);
    if (armed_settings_.timeline)
        timeline_.open(std::filesystem::path(widen(run_dir_ + "\\timeline.jsonl")), std::ios::binary | std::ios::trunc);
    host_.print("run " + name + " started");
}

void Bootleg::timeline_line(const std::string& line) { timeline_ << line << '\n'; }

void Bootleg::run_finished(const RunSummary& summary) {
    timeline_.close();
    RunMeta meta{impl_, std::nullopt, run_settings(), capture_.width(), capture_.height(), "none", ""};
    // The hold began before the run's first frame (at arming); it covers the run unless it ended before that frame.
    if ((hold_.time || hold_.weather) && !(hold_.zoned_frame && *hold_.zoned_frame <= summary.first_frame)) {
        meta.pin = PinMeta{hold_.time, hold_.weather, std::nullopt};
        if (hold_.zoned_frame && *hold_.zoned_frame <= summary.last_frame) meta.pin->until_frame = hold_.zoned_frame;
    }
    const std::string dir = run_dir_;
    // The run's audio: the game's output from the run's first frame for as long as the video lasts.
    struct AudioCut {
        bool on = false;
        std::string ffmpeg, raw;
        AudioTap::Format format;
        std::vector<AudioTap::Block> blocks;
        int64_t start_us = 0, duration_us = 0;
    } cut;
    if (audio_.running()) {
        cut.on = true;
        cut.ffmpeg = armed_settings_.ffmpeg;
        cut.raw = buffer_dir_ + "\\audio.raw";
        cut.format = audio_.format();
        cut.blocks = audio_.blocks();
        cut.start_us = arm_us_ + summary.start_us;
        const auto& p = summary.present_us;
        cut.duration_us = p.back() + (p.size() > 1 ? p.back() - p[p.size() - 2] : 33333);
    }
    host_.print("run " + summary.name + " ended: " + std::to_string(summary.present_us.size()) +
                " frames; writing video");

    ExportJob job;
    job.video_path = dir + "\\video.mkv";
    job.first_frame = summary.first_frame;
    job.present_us = summary.present_us;
    job.finished = [meta, summary, dir, cut](const std::string& error) mutable {
        if (cut.on) {
            std::string audio_error;
            if (write_audio(cut.ffmpeg, cut.raw, cut.format, cut.blocks, cut.start_us, cut.duration_us,
                            dir + "\\audio.flac", audio_error)) {
                meta.audio = "game output, " + std::to_string(cut.format.rate) + " Hz, " +
                    std::to_string(cut.format.channels) + " channels";
                meta.audio_file = "audio.flac";
            } else {
                meta.audio = "none (" + audio_error + ")";
            }
        }
        write_file(dir + "\\run.json", make_run_json(meta, summary, error));
    };
    encoder_->export_run(std::move(job));
}

} // namespace bootleg::win
