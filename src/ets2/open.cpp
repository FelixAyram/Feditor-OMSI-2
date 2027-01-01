#include "ets2/open.hpp"

#include "ets2/sector.hpp"
#include "omsi/ets2_map.hpp"
#include "omsi/path_utf8.hpp"
#include "ui/i18n.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace omsi::ets2 {
namespace fs = std::filesystem;
using ui::i18n::tr_lit;

void open_all(Files& f, const std::vector<fs::path>& mods, const fs::path& game, std::vector<std::string>* notes) {
    std::error_code ec;
    std::vector<fs::path> own;
    if (!game.empty())
        for (const auto& e : fs::directory_iterator(game, ec)) {
            const std::string n = lower(path_utf8(e.path().filename()));
            if (n.size() < 5 || n.substr(n.size() - 4) != ".scs" || n.rfind("locale", 0) == 0 || n.rfind("base_vehicle", 0) == 0) continue;
            own.push_back(e.path());
        }
    std::sort(own.begin(), own.end()); // base, base_*, def, dlc_*: the extras after what they add to
    const auto add = [&](const fs::path& p, bool is_game) {
        std::string why;
        if (!f.add(p, is_game, why) && notes) notes->push_back(path_utf8(p.filename()) + ": " + tr_lit(why.c_str()));
    };
    for (const auto& p : own) add(p, true);
    for (const auto& p : mods) add(p, false);
}

MapSectors map_sectors(Files& f, const std::string& map, bool whole) {
    MapSectors r;
    bool mbd_game = false;
    const bool mbd = f.has("map/" + map + ".mbd", &mbd_game);
    std::vector<std::string> mod;
    for (const auto& s : f.list("map/" + map)) {
        int x = 0, z = 0;
        if (s.dir || s.name.size() < 5 || s.name.substr(s.name.size() - 5) != ".base" || !sector_of_name(s.name, x, z)) continue;
        r.names.push_back(s.name);
        bool game = false;
        if (f.has("map/" + map + "/" + s.name, &game) && !game) mod.push_back(s.name);
    }
    // (some bring the game's usa.mbd along: it is still the game's map)
    r.addon = !mod.empty() && (!mbd || mbd_game || map == "europe" || map == "usa" || mod.size() < r.names.size());
    if (r.addon && !whole) r.names = std::move(mod);
    return r;
}

std::vector<MapInfo> list_maps(const std::vector<fs::path>& mods, const fs::path& game, std::vector<std::string>* notes, bool open_locked) {
    Files f;
    f.unlock = open_locked;
    open_all(f, mods, game, notes);
    std::vector<MapInfo> out;
    std::vector<std::string> names;
    for (const auto& e : f.list("map")) {
        const bool mbd = !e.dir && e.name.size() > 4 && e.name.substr(e.name.size() - 4) == ".mbd";
        if (mbd || e.dir) names.push_back(mbd ? e.name.substr(0, e.name.size() - 4) : e.name);
    }
    std::sort(names.begin(), names.end());
    names.erase(std::unique(names.begin(), names.end()), names.end());
    for (const auto& name : names) {
        MapInfo m;
        m.name = name;
        bool start = false;
        if (const auto b = f.read("map/" + name + ".mbd", &m.game)) try {
                const MapHeader h = read_mbd(*b);
                m.version = h.version;
                m.start_x = h.start.x;
                m.start_z = h.start.z;
                start = true;
            } catch (const std::exception&) {
                if (notes) notes->push_back(name + ".mbd: " + tr_lit("no es un mapa en el formato del juego (los guardados como texto no se leen)."));
                continue;
            }
        const auto own = map_sectors(f, name, false);
        m.addon = own.addon;
        if (own.addon) m.game = start = false;
        // (many leave the start where the game's map has it, far from their streets)
        if (start) start = std::find(own.names.begin(), own.names.end(), sector_name(static_cast<int>(std::floor(m.start_x / kSectorM)), static_cast<int>(std::floor(m.start_z / kSectorM))) + ".base") != own.names.end();
        std::string fullest, bytes;
        for (const auto& s : own.names) {
            int x = 0, z = 0;
            if (!sector_of_name(s, x, z)) continue;
            const double a = x * kSectorM, c = z * kSectorM;
            m.x0 = m.sectors ? std::min(m.x0, a) : a;
            m.z0 = m.sectors ? std::min(m.z0, c) : c;
            m.x1 = m.sectors ? std::max(m.x1, a + kSectorM) : a + kSectorM;
            m.z1 = m.sectors ? std::max(m.z1, c + kSectorM) : c + kSectorM;
            ++m.sectors;
            if (start) continue;
            if (auto b = f.read("map/" + name + "/" + s); b && b->size() > bytes.size()) fullest = s, bytes = std::move(*b);
        }
        if (!start && !bytes.empty()) try { // no start of its own: a street of the sector with the most in it
                Sector s;
                if (!sector_of_name(fullest, s.x, s.z)) continue;
                read_items(s, bytes, fullest);
                m.version = s.version;
                std::vector<V3> at;
                for (const Item& it : s.items)
                    if (it.type == kRoad && !it.nodes.empty() && s.nodes.count(it.nodes[0])) at.push_back(s.nodes[it.nodes[0]].pos);
                m.start_x = (s.x + 0.5) * kSectorM;
                m.start_z = (s.z + 0.5) * kSectorM;
                if (!at.empty()) m.start_x = at[at.size() / 2].x, m.start_z = at[at.size() / 2].z;
            } catch (const std::exception&) {
            }
        if (!start && m.sectors && bytes.empty()) { // none of its sectors could be read
            if (notes) notes->push_back("map/" + name + ": " + tr_lit(open_locked ? "El mapa está cifrado de verdad: no se abre sin su autor." : "El mapa está protegido por su autor. Si es para uso propio, probá con «Abrir mapas con candado»."));
            continue;
        }
        if (m.sectors) out.push_back(m);
    }
    if (out.empty() && notes && notes->empty()) notes->push_back(tr_lit(open_locked ? "No se encontró ningún mapa en esos archivos." : "No hay ningún mapa en esos archivos, o su autor escondió la lista. Si es para uso propio, probá con «Abrir mapas con candado»."));
    return out;
}

std::string clean_name(const std::string& s) {
    static constexpr struct {
        const char *from, *to;
    } kPlain[] = {{"á", "a"}, {"à", "a"}, {"â", "a"}, {"ä", "ae"}, {"ã", "a"}, {"é", "e"}, {"è", "e"}, {"ê", "e"}, {"í", "i"}, {"ó", "o"}, {"ô", "o"}, {"ö", "oe"}, {"õ", "o"},
                  {"ú", "u"}, {"ü", "ue"}, {"ñ", "n"}, {"ç", "c"}, {"ß", "ss"}, {"Á", "a"}, {"Ä", "ae"}, {"É", "e"}, {"Í", "i"}, {"Ó", "o"}, {"Ö", "oe"}, {"Ú", "u"}, {"Ü", "ue"}, {"Ñ", "n"}};
    std::string o;
    for (std::size_t i = 0; i < s.size() && o.size() < 12;) {
        const char c = s[i];
        bool hit = false;
        for (const auto& k : kPlain)
            if (s.compare(i, std::strlen(k.from), k.from) == 0) {
                o += k.to;
                i += std::strlen(k.from);
                hit = true;
                break;
            }
        if (hit) continue;
        ++i;
        if (c >= 'A' && c <= 'Z') o += static_cast<char>(c + 32);
        else if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) o += c;
        else if (!o.empty() && o.back() != '_' && static_cast<u8>(c) < 0x80) o += '_';
    }
    if (o.size() > 12) o.resize(12);
    while (!o.empty() && o.back() == '_') o.pop_back();
    return o.empty() ? "mapa" : o;
}

fs::path find_mods_dir() {
    std::error_code ec;
    for (const char* v : {"USERPROFILE", "OneDrive", "HOME"}) {
        const char* h = std::getenv(v);
        if (!h || !*h) continue;
        for (const char* d : {"Documents", "Documentos"}) {
            const fs::path p = fs::path(h) / d / "Euro Truck Simulator 2";
            if (fs::is_directory(p, ec)) return p / "mod";
        }
    }
    return {};
}

} // namespace omsi::ets2
