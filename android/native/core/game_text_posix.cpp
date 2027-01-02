// omsi::text (include/omsi/game_text.hpp) without Windows: the letters of the game's files. src/cfg/game_text.cpp asks
// Windows and its ICU; here the three pages the maps are written in (1250, 1251, 1252) are enough.
#include "omsi/game_text.hpp"

#include "omsi/utf8_win32.hpp"

namespace omsi::text {
namespace {
// the byte of a letter in the page; -1: it has none
int byte_of(char32_t c, unsigned page) {
    if (c < 0x80) return static_cast<int>(c);
    for (int b = 0x80; b < 0x100; ++b)
        if (omsi::detail::from_page(static_cast<unsigned char>(b), page) == c) return b;
    return -1;
}
// one like it without its accent, or its Latin letters; "": nothing alike
const char* alike(char32_t c) {
    static constexpr struct {
        char32_t from;
        const char* to;
    } k[] = {{U'А', "A"}, {U'Б', "B"}, {U'В', "V"}, {U'Г', "G"}, {U'Д', "D"}, {U'Е', "E"}, {U'Ж', "Zh"}, {U'З', "Z"}, {U'И', "I"}, {U'Й', "Y"},
             {U'К', "K"}, {U'Л', "L"}, {U'М', "M"}, {U'Н', "N"}, {U'О', "O"}, {U'П', "P"}, {U'Р', "R"}, {U'С', "S"}, {U'Т', "T"}, {U'У', "U"},
             {U'Ф', "F"}, {U'Х', "Kh"}, {U'Ц', "Ts"}, {U'Ч', "Ch"}, {U'Ш', "Sh"}, {U'Щ', "Shch"}, {U'Ъ', ""}, {U'Ы', "Y"}, {U'Ь', ""}, {U'Э', "E"},
             {U'Ю', "Yu"}, {U'Я', "Ya"}, {U'а', "a"}, {U'б', "b"}, {U'в', "v"}, {U'г', "g"}, {U'д', "d"}, {U'е', "e"}, {U'ж', "zh"}, {U'з', "z"},
             {U'и', "i"}, {U'й', "y"}, {U'к', "k"}, {U'л', "l"}, {U'м', "m"}, {U'н', "n"}, {U'о', "o"}, {U'п', "p"}, {U'р', "r"}, {U'с', "s"},
             {U'т', "t"}, {U'у', "u"}, {U'ф', "f"}, {U'х', "kh"}, {U'ц', "ts"}, {U'ч', "ch"}, {U'ш', "sh"}, {U'щ', "shch"}, {U'ъ', ""}, {U'ы', "y"},
             {U'ь', ""}, {U'э', "e"}, {U'ю', "yu"}, {U'я', "ya"}, {U'ё', "yo"}, {U'Ё', "Yo"}, {U'ß', "ss"}, {U'ł', "l"}, {U'Ł', "L"}, {U'đ', "d"},
             {U'Đ', "D"}, {U'ø', "o"}, {U'Ø', "O"}, {U'æ', "ae"}, {U'Æ', "Ae"}, {U'œ', "oe"}, {U'Œ', "Oe"}};
    for (const auto& e : k)
        if (e.from == c) return e.to;
    static constexpr struct {
        const char32_t* set;
        const char* to;
    } a[] = {{U"àáâãäåāăą", "a"}, {U"ÀÁÂÃÄÅĀĂĄ", "A"}, {U"çćčĉ", "c"}, {U"ÇĆČĈ", "C"}, {U"ď", "d"}, {U"Ď", "D"}, {U"èéêëēĕėęě", "e"},
             {U"ÈÉÊËĒĔĖĘĚ", "E"}, {U"ĝğġģ", "g"}, {U"ĜĞĠĢ", "G"}, {U"ìíîïĩīĭįı", "i"}, {U"ÌÍÎÏĨĪĬĮİ", "I"}, {U"ĺļľ", "l"}, {U"ĹĻĽ", "L"},
             {U"ñńņň", "n"}, {U"ÑŃŅŇ", "N"}, {U"òóôõöōŏő", "o"}, {U"ÒÓÔÕÖŌŎŐ", "O"}, {U"ŕŗř", "r"}, {U"ŔŖŘ", "R"}, {U"śŝşšș", "s"},
             {U"ŚŜŞŠȘ", "S"}, {U"ţťț", "t"}, {U"ŢŤȚ", "T"}, {U"ùúûüũūŭůűų", "u"}, {U"ÙÚÛÜŨŪŬŮŰŲ", "U"}, {U"ýÿ", "y"}, {U"ÝŸ", "Y"},
             {U"źżž", "z"}, {U"ŹŻŽ", "Z"}, {U"‘’‚", "'"}, {U"“”„«»", "\""}, {U"–—", "-"}};
    for (const auto& e : a)
        for (const char32_t* p = e.set; *p; ++p)
            if (*p == c) return e.to;
    return "";
}
template <class Fn>
void letters(const std::string& utf8, Fn fn) {
    const std::string s = is_valid_utf8(utf8) ? utf8 : acp_to_utf8(utf8);
    for (std::size_t i = 0; i < s.size();) fn(omsi::detail::next_utf8(s, i));
}
} // namespace

unsigned game_page() { return text_page(); }
std::string page_to_utf8(std::string_view bytes, unsigned page) {
    return page == 65001 ? std::string(bytes) : omsi::page_to_utf8(bytes, page);
}
bool fits(const std::string& utf8, unsigned page) {
    bool ok = true;
    letters(utf8, [&](char32_t c) { ok = ok && byte_of(c, page) >= 0; });
    return ok;
}
std::string utf8_to_page(const std::string& utf8, unsigned page) {
    std::string o;
    letters(utf8, [&](char32_t c) {
        if (const int b = byte_of(c, page); b >= 0) o += static_cast<char>(b);
        else o += alike(c);
    });
    return o;
}
std::string game_name(const std::string& utf8) { return page_to_utf8(utf8_to_page(utf8, game_page()), game_page()); }
std::string to_latin(const std::string& utf8) {
    std::string o;
    letters(utf8, [&](char32_t c) {
        if (c < 0x80) o += static_cast<char>(c);
        else o += alike(c);
    });
    return o;
}
unsigned page_of(std::string_view, unsigned usual) { return usual ? usual : game_page(); }

std::string decode(std::string_view b, Coding* how, unsigned usual) {
    Coding c;
    std::string out;
    if (b.size() >= 2 && b[0] == '\xFF' && b[1] == '\xFE') {
        c.kind = Coding::utf16;
        std::wstring w;
        for (std::size_t i = 2; i + 1 < b.size(); i += 2)
            w += static_cast<wchar_t>(static_cast<unsigned char>(b[i]) | (static_cast<unsigned char>(b[i + 1]) << 8));
        out = wide_to_utf8(w);
    } else if (b.size() >= 3 && b.substr(0, 3) == "\xEF\xBB\xBF") {
        c.kind = Coding::utf8_bom;
        out = std::string(b.substr(3));
    } else {
        bool high = false;
        for (const char x : b) high = high || static_cast<unsigned char>(x) >= 0x80;
        if (high && is_valid_utf8(b)) c.kind = Coding::utf8, out = std::string(b);
        else c.page = page_of(b, usual), out = high ? page_to_utf8(b, c.page) : std::string(b);
    }
    if (how) *how = c;
    return out;
}
std::string encode(const std::string& utf8, const Coding& how) {
    switch (how.kind) {
    case Coding::utf16: return "\xFF\xFE" + utf16le_bytes(utf8);
    case Coding::utf8_bom: return "\xEF\xBB\xBF" + utf8;
    case Coding::utf8: return utf8;
    default: return utf8_to_page(utf8, how.page ? how.page : game_page());
    }
}
std::string on_screen(const std::string& utf8) { return utf8; } // (Android orders and joins the letters itself)

} // namespace omsi::text
