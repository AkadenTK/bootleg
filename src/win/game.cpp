#include "win/game.h"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>

#include "core/json.h"
#include "core/text.h"
#include "win/util.h"

namespace bootleg::win {

using client::read;

Game::~Game() {
    set_30fps(false);
    client::remove_opcode_hook();
}

bool Game::init(std::string& error) {
    std::string missing;
    if (!client::find(a_, missing)) return error = "not found in the client: " + missing, false;
    if (!client::install_opcode_hook(a_, error)) return false;
    // An event already running when bootleg loads is not followed: its tick 0 has passed.
    skip_running_ = read<uint8_t>(a_.event_active) != 0;
    ready_ = true;
    return true;
}

uintptr_t Game::timing() const { return read<uintptr_t>(a_.timing); }

void Game::packet(bool incoming, uint16_t id, const uint8_t* data, uint32_t size) {
    (void)data, (void)size;
    const bool event_packet = incoming ? (id >= 0x032 && id <= 0x034) : (id == 0x05B || id == 0x05C);
    if (!event_packet) return;
    std::lock_guard<std::mutex> lock(mu_);
    packets_.push_back({incoming, id});
}

std::vector<uintptr_t> Game::event_actors(uint32_t owner) const {
    static constexpr uint32_t kEntities = 0x900;
    std::vector<uintptr_t> table(kEntities);
    std::vector<uintptr_t> out;
    if (!client::read_bytes(a_.actors, table.data(), table.size() * sizeof(uintptr_t))) return out;
    for (uintptr_t e : table) {
        if (!e) continue;
        const bool scripted = read<uintptr_t>(e + client::entity::kEvent) != 0;
        const bool is_owner = read<uint32_t>(e + client::entity::kServerId) == owner;
        const bool is_player = (read<uint32_t>(e + client::entity::kSpawnFlags) & client::entity::kLocalPlayer) ==
            client::entity::kLocalPlayer;
        if (scripted || is_owner || is_player) out.push_back(e);
    }
    return out;
}

std::string Game::entity_name(uint32_t server_id) const {
    for (uint32_t i = 0; i < 0x900; ++i) {
        uintptr_t e = read<uintptr_t>(a_.actors + i * 4);
        if (e && read<uint32_t>(e + client::entity::kServerId) == server_id) {
            char name[29] = {};
            client::read_bytes(e + client::entity::kName, name, 28);
            return name;
        }
    }
    return {};
}

Observation Game::observe() {
    Observation obs;
    {
        std::lock_guard<std::mutex> lock(mu_);
        obs.packets.swap(packets_);
    }
    std::vector<client::OpcodeRecord> ops = client::take_opcodes();
    if (!ready_) return obs;

    const uintptr_t t = timing();
    obs.step = int(std::lround(read<float>(t + client::timing::kStep, 2.0f)));
    if (uintptr_t z = read<uintptr_t>(a_.zone_obj)) obs.zone = read<uint16_t>(z + a_.zone_offset);

    for (const auto& op : ops) {
        if (op.message >= 0) message_ = op.message;
        if (op.hidden_rows >= 0) hidden_rows_ = op.hidden_rows;
    }

    const bool active = read<uint8_t>(a_.event_active) != 0;
    const uint32_t owner = read<uint32_t>(a_.event_actor);
    if (skip_running_ && !active) skip_running_ = false;
    if (!event_ && active && !skip_running_) {
        // Tick 0 is the update in which the owner's script first executes.
        for (const auto& op : ops) {
            if (op.owner != owner) continue;
            event_ = EventInfo{read<uint16_t>(a_.event_id), owner, 0};
            obs.event_begin = event_->id;
            break;
        }
    } else if (event_ && !active) {
        const bool cancelled = read<uint8_t>(a_.event_cancel) != 0;
        obs.event_end = std::make_pair(event_->id, cancelled ? EventEndWhy::Player : EventEndWhy::Finished);
        event_.reset();
        message_ = -1;
        timed_message_ = {};
    } else if (event_) {
        event_->clock += obs.step;
    }

    if (event_) {
        actors_.update(event_actors(owner), obs);
        // A routine the script is loading holds the gate until it starts. Schedulers the script starts by name (0x45)
        // start in the update the opcode runs (every one in B), so they are never pending.
        for (const auto& op : ops) {
            if (!op.action || (op.opcode != 0x5B && op.opcode != 0x66)) continue;
            char name[5] = {};
            std::memcpy(name, &op.action, 4);
            bool started = false;
            for (const Start& s : obs.starts) started = started || (s.kind == Kind::Routine && s.name == name);
            bool listed = false;
            for (const Pending& p : obs.pending) listed = listed || p.name == name;
            if (!started && !listed) obs.pending.push_back({op.owner, Kind::Routine, name});
        }
    } else {
        actors_.clear();
    }

    if (event_) {
        obs.event = event_;
        // The message state is 1 while a printed message waits for the player; it reads 2 around a choice and
        // after it, when no message is shown.
        const uint8_t mess = read<uint8_t>(a_.mess_open);
        if (read<uint8_t>(a_.query_open)) {
            obs.dialog.state = DialogState::Choice;
            obs.dialog.options = choice_options();
        } else if (mess == 1)
            obs.dialog.state = closes_by_itself(message_) ? DialogState::Showing : DialogState::Prompt;
        obs.dialog.message = message_;
    }

    if (trace_.is_open()) trace_frame(obs, ops);
    return obs;
}

bool Game::closes_by_itself(int64_t message) {
    if (message < 0 || !a_.event_messages) return false;
    // The event message file loaded for the zone, already decoded (docs/INTERNALS.md, "Timed text").
    const uintptr_t file = read<uintptr_t>(a_.event_messages);
    if (!file) return false;
    if (file == timed_message_.file && message == timed_message_.number) return timed_message_.timed;
    auto word = [file](uint32_t at) -> std::optional<uint32_t> {
        uint32_t v;
        if (!client::read_bytes(file + at, &v, sizeof v)) return std::nullopt;
        return v;
    };
    uint32_t from, to;
    if (!event_message_span(word, message, from, to)) return false;
    // A longer text than this is taken as a prompt rather than judged on its first part.
    if (to - from > 0x1000) return false;
    std::string text(to - from, '\0');
    // A file that can't be read yet isn't remembered, so the next frame tries again.
    if (!client::read_bytes(file + 4 + from, text.data(), text.size())) return false;
    timed_message_ = {file, message, bootleg::closes_by_itself(text)};
    return timed_message_.timed;
}

std::vector<std::string> Game::choice_options() const {
    // The rows follow the title after 0x0B, separated by 0x07; 0x7F starts a two-byte control code. Rows the script
    // hides are left out, so the list matches the rows as shown. Text is converted to UTF-8 (core/text.h).
    char buf[1024] = {};
    if (!a_.query_text || !client::read_bytes(a_.query_text, buf, sizeof buf - 1)) return {};
    std::vector<std::string> rows;
    const char* p = std::strchr(buf, 0x0B);
    if (!p) return {};
    std::string row;
    int index = 0;
    auto flush = [&] {
        if (!((hidden_rows_ >> index) & 1)) rows.push_back(game_text(row));
        row.clear();
        ++index;
    };
    for (++p; *p && index < 32; ++p) {
        const unsigned char c = static_cast<unsigned char>(*p);
        if (c == 0x07) flush();
        else if (c == 0x7F) {
            if (p[1]) ++p;
        } else row += char(c); // a two-byte character's second byte is never 0x07 or 0x7F
    }
    if (!row.empty()) flush();
    return rows;
}

std::optional<std::pair<int, int>> Game::choice_cursor() const {
    if (!ready_ || !read<uint8_t>(a_.query_open)) return std::nullopt;
    const uintptr_t w = read<uintptr_t>(a_.query_window);
    if (!w) return std::nullopt;
    return std::make_pair(int(read<uint32_t>(w + client::choice::kCursor)),
                          int(read<uint32_t>(w + client::choice::kRows)));
}

bool Game::set_30fps(bool on) {
    const uintptr_t t = ready_ ? timing() : 0;
    if (!t) return false;
    uint32_t* divisor = reinterpret_cast<uint32_t*>(t + client::timing::kDivisor);
    if (on) {
        if (!saved_divisor_) saved_divisor_ = *divisor;
        *divisor = 2;
    } else if (saved_divisor_) {
        *divisor = *saved_divisor_;
        saved_divisor_.reset();
    }
    return true;
}

std::optional<uint32_t> Game::clock() const {
    if (!a_.earth_clock || !a_.clock_offset) return std::nullopt;
    return reinterpret_cast<uint32_t(__cdecl*)()>(a_.earth_clock)() + read<uint32_t>(a_.clock_offset);
}

bool Game::hold_clock(uint32_t value) {
    if (!a_.earth_clock || !a_.clock_offset) return false;
    uint32_t* offset = reinterpret_cast<uint32_t*>(a_.clock_offset);
    if (written_clock_offset_ && *offset != *written_clock_offset_) return false;
    if (!saved_clock_offset_) saved_clock_offset_ = *offset;
    *offset = value - reinterpret_cast<uint32_t(__cdecl*)()>(a_.earth_clock)();
    written_clock_offset_ = *offset;
    return true;
}

void Game::release_clock() {
    uint32_t* offset = reinterpret_cast<uint32_t*>(a_.clock_offset);
    if (saved_clock_offset_ && written_clock_offset_ && *offset == *written_clock_offset_)
        *offset = *saved_clock_offset_;
    saved_clock_offset_.reset();
    written_clock_offset_.reset();
}

std::optional<WeatherState> Game::weather() const {
    if (!a_.weather) return std::nullopt;
    return WeatherState{read<uint32_t>(a_.weather_start), read<uint16_t>(a_.weather),
                        read<uint16_t>(a_.weather_transition)};
}

std::vector<std::string> Game::debug_lines() {
    if (!ready_) return {"client not recognised"};
    const uintptr_t t = timing();
    Json j;
    j.begin_object()
        .field("divisor", read<uint32_t>(t + client::timing::kDivisor))
        .field("step", double(read<float>(t + client::timing::kStep)))
        .field("active", int(read<uint8_t>(a_.event_active)))
        .field("event", int(read<uint16_t>(a_.event_id)))
        .field("mess", int(read<uint8_t>(a_.mess_open)))
        .field("query", int(read<uint8_t>(a_.query_open)))
        .field("timed_text", a_.event_messages != 0);
    if (const std::optional<uint32_t> c = clock()) j.field("clock", clock_text(minute_of_day(*c)));
    else j.key("clock").null();
    if (const std::optional<WeatherState> w = weather()) j.field("weather", weather_text(w->weather));
    else j.key("weather").null();
    j.end_object();
    return {j.take()};
}

bool Game::trace(const std::string& path) {
    trace_.close();
    if (path == "off") return true;
    trace_.open(std::filesystem::path(widen(path)), std::ios::binary | std::ios::trunc);
    return trace_.is_open();
}

void Game::trace_frame(const Observation& obs, const std::vector<client::OpcodeRecord>& ops) {
    const uintptr_t t = timing();
    const uint32_t updates = read<uint32_t>(t + client::timing::kUpdates);
    Json j;
    j.begin_object()
        .field("us", now_us())
        .field("updates", int64_t(updates - last_updates_))
        .field("step", double(read<float>(t + client::timing::kStep)))
        .field("raw_step", double(read<float>(t + client::timing::kStep + 4)))
        .field("active", int(read<uint8_t>(a_.event_active)))
        .field("mess", int(read<uint8_t>(a_.mess_open)))
        .field("query", int(read<uint8_t>(a_.query_open)))
        .field("cancel", int(read<uint8_t>(a_.event_cancel)))
        .field("event", int(read<uint16_t>(a_.event_id)))
        .field("zone", obs.zone);
    // Every entity with an event VM block, and the event's owner: action and motion slots.
    j.key("ents").begin_array();
    for (uint32_t i = 0; i < 0x900; ++i) {
        uintptr_t e = read<uintptr_t>(a_.actors + i * 4);
        if (!e) continue;
        const uint32_t sid = read<uint32_t>(e + client::entity::kServerId);
        if (!read<uintptr_t>(e + client::entity::kEvent) && sid != read<uint32_t>(a_.event_actor)) continue;
        char act[5] = {};
        client::read_bytes(e + client::entity::kLastAction, act, 4);
        j.begin_object().field("id", hex_id(sid)).field("act", std::string(act, strnlen(act, 4)));
        const uintptr_t actor = read<uintptr_t>(e + client::entity::kActor);
        float pose[7] = {};
        if (actor) client::read_bytes(actor + client::actor::kPosition, pose, sizeof pose);
        j.key("pose").begin_array();
        for (float x : pose) j.value(double(x));
        j.end_array();
        const uintptr_t model = actor ? read<uintptr_t>(actor + client::actor::kModel) : 0;
        // The first part's slot, whole: every word, and for each one that points to a motion entry, the entry.
        j.key("slot0").begin_array();
        for (uint32_t w = 0; model && w < client::model::kSlotStride / 4; ++w) {
            const uintptr_t v = read<uintptr_t>(model + client::model::kMainSlots + w * 4);
            j.begin_array().value(int64_t(v));
            uint8_t raw[0x40] = {};
            if (v > 0x10000 && client::read_bytes(v, raw, sizeof raw)) {
                j.value(std::string(reinterpret_cast<char*>(raw + client::motion::kName), 4));
                float f[8];
                std::memcpy(f, raw + 0x10, sizeof f);
                for (float x : f) j.value(double(x));
            }
            j.end_array();
        }
        j.end_array();
        j.key("slots").begin_array();
        for (uint32_t base : {client::model::kMainSlots, client::model::kSubSlots}) {
            for (uint32_t k = 0; k < 3 && model; ++k) {
                uintptr_t q =
                    read<uintptr_t>(model + base + k * client::model::kSlotStride + client::model::kSlotQueue);
                j.begin_array();
                for (int depth = 0; q && depth < 3; ++depth) {
                    uint8_t raw[0x60] = {};
                    if (!client::read_bytes(q, raw, sizeof raw)) break;
                    float f[8];
                    std::memcpy(f, raw + 0x10, sizeof f);
                    uint32_t w[10];
                    std::memcpy(w, raw + 0x34, sizeof w);
                    j.begin_array().value(std::string(reinterpret_cast<char*>(raw + client::motion::kName), 4));
                    for (float x : f) j.value(double(x));
                    for (uint32_t x : w) j.value(int64_t(x));
                    j.end_array();
                    q = read<uintptr_t>(q + client::motion::kLayer);
                }
                j.end_array();
            }
        }
        j.end_array().end_object();
    }
    j.end_array();
    j.key("ops").begin_array();
    for (const auto& op : ops) {
        j.begin_array().value(hex_id(op.owner)).value(int(op.opcode)).value(int(op.exec));
        if (op.message >= 0) j.value(op.message);
        if (op.action) {
            char n[5] = {};
            std::memcpy(n, &op.action, 4);
            j.value(std::string(n));
        }
        j.end_array();
    }
    j.end_array().end_object();
    last_updates_ = updates;
    trace_ << j.str() << '\n';
}

} // namespace bootleg::win
