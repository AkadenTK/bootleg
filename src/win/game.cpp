#include "win/game.h"

#include <windows.h>

#include <cmath>
#include <cstring>
#include <filesystem>

#include "core/json.h"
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

    for (const auto& op : ops)
        if (op.message >= 0) message_ = op.message;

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
    } else if (event_) {
        event_->clock += obs.step;
    }

    if (event_) {
        obs.event = event_;
        const uint8_t mess = read<uint8_t>(a_.mess_open);
        if (read<uint8_t>(a_.query_open)) obs.dialog.state = DialogState::Choice;
        else if (mess == 1) obs.dialog.state = DialogState::Prompt;
        else if (mess == 2) obs.dialog.state = DialogState::Showing;
        obs.dialog.message = message_;
    }

    if (trace_.is_open()) trace_frame(obs, ops);
    return obs;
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
        .end_object();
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
    j.key("ops").begin_array();
    for (const auto& op : ops) {
        j.begin_array().value(hex_id(op.owner)).value(int(op.opcode)).value(int(op.exec));
        if (op.message >= 0) j.value(op.message);
        j.end_array();
    }
    j.end_array().end_object();
    last_updates_ = updates;
    trace_ << j.str() << '\n';
}

} // namespace bootleg::win
