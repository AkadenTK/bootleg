#include "core/json.h"

#include <cstdio>

namespace bootleg {

void Json::separate() {
    if (need_comma_) out_ += ',';
    need_comma_ = false;
}

Json& Json::begin_object() {
    separate();
    out_ += '{';
    return *this;
}
Json& Json::end_object() {
    out_ += '}';
    need_comma_ = true;
    return *this;
}
Json& Json::begin_array() {
    separate();
    out_ += '[';
    return *this;
}
Json& Json::end_array() {
    out_ += ']';
    need_comma_ = true;
    return *this;
}

Json& Json::key(std::string_view k) {
    separate();
    out_ += '"';
    json_escape(out_, k);
    out_ += "\":";
    return *this;
}

Json& Json::value(std::string_view s) {
    separate();
    out_ += '"';
    json_escape(out_, s);
    out_ += '"';
    need_comma_ = true;
    return *this;
}

Json& Json::value(int64_t n) {
    separate();
    out_ += std::to_string(n);
    need_comma_ = true;
    return *this;
}

Json& Json::value(double d) {
    separate();
    char buf[32];
    std::snprintf(buf, sizeof buf, "%.6g", d);
    out_ += buf;
    need_comma_ = true;
    return *this;
}

Json& Json::value(bool b) {
    separate();
    out_ += b ? "true" : "false";
    need_comma_ = true;
    return *this;
}

Json& Json::null() {
    separate();
    out_ += "null";
    need_comma_ = true;
    return *this;
}

std::string hex_id(uint32_t id) {
    char buf[16];
    std::snprintf(buf, sizeof buf, "0x%08X", id);
    return buf;
}

namespace {

// Length of the UTF-8 sequence starting at s[i], or 0 when it is not a valid one.
size_t utf8_length(std::string_view s, size_t i) {
    unsigned char c = s[i];
    size_t n = c < 0x80 ? 1 : (c >> 5) == 0x6 ? 2 : (c >> 4) == 0xE ? 3 : (c >> 3) == 0x1E ? 4 : 0;
    if (n == 0 || i + n > s.size()) return 0;
    for (size_t k = 1; k < n; ++k)
        if ((static_cast<unsigned char>(s[i + k]) >> 6) != 0x2) return 0;
    return n;
}

} // namespace

void json_escape(std::string& out, std::string_view s) {
    for (size_t i = 0; i < s.size();) {
        unsigned char c = s[i];
        char buf[8];
        if (c == '"' || c == '\\') {
            out += '\\';
            out += char(c);
            ++i;
        } else if (c < 0x20) {
            switch (c) {
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default: std::snprintf(buf, sizeof buf, "\\u%04x", c); out += buf;
            }
            ++i;
        } else if (size_t n = utf8_length(s, i)) {
            out.append(s.substr(i, n));
            i += n;
        } else {
            std::snprintf(buf, sizeof buf, "\\u%04x", c);
            out += buf;
            ++i;
        }
    }
}

} // namespace bootleg
