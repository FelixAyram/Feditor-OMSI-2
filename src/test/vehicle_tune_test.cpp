// vehicle_tune_test: a vehicle's numbers, read and changed only in a copy (omsi/vehicle_tune.hpp). 0 = all well.
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <random>
#include <string>

#include "omsi/vehicle_tune.hpp"

namespace vt = omsi::vehicle_tune;
namespace fs = std::filesystem;
static int s_bad = 0, s_done = 0;
static void is(bool ok, const char* what, const std::string& got = {}) {
    ++s_done;
    if (!ok) ++s_bad, std::printf("MAL: %s %s\n", what, got.substr(0, 400).c_str());
}
static std::string get(const fs::path& p) {
    std::ifstream f(p, std::ios::binary);
    return {std::istreambuf_iterator<char>(f), {}};
}
static void put(const fs::path& p, const std::string& s) {
    fs::create_directories(p.parent_path());
    std::ofstream(p, std::ios::binary) << s;
}
static std::string with(std::string s, const std::string& a, const std::string& b) {
    const auto i = s.find(a);
    return i == s.npos ? s : s.replace(i, a.size(), b);
}
static double of(const vt::Vehicle& v, const std::string& n) {
    for (const auto& q : v.numbers)
        if (q.name == n) return q.value;
    return -12345;
}

int main() {
    const auto root = fs::temp_directory_path() / ("feditor_bus_" + std::to_string(std::random_device{}())), dir = root / "Vehicles" / "Prueba";
    const std::string bus = "Un bus de prueba\xF1\r\n\r\n[friendlyname]\r\nMarca\r\nModelo\r\nBlanco\r\n\r\n[constfile]\r\n2\r\nscript\\motor.txt\r\n..\\..\\..\\fuera.txt\r\n\r\n[mass]\r\n 10.5\r\n\r\n[momentofintertia]\r\n100\r\n110\r\n20\r\n\r\n[boundingbox]\r\n2.5\r\n12\r\n3\r\n0\r\n0\r\n1.6\r\n\r\n"
                            "[inv_min_turnradius]\r\n0.1\r\n\r\n[newachse]\r\nachse_long\r\n3.4\r\nachse_feder\r\n150\r\nachse_antrieb\r\n0\r\n\r\n[newachse]\r\nachse_long\r\n-2.1\r\nachse_feder\r\n300\r\nachse_antrieb\r\n1\r\n\r\n[model]\r\nmodel\\m.cfg\r\n";
    const std::string consts = "motor\r\n[const]\r\nengine_power\r\n180\r\n\r\n[newcurve]\r\ncurva\r\n[pnt]\r\n0\r\n180\r\n\r\n[const]\r\n'comentario\r\nbrake_force\r\n1.25\r\n";
    put(dir / "p.bus", bus), put(dir / "script" / "motor.txt", consts), put(root / "fuera.txt", "[const]\r\nsecreto\r\n1\r\n");
    vt::Vehicle v;
    is(vt::read(dir / "p.bus", v).empty() && v.maker == "Marca" && v.model == "Modelo", "leer", v.model);
    is(of(v, "mass_t") == 10.5 && of(v, "length") == 12 && of(v, "axle1_spring") == 150 && of(v, "axle2_position") == -2.1 && of(v, "axle2_driven") == 1 && of(v, "const:engine_power") == 180 && of(v, "const:brake_force") == 1.25, "los números");
    is(of(v, "const:secreto") == -12345, "fuera de Vehicles no se lee");

    std::vector<vt::File> f;
    is(vt::prepare(dir / "p.bus", "rapido", {{"mass_t", 9}, {"axle2_spring", 320.5}, {"const:engine_power", 250}}, f).empty() && f.size() == 2, "preparar");
    is(!fs::exists(dir / "p_rapido.bus"), "preparar no escribe");
    is(vt::write(f).empty(), "escribir");
    is(get(dir / "p.bus") == bus && get(dir / "script" / "motor.txt") == consts, "el original, igual byte por byte");
    is(get(dir / "motor_rapido.txt") == with(consts, "\r\n180\r\n", "\r\n250\r\n"), "la copia de las constantes", get(dir / "motor_rapido.txt"));
    auto want = with(with(with(with(bus, " 10.5", " 9"), "\r\n300\r\n", "\r\n320.5\r\n"), "script\\motor.txt", "motor_rapido.txt"), "Modelo", "Modelo (rapido)");
    is(get(dir / "p_rapido.bus") == want, "sólo cambia lo pedido", get(dir / "p_rapido.bus"));
    is(vt::read(dir / "p_rapido.bus", v).empty() && of(v, "const:engine_power") == 250 && of(v, "const:brake_force") == 1.25 && of(v, "mass_t") == 9 && v.model == "Modelo (rapido)", "la copia se lee");
    const auto no = [&](const std::string& n, const std::vector<std::pair<std::string, double>>& c, const char* what) { is(!vt::prepare(dir / "p.bus", n, c, f).empty() && f.empty(), what); };
    no("rapido", {{"mass_t", 8}}, "no se pisa una copia"), no("../x", {{"mass_t", 8}}, "nombre con ruta"), no("", {{"mass_t", 8}}, "sin nombre"), no("a b", {{"mass_t", 8}}, "nombre con espacio");
    no("b", {}, "sin cambios"), no("b", {{"mass_t", 1e9}}, "fuera de rango"), no("b", {{"mass_t", NAN}}, "no es un número"), no("b", {{"nada", 1}}, "no existe"), no("b", {{"mass_t", 8}, {"mass_t", 9}}, "dos veces");
    { // UTF-16, as OMSI's own editor writes some
        std::string w = "\xFF\xFE";
        for (const char c : std::string("[mass]\r\n12\r\n")) w += c, w += '\0';
        put(dir / "w.bus", w);
        is(vt::prepare(dir / "w.bus", "x", {{"mass_t", 13}}, f).empty() && f.size() == 1 && f[0].bytes == with(w, std::string("1\0002\0", 4), std::string("1\0003\0", 4)), "UTF-16");
    }
    { // damaged files
        std::mt19937 rng(3);
        for (int i = 0; i < 3000; ++i) {
            auto s = bus;
            for (int k = 0; k < 6; ++k) {
                const auto at = rng() % s.size();
                if (rng() % 2) s[at] = static_cast<char>(rng());
                else s.erase(at, rng() % 20);
            }
            put(dir / "r.bus", s);
            (void)vt::read(dir / "r.bus", v);
            (void)vt::prepare(dir / "r.bus", "x", {{"mass_t", 13}, {"const:engine_power", 1}}, f);
            for (const auto& q : f) is(q.at.parent_path() == dir, "siempre al lado");
        }
    }
    std::error_code ec;
    fs::remove_all(root, ec);
    std::printf("%d pruebas, %d mal\n", s_done, s_bad);
    return s_bad ? 1 : 0;
}
