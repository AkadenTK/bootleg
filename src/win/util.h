// Small Windows helpers shared by the Windows-side code.
#pragma once
#include <windows.h>

#include <cstdint>
#include <string>
#include <string_view>

namespace bootleg::win {

std::wstring widen(const std::string& utf8);
std::string narrow(const std::wstring& wide);

// The client's text (core/text.h) to UTF-8, decoding Shift-JIS pairs with Windows' code page 932.
std::string game_text(std::string_view text);

// Microseconds on the performance counter.
int64_t now_us();

// "YYYYMMDD_HHMMSS" in local time.
std::string local_stamp();

// Creates a directory and its parents. True if it exists afterwards.
bool make_dirs(const std::string& utf8);

// Deletes a directory tree. Used only on bootleg's own buffer directories.
void remove_tree(const std::string& utf8);

} // namespace bootleg::win
