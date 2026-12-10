// A small JSON writer for timeline rows and run.json: objects and arrays written in order, no DOM.
#pragma once
#include <cstdint>
#include <string>
#include <string_view>

namespace bootleg {

class Json {
public:
    Json& begin_object();
    Json& end_object();
    Json& begin_array();
    Json& end_array();

    Json& key(std::string_view k);
    Json& value(std::string_view s);
    Json& value(const char* s) { return value(std::string_view(s)); }
    Json& value(int64_t n);
    Json& value(int n) { return value(int64_t(n)); }
    Json& value(uint32_t n) { return value(int64_t(n)); }
    Json& value(double d);
    Json& value(bool b);
    Json& null();

    template <class T>
    Json& field(std::string_view k, const T& v) {
        return key(k).value(v);
    }

    const std::string& str() const { return out_; }
    std::string take() { return std::move(out_); }

private:
    void separate();
    std::string out_;
    bool need_comma_ = false;
};

// Server ids are written as 0x-prefixed eight-digit upper-case hex, as in the spec's examples.
std::string hex_id(uint32_t id);

// Escapes a string for JSON. Bytes that are not valid UTF-8 are written as \u00XX so the output stays valid.
void json_escape(std::string& out, std::string_view s);

} // namespace bootleg
