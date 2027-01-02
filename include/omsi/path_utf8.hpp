#pragma once

#include <filesystem>
#include <string>
#include <string_view>
#include <system_error>

namespace omsi {

// UTF-8 text of a path. std::filesystem::path::string() converts through the ANSI code page
// on Windows and throws for characters it cannot map (OMSI content has Cyrillic, umlaut and
// CJK file names), so loaders use this for logs, cache keys and extension checks.
[[nodiscard]] inline std::string path_utf8(const std::filesystem::path& p) {
    const auto s = p.u8string();
    return std::string(s.begin(), s.end());
}

// The other way: a name as it came out of a file, a setting or a list. UTF-8 (what the .cfg readers give), else Windows'
// own code page, else Latin-1 (the names inside an .o3d). path(std::string) takes every text for the code page: "Straße.bmp"
// is then another file in the West and throws in a Chinese, Japanese or Korean Windows ("No mapping for the Unicode
// character exists in the target multi-byte code page").
[[nodiscard]] inline std::filesystem::path text_path(std::string_view s) {
#ifndef _WIN32
    // The game's files write "folder\\file"; only '/' separates folders here. Their texts come as UTF-8 from the readers.
    std::string p(s);
    for (char& c : p)
        if (c == '\\') c = '/';
    return std::filesystem::path(std::move(p));
#else
    bool ascii = true;
    for (const char c : s) ascii = ascii && static_cast<unsigned char>(c) < 0x80;
    if (ascii) return std::filesystem::path(s);
    try {
        return std::filesystem::path(std::u8string(s.begin(), s.end()));
    } catch (const std::system_error&) {
    }
    try {
        return std::filesystem::path(s);
    } catch (const std::system_error&) {
    }
    std::wstring w;
    for (const char c : s) w += static_cast<wchar_t>(static_cast<unsigned char>(c));
    return std::filesystem::path(w);
#endif
}

} // namespace omsi
