#include "core/text.h"

namespace bootleg {
namespace {

void put(std::string& out, uint32_t cp) {
    if (cp < 0x80) {
        out += char(cp);
    } else if (cp < 0x800) {
        out += char(0xC0 | (cp >> 6));
        out += char(0x80 | (cp & 0x3F));
    } else if (cp < 0x10000) {
        out += char(0xE0 | (cp >> 12));
        out += char(0x80 | ((cp >> 6) & 0x3F));
        out += char(0x80 | (cp & 0x3F));
    } else {
        out += char(0xF0 | (cp >> 18));
        out += char(0x80 | ((cp >> 12) & 0x3F));
        out += char(0x80 | ((cp >> 6) & 0x3F));
        out += char(0x80 | (cp & 0x3F));
    }
}

constexpr uint32_t kReplacement = 0xFFFD;

// Windows-1252 0x80-0x9F (0 where it has no character).
constexpr uint16_t kCp1252High[32] = {
    0x20AC, 0,      0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021, 0x02C6, 0x2030, 0x0160,
    0x2039, 0x0152, 0,      0x017D, 0,      0,      0x2018, 0x2019, 0x201C, 0x201D, 0x2022,
    0x2013, 0x2014, 0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0,      0x017E, 0x0178,
};

// Row 0x85: trail bytes 0x40-0x5F are Windows-1252 0x80-0x9F, trail bytes 0x80-0xDE are U+00A1-U+00FF.
uint32_t row85(uint8_t trail) {
    if (trail >= 0x40 && trail <= 0x5F) return kCp1252High[trail - 0x40];
    if (trail >= 0x80 && trail <= 0xDE) return trail + 0x21u;
    return 0;
}

bool is_lead(uint8_t c) { return (c >= 0x81 && c <= 0x9F) || (c >= 0xE0 && c <= 0xFC); }

} // namespace

std::string game_text_utf8(std::string_view text, DecodePair decode) {
    std::string out;
    for (size_t i = 0; i < text.size(); ++i) {
        const uint8_t c = uint8_t(text[i]);
        if (c >= 0x20 && c < 0x7F) {
            out += char(c);
        } else if (c >= 0xA1 && c <= 0xDF) {
            put(out, 0xFF61 + (c - 0xA1)); // half-width katakana
        } else if (is_lead(c) && i + 1 < text.size()) {
            const uint8_t t = uint8_t(text[++i]);
            uint32_t cp = 0;
            if (c == 0x85) cp = row85(t);
            else if (c == 0x87 && t == 0xB2) cp = 0x201C;
            else if (c == 0x87 && t == 0xB3) cp = 0x201D;
            else if (decode) cp = decode(c, t);
            put(out, cp ? cp : kReplacement);
        } else if (c >= 0x80) {
            put(out, kReplacement);
        }
    }
    return out;
}

bool closes_by_itself(std::string_view message) {
    // 0x7F starts every control code and is never the second byte of a Shift-JIS pair.
    bool timed = false;
    for (size_t i = 0; i + 1 < message.size(); ++i) {
        if (message[i] != 0x7F) continue;
        if (message[i + 1] == 0x31) return false;
        if (message[i + 1] == 0x34) timed = true;
        ++i;
    }
    return timed;
}

bool event_message_span(const std::function<std::optional<uint32_t>(uint32_t at)>& word, int64_t number, uint32_t& from,
                        uint32_t& to) {
    // The length word may carry the 0x10000000 flag the files on disk have.
    std::optional<uint32_t> size = word(0);
    const std::optional<uint32_t> first = word(4);
    if (size) *size &= 0x0FFFFFFF;
    // The client looks up numbers up to (first offset - 4) / 4; the text of the last one runs to the end of the file.
    if (!size || !first || *size < 8 || *first < 4 || *first > *size - 4 || number < 0 ||
        uint64_t(number) > (*first - 4) / 4)
        return false;
    const uint32_t n = uint32_t(number);
    const std::optional<uint32_t> start = word(4 + n * 4);
    const std::optional<uint32_t> end = (n + 1) * 4 < *first ? word(8 + n * 4) : std::optional<uint32_t>(*size - 4);
    if (!start || !end || *start < *first || *end <= *start || *end > *size - 4) return false;
    from = *start;
    to = *end;
    return true;
}

} // namespace bootleg
