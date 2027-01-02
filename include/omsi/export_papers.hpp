#pragma once
// What goes beside a map taken to another game (ETS2, BeamNG): the conditions whoever made it agreed to, what was put in
// place of things, and where its bus stops are.

#include "omsi/path_utf8.hpp"
#include "ui/i18n.hpp"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <tuple>
#include <vector>

namespace omsi::export_papers {

struct Stop {
    std::string name;
    double x = 0, y = 0, z = 0; // in the game's own axes
};
struct Papers {
    std::map<std::tuple<std::string, std::string, std::string>, int> lost; // what, which one, why (translated) -> how many
    std::vector<Stop> stops;
};

// The window asks to agree to these before it makes anything (Spanish: each goes through tr_lit).
inline constexpr const char* kConditions[] = {
    "Los objetos, las calles y las texturas del mapa son de sus autores.",
    "El resultado es sólo para tu uso personal.",
    "No lo compartas ni lo publiques sin el permiso de cada autor.",
    "Feditor no se hace responsable si alguien lo comparte.",
    "Lo que su autor protegió no se abre: en su lugar va algo simple, y queda anotado en una lista.",
};

inline std::string readme(const std::string& title) {
    std::string s = title + "\r\n\r\n" + ui::i18n::tr_lit("Mapa de OMSI 2 convertido con Feditor. Los derechos del mapa son de su autor.") + "\r\n\r\n";
    for (const char* c : kConditions) s += std::string("- ") + ui::i18n::tr_lit(c) + "\r\n";
    return s;
}

inline bool write(const std::filesystem::path& dir, const std::string& title, const Papers& p) {
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    const auto put = [&](const char* name, const std::string& s) {
        std::ofstream f(dir / name, std::ios::binary | std::ios::trunc);
        f << "\xEF\xBB\xBF" << s; // (so that Notepad reads it well anywhere)
        f.close();
        return !f.fail();
    };
    bool good = put("LEEME.txt", readme(title));
    std::string s = std::string(ui::i18n::tr_lit("Lo que no pasó igual")) + "\r\n\r\n";
    for (const auto& [k, n] : p.lost) s += std::to_string(n) + "  " + std::get<0>(k) + (std::get<1>(k).empty() ? "" : " (" + std::get<1>(k) + ")") + ": " + std::get<2>(k) + "\r\n";
    good = put("reemplazos.txt", s) && good;
    if (p.stops.empty()) return good;
    s = "x;y;z;" + std::string(ui::i18n::tr_lit("Parada")) + "\r\n";
    for (const auto& q : p.stops) {
        char b[96];
        std::snprintf(b, sizeof b, "%.2f;%.2f;%.2f;", q.x, q.y, q.z);
        s += b + q.name + "\r\n";
    }
    return put("paradas.txt", s) && good;
}

} // namespace omsi::export_papers
