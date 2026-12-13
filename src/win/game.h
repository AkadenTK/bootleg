// Reads what the timeline needs from the running game client: zone, events, the event clock, dialog state,
// motions, camera, movement and fades. Shared by both hosts; the internals it relies on are in client.h and
// docs/INTERNALS.md.
#pragma once
#include <cstdint>
#include <fstream>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

#include "core/frame.h"
#include "core/pin.h"
#include "win/actors.h"
#include "win/client.h"

namespace bootleg::win {

class Game {
public:
    ~Game();

    // Finds what it needs in the game's memory and starts watching the event VM. False with `error` when the
    // client is not one it knows.
    bool init(std::string& error);
    bool ready() const { return ready_; }

    // From the host's packet hooks.
    void packet(bool incoming, uint16_t id, const uint8_t* data, uint32_t size);

    // The update that just ran, called once per frame before Present.
    Observation observe();

    // The open choice window's cursor row and number of rows as shown (from 0), if one is open.
    std::optional<std::pair<int, int>> choice_cursor() const;

    // Sets the client's frame rate divisor to 2 (30 fps), or puts back what it was.
    bool set_30fps(bool on);

    // The Vana'diel clock (seconds; core/pin.h), or nullopt when the client's clock wasn't found.
    std::optional<uint32_t> clock() const;
    // Holds the clock at `value`; called every frame while held. False, without writing, when something else (a
    // zone-in) set the clock since the last call.
    bool hold_clock(uint32_t value);
    // Ends the hold: puts the clock back as it was, unless something else set it meanwhile.
    void release_clock();
    // The weather in effect, or nullopt when it wasn't found.
    std::optional<WeatherState> weather() const;

    // `debug`: a status line; `debug trace PATH|off`: one line of raw client state per frame.
    std::vector<std::string> debug_lines();
    bool trace(const std::string& path);

private:
    uintptr_t timing() const;
    std::string entity_name(uint32_t server_id) const;
    // The entity objects of the running event's actors: the entities it runs scripts on, its owner, the player.
    std::vector<uintptr_t> event_actors(uint32_t owner) const;
    void trace_frame(const Observation& obs, const std::vector<client::OpcodeRecord>& ops);

    client::Addresses a_;
    bool ready_ = false;

    std::mutex mu_;
    std::vector<Packet> packets_;

    std::optional<EventInfo> event_;
    bool skip_running_ = false;
    int64_t message_ = -1;
    int64_t hidden_rows_ = 0;
    std::vector<std::string> choice_options() const;
    // Whether the event message `message` closes by itself instead of waiting for the player (read from the loaded
    // message file once per message).
    bool closes_by_itself(int64_t message);
    struct TimedMessage {
        uintptr_t file = 0; // the zone's message file it was read from
        int64_t number = -1;
        bool timed = false;
    } timed_message_;
    std::optional<uint32_t> saved_divisor_;
    std::optional<uint32_t> saved_clock_offset_, written_clock_offset_;
    ActorTracker actors_;

    std::ofstream trace_;
    uint32_t last_updates_ = 0;
};

} // namespace bootleg::win
