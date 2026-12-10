#include "win/util.h"

#include <cstdio>
#include <filesystem>

#include "core/text.h"

namespace bootleg::win {

std::wstring widen(const std::string& s) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0);
    std::wstring out(size_t(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), out.data(), n);
    return out;
}

namespace {
uint32_t cp932_pair(uint8_t lead, uint8_t trail) {
    const char in[2] = {char(lead), char(trail)};
    wchar_t out[2] = {};
    return MultiByteToWideChar(932, MB_ERR_INVALID_CHARS, in, 2, out, 2) == 1 ? uint32_t(out[0]) : 0;
}
} // namespace

std::string game_text(std::string_view text) { return game_text_utf8(text, cp932_pair); }

std::string narrow(const std::wstring& s) {
    if (s.empty()) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0, nullptr, nullptr);
    std::string out(size_t(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, s.data(), int(s.size()), out.data(), n, nullptr, nullptr);
    return out;
}

int64_t now_us() {
    static const int64_t freq = [] {
        LARGE_INTEGER f;
        QueryPerformanceFrequency(&f);
        return int64_t(f.QuadPart);
    }();
    LARGE_INTEGER c;
    QueryPerformanceCounter(&c);
    return int64_t(c.QuadPart / freq * 1000000 + (c.QuadPart % freq) * 1000000 / freq);
}

std::string local_stamp() {
    SYSTEMTIME t;
    GetLocalTime(&t);
    char buf[32];
    std::snprintf(buf, sizeof buf, "%04u%02u%02u_%02u%02u%02u", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute,
                  t.wSecond);
    return buf;
}

bool make_dirs(const std::string& s) {
    std::error_code ec;
    std::filesystem::create_directories(std::filesystem::path(widen(s)), ec);
    return std::filesystem::is_directory(std::filesystem::path(widen(s)), ec);
}

void remove_tree(const std::string& s) {
    std::error_code ec;
    std::filesystem::remove_all(std::filesystem::path(widen(s)), ec);
}

} // namespace bootleg::win
