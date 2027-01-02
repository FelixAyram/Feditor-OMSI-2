// The Workshop without the editor: what a map turns into for others, what is not believed of what comes back, the file names
// of a bus, the list as the server writes it. With FEDITOR_TEST_WORKSHOP set (node tools/workshop_server/test.mjs 8787) also
// the whole round over the net.
#include "omsi/map_share.hpp"
#include "omsi/workshop.hpp"

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>

namespace fs = std::filesystem;
namespace ws = omsi::workshop;
namespace rg = omsi::routegen;

static int g_bad = 0;
#define CHECK(x) ((x) ? void() : void((++g_bad, std::printf("BAD line %d: %s\n", __LINE__, #x))))
static bool has(const std::string& s, const char* t) { return s.find(t) != std::string::npos; }

int main() {
    const fs::path root = fs::temp_directory_path() / "feditor_workshop_test", map = root / "maps" / "Linea 65", cache = root / ".feditor" / "gtfs";
    std::error_code ec;
    fs::remove_all(root, ec);
    fs::create_directories(map), fs::create_directories(cache), fs::create_directories(root / "Splines" / "Feditor_65");
    std::ofstream(map / "global.cfg") << "[name]\r\nLinea 65\r\n\r\n[map]\r\n0\r\n0\r\ntile_0_0.map\r\n\r\n[map]\r\n1\r\n0\r\ntile_1_0.map\r\n";
    std::ofstream(map / "tile_0_0.map") << std::string(3000, ' ');
    std::ofstream(root / "Splines" / "Feditor_65" / "a.sli") << std::string(2000, ' ');
    const auto recipe = [&](const std::string& lines) {
        std::ofstream f(map / "feditor_recorrido.txt", std::ios::binary);
        f << "feditor_recorrido 1\norigen -34.61 -58.44\nmano 0 1\nopciones 180 1 1 1 1 1 1 2048 0 1 0 1 0\ncasas 0 1 1\n"
             "ob nombre Mis cosas\nmapa 1 2 1 1000 1 12 6 22 0 2 0 1 0\nsplines Mi pack\npropias \tC:\\Users\\alguien\\vereda.jpg\t2\t\n"
             "bus Vehicles\\Mio\\mio.bus\ntrafico \tOtro mapa\t*\nsubtes \t1\t\ngtfs C:\\OMSI 2\\.feditor\\gtfs\\gtfs_mdb_7.zip\ngtfs_mas D:\\mis cosas\\otro.zip\n"
          << lines << "calles Feditor_65\ne 0 1 0 1 0 0 0 0 5 1 1 30 0 0 20 20 3 0 0 0 2 11 12 1 5 0 0 0 0 0 0\n";
    };
    // (names as they come: accents, quotes)
    recipe("linea \t4711 41 13.75 0 0 0 0\t65\tCosta \"Azul\"\tBelgrano\tConstituci\xC3\xB3n\tDota\t\t\tBuenos Aires, Argentina\tAR\t\t\t\n");
    const auto m = rg::share_map(map);
    CHECK(m.why.empty());
    CHECK(m.line == "65" && m.place == "Buenos Aires, Argentina" && m.cc == "AR" && m.tiles == 2 && m.stops == 41);
    CHECK(m.bytes > 5000 && m.bytes < 9000);
    for (const char* no : {"alguien", "Users", "C:", "D:", "\\\\", "..", "Mi pack", "Mio", "Mis cosas", "Otro mapa", "otro.zip", "Feditor_65"}) CHECK(!has(m.recipe, no));
    CHECK(has(m.recipe, "gtfs gtfs_mdb_7.zip\n"));

    std::ofstream(cache / "gtfs_mdb_7.zip") << "PK";
    std::atomic<std::uint64_t> bytes{0};
    std::atomic<bool> stop{false};
    rg::Options o;
    std::string err;
    CHECK(rg::options_from_shared(m.recipe, root, o, err, bytes, stop));
    CHECK(err.empty() && o.lines.size() == 1 && o.lines[0].osm_id == 4711 && o.lines[0].to == "Constituci\xC3\xB3n" && o.lines[0].name == "Costa \"Azul\"");
    CHECK(o.headway_min == 12 && o.first_hour == 6 && o.last_hour == 22 && o.decor == 2 && o.paint == 1 && o.textures == 2 && o.corridor_m == 180.f);
    CHECK(o.gtfs_zip == cache / "gtfs_mdb_7.zip" && o.gtfs_more.empty() && o.bus == rg::Options{}.bus && o.omsi_root == root);

    // what somebody else may write in it
    std::string evil = m.recipe + "bus \\\\pc\\x.bus\npropias \t..\\..\\a.png\t2\tb\nsplines ..\\..\ngtfs_mas ..\\..\\gtfs_x.zip\nopciones nan 1 1 1 1 1 1 99999999 77 1 88 1 0\n";
    CHECK(rg::options_from_shared(evil, root, o, err, bytes, stop));
    CHECK(o.bus == rg::Options{}.bus && o.pack.empty() && o.walk_picture.empty() && o.corridor_m >= 20.f && o.corridor_m <= 2000.f && o.aerial_px <= 4096);
    CHECK(static_cast<int>(o.satellite) == static_cast<int>(rg::Options{}.satellite));
    CHECK(!rg::options_from_shared("hola", root, o, err, bytes, stop) && !err.empty());
    CHECK(!rg::options_from_shared("feditor_recorrido 1\n", root, o, err, bytes, stop));

    // a line of a file nobody else has
    recipe("linea \t0 41 13.75 0 0 0 0\t65\tx\ta\tb\tc\t\tviaje_1\t\tAR\t\t\tC:\\mio\\viajes.zip\n");
    CHECK(!rg::share_map(map).why.empty() && rg::share_map(map).recipe.empty());
    CHECK(!rg::share_map(root / "maps" / "no").why.empty());

    for (const char* ok : {"Vehicles/King Long XMQ6127G GNC/Model/KL/a.o3d", "Fonts/KL_Interno.oft", "Vehicles/b/LEEME.txt"}) CHECK(ws::bus_path(ok));
    for (const char* no : {"", "Vehicles/a.txt", "Fonts/a/b.oft", "maps/x/global.cfg", "../Vehicles/b/c", "Vehicles/../../x/y", "Vehicles/b/../../Omsi.exe", "C:/Vehicles/b/c", "/Vehicles/b/c", "Vehicles\\b\\c",
                           "Vehicles/b/c.EXE", "Vehicles/b/c.dll", "Vehicles/b/c.dll.", "Vehicles/b /c", "Vehicles/b/c:x"})
        CHECK(!ws::bus_path(no));
    const auto p = ws::read_page(R"({"items":[{"id":3,"kind":"map","title":"L\u00ednea \"65\"","km":12.5,"bytes":2500000000,"rating":4.75,"mine":9,"got":1,"otro":[1,{"a":null}],"votes":2},{"id":0},{"id":4,"kind":"bus","tiles":-5,"stops":1e300}],"more":1})");
    CHECK(p.error.empty() && p.more && p.items.size() == 2 && p.items[0].bytes == 2500000000ull && p.items[0].mine == 9 && p.items[0].got && !p.items[0].bus);
    CHECK(p.items.size() == 2 && p.items[1].bus && p.items[1].tiles == 0 && p.items[1].stops == 0);
    CHECK(!ws::read_page("<html>").error.empty());
    CHECK(ws::quoted("a\"\\\n") == "\"a\\\"\\\\\\u000a\"");

    if (std::getenv("FEDITOR_TEST_WORKSHOP")) { // (never against the real one)
        CHECK(ws::set_name("Prueba 65").empty());
        CHECK(!ws::set_name("x").empty());
        CHECK(ws::publish(m, "L\xC3\xADnea 65 \"Costa\"", "dos\nrenglones").empty());
        CHECK(!ws::publish(m, "otra vez", "").empty());
        ws::Query q;
        q.text = "l\xC3\xADnea 65 &=%";
        CHECK(ws::list(q).items.empty());
        q.text = "65";
        const auto l = ws::list(q);
        CHECK(l.error.empty() && l.items.size() == 1);
        if (!l.items.empty()) {
            const auto& i = l.items[0];
            CHECK(i.title == "L\xC3\xADnea 65 \"Costa\"" && i.about == "dos renglones" && i.author == "Prueba 65" && i.stops == 41 && i.km > 13.69 && i.km < 13.76 && i.bytes == m.bytes);
            CHECK(ws::recipe(i, err) == m.recipe && err.empty());
            CHECK(!ws::rate(i.id, 9).empty()); // (one's own)
            CHECK(ws::profile(0).items == 1 && ws::profile(0).name == "Prueba 65");
            CHECK(ws::remove(i.id).empty() && ws::list(q).items.empty());
        }
        std::puts("over the net: done");
    }
    fs::remove_all(root, ec);
    std::puts(g_bad ? "FAILED" : "all good");
    return g_bad != 0;
}
