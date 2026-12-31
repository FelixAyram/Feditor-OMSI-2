#pragma once
// The letters of the game's files, whatever the country.
//
// What Omsi.exe does (seen in it): global.cfg, the tiles (.map) and the depot files (.hof) are read as UTF-16 when they
// begin with FF FE, and byte by byte (each one the letter of that number, U+0000..U+00FF) when they do not. The
// timetables (TTData: .ttr .ttp .ttl Busstops.cfg StnLinks.cfg) are always read in the code page of the PC's Windows:
// UTF-16 or UTF-8 there is garbage to the game. In the editor every text is UTF-8.
#include <string>
#include <string_view>

namespace omsi::text {

[[nodiscard]] unsigned game_page(); // Windows' ANSI code page: the one the game reads and writes its timetables in

[[nodiscard]] std::string page_to_utf8(std::string_view bytes, unsigned page);
[[nodiscard]] bool fits(const std::string& utf8, unsigned page); // every letter of it is in that page, as it is

// UTF-8 to a code page. A letter the page has not is written with others that read alike (Централна гара: Tsentralna
// gara), never with "?".
[[nodiscard]] std::string utf8_to_page(const std::string& utf8, unsigned page);
// The same, left in UTF-8: a name as it will be in all of the game's files (so that a stop is called the same in the
// tile, which could take any letter, and in the timetable, which cannot).
[[nodiscard]] std::string game_name(const std::string& utf8);
[[nodiscard]] std::string to_latin(const std::string& utf8); // only ASCII

// The code page of a text without a mark, from the letters it would have in each; `usual` (0: game_page()) unless
// another one is clear, so that a western text with some accents never changes.
[[nodiscard]] unsigned page_of(std::string_view bytes, unsigned usual = 0);

// A whole file, and how it was written, to write it back the same
struct Coding {
    enum Kind { ansi, utf8, utf8_bom, utf16 } kind = ansi;
    unsigned page = 0;
};
[[nodiscard]] std::string decode(std::string_view bytes, Coding* how = nullptr, unsigned usual = 0);
[[nodiscard]] std::string encode(const std::string& utf8, const Coding& how);

// For the screen, which draws letter after letter from left to right: Hebrew and Arabic in the order they are read in,
// the Arabic ones joined. Any other text comes back as it is.
[[nodiscard]] std::string on_screen(const std::string& utf8);

} // namespace omsi::text
