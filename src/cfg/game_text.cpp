#include "omsi/game_text.hpp"

#include "omsi/utf8_win32.hpp"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <mutex>
#include <type_traits>
#include <unordered_map>
#include <vector>

#pragma comment(lib, "normaliz") // NormalizeString

namespace omsi::text {
namespace {

std::wstring wide(std::string_view s, unsigned page, bool strict = false) {
    const DWORD f = strict ? MB_ERR_INVALID_CHARS : 0;
    const int n = s.empty() ? 0 : MultiByteToWideChar(page, f, s.data(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring w(static_cast<std::size_t>((std::max)(0, n)), L'\0');
    if (n > 0) MultiByteToWideChar(page, f, s.data(), static_cast<int>(s.size()), w.data(), n);
    return w;
}
std::wstring from_utf8(const std::string& s) { return is_valid_utf8(s) ? wide(s, CP_UTF8) : wide(s, text_page()); }
bool ascii(std::string_view s) {
    return std::none_of(s.begin(), s.end(), [](char c) { return static_cast<unsigned char>(c) >= 0x80; });
}

// the letters (one, or the two halves of a high one) in the page; "" when it has not got them
std::string in_page(const wchar_t* w, int n, unsigned page) {
    char b[16];
    BOOL bad = FALSE;
    const bool utf = page == CP_UTF8;
    const int k = WideCharToMultiByte(page, utf ? 0 : WC_NO_BEST_FIT_CHARS, w, n, b, sizeof(b), nullptr, utf ? nullptr : &bad);
    return k > 0 && !bad ? std::string(b, static_cast<std::size_t>(k)) : std::string();
}

// ---- Windows' own ICU (Windows 10 1903 and later), taken when it is there ----
struct Icu {
    using UChar = wchar_t;
    void* latin = nullptr; // the transliterator
    void(__cdecl* trans)(const void*, UChar*, std::int32_t*, std::int32_t, std::int32_t, std::int32_t*, int*) = nullptr;
    std::int32_t(__cdecl* shape)(const UChar*, std::int32_t, UChar*, std::int32_t, std::uint32_t, int*) = nullptr;
    void*(__cdecl* bidi_open)() = nullptr;
    void(__cdecl* bidi_close)(void*) = nullptr;
    void(__cdecl* bidi_set)(void*, const UChar*, std::int32_t, std::uint8_t, std::uint8_t*, int*) = nullptr;
    std::int32_t(__cdecl* bidi_write)(void*, UChar*, std::int32_t, std::uint16_t, int*) = nullptr;
    std::mutex mu; // (a transliterator is not for two threads at once)
    Icu() {
        const HMODULE m = LoadLibraryExW(L"icu.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (!m) return;
        const auto get = [&](auto& f, const char* n) { f = reinterpret_cast<std::remove_reference_t<decltype(f)>>(GetProcAddress(m, n)); };
        void*(__cdecl* open)(const UChar*, std::int32_t, int, const UChar*, std::int32_t, void*, int*) = nullptr;
        get(open, "utrans_openU"), get(trans, "utrans_transUChars"), get(shape, "u_shapeArabic");
        get(bidi_open, "ubidi_open"), get(bidi_close, "ubidi_close"), get(bidi_set, "ubidi_setPara"), get(bidi_write, "ubidi_writeReordered");
        int e = 0;
        if (open && trans) latin = open(L"Any-Latin; Latin-ASCII", -1, 0, nullptr, -1, nullptr, &e);
        if (e > 0) latin = nullptr;
    }
    std::wstring to_latin(const std::wstring& s) {
        if (!latin || s.empty()) return {};
        std::vector<wchar_t> b(s.size() * 8 + 64);
        std::copy(s.begin(), s.end(), b.begin());
        std::int32_t n = static_cast<std::int32_t>(s.size()), lim = n;
        int e = 0;
        const std::lock_guard<std::mutex> lk(mu);
        trans(latin, b.data(), &n, static_cast<std::int32_t>(b.size()), 0, &lim, &e);
        return e > 0 ? std::wstring() : std::wstring(b.data(), static_cast<std::size_t>(n));
    }
};
Icu& icu() {
    static Icu* const i = new Icu; // (never closed: a thread may still be in it at the end)
    return *i;
}

// Cyrillic and Greek as a passenger reads them on a sign, not as a scholar writes them (ц "c", щ "s")
const char* by_hand(wchar_t c) {
    static const std::unordered_map<wchar_t, const char*> k{
        {L'\u0430', "a"}, {L'\u0431', "b"}, {L'\u0432', "v"}, {L'\u0433', "g"}, {L'\u0434', "d"}, {L'\u0435', "e"}, {L'\u0436', "zh"}, {L'\u0437', "z"},
        {L'\u0438', "i"}, {L'\u0439', "y"}, {L'\u043A', "k"}, {L'\u043B', "l"}, {L'\u043C', "m"}, {L'\u043D', "n"}, {L'\u043E', "o"}, {L'\u043F', "p"},
        {L'\u0440', "r"}, {L'\u0441', "s"}, {L'\u0442', "t"}, {L'\u0443', "u"}, {L'\u0444', "f"}, {L'\u0445', "h"}, {L'\u0446', "ts"}, {L'\u0447', "ch"},
        {L'\u0448', "sh"}, {L'\u0449', "sht"}, {L'\u044A', "a"}, {L'\u044B', "y"}, {L'\u044C', ""}, {L'\u044D', "e"}, {L'\u044E', "yu"}, {L'\u044F', "ya"},
        {L'\u0450', "e"}, {L'\u0451', "yo"}, {L'\u0452', "dj"}, {L'\u0453', "g"}, {L'\u0454', "ye"}, {L'\u0455', "dz"}, {L'\u0456', "i"}, {L'\u0457', "yi"},
        {L'\u0458', "j"}, {L'\u0459', "lj"}, {L'\u045A', "nj"}, {L'\u045B', "c"}, {L'\u045C', "k"}, {L'\u045D', "i"}, {L'\u045E', "u"}, {L'\u045F', "dz"}, {L'\u0491', "g"},
        {L'\u03B1', "a"}, {L'\u03B2', "v"}, {L'\u03B3', "g"}, {L'\u03B4', "d"}, {L'\u03B5', "e"}, {L'\u03B6', "z"}, {L'\u03B7', "i"}, {L'\u03B8', "th"},
        {L'\u03B9', "i"}, {L'\u03BA', "k"}, {L'\u03BB', "l"}, {L'\u03BC', "m"}, {L'\u03BD', "n"}, {L'\u03BE', "x"}, {L'\u03BF', "o"}, {L'\u03C0', "p"},
        {L'\u03C1', "r"}, {L'\u03C2', "s"}, {L'\u03C3', "s"}, {L'\u03C4', "t"}, {L'\u03C5', "y"}, {L'\u03C6', "f"}, {L'\u03C7', "ch"}, {L'\u03C8', "ps"}, {L'\u03C9', "o"},
        {L'\u03AC', "a"}, {L'\u03AD', "e"}, {L'\u03AE', "i"}, {L'\u03AF', "i"}, {L'\u03CC', "o"}, {L'\u03CD', "y"}, {L'\u03CE', "o"}, {L'\u03CA', "i"}, {L'\u03CB', "y"}, {L'\u0390', "i"}, {L'\u03B0', "y"},
        {L'\u00DF', "ss"}, {L'\u00E6', "ae"}, {L'\u0153', "oe"}, {L'\u00F8', "o"}, {L'\u0142', "l"}, {L'\u0111', "d"}, {L'\u0131', "i"}, {L'\u00FE', "th"}, {L'\u00F0', "d"}, {L'\u0127', "h"}, {L'\u014B', "ng"},
        {L'\u2018', "'"}, {L'\u2019', "'"}, {L'\u201A', "'"}, {L'\u201C', "\""}, {L'\u201D', "\""}, {L'\u201E', "\""}, {L'\u00AB', "\""}, {L'\u00BB', "\""},
        {L'\u2010', "-"}, {L'\u2011', "-"}, {L'\u2012', "-"}, {L'\u2013', "-"}, {L'\u2014', "-"}, {L'\u2015', "-"}, {L'\u2212', "-"}, {L'\u2026', "..."}, {L'\u00B7', "-"}, {L'\u2022', "-"},
        {L'\u2116', "No."}, {L'\u20AC', "EUR"}, {L'\u00BA', "o"}, {L'\u00AA', "a"}, {L'\u00BF', ""}, {L'\u00A1', ""}, {L'\u00B0', "o"}, {L'\u2192', ">"}, {L'\u2190', "<"}};
    const auto it = k.find(c);
    return it == k.end() ? nullptr : it->second;
}
bool upper(wchar_t c) { return IsCharUpperW(c) != FALSE; }

bool nothing_to_see(wchar_t c) { // marks of direction, joiners, variants of an emoji
    return (c >= 0x200B && c <= 0x200F) || (c >= 0x202A && c <= 0x202E) || (c >= 0x2060 && c <= 0x206F) || (c >= 0xFE00 && c <= 0xFE0F) || c == 0xFEFF || c == 0x00AD;
}

// one letter that is not in the page, with those it has (caps: the letters beside it are capitals)
std::string alike(const std::wstring& one, unsigned page, bool caps) {
    if (one.size() == 1 && nothing_to_see(one[0])) return {};
    const auto as = [&](std::string s, bool big) {
        if (!big || s.empty()) return s;
        for (std::size_t i = 0; i < (caps ? s.size() : 1); ++i)
            if (s[i] >= 'a' && s[i] <= 'z') s[i] = static_cast<char>(s[i] - 32);
        return s;
    };
    if (one.size() == 1) {
        wchar_t l = one[0];
        CharLowerBuffW(&l, 1);
        if (const char* s = by_hand(l)) return as(s, upper(one[0]));
        // the letter without its accents
        wchar_t d[16];
        if (const int n = NormalizeString(NormalizationKD, one.data(), 1, d, 16); n > 0 && !(n == 1 && d[0] == one[0])) {
            std::string o;
            bool all = true;
            for (int i = 0; i < n; ++i) {
                if ((d[i] >= 0x300 && d[i] <= 0x36F) || nothing_to_see(d[i])) continue;
                std::string p = in_page(d + i, 1, page);
                if (p.empty()) {
                    wchar_t q = d[i];
                    CharLowerBuffW(&q, 1);
                    if (const char* s = by_hand(q)) p = as(s, upper(d[i]));
                    else all = false;
                }
                o += p;
            }
            if (all && !o.empty()) return o;
        }
    }
    return {};
}

std::string convert(const std::string& utf8, unsigned page) {
    std::wstring w = from_utf8(utf8);
    { // (an accent written apart, as macOS does, is the same letter)
        const int n = w.empty() ? 0 : NormalizeString(NormalizationC, w.data(), static_cast<int>(w.size()), nullptr, 0);
        std::wstring c(static_cast<std::size_t>((std::max)(0, n)), L'\0');
        const int k = n > 0 ? NormalizeString(NormalizationC, w.data(), static_cast<int>(w.size()), c.data(), n) : 0;
        if (k > 0) c.resize(static_cast<std::size_t>(k)), w = std::move(c);
    }
    std::string o;
    std::wstring rest; // what neither the page nor the tables have: all together, a word at a time
    const auto end_rest = [&] {
        if (rest.empty()) return;
        std::string t;
        for (const wchar_t c : icu().to_latin(rest))
            if (c < 0x80) t += static_cast<char>(c);
        while (!t.empty() && t.back() == ' ') t.pop_back();
        if (t.empty()) // (an emoji, or a Windows without ICU: its number, so that two names stay two)
            for (std::size_t i = 0; i < rest.size(); ++i) {
                char b[16];
                unsigned c = rest[i];
                if (c >= 0xD800 && c < 0xDC00 && i + 1 < rest.size()) c = 0x10000 + ((c - 0xD800) << 10) + (rest[++i] - 0xDC00u);
                if (c < 0x20 || c == ' ') continue;
                std::snprintf(b, sizeof(b), "u%X", c);
                t += b;
            }
        else if (t[0] >= 'a' && t[0] <= 'z') t[0] = static_cast<char>(t[0] - 32);
        if (!o.empty() && static_cast<unsigned char>(o.back()) > ' ' && std::isalnum(static_cast<unsigned char>(o.back()))) o += ' ';
        o += t;
        rest.clear();
    };
    for (std::size_t i = 0; i < w.size(); ++i) {
        const bool pair = w[i] >= 0xD800 && w[i] < 0xDC00 && i + 1 < w.size() && w[i + 1] >= 0xDC00 && w[i + 1] < 0xE000;
        const std::wstring one = w.substr(i, pair ? 2 : 1);
        const bool caps = (i + 1 < w.size() && upper(w[i + 1])) || (i > 0 && upper(w[i - 1]) && (i + 1 >= w.size() || !IsCharLowerW(w[i + 1])));
        i += pair;
        if (const std::string p = in_page(one.data(), static_cast<int>(one.size()), page); !p.empty()) {
            // (blanks and points between two words of the rest go with them)
            end_rest();
            o += p;
            continue;
        }
        if (!pair && (nothing_to_see(one[0]) || (one[0] >= 0xDC00 && one[0] < 0xE000))) continue;
        const std::string s = alike(one, page, caps);
        wchar_t l = one[0];
        CharLowerBuffW(&l, 1);
        if (!s.empty() || (!pair && by_hand(l))) end_rest(), o += s;
        else rest += one;
    }
    end_rest();
    return o;
}

// ---- which code page ----
// How usual each letter is in names of streets and stops, from the most to the least; what is not there counts against
struct Script {
    unsigned page;
    const wchar_t* often;
    const wchar_t* seldom;
    bool pairs; // two bytes a letter
};
const Script kScripts[] = {
    {1251, L"\u043E\u0430\u0435\u0438\u043D\u0442\u0440\u0441\u043B\u0432\u043A", L"\u043C\u0434\u043F\u0443\u044F\u044B\u044C\u0433\u0437\u0431\u0447\u0439\u0445\u0436\u0448\u044E\u0446\u0449\u044D\u0444\u044A\u0451\u0456\u0457\u0454\u0491\u0458\u0459\u045A\u045B\u0452\u045F\u045E\u2116", false},
    {1253, L"\u03B1\u03BF\u03B9\u03B5\u03C4\u03C3\u03BD\u03B7\u03C5\u03C1\u03BA\u03BB\u03C2", L"\u03C0\u03BC\u03C9\u03B3\u03B4\u03C7\u03B8\u03C6\u03B2\u03BE\u03B6\u03C8\u03AC\u03AD\u03AE\u03AF\u03CC\u03CD\u03CE\u03CA\u03CB\u0390\u03B0", false},
    {1255, L"\u05D9\u05D5\u05D4\u05DC\u05D0\u05E8\u05DE\u05D1\u05EA", L"\u05E9\u05E0\u05DB\u05D3\u05D7\u05E7\u05E4\u05E1\u05D2\u05E2\u05E6\u05D6\u05D8\u05DD\u05DF\u05DA\u05E3\u05E5", false},
    {1256, L"\u0627\u0644\u064A\u0648\u062A\u0646\u0645\u0631\u0633\u062F\u0628\u0629", L"\u0647\u0639\u0641\u0642\u0643\u062D\u062C\u062E\u0634\u0635\u0637\u0636\u0632\u0630\u062B\u0623\u0621\u0625\u063A\u0638\u0626\u0649\u0624\u0622\u067E\u0686\u0698\u06AF\u06A9\u060C", false},
    {874, L"\u0E32\u0E19\u0E23\u0E01\u0E2D\u0E40\u0E07\u0E21\u0E22\u0E25\u0E27\u0E17\u0E2A\u0E48\u0E49", L"\u0E14\u0E15\u0E30\u0E1B\u0E1A\u0E04\u0E2B\u0E41\u0E08\u0E1E\u0E0A\u0E02\u0E43\u0E44\u0E1C\u0E42\u0E34\u0E35\u0E38\u0E39\u0E31\u0E33\u0E47\u0E37\u0E4C\u0E16\u0E18\u0E13\u0E0B\u0E1F\u0E20\u0E1D\u0E28\u0E29\u0E0D\u0E36\u0E46\u0E2E\u0E10\u0E0E\u0E0F\u0E1E\u0E2F", false},
    {932, L"\u99C5\u524D\u753A\u5C71\u7530\u4E2D\u5927\u5C0F\u5DDD\u672C\u6771\u897F\u5357\u5317\u6A4B\u5712\u5B66\u6821\u5E02\u5F79\u6240\u75C5\u9662\u516C\u65B0\u5BBF\u6751\u539F\u91CE\u6D5C\u6E2F\u4EAC\u5165\u53E3\u4E0A\u4E0B\u901A\u795E\u793E\u5BFA\u4E09\u4E00\u4E8C\u5CF6\u5E83\u6238\u5009", L"", true},
    {936, L"\u8DEF\u7AD9\u8857\u5927\u4E2D\u4E1C\u897F\u5357\u5317\u65B0\u516C\u56ED\u5B66\u9662\u6865\u57CE\u533A\u5E7F\u573A\u8F66\u706B\u6C7D\u592E\u5BA2\u8FD0\u4EBA\u6C11\u5E02\u533B\u6821\u5C0F\u6751\u53E3\u95E8\u6D77\u5C71\u6C5F\u5B89\u5C71\u5149\u5730\u94C1\u4E00\u4E8C\u4E09\u56FD\u9053\u4E0A\u4E0B\u82B1\u7EBF\u6CB3\u6E56\u91D1\u5DE5\u4E1A\u82D1\u65B9\u5E73", L"", true},
    {950, L"\u8DEF\u7AD9\u8857\u5927\u4E2D\u6771\u897F\u5357\u5317\u65B0\u516C\u5712\u5B78\u9662\u6A4B\u57CE\u5340\u5EE3\u5834\u8ECA\u706B\u6C7D\u592E\u5BA2\u904B\u4EBA\u6C11\u5E02\u91AB\u6821\u5C0F\u6751\u53E3\u9580\u6D77\u5C71\u6C5F\u5B89\u5149\u5730\u9435\u4E00\u4E8C\u4E09\u570B\u9053\u4E0A\u4E0B\u82B1\u7DDA\u6CB3\u6E56\u91D1\u5DE5\u696D\u82D1\u65B9\u5E73\u7E3D\u8F49\u81FA\u7063", L"", true},
};
double score(std::string_view s, const Script& k) { // for each byte that is not ASCII: 1 is as good as it gets
    const std::wstring w = wide(s, k.page, true);
    if (w.empty()) return -9;
    double t = 0, n = 0;
    wchar_t before = 0;
    for (const wchar_t c : w) {
        const double had = before != 0 ? 1.0 : 0.0;
        if (c < 0x80) {
            before = 0;
            continue;
        }
        const double by = k.pairs ? 2 : 1;
        n += by;
        wchar_t l = c;
        CharLowerBuffW(&l, 1);
        if (k.page == 949) t += c >= 0xAC00 && c < 0xD7A4 ? 2 * 0.8 : -2 * 0.5;
        else if (std::wcschr(k.often, l)) t += by;
        else if (k.seldom[0] && std::wcschr(k.seldom, l)) t += 0.6;
        else if (k.page == 932 && c >= 0x3041 && c <= 0x30FE) t += 2 * 0.95;
        else if (k.page == 932 && c >= 0xFF61 && c <= 0xFF9F) n -= 1, t -= 0.5; // (half width kana: one byte, and rare)
        else if (k.pairs && ((c >= 0x4E00 && c < 0xA000) || (c >= 0x3000 && c < 0x3020) || (c >= 0xFF01 && c < 0xFF5F))) t += 2 * 0.35;
        else t -= by;
        if (had > 0 && l != c && !IsCharUpperW(before)) t -= 0.8; // (a capital in the middle of a word)
        before = c;
    }
    return n > 0 ? t / n : -9;
}

bool letter(unsigned char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= 0xC0 && c != 0xD7 && c != 0xF7); }
bool plain_letter(unsigned char c) { return c < 0x80 && letter(c); }

} // namespace

unsigned game_page() { return GetACP(); }

std::string page_to_utf8(std::string_view b, unsigned page) { return ascii(b) ? std::string(b) : wide_to_utf8(wide(b, page)); }

bool fits(const std::string& u8, unsigned page) {
    if (ascii(u8) || page == CP_UTF8) return true;
    const std::wstring w = from_utf8(u8);
    BOOL bad = FALSE;
    const int n = WideCharToMultiByte(page, WC_NO_BEST_FIT_CHARS, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, &bad);
    if (n <= 0 || bad) return false;
    std::string b(static_cast<std::size_t>(n), '\0');
    WideCharToMultiByte(page, WC_NO_BEST_FIT_CHARS, w.data(), static_cast<int>(w.size()), b.data(), n, nullptr, nullptr);
    return wide(b, page) == w;
}

std::string utf8_to_page(const std::string& u8, unsigned page) {
    if (ascii(u8)) return u8;
    if (page == CP_UTF8) return is_valid_utf8(u8) ? u8 : wide_to_utf8(from_utf8(u8));
    if (fits(u8, page)) {
        const std::wstring w = from_utf8(u8);
        std::string b(static_cast<std::size_t>(WideCharToMultiByte(page, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr)), '\0');
        WideCharToMultiByte(page, 0, w.data(), static_cast<int>(w.size()), b.data(), static_cast<int>(b.size()), nullptr, nullptr);
        return b;
    }
    return convert(u8, page);
}
std::string game_name(const std::string& u8) { return ascii(u8) ? u8 : page_to_utf8(utf8_to_page(u8, game_page()), game_page()); }
std::string to_latin(const std::string& u8) { return ascii(u8) ? u8 : convert(u8, 20127); }

unsigned page_of(std::string_view s, unsigned usual) {
    if (!usual) usual = game_page();
    if (usual == CP_UTF8) usual = text_page(); // (asked only for what is no UTF-8)
    std::size_t high = 0, run = 0, in_runs = 0, alone = 0;
    std::size_t polish = 0, inside = 0, turkish = 0, icelandic = 0;
    const auto at = [&](std::size_t i) { return i < s.size() ? static_cast<unsigned char>(s[i]) : 0u; };
    for (std::size_t i = 0; i <= s.size(); ++i) {
        const unsigned c = at(i);
        if (c >= 0x80) {
            ++high, ++run;
            const bool was = i > 0 && letter(static_cast<unsigned char>(at(i - 1))), then = letter(static_cast<unsigned char>(at(i + 1)));
            if (was || then) {
                // letters of Central Europe where the western page has signs no word has inside: ³ ¹ ¿ ¾ Ÿ
                if (was && (c == 0xB3 || c == 0xB9 || c == 0xBF || c == 0xBE || (c == 0x9F && then))) polish += then ? 2 : 1, inside += then;
                if (!was && then && (c == 0xA3 || c == 0xAF)) ++polish; // £ ¯
                if (c == 0xFE || c == 0xF0 || c == 0xFD || c == 0xDD || c == 0xDE || c == 0xD0) ++turkish;
                if (c == 0xE6 || c == 0xE1 || c == 0xED || c == 0xFA || c == 0xC1 || c == 0xCD || c == 0xE3 || c == 0xF5) ++icelandic;
            }
            continue;
        }
        if (run >= 3) in_runs += run;
        else if (run == 1 && ((i >= 2 && plain_letter(static_cast<unsigned char>(at(i - 2)))) || plain_letter(static_cast<unsigned char>(c)))) ++alone;
        run = 0;
    }
    if (high == 0) return usual;
    if (in_runs >= 4 && in_runs * 2 >= high) { // words with no Latin letter
        std::string_view part = s.substr(0, 200000);
        unsigned best = usual;
        double top = 0.45;
        const auto look = [&](const Script& k) {
            const double v = score(part, k) + (k.page == usual ? 0.15 : 0.0);
            if (v > top) top = v, best = k.page;
        };
        for (const auto& k : kScripts) look(k);
        look({949, L"", L"", true});
        return best;
    }
    if (usual == 1252) {
        if (inside > 0 && polish >= 2 && polish > turkish) return 1250;
        if (turkish >= 1 && icelandic == 0) return 1254;
        return usual;
    }
    // accents one by one among Latin letters, on a PC of another alphabet
    static constexpr unsigned kOther[] = {874, 932, 936, 949, 950, 1251, 1253, 1255, 1256};
    if (alone * 2 >= high && std::find(std::begin(kOther), std::end(kOther), usual) != std::end(kOther)) return inside > 0 && polish >= 2 ? 1250 : turkish && !icelandic ? 1254 : 1252;
    return usual;
}

std::string decode(std::string_view b, Coding* how, unsigned usual) {
    Coding c;
    std::string o;
    const auto at = [&](std::size_t i) { return i < b.size() ? static_cast<unsigned char>(b[i]) : 0u; };
    if (at(0) == 0xFF && at(1) == 0xFE) {
        c.kind = Coding::utf16;
        std::wstring w((b.size() - 2) / 2, L'\0');
        if (!w.empty()) std::memcpy(w.data(), b.data() + 2, w.size() * 2);
        o = wide_to_utf8(w);
    } else if (at(0) == 0xEF && at(1) == 0xBB && at(2) == 0xBF) {
        c.kind = Coding::utf8_bom;
        o = b.substr(3);
    } else if (ascii(b)) {
        c.page = usual ? usual : game_page();
        o = b;
    } else if (!wide(b, CP_UTF8, true).empty()) {
        c.kind = Coding::utf8;
        o = b;
    } else {
        c.page = page_of(b, usual);
        o = page_to_utf8(b, c.page);
    }
    if (how) *how = c;
    return o;
}

std::string encode(const std::string& u8, const Coding& how) {
    switch (how.kind) {
    case Coding::utf8: return u8;
    case Coding::utf8_bom: return "\xEF\xBB\xBF" + u8;
    case Coding::utf16: {
        const std::wstring w = from_utf8(u8);
        std::string o = "\xFF\xFE";
        o.append(reinterpret_cast<const char*>(w.data()), w.size() * 2);
        return o;
    }
    default: break;
    }
    return utf8_to_page(u8, how.page ? how.page : game_page());
}

std::string on_screen(const std::string& u8) {
    // (the lead bytes of U+0590..U+08FF, and of the forms already joined)
    bool rtl = false;
    for (const char ch : u8) {
        const auto c = static_cast<unsigned char>(ch);
        rtl = rtl || (c >= 0xD6 && c <= 0xDF) || c == 0xE0;
    }
    if (!rtl || !is_valid_utf8(u8)) return u8;
    static std::mutex mu;
    static std::unordered_map<std::string, std::string> had;
    {
        const std::lock_guard<std::mutex> lk(mu);
        if (const auto it = had.find(u8); it != had.end()) return it->second;
    }
    Icu& i = icu();
    std::wstring w = wide(u8, CP_UTF8);
    const auto of_rtl = [](wchar_t c) { return (c >= 0x590 && c < 0x900) || (c >= 0xFB1D && c < 0xFDFE) || (c >= 0xFE70 && c < 0xFEFF); };
    std::string out = u8;
    if (std::any_of(w.begin(), w.end(), of_rtl) && i.bidi_open && i.bidi_close && i.bidi_set && i.bidi_write) {
        int e = 0;
        if (i.shape) {
            std::wstring s(w.size() * 2 + 8, L'\0');
            // letters joined (8), lam-alef in one, the length free (0), the text in the order of reading (0)
            const auto n = i.shape(w.data(), static_cast<std::int32_t>(w.size()), s.data(), static_cast<std::int32_t>(s.size()), 8u, &e);
            if (e <= 0 && n > 0) s.resize(static_cast<std::size_t>(n)), w = std::move(s);
        }
        out.clear();
        for (std::size_t a = 0; a <= w.size();) { // line by line
            const std::size_t z = (std::min)(w.find(L'\n', a), w.size());
            const std::wstring line = w.substr(a, z - a);
            std::wstring s(line.size() * 2 + 8, L'\0');
            void* b = i.bidi_open();
            e = 0;
            i.bidi_set(b, line.data(), static_cast<std::int32_t>(line.size()), 0xFE, nullptr, &e); // (the side of its first letter)
            const auto n = e > 0 ? 0 : i.bidi_write(b, s.data(), static_cast<std::int32_t>(s.size()), 2 | 8, &e); // (brackets turned round, marks of direction out)
            i.bidi_close(b);
            out += wide_to_utf8(e <= 0 && n > 0 ? s.substr(0, static_cast<std::size_t>(n)) : line);
            if (z < w.size()) out += '\n';
            a = z + 1;
        }
    }
    const std::lock_guard<std::mutex> lk(mu);
    if (had.size() > 4000) had.clear();
    return had[u8] = out;
}

} // namespace omsi::text
