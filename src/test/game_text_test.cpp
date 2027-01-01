// Texts of twelve alphabets through the game's files and back. Exit code 0: all good.
#include "omsi/game_text.hpp"
#include "omsi/tt_hof.hpp"
#include "omsi/tt_loader.hpp"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

using namespace omsi::text;
namespace {
int bad = 0;
void check(bool ok, const std::string& what) {
    if (!ok) ++bad, std::printf("MAL  %s\n", what.c_str());
}
struct Case {
    const char* name;
    unsigned page; // 0: no Windows page has it
    std::string text;
};

namespace fs = std::filesystem;
std::string bytes(const fs::path& p) {
    std::ifstream in(p, std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}
std::vector<std::string> lines(const std::string& t) {
    std::vector<std::string> v;
    for (std::size_t a = 0; a < t.size();) {
        const auto z = t.find("\r\n", a);
        v.push_back(t.substr(a, z - a));
        a = z + 2;
    }
    return v;
}

// a timetable and its depot file, written, read, and written again
void files(const Case& c, const fs::path& root) {
    using namespace omsi::tt;
    const std::string n = c.name;
    const auto map = root / "maps" / ("m" + std::to_string(c.page) + "_" + std::to_string(c.text.size()));
    std::vector<std::string> names;
    for (const auto& l : lines(c.text)) names.push_back(game_name(l));
    TimeTableData d;
    d.root = map / "TTData", d.map_version = 14;
    Track tr;
    std::string file = names[0]; // (what Windows takes in a file's name)
    std::erase(file, '?');
    tr.name = file;
    Trip tp;
    tp.name = tp.track_name = file, tp.terminus = names.back(), tp.line = "7";
    int id = 10;
    for (const auto& s : names) {
        BusstopListEntry b;
        b.name = s, b.object_id = id;
        d.busstops.push_back(b);
        TripStation q;
        q.name = s, q.object_id = id++, q.track_entry_index = 0;
        tp.stations.push_back(q);
    }
    tp.track_index = 0;
    d.tracks.push_back(tr), d.trips.push_back(tp);
    check(save_ttdata(d), n + ": horario guardado");
    TimeTableData r;
    check(load_ttdata(map / "TTData", r, 14) && r.trips.size() == 1 && r.tracks.size() == 1 && r.busstops.size() == names.size(), n + ": horario leido");
    if (r.trips.size() != 1) return;
    check(r.trips[0].name == file && r.trips[0].track_name == file && r.tracks[0].name == file && r.trips[0].terminus == names.back(), n + ": nombres del viaje");
    for (std::size_t i = 0; i < names.size() && i < r.busstops.size(); ++i) check(r.busstops[i].name == names[i], n + ": parada " + names[i] + " / " + r.busstops[i].name);
    const auto f = map / "TTData" / "Busstops.cfg";
    const std::string was = bytes(f);
    check(was.find('?') == std::string::npos || c.text.find('?') != std::string::npos, n + ": sin signos de pregunta en el horario");
    check(save_ttdata(r) && bytes(f) == was, n + ": horario vuelto a guardar igual");
    // the same folder in the letters of its country's Windows
    if (c.page) {
        std::ofstream(f, std::ios::binary | std::ios::trunc) << "[busstop]\r\n" + utf8_to_page(c.text, c.page);
        std::string all = "x\r\n";
        for (const auto& l : lines(c.text)) all += "[busstop]\r\n" + l + "\r\n0\r\n" + std::to_string(id++) + "\r\n0.000\r\n0\r\n0\r\n\r\n\r\n";
        std::ofstream(f, std::ios::binary | std::ios::trunc) << utf8_to_page(all, c.page);
        fs::last_write_time(f, fs::last_write_time(f) + std::chrono::seconds(5));
        std::vector<BusstopListEntry> v;
        const auto want = lines(c.text);
        check(load_busstops_cfg(f, v) && v.size() == want.size(), n + ": paradas de su pais");
        for (std::size_t i = 0; i < v.size() && i < want.size(); ++i) check(v[i].name == want[i], n + ": " + want[i] + " / " + v[i].name);
        check(save_busstops_cfg(f, v), n + ": paradas guardadas");
        std::vector<BusstopListEntry> w;
        fs::last_write_time(f, fs::last_write_time(f) + std::chrono::seconds(9));
        check(load_busstops_cfg(f, w) && w.size() == v.size() && !w.empty() && w[0].name == want[0], n + ": en su misma pagina");
    }
    Hof h;
    h.name = lines(c.text)[0];
    for (const auto& s : lines(c.text)) h.stops.push_back({s, {s, s, s, s}}), h.termini.push_back({id++, false, s, {s}});
    const auto out = map / "m.hof";
    check(write_hof(h, out) && made_by_feditor(out), n + ": hof escrito");
    Hof g;
    check(read_hof(out, g) && g.name == h.name && g.stops.size() == h.stops.size(), n + ": hof leido");
    for (std::size_t i = 0; i < h.stops.size() && i < g.stops.size(); ++i) check(g.stops[i].ident == h.stops[i].ident, n + ": hof " + h.stops[i].ident);
    check(write_hof(g, out), n + ": hof otra vez");
    HofMap m;
    m.dir = map, m.stops = m.termini = names, m.routes = {{"7", names.back(), names}};
    const Hof made = suggest_hof(root, m, nullptr, "", "");
    for (const auto& s : made.stops)
        for (std::size_t i = 0; i < s.text.size(); ++i) check(s.text[i].find('?') == std::string::npos || c.text.find('?') != std::string::npos, n + ": cartel " + s.text[i]);
    if (!made.stops.empty()) std::printf("             %s\n", made.stops[0].text[0].c_str());
}
} // namespace

int main() {
    const auto root = fs::temp_directory_path() / "feditor_game_text_test";
    fs::remove_all(root);
    const std::vector<Case> all{
        {"bulgaro", 1251, "Централна гара\r\nСточна гара\r\nНационален дворец на културата\r\nбул. Васил Левски\r\n"},
        {"ruso", 1251, "Улица Ленина\r\nПлощадь Революции\r\nЖелезнодорожный вокзал\r\n"},
        {"griego", 1253, "Πλατεία Ομονοίας\r\nΣύνταγμα\r\nΣταθμός Λαρίσης\r\n"},
        {"polaco", 1250, "Kraków Główny\r\nPlac Wolności\r\nŁódź Żabieniec\r\nMiędzyrzecka\r\n"},
        {"turco", 1254, "Beşiktaş İskelesi\r\nKadıköy\r\nTaksim Meydanı\r\nÜsküdar\r\n"},
        {"hebreo", 1255, "תחנה מרכזית\r\nשדרות רוטשילד\r\nרחוב הרצל\r\n"},
        {"arabe", 1256, "محطة الحافلات\r\nشارع الملك فهد\r\nميدان التحرير\r\n"},
        {"hindi", 0, "बस अड्डा\r\nरेलवे स्टेशन\r\n"},
        {"tailandes", 874, "สถานีขนส่งหมอชิต\r\nอนุสาวรีย์ชัยสมรภูมิ\r\nตลาดน้อย\r\n"},
        {"chino", 936, "中央车站\r\n人民广场\r\n火车站南路\r\n新街口\r\n"},
        {"chino trad.", 950, "臺北車站\r\n中山北路\r\n火車站\r\n國父紀念館\r\n"},
        {"japones", 932, "東京駅前\r\n市役所前\r\nさくら通り\r\nバスターミナル\r\n"},
        {"coreano", 949, "서울역\r\n시청 앞\r\n버스터미널\r\n강남대로\r\n"},
        {"emoji", 0, "Terminal \xF0\x9F\x9A\x8C norte\r\n"},
        {"frances", 1252, "Gare de l’Est\r\nHôtel de Ville\r\nÉglise Saint-Médard\r\nœuvre\r\n"},
        {"aleman", 1252, "Straße der Jugend\r\nÄußere Brücke\r\nFriedhof Süd\r\nÜ\r\n"},
        {"español", 1252, "¿Dónde?\r\nAv. España 1ª sección\r\nPeñón nº 3\r\n25 m³\r\nCigüeña\r\n"},
        {"islandes", 1252, "Þjóðvegur\r\nHlíð\r\nLækjargata\r\nVeðurstofa\r\n"},
        {"portugues", 1252, "Praça da Estação\r\nSão João\r\nÓbidos\r\n"},
    };
    for (const auto& c : all) {
        const std::string n = c.name;
        for (const auto kind : {Coding::utf8, Coding::utf8_bom, Coding::utf16}) {
            Coding got;
            const Coding how{kind, 0};
            const std::string b = encode(c.text, how);
            check(decode(b, &got) == c.text && got.kind == kind && encode(c.text, got) == b, n + ": unicode ida y vuelta");
        }
        if (c.page) {
            const std::string b = utf8_to_page(c.text, c.page);
            check(fits(c.text, c.page), n + ": entra en su pagina");
            check(page_to_utf8(b, c.page) == c.text, n + ": su pagina ida y vuelta");
            const unsigned p = page_of(b, 1252);
            if (p != c.page) std::printf("     (%s: %u)\n", c.name, p);
            check(p == c.page, n + ": detectada en un Windows occidental");
            check(page_of(b, c.page) == c.page, n + ": detectada en su Windows");
            Coding how;
            const std::string t = decode(b, &how, 1252);
            check(t == c.text && encode(t, how) == b, n + ": archivo sin cambios igual byte por byte");
        }
        for (const unsigned page : {1250u, 1251u, 1252u, 1253u, 1254u, 932u, 936u, 20127u}) {
            const std::string b = utf8_to_page(c.text, page);
            std::size_t q = 0, was = 0;
            for (const char x : b) q += x == '?';
            for (const char x : c.text) was += x == '?';
            check(q <= was, n + ": sin signos de pregunta en " + std::to_string(page));
            check(utf8_to_page(page_to_utf8(b, page), page) == b, n + ": estable en " + std::to_string(page));
        }
        files(c, root);
        std::string l = to_latin(c.text);
        for (char& x : l)
            if (x == '\r' || x == '\n') x = x == '\n' ? '|' : ' ';
        std::printf("%-12s %s\n", c.name, l.c_str());
    }
    for (int k = 128; k < 256; ++k) { // every byte of the western page, alone among letters: the file never changes
        const std::string b = std::string("Calle ") + static_cast<char>(k) + "bc y San " + static_cast<char>(k) + ".\r\n";
        Coding how;
        const std::string t = decode(b, &how, 1252);
        check(encode(t, how) == b, "byte " + std::to_string(k));
    }
    check(on_screen("Centro ñandú") == "Centro ñandú", "pantalla: latino igual");
    check(on_screen("שלום") == "םולש", "pantalla: hebreo");
    check(on_screen("21 שלום") != "21 שלום", "pantalla: hebreo con numero");
    check(on_screen("سلام") != "سلام", "pantalla: arabe");
    check(on_screen("บางนา") == "บางนา", "pantalla: tailandes igual");
    fs::remove_all(root);
    std::printf(bad ? "%d MAL\n" : "TODO BIEN\n", bad);
    return bad ? 1 : 0;
}
