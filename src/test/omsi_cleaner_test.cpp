// What no map uses (omsi/omsi_cleaner.hpp), over a small OMSI folder made up here.
#include "omsi/omsi_cleaner.hpp"

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <set>

namespace fs = std::filesystem;
using namespace omsi::cleaner;

static int bad = 0;
static void is(const char* what, bool ok) { std::printf("%s %s\n", ok ? "ok  " : "FAIL", what), bad += !ok; }

static fs::path root;
static void put(const std::string& rel, const std::string& bytes = "x") {
    const auto p = root / fs::path(std::u8string(rel.begin(), rel.end()));
    fs::create_directories(p.parent_path());
    std::ofstream(p, std::ios::binary) << bytes;
}
static std::string wide(const std::string& s) {
    std::string o = "\xFF\xFE";
    for (const char c : s) o += c, o += '\0';
    return o;
}
static std::string mesh(const std::vector<std::string>& textures) { // the part of a .o3d that matters: name after its length
    std::string o = "\x84\x19\x03";
    for (const auto& t : textures) o += std::string("\x01\x80?\x80?", 5) + static_cast<char>(t.size()) + t + "AB";
    return o;
}
static std::set<std::string> listed(const Result& r) {
    std::set<std::string> s;
    for (const auto& i : r.items) s.insert(i.show);
    return s;
}
static Result look() {
    Progress p;
    return scan(root, p);
}

static void fill() {
    fs::remove_all(root);
    put("maps/Uno/global.cfg", "[name]\r\nUno\r\n[groundtex]\r\nTexture\\pasto.bmp\r\n");
    put("maps/Uno/tile_0_0.map", "[object]\r\n0\r\nSceneryobjects\\Casas\\casa.sco\r\n1\r\n[spline]\r\n0\r\nSplines\\Calles\\calle.sli\r\n");
    put("maps/Dos/tile_1_0.map", wide("[object]\r\n0\r\nsceneryobjects\\ANCHO\\Poste.SCO\r\n"));
    put("maps/Dos/parklist_p.txt", "Sceneryobjects\\Autos\\auto.sco\r\n");
    put(".feditor/Dos_actual/tile_1_0.map", "[object]\r\n0\r\nSceneryobjects\\Editado\\nuevo.sco\r\n");
    put(".feditor/restore/Uno/objects/ab12.bin", "[object]\r\n0\r\nSceneryobjects\\Antes\\viejo.sco\r\n");
    put(".feditor/catalogo/Sceneryobjects.txt", "Sceneryobjects\\Nadie\\nadie.sco\r\n");
    put("logfile.txt", "Error: Sceneryobjects\\Nadie\\nadie.sco\r\n");
    put("Vehicles/Bus/bus.bus", "[x]\r\nSceneryobjects\\Coche\\pieza.sco\r\n");
    put("Vehicles/Bus/Texture/suelta.bmp");
    put("Texture/suelta.bmp");

    put("Sceneryobjects/Casas/casa.sco", "[mesh]\r\ncasa.o3d\r\n[matl]\r\nVentana.BMP\r\n0\r\n[matl_nightmap]\r\nluz.dds\r\n[attachobj]\r\nSceneryobjects\\Cosas\\maceta.sco\r\n");
    put("Sceneryobjects/Casas/otra.sco", "[mesh]\r\notra.o3d\r\n");
    put("Sceneryobjects/Casas/model/casa.o3d", mesh({"pared.bmp", "un nombre bastante largo para la pared.tga"}));
    put("Sceneryobjects/Casas/model/otra.o3d", mesh({"otra.bmp"}));
    for (const char* t : {"pared.bmp", "pared.bmp.cfg", "WinterSnow/pared.dds", "un nombre bastante largo para la pared.tga", "ventana.dds", "luz.dds", "otra.bmp", "WinterSnow/otra.bmp"})
        put(std::string("Sceneryobjects/Casas/texture/") + t);
    put("Sceneryobjects/Casas/autor.jpg");
    put("Sceneryobjects/Cosas/maceta.sco", "[mesh]\r\nsub\\maceta.x\r\n");
    put("Sceneryobjects/Cosas/model/sub/maceta.x", "xof 0303txt 0032\nTextureFilename { \"flor.png\"; }\n");
    put("Sceneryobjects/Cosas/texture/flor.png");
    put("Sceneryobjects/Ancho/poste.sco", "[mesh]\r\nposte.o3d\r\n[matl_freetex]\r\nx.bmp\r\nvar\r\n");
    put("Sceneryobjects/Ancho/texture/cualquiera.bmp");
    put("Sceneryobjects/Autos/auto.sco", "[matl]\r\n..\\..\\Prestado\\texture\\chapa.bmp\r\n[matl]\r\nperdida.bmp\r\n");
    put("Sceneryobjects/Prestado/texture/chapa.bmp");
    put("Sceneryobjects/Prestado/texture/sobra.bmp", std::string(5000, 'x'));
    put("Sceneryobjects/Lejos/texture/perdida.bmp");
    put("Sceneryobjects/Editado/nuevo.sco");
    put("Sceneryobjects/Antes/viejo.sco");
    put("Sceneryobjects/Coche/pieza.sco");
    put("Sceneryobjects/Nadie/nadie.sco", "[mesh]\r\nnadie.o3d\r\n");
    put("Sceneryobjects/Nadie/texture/nadie.bmp");
    put("Splines/Calles/calle.sli", "[texture]\r\nStra\xDF" "e.bmp\r\n"); // as Windows writes it there
    put("Splines/Calles/texture/Stra\xC3\x9F" "e.bmp");
    put("Splines/Calles/vieja.sli", "[texture]\r\nvieja.bmp\r\n");
    put("Splines/Calles/texture/vieja.bmp");
}

int main() {
    root = fs::temp_directory_path() / "feditor_cleaner_test";

    is("key: case, bars, dots", path_key("Splines\\A\\..\\B\\./C.sli ") == "splines/b/c.sli");
    is("key: out of the folder", path_key("a\\..\\..\\b").empty());
    is("key: one letter in three code pages", path_key("Stra\xDF" "e") == path_key("Stra\xC3\x9F" "e"));

    fill();
    Result r = look();
    const auto got = listed(r);
    const std::set<std::string> want = {
        "Sceneryobjects/Casas/otra.sco", "Sceneryobjects/Casas/texture/otra.bmp", "Sceneryobjects/Casas/texture/WinterSnow/otra.bmp",
        "Sceneryobjects/Prestado/texture/sobra.bmp", "Sceneryobjects/Nadie/nadie.sco", "Sceneryobjects/Nadie/texture/nadie.bmp",
        "Splines/Calles/vieja.sli", "Splines/Calles/texture/vieja.bmp"};
    for (const auto& s : got)
        if (!want.count(s)) std::printf("     listed but in use: %s\n", s.c_str());
    for (const auto& s : want)
        if (!got.count(s)) std::printf("     not listed: %s\n", s.c_str());
    is("only what nothing uses is listed", got == want);
    is("the biggest package first", !r.items.empty() && r.items[0].package == "Sceneryobjects/Prestado" && r.items[0].bytes == 5000);
    is("maps and tiles counted", r.maps == 2 && r.tiles == 2 && r.unread.empty());

    {
        Progress p;
        const auto g = scan(root, p, [](const std::string& s) { return s == "splines\\calles\\vieja.sli"; });
        is("what came with the game is marked", std::count_if(g.items.begin(), g.items.end(), [](const Item& i) { return i.from_game; }) == 1);
        Progress q;
        q.stop = true;
        const auto c = scan(root, q);
        is("cancelled: no list", c.cancelled && c.items.empty());
    }

    // ---- aside and back ----
    {
        auto pick = r.items;
        Item no;
        no.rel = "maps/Uno/global.cfg", no.show = "maps/Uno/global.cfg", no.bytes = fs::file_size(root / no.rel);
        pick.push_back(no);
        put("Sceneryobjects/Nadie/nadie.sco", "changed since it was listed");
        Progress p;
        const auto m = set_aside(root, pick, p);
        is("moved all but the two that may not be", m.done.size() == r.items.size() - 1 && m.failed.size() == 2);
        is("a map's file stays", fs::exists(root / "maps/Uno/global.cfg"));
        is("one written since stays", fs::exists(root / "Sceneryobjects/Nadie/nadie.sco"));
        is("it is not in its place", !fs::exists(root / "Splines/Calles/vieja.sli") && fs::exists(m.batch / "Splines/Calles/vieja.sli"));
        is("what is aside is not looked at", listed(look()) == std::set<std::string>{"Sceneryobjects/Nadie/nadie.sco"});
        const auto b = batches(root);
        is("one batch, whole", b.size() == 1 && b[0].files == m.done.size() && b[0].bytes == m.bytes);
        put("Splines/Calles/vieja.sli", "another one");
        std::vector<std::string> failed;
        const auto n = put_back(root, m.batch, &failed);
        is("back, but not over another file", n == m.done.size() - 1 && failed == std::vector<std::string>{"Splines/Calles/vieja.sli"});
        is("the one that did not go back is still aside", batches(root).size() == 1);
        fs::remove(root / "Splines/Calles/vieja.sli");
        is("and goes back later", put_back(root, m.batch) == 1 && batches(root).empty() && !fs::exists(m.batch));
        is("no other folder is taken for one", put_back(root, root / "maps/Uno") == 0);
    }

    // ---- what cannot be read ----
    fill();
    put("Sceneryobjects/Cosas/model/sub/maceta.x", "xof 0303tzip0032.....");
    put("Sceneryobjects/Cosas/sobra.sco");
    r = look();
    is("a mesh that cannot be read keeps its folder", r.unread.size() == 1 && !listed(r).count("Sceneryobjects/Cosas/sobra.sco") && !listed(r).count("Sceneryobjects/Cosas/texture/flor.png") && r.items.size() == want.size());
    put("maps/Dos/tile_2_0.map", std::string(400, '\0'));
    r = look();
    is("a map that cannot be read: nothing is listed", r.map_unread && r.items.empty());
    fs::remove_all(root / "maps");
    is("no maps: nothing is listed", look().items.empty());

    fs::remove_all(root);
    std::printf(bad ? "%d failed\n" : "all good\n", bad);
    return bad != 0;
}
