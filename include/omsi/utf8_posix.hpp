#pragma once
// utf8_win32.hpp where there is no windows.h (Android). Same names, same results: wchar_t has 32 bits here, so what goes
// into the game's UTF-16 files is encoded by hand, and a path is UTF-8 text with '/' between its folders. The page of the
// 8-bit texts is the western one (1252) unless the user says otherwise (set_text_page: 1250, 1251).

#include <array>
#include <atomic>
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>

namespace omsi {

using UINT = unsigned int;

[[nodiscard]] inline bool is_valid_utf8(std::string_view s) {
    const auto* p = reinterpret_cast<const unsigned char*>(s.data());
    std::size_t i = 0;
    while (i < s.size()) {
        const unsigned char c = p[i];
        if (c <= 0x7F) {
            ++i;
            continue;
        }
        std::size_t need = 0;
        if ((c & 0xE0) == 0xC0) need = 1;
        else if ((c & 0xF0) == 0xE0) need = 2;
        else if ((c & 0xF8) == 0xF0) need = 3;
        else return false;
        if (i + need >= s.size()) return false;
        for (std::size_t j = 1; j <= need; ++j)
            if ((p[i + j] & 0xC0) != 0x80) return false;
        i += need + 1;
    }
    return true;
}

namespace detail {
inline std::atomic<UINT>& text_page_ref() {
    static std::atomic<UINT> page{1252};
    return page;
}
// 0x80..0x9F and, for the eastern pages, 0xA0..0xFF
inline constexpr std::array<std::uint16_t, 32> k1252{
    0x20AC, 0x81, 0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021, 0x02C6, 0x2030, 0x0160, 0x2039, 0x0152, 0x8D, 0x017D, 0x8F,
    0x90, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014, 0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0x9D, 0x017E, 0x0178};
inline constexpr std::array<std::uint16_t, 128> k1250{
    0x20AC, 0x81, 0x201A, 0x83, 0x201E, 0x2026, 0x2020, 0x2021, 0x88, 0x2030, 0x0160, 0x2039, 0x015A, 0x0164, 0x017D, 0x0179,
    0x90, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014, 0x98, 0x2122, 0x0161, 0x203A, 0x015B, 0x0165, 0x017E, 0x017A,
    0x00A0, 0x02C7, 0x02D8, 0x0141, 0x00A4, 0x0104, 0x00A6, 0x00A7, 0x00A8, 0x00A9, 0x015E, 0x00AB, 0x00AC, 0x00AD, 0x00AE, 0x017B,
    0x00B0, 0x00B1, 0x02DB, 0x0142, 0x00B4, 0x00B5, 0x00B6, 0x00B7, 0x00B8, 0x0105, 0x015F, 0x00BB, 0x013D, 0x02DD, 0x013E, 0x017C,
    0x0154, 0x00C1, 0x00C2, 0x0102, 0x00C4, 0x0139, 0x0106, 0x00C7, 0x010C, 0x00C9, 0x0118, 0x00CB, 0x011A, 0x00CD, 0x00CE, 0x010E,
    0x0110, 0x0143, 0x0147, 0x00D3, 0x00D4, 0x0150, 0x00D6, 0x00D7, 0x0158, 0x016E, 0x00DA, 0x0170, 0x00DC, 0x00DD, 0x0162, 0x00DF,
    0x0155, 0x00E1, 0x00E2, 0x0103, 0x00E4, 0x013A, 0x0107, 0x00E7, 0x010D, 0x00E9, 0x0119, 0x00EB, 0x011B, 0x00ED, 0x00EE, 0x010F,
    0x0111, 0x0144, 0x0148, 0x00F3, 0x00F4, 0x0151, 0x00F6, 0x00F7, 0x0159, 0x016F, 0x00FA, 0x0171, 0x00FC, 0x00FD, 0x0163, 0x02D9};
inline constexpr std::array<std::uint16_t, 64> k1251{
    0x0402, 0x0403, 0x201A, 0x0453, 0x201E, 0x2026, 0x2020, 0x2021, 0x20AC, 0x2030, 0x0409, 0x2039, 0x040A, 0x040C, 0x040B, 0x040F,
    0x0452, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014, 0x98, 0x2122, 0x0459, 0x203A, 0x045A, 0x045C, 0x045B, 0x045F,
    0x00A0, 0x040E, 0x045E, 0x0408, 0x00A4, 0x0490, 0x00A6, 0x00A7, 0x0401, 0x00A9, 0x0404, 0x00AB, 0x00AC, 0x00AD, 0x00AE, 0x0407,
    0x00B0, 0x00B1, 0x0406, 0x0456, 0x0491, 0x00B5, 0x00B6, 0x00B7, 0x0451, 0x2116, 0x0454, 0x00BB, 0x0458, 0x0405, 0x0455, 0x0457};

inline char32_t from_page(unsigned char c, UINT page) {
    if (c < 0x80) return c;
    if (page == 1250) return k1250[c - 0x80];
    if (page == 1251) return c >= 0xC0 ? static_cast<char32_t>(0x0410 + (c - 0xC0)) : k1251[c - 0x80];
    return c < 0xA0 ? k1252[c - 0x80] : c;
}
inline void put_utf8(std::string& o, char32_t c) {
    if (c < 0x80) o += static_cast<char>(c);
    else if (c < 0x800) o += static_cast<char>(0xC0 | (c >> 6)), o += static_cast<char>(0x80 | (c & 0x3F));
    else if (c < 0x10000)
        o += static_cast<char>(0xE0 | (c >> 12)), o += static_cast<char>(0x80 | ((c >> 6) & 0x3F)),
            o += static_cast<char>(0x80 | (c & 0x3F));
    else
        o += static_cast<char>(0xF0 | (c >> 18)), o += static_cast<char>(0x80 | ((c >> 12) & 0x3F)),
            o += static_cast<char>(0x80 | ((c >> 6) & 0x3F)), o += static_cast<char>(0x80 | (c & 0x3F));
}
inline char32_t next_utf8(std::string_view s, std::size_t& i) { // (of valid UTF-8)
    const auto at = [&](std::size_t k) { return static_cast<unsigned char>(s[k]); };
    const unsigned char c = at(i);
    if (c < 0x80) return ++i, c;
    const int n = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : 1;
    char32_t v = c & (0x3F >> n);
    for (int k = 1; k <= n; ++k) v = (v << 6) | (at(i + static_cast<std::size_t>(k)) & 0x3F);
    i += static_cast<std::size_t>(n) + 1;
    return v;
}
} // namespace detail

[[nodiscard]] inline UINT text_page() { return detail::text_page_ref().load(std::memory_order_relaxed); }
inline void set_text_page(UINT page) { detail::text_page_ref().store(page); }

[[nodiscard]] inline std::string page_to_utf8(std::string_view s, UINT page) {
    std::string o;
    o.reserve(s.size() + s.size() / 8);
    for (const char c : s) detail::put_utf8(o, detail::from_page(static_cast<unsigned char>(c), page));
    return o;
}
[[nodiscard]] inline std::string acp_to_utf8(const std::string& acp) { return page_to_utf8(acp, text_page()); }

[[nodiscard]] inline std::wstring utf8_to_wide(const std::string& s) {
    const std::string conv = is_valid_utf8(s) ? std::string() : acp_to_utf8(s);
    const std::string_view v = conv.empty() ? std::string_view(s) : std::string_view(conv);
    std::wstring w;
    w.reserve(v.size());
    for (std::size_t i = 0; i < v.size();) w += static_cast<wchar_t>(detail::next_utf8(v, i));
    return w;
}
[[nodiscard]] inline std::string wide_to_utf8(const std::wstring& w) {
    std::string o;
    o.reserve(w.size());
    for (std::size_t i = 0; i < w.size(); ++i) {
        auto c = static_cast<char32_t>(w[i]);
        // (units of a UTF-16 file put one by one into the string: join the halves)
        if (c >= 0xD800 && c < 0xDC00 && i + 1 < w.size() && static_cast<char32_t>(w[i + 1]) >= 0xDC00 &&
            static_cast<char32_t>(w[i + 1]) < 0xE000)
            c = 0x10000 + ((c - 0xD800) << 10) + (static_cast<char32_t>(w[++i]) - 0xDC00);
        detail::put_utf8(o, c);
    }
    return o;
}

[[nodiscard]] inline std::string utf16le_bytes(const std::string& s) {
    std::string o;
    o.reserve(s.size() * 2);
    const auto unit = [&](char32_t u) { o += static_cast<char>(u & 0xFF), o += static_cast<char>((u >> 8) & 0xFF); };
    for (const wchar_t ch : utf8_to_wide(s)) {
        const auto c = static_cast<char32_t>(ch);
        if (c < 0x10000) unit(c);
        else unit(0xD800 + ((c - 0x10000) >> 10)), unit(0xDC00 + ((c - 0x10000) & 0x3FF));
    }
    return o;
}

[[nodiscard]] inline std::string path_text(const std::filesystem::path& p) { return p.native(); }

[[nodiscard]] inline std::string repair_omsi_path_mojibake(const std::string& path) {
    const std::wstring w = utf8_to_wide(path);
    std::string raw;
    raw.reserve(w.size());
    for (const wchar_t ch : w) {
        if (static_cast<char32_t>(ch) > 0xFF) return path;
        raw.push_back(static_cast<char>(static_cast<unsigned char>(ch)));
    }
    return raw != path && is_valid_utf8(raw) ? raw : path;
}

[[nodiscard]] inline std::filesystem::path join_omsi_path(const std::filesystem::path& root, const std::string& rel_utf8) {
    if (rel_utf8.empty()) return root;
    std::string rel = is_valid_utf8(rel_utf8) ? rel_utf8 : acp_to_utf8(rel_utf8);
    for (char& c : rel)
        if (c == '\\') c = '/';
    // ("\Sceneryobjects\x.sco" and a Windows drive of another PC are not absolute paths of this phone)
    if (rel.size() > 2 && rel[1] == ':') rel.erase(0, 2);
    if (rel.rfind(root.native(), 0) == 0) return std::filesystem::path(rel);
    rel.erase(0, rel.find_first_not_of('/') == std::string::npos ? rel.size() : rel.find_first_not_of('/'));
    return root / rel;
}

} // namespace omsi
