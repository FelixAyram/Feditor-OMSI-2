// own_building_test: the houses and details made from measures (omsi/own_building.hpp): what is asked for is checked, the
// mesh is sound (finite, looking outwards, inside its measures), and the files are as OMSI reads them. 0 = all well.
//   own_building_test <folder>: also leaves there some of them, to look at.
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <random>
#include <string>

#include "o3d/o3d_loader.hpp"
#include "omsi/own_building.hpp"

using namespace omsi;
namespace ob = omsi::own_building;
namespace fs = std::filesystem;
using Json = bng::JsonValue;

static int s_bad = 0, s_done = 0;
static void is(bool ok, const char* what, const std::string& got = {}) {
    ++s_done;
    if (!ok) ++s_bad, std::printf("MAL: %s %s\n", what, got.substr(0, 300).c_str());
}
static Json json(const std::string& s) {
    Json j;
    is(bng::json_parse(s, j).ok, "JSON de la prueba", s);
    return j;
}
static std::string bytes(const fs::path& p) {
    std::ifstream f(p, std::ios::binary);
    return {std::istreambuf_iterator<char>(f), {}};
}
static double area(const o3d::WritableMesh& m, double* volume = nullptr) {
    double a = 0, v = 0;
    for (const auto& t : m.triangles) {
        const auto *p = m.vertices[t.i0].position, *q = m.vertices[t.i1].position, *r = m.vertices[t.i2].position;
        const double x = double(q[1] - p[1]) * (r[2] - p[2]) - double(q[2] - p[2]) * (r[1] - p[1]), y = double(q[2] - p[2]) * (r[0] - p[0]) - double(q[0] - p[0]) * (r[2] - p[2]), z = double(q[0] - p[0]) * (r[1] - p[1]) - double(q[1] - p[1]) * (r[0] - p[0]);
        a += std::sqrt(x * x + y * y + z * z) / 2, v += (p[0] * x + p[1] * y + p[2] * z) / 6;
    }
    if (volume) *volume = v;
    return a;
}
static void sound(const ob::Made& m, const char* who) {
    bool fine = true;
    for (const auto& v : m.mesh.vertices) {
        for (const float q : {v.position[0], v.position[1], v.position[2], v.uv[0], v.uv[1]}) fine = fine && std::isfinite(q) && std::fabs(q) < 1000;
        fine = fine && std::fabs(std::hypot(v.normal[0], v.normal[1], v.normal[2]) - 1.f) < 0.001f;
    }
    for (const auto& t : m.mesh.triangles) {
        fine = fine && t.i0 < m.mesh.vertices.size() && t.i1 < m.mesh.vertices.size() && t.i2 < m.mesh.vertices.size() && t.material < m.mesh.materials.size();
        if (!fine) break;
        const auto *a = m.mesh.vertices[t.i0].position, *b = m.mesh.vertices[t.i1].position, *c = m.mesh.vertices[t.i2].position, *n = m.mesh.vertices[t.i0].normal;
        const double x = double(b[1] - a[1]) * (c[2] - a[2]) - double(b[2] - a[2]) * (c[1] - a[1]), y = double(b[2] - a[2]) * (c[0] - a[0]) - double(b[0] - a[0]) * (c[2] - a[2]), z = double(b[0] - a[0]) * (c[1] - a[1]) - double(b[1] - a[1]) * (c[0] - a[0]);
        fine = fine && x * n[0] + y * n[1] + z * n[2] > -1e-6;
    }
    is(fine, "malla sana", who);
    is(m.mesh.materials.size() == m.textures.size() && m.textures.size() <= ob::kMostTextures && m.mesh.triangles.size() <= ob::kMostTriangles, "dentro del tope", who);
    for (const auto& t : m.textures) is(t.day.bgr.size() == static_cast<std::size_t>(t.day.w * t.day.h * 3) && t.day.w >= 64 && t.day.w <= 1024 && (t.day.w & (t.day.w - 1)) == 0 && (t.day.h & (t.day.h - 1)) == 0, "textura de potencia de dos", t.file);
}
static ob::Made made(const char* who, const std::string& ask, const fs::path& out, bool details = false) {
    ob::Building b;
    ob::Made m;
    const auto j = json(ask);
    const auto bad = details ? ob::read_details(j, b) : ob::read_building(j, b);
    is(bad.empty(), who, bad);
    if (!bad.empty()) return m;
    const auto why = ob::make(b, m);
    is(why.empty(), who, why);
    sound(m, who);
    if (!out.empty()) is(ob::write(out / ob::folder_name(b.name), ob::folder_name(b.name), m).empty(), "escribir", who);
    return m;
}

int main(int argc, char** argv) {
    const fs::path out = argc > 1 ? fs::path(argv[1]) : fs::path{};
    { // closed bodies: their volume says that they look outwards all round
        for (const char* k : {"box", "cylinder", "wedge"}) {
            const auto m = made(k, std::string(R"({"name":"a","details":[{"kind":")") + k + R"(","width":2,"depth":3,"height":4,"x":5,"y":-7,"z":1,"turn":33}]})", {}, true);
            double v = 0;
            (void)area(m.mesh, &v);
            const double want = k[0] == 'b' ? 24 : k[0] == 'w' ? 12 : 3.14159 * 1 * 1.5 * 4;
            is(std::fabs(v - want) < want * 0.04, "volumen", std::string(k) + " " + std::to_string(v));
            is(std::fabs(m.high - 5) < 0.01, "alto", std::to_string(m.high));
        }
        // turned clockwise: what was at the front (south) goes to the west
        const auto m = made("giro", R"({"name":"a","details":[{"kind":"wedge","width":2,"depth":2,"height":1,"turn":90}]})", {}, true);
        float west = 0, east = 0;
        for (const auto& v : m.mesh.vertices) (v.position[0] < 0 ? west : east) = (std::max)(v.position[0] < 0 ? west : east, v.position[2]);
        is(west < 0.01f && east > 0.99f, "giro en el sentido del reloj", std::to_string(west) + " " + std::to_string(east));
    }
    const char* kHouse = R"({"name":"Casa de ladrillo","width":10,"depth":8,"floors":2,"floor_height":2.8,"walls":{"material":"brick","color":"#9a4f3c","plinth":0.6,"windows":{"width":1.2,"height":1.4,"shutters":true}},
        "front":{"doors":[{"at":0.5,"color":"#2f4f3a"}]},"back":{"windows":{"each_floor":2}},"roof":{"kind":"gable","pitch":38,"material":"roof_tiles"},
        "details":[{"kind":"box","material":"brick","x":3,"y":1,"z":6,"width":0.7,"depth":0.7,"height":4},{"kind":"steps","x":0,"y":-4.4,"width":1.8,"depth":0.9,"height":0.34},{"kind":"awning","x":0,"y":-4.6,"z":2.4,"width":2.2,"depth":1.2}]})";
    const char* kTower = R"({"name":"Edificio céntrico","width":18,"depth":14,"floors":9,"floor_height":2.9,"ground_floor_height":4,"walls":{"material":"plaster","color":"#d8cdb4","windows":{"each_floor":5,"width":1.4,"height":1.6}},
        "front":{"shop":true,"doors":[{"at":0.5,"width":1.6,"height":2.5,"glass":true}]},"roof":{"kind":"flat","parapet":1},
        "wings":[{"wing_x":14,"wing_y":2,"width":10,"depth":10,"floors":3,"roof":{"kind":"hip","material":"slate"}},{"wing_x":0,"wing_y":0,"up":27.2,"width":6,"depth":5,"floors":1,"walls":{"windows":{"each_floor":0}},"roof":{"kind":"shed","material":"metal"}}],
        "details":[{"kind":"balcony","x":-5.4,"y":-7.5,"z":6.8},{"kind":"balcony","x":5.4,"y":-7.5,"z":6.8},{"kind":"window","x":0,"y":7.03,"z":12,"turn":180},{"kind":"railing","x":0,"y":-6.5,"z":28.2,"width":17}]})";
    const auto house = made("casa", kHouse, out);
    is(house.high > 5.6f + 3.f && house.high < 10.1f, "alto de la casa", std::to_string(house.high));
    is(!house.walls.triangles.empty() && house.walls.triangles.size() >= 8, "choque de la casa");
    const auto tower = made("edificio", kTower, out);
    is(tower.high > 28 && tower.textures.size() < 20, "edificio", std::to_string(tower.textures.size()));
    (void)made("oficinas", R"({"name":"Oficinas","width":24,"depth":16,"floors":6,"floor_height":3.2,"walls":{"material":"glass","windows":{"each_floor":0}},"front":{"doors":[{"width":3,"height":2.6,"glass":true}]},"roof":{"kind":"flat","parapet":0.4}})", out);
    { // the front's picture: a hole for each window, the door in it, the colour asked for
        ob::Building b;
        is(ob::read_building(json(R"({"name":"x","width":10,"depth":8,"floors":1,"walls":{"color":"#4080c0","windows":{"each_floor":3}}})"), b).empty(), "casa simple");
        is(b.volumes[0].fronts[0].doors.size() == 1 && b.volumes[0].fronts[2].doors.empty(), "la puerta, sólo adelante");
        ob::Made m;
        is(ob::make(b, m).empty(), "casa simple");
        double r = 0, g = 0, bl = 0;
        int n = 0;
        const auto& t = m.textures[0].day;
        for (int y = t.h / 20; y < t.h / 6; ++y)
            for (int x = t.w / 20; x < t.w - t.w / 20; ++x, ++n) {
                const auto* p = &t.bgr[static_cast<std::size_t>((y * t.w + x) * 3)];
                bl += p[0], g += p[1], r += p[2];
            }
        is(std::fabs(r / n - 64) < 14 && std::fabs(g / n - 128) < 20 && std::fabs(bl / n - 192) < 26, "el color pedido", std::to_string(r / n) + " " + std::to_string(g / n) + " " + std::to_string(bl / n));
        b.volumes[0].roof.kind = ob::Roof::Kind::flat, b.volumes[0].roof.parapet = 0;
        (void)ob::make(b, m);
        double v = 0;
        (void)area(m.mesh, &v);
        is(std::fabs(v - 10 * 8 * 2.8) < 8, "volumen de la casa", std::to_string(v)); // (less its holes; the floor is at z = 0: nothing to add)
    }
    { // what makes no sense is told, and never gets to be made
        const auto no = [](const char* ask, bool details = false) {
            ob::Building b;
            is(!(details ? ob::read_details(json(ask), b) : ob::read_building(json(ask), b)).empty(), "pedido malo", ask);
        };
        no(R"({"name":""})"), no(R"({"name":"a","width":0})"), no(R"({"name":"a","width":1e9})"), no(R"({"name":"a","floors":500})"), no(R"({"name":"a","walls":{"color":"rojo"}})"), no(R"({"name":"a","walls":{"material":"oro"}})");
        no(R"({"name":"a","walls":{"windows":{"width":"x"}}})"), no(R"({"name":"a"})", true), no(R"({"name":"a","details":[{"kind":"gun"}]})", true), no(R"({"name":"a","details":[{"kind":"box","width":-1}]})", true);
        std::string many = R"({"name":"a","details":[{"kind":"box"})";
        for (int i = 0; i < 300; ++i) many += R"(,{"kind":"box"})";
        no((many + "]}").c_str(), true);
        std::string colours = R"({"name":"a","details":[{"kind":"box"})";
        for (int i = 10; i < 50; ++i) colours += R"(,{"kind":"box","color":"#)" + std::to_string(i) + R"(0000"})";
        ob::Building b;
        ob::Made m;
        is(ob::read_details(json(colours + "]}"), b).empty() && !ob::make(b, m).empty(), "demasiadas texturas");
    }
    is(ob::folder_name("../../Windows\\x") == "Windows_x" && ob::folder_name("CON") == "o_CON" && ob::folder_name("com1") == "o_com1" && ob::folder_name("Peluquería Ñandú") == "Peluqueria_nandu" && ob::folder_name("  ") == "objeto" && ob::folder_name("家") == "objeto", "nombre de carpeta", ob::folder_name("Peluquería Ñandú"));
    { // the files
        const auto dir = fs::temp_directory_path() / ("feditor_casa_" + std::to_string(std::random_device{}()));
        is(ob::write(dir, "casa", house).empty(), "escribir la casa");
        const auto sco = bytes(dir / "casa.sco");
        is(sco.find("[mesh]\r\ncasa.o3d\r\n") != sco.npos && sco.find("[collision_mesh]\r\ncasa_c.o3d\r\n") != sco.npos && sco.find("[matl_nightmap]\r\nfrente_1_noche.bmp\r\n") != sco.npos && sco.find("[fixed]") != sco.npos, ".sco", sco);
        for (const auto& t : house.textures) {
            const auto b = bytes(dir / "texture" / t.file);
            is(b.size() == 54 + t.day.bgr.size() && b.compare(0, 2, "BM") == 0 && static_cast<unsigned char>(b[28]) == 24, ".bmp", t.file);
        }
        const auto o = bytes(dir / "model" / "casa.o3d");
        std::uint32_t n = 0;
        if (o.size() > 13) std::memcpy(&n, o.data() + 9, 4);
        is(o.size() > 13 && static_cast<unsigned char>(o[0]) == 0x84 && o[1] == 0x19 && o[2] == 4 && o[8] == 0x17 && n == house.mesh.vertices.size(), ".o3d");
        is(!ob::write(dir, "casa", house).empty() && bytes(dir / "casa.sco") == sco, "no se pisa nada");
        std::error_code ec;
        fs::remove_all(dir, ec);
    }
    { // whatever comes
        std::mt19937 rng(9);
        const std::string seed = kTower;
        int built = 0;
        for (int i = 0; i < 1500; ++i) {
            std::string s = seed;
            for (unsigned k = 0, n = 1 + rng() % 4; k < n; ++k) {
                const auto at = rng() % s.size();
                if (rng() % 3) s[at] = "0123456789.-e\"{}[]"[rng() % 18];
                else s.erase(at, 1 + rng() % 5);
            }
            Json j;
            ob::Building b;
            if (!bng::json_parse(s, j).ok || !ob::read_building(j, b).empty()) continue;
            if (++built % 40) continue; // (painting takes its time)
            ob::Made m;
            if (ob::make(b, m).empty()) sound(m, "pedido al azar");
        }
        is(built > 50, "pedidos al azar", std::to_string(built));
    }
    // An .o3d of each version, a small shape of our own: the counts have 16 bits up to version 2 and 32 from 3 on
    {
        const fs::path dir = fs::temp_directory_path() / "feditor_o3d_versions";
        std::error_code ec;
        fs::create_directories(dir, ec);
        for (int version = 1; version <= 7; ++version)
            for (const bool wide : {false, true}) {
                if (wide && version < 3) continue;
                std::string b = "\x84\x19";
                const auto num = [&b](std::uint32_t v, int n) { for (int k = 0; k < n; ++k) b += static_cast<char>(v >> (8 * k)); };
                num(static_cast<std::uint32_t>(version), 1);
                if (version >= 3) num(wide ? 1 : 0, 1);
                if (version >= 4) num(0xFFFFFFFFu, 4);
                num(0x17, 1), num(5, version >= 3 ? 4 : 2), b.append(5 * 32, '\0');
                num(0x49, 1), num(3, version >= 3 ? 4 : 2), b.append(3 * (wide ? 14 : 8), '\0');
                num(0x26, 1), num(2, 2);
                for (int k = 0; k < 2; ++k) b.append(44, '\0'), num(5, 1), b += "a.bmp";
                const fs::path p = dir / ("v" + std::to_string(version) + (wide ? "w" : "") + ".o3d");
                std::ofstream(p, std::ios::binary).write(b.data(), static_cast<std::streamsize>(b.size()));
                const auto m = o3d::load_mapped(p);
                is(m && m->mesh().vertex_count == 5 && m->mesh().triangle_count == 3 && m->mesh().material_count == 2, ".o3d de la version", p.filename().string());
            }
        fs::remove_all(dir, ec);
    }
    std::printf("%d pruebas, %d mal\n", s_done, s_bad);
    return s_bad ? 1 : 0;
}
