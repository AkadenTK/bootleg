// The client's text encoding to UTF-8. The client writes Shift-JIS (code page 932) with its own additions: row
// 0x85 holds the Western European letters and punctuation, and 0x87 0xB2 / 0x87 0xB3 are the double quotes the
// English text uses (docs/INTERNALS.md, "Game text").
#pragma once
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>

namespace bootleg {

// Decodes one Shift-JIS two-byte character to a code point, 0 when the pair has none. The platform supplies it.
using DecodePair = uint32_t (*)(uint8_t lead, uint8_t trail);

// Converts printable text: control bytes (below 0x20, and 0x7F) are dropped, so callers remove the client's control
// codes first. A character with no Unicode equivalent becomes U+FFFD.
std::string game_text_utf8(std::string_view text, DecodePair decode);

// Whether an event message, as the game's message file holds it, closes by itself: it carries the timed close code
// (0x7F 0x34, then the seconds) and no prompt code (0x7F 0x31, which waits for the player).
bool closes_by_itself(std::string_view message);

// Where message `number` lies in a loaded event message file: a length word (the file's size), then one offset per
// message counted from the end of that word, then the texts (docs/INTERNALS.md, "Timed text"). `word(at)` reads the
// file's 32-bit word at byte `at`. Sets [from, to), counted like the offsets; false when the number is out of range,
// a word can't be read or the offsets make no sense.
bool event_message_span(const std::function<std::optional<uint32_t>(uint32_t at)>& word, int64_t number, uint32_t& from,
                        uint32_t& to);

} // namespace bootleg
