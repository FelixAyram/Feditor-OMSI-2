// Maps whose files are on another disk (omsi/map_elsewhere.hpp), over folders made up here; the links are symbolic ones. The
// cleaner is tried over them as well.
#include "omsi/map_elsewhere.hpp"
#include "omsi/omsi_cleaner.hpp"

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <unistd.h>

namespace fs = std::filesystem;
namespace el = omsi::map::elsewhere;

static int bad = 0;
static void is(const char* what, bool ok) { std::printf("%s %s\n", ok ? "ok  " : "FAIL", what), bad += !ok; }
static void put(const fs::path& p, const std::string& bytes = "x") {
    fs::create_directories(p.parent_path());
    std::ofstream(p, std::ios::binary) << bytes;
}
static std::string get(const fs::path& p) {
    std::ifstream f(p, std::ios::binary);
    return {std::istreambuf_iterator<char>(f), {}};
}
static bool empty(const fs::path& d) { return !fs::exists(d) || fs::directory_iterator(d) == fs::directory_iterator(); }

int main() {
    const auto base = fs::temp_directory_path() / ("feditor_elsewhere_" + std::to_string(getpid()));
    const fs::path root = base / u8"OMSI ñandú", other = base / u8"Otro disco ж", maps = root / "maps";
    fs::create_directories(maps), fs::create_directories(other);
    const auto made = [&](const char* n) {
        put(maps / n / "global.cfg", "[name]\r\nx\r\n"), put(maps / n / "tile_0_0.map", std::string(3000000, 'a') + n);
        put(maps / n / "texture/map/a.bmp"), fs::create_directories(maps / n / "TTData");
    };

    // ---- where new maps go ----
    std::string why;
    is("no place chosen: nothing is done", el::home(root).empty() && el::prepare(root, maps / "Uno", why) && !fs::exists(maps / "Uno"));
    is("a folder inside OMSI is refused", !el::problem(root, maps).empty() && !el::problem(root, root).empty());
    fs::create_directory_symlink(maps, base / "atajo");
    is("also by way of a link", !el::problem(root, base / "atajo").empty());
    is("one that is not there is refused", !el::problem(root, base / "nada").empty() && !el::problem(root, "relativa").empty());
    is("one beside it is good", el::problem(root, other).empty() && empty(other) && !el::hint(root, other).empty());
    is("there is room", el::room(other).value_or(0) > 0 && el::room(base / "no" / "esta") == el::room(base / "no"));
    is("it is remembered", el::set_home(root, other) && el::home(root) == other);
    is("a new map: folder and link", el::prepare(root, maps / "Uno", why) && el::is_link(maps / "Uno") && el::target_of(maps / "Uno") == other / "Uno" && el::reachable(maps / "Uno"));
    put(maps / "Uno" / "global.cfg", "[name]\r\nUno\r\n");
    is("what is written in it is there", get(other / "Uno/global.cfg").size() > 5);
    is("one that is there is let be", el::prepare(root, maps / "Uno", why) && !fs::exists(other / "Uno (2)"));
    put(other / "Dos" / "ajeno.txt");
    is("a name that is taken there gets a number", el::prepare(root, maps / "Dos", why) && el::target_of(maps / "Dos") == other / "Dos (2)");
    is("no link over a folder", !el::make_link(maps / "Uno", other / "Dos").empty() && el::target_of(maps / "Uno") == other / "Uno");
    fs::rename(other, base / "lejos");
    is("the disk is not there: said, nothing half made", !el::prepare(root, maps / "Tres", why) && !why.empty() && !fs::exists(fs::symlink_status(maps / "Tres")) && !fs::exists(other));
    is("its maps are missing, not gone", el::missing(root).size() == 2 && el::is_link(maps / "Uno") && !el::reachable(maps / "Uno"));
    std::error_code ec;
    auto left = el::remove_tree(root, maps / "Dos", ec);
    is("deleting one that is missing: the link, and where the rest is", !ec && left == std::vector<fs::path>{other / "Dos (2)"} && !el::is_link(maps / "Dos") && fs::exists(base / "lejos/Dos (2)"));
    fs::rename(base / "lejos", other);
    is("back again", el::missing(root).empty() && el::reachable(maps / "Uno"));
    el::set_home(root, {});

    // ---- deleting ----
    left = el::remove_tree(root, maps / "Uno", ec);
    is("deleting: the real folder too", !ec && left.empty() && !fs::exists(other / "Uno") && !fs::exists(fs::symlink_status(maps / "Uno")));
    fs::create_directory_symlink(other / "Dos", maps / "Ajeno");
    left = el::remove_tree(root, maps / "Ajeno", ec);
    is("another's folder stays, and is told", !ec && left == std::vector<fs::path>{other / "Dos"} && fs::exists(other / "Dos/ajeno.txt") && !el::is_link(maps / "Ajeno"));

    // ---- moving ----
    made("Mapa");
    el::Progress p;
    is("moved", el::move_out(root, maps / "Mapa", other, p).empty() && el::is_link(maps / "Mapa") && p.left.empty());
    is("whole", get(other / "Mapa/tile_0_0.map").size() == 3000004 && fs::exists(maps / "Mapa/texture/map/a.bmp") && fs::is_directory(maps / "Mapa/TTData"));
    is("nothing left behind", empty(root / ".feditor/mudanza") && !fs::exists(other / "Mapa.copiando"));
    is("not twice", !el::move_out(root, maps / "Mapa", other, p).empty());
    std::size_t n = 0, lost = 0;
    el::each_file(maps, [&](const auto&) { ++n; }, [&](const auto&) { ++lost; });
    is("its files are seen through the link", n == 3 && lost == 0 && el::bytes_of(maps / "Mapa") > 3000000);
    // (an update puts the old version aside by its link, and later deletes the folder that is in)
    fs::create_directories(root / ".feditor/anterior/Mapa"), fs::rename(maps / "Mapa", root / ".feditor/anterior/Mapa/mapa");
    is("the link can be moved", el::target_of(root / ".feditor/anterior/Mapa/mapa") == other / "Mapa" && el::bytes_of(root / ".feditor/anterior") > 3000000);
    fs::rename(root / ".feditor/anterior/Mapa/mapa", maps / "Mapa");
    is("brought back", el::bring_back(root, maps / "Mapa", p).empty() && !el::is_link(maps / "Mapa") && get(maps / "Mapa/tile_0_0.map").size() == 3000004 && !fs::exists(other / "Mapa") && p.left.empty());
    fs::create_directories(root / ".feditor/anterior/Mapa");
    is("moved again", el::move_out(root, maps / "Mapa", other, p).empty());
    fs::rename(maps / "Mapa", root / ".feditor/anterior/Mapa/mapa");
    left = el::remove_tree(root, root / ".feditor/anterior/Mapa", ec);
    is("a link inside what is deleted leaves no orphan", !ec && left.empty() && !fs::exists(other / "Mapa") && !fs::exists(root / ".feditor/anterior/Mapa"));

    made("Fijo");
    p.stop = true;
    is("stopped: as it was", !el::move_out(root, maps / "Fijo", other, p).empty() && !el::is_link(maps / "Fijo") && fs::exists(maps / "Fijo/global.cfg") && !fs::exists(other / "Fijo") && !fs::exists(other / "Fijo.copiando"));
    p.stop = false;
    fs::create_directory_symlink(other / "Dos", maps / "Fijo/otra");
    is("one with a link inside is refused", !el::move_out(root, maps / "Fijo", other, p).empty() && !fs::exists(other / "Fijo") && fs::exists(maps / "Fijo/tile_0_0.map"));
    fs::remove(maps / "Fijo/otra");
    // cut between its two steps
    fs::create_directories(root / ".feditor/mudanza"), fs::rename(maps / "Fijo", root / ".feditor/mudanza/Fijo");
    fs::create_directories(root / ".feditor/mudanza/.trayendo_Otro");
    el::recover(root);
    is("a move that was cut: the map is back", fs::exists(maps / "Fijo/global.cfg") && !fs::exists(maps / ".trayendo_Otro"));
    fs::create_directory_symlink(other / "Dos", maps / "Ajeno");
    is("bringing another's folder leaves it there", el::bring_back(root, maps / "Ajeno", p).empty() && p.left == other / "Dos" && fs::exists(other / "Dos/ajeno.txt") && fs::exists(maps / "Ajeno/ajeno.txt"));
    fs::remove_all(maps / "Ajeno");

    // ---- the cleaner ----
    put(maps / "Fijo/tile_0_0.map", "[object]\r\n0\r\nSceneryobjects\\Casas\\casa.sco\r\n1\r\n");
    put(root / "Sceneryobjects/Casas/casa.sco", "[mesh]\r\ncasa.o3d\r\n"), put(root / "Sceneryobjects/Sobra/sobra.sco", "[mesh]\r\nsobra.o3d\r\n");
    const auto look = [&] {
        omsi::cleaner::Progress q;
        return omsi::cleaner::scan(root, q);
    };
    const auto before = look().items.size();
    p.left.clear();
    is("moved, for the cleaner", before == 1 && el::move_out(root, maps / "Fijo", other, p).empty());
    const auto r = look();
    is("the cleaner reads a map through its link", !r.map_unread && r.items.size() == 1 && r.items[0].show.find("sobra") != std::string::npos);
    omsi::cleaner::Progress q;
    (void)omsi::cleaner::set_aside(root, r.items, q);
    is("and moves nothing of it", fs::exists(other / "Fijo/tile_0_0.map") && fs::exists(other / "Fijo/global.cfg") && !fs::exists(root / "Sceneryobjects/Sobra/sobra.sco"));
    put(root / "Sceneryobjects/Sobra/sobra.sco", "[mesh]\r\nsobra.o3d\r\n");
    fs::rename(other, base / "lejos");
    is("with its disk away nothing is listed", look().map_unread && look().items.empty());

    fs::remove_all(base);
    std::printf(bad ? "%d failed\n" : "all good\n", bad);
    return bad != 0;
}
