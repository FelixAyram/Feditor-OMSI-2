#include "routegen/city_look.hpp"
#include "routegen/look_rules.hpp"

#include "omsi/logger.hpp"
#include "omsi/path_utf8.hpp"
#include "ui/i18n.hpp"

#define NOMINMAX
#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <map>
#include <mutex>
#include <set>
#include <sstream>
#include <tuple>

namespace omsi::routegen {

namespace fs = std::filesystem;
using omsi::ui::i18n::tr_lit;

namespace {

struct Anchor { // a place in a country
    char cc[3];
    float lat, lon;
};
#include "routegen/world_looks.inc.cpp"

// ---- the looks ----

std::vector<CityLook> make_looks() {
    struct Row {
        const char *id, *name, *fallback;
        float pitched, slope, mansard, bay, chimneys, setback, railing, garage, balcony, plot;
        int lo, hi;
        bool row;
    };
    const Row rows[] = {
        // roof with a ridge, its slope, mansard, bay window, chimneys, front garden (m), railing, garage, balcony, plot (m), storeys, wall to wall
        {"ba", tr_lit("Buenos Aires"), "", 0.05f, 14.f, 0.f, 0.f, 0.f, 0.f, 0.12f, 0.3f, 0.3f, 8.66f, 1, 2, true},
        {"ba_palermo", tr_lit("Buenos Aires: Palermo y barrios viejos"), "ba", 0.05f, 14.f, 0.03f, 0.f, 0.f, 0.f, 0.1f, 0.22f, 0.55f, 8.66f, 1, 3, true},
        {"ba_colegiales", tr_lit("Buenos Aires: Colegiales, Belgrano R y zona norte"), "ba", 0.18f, 28.f, 0.f, 0.f, 0.06f, 0.8f, 0.45f, 0.35f, 0.35f, 8.66f, 1, 2, true},
        {"ba_solano", tr_lit("Conurbano: Solano, Quilmes, Varela, La Matanza"), "ba", 0.4f, 12.f, 0.f, 0.f, 0.f, 2.8f, 0.75f, 0.45f, 0.08f, 10.f, 1, 2, true},
        {"ba_flores", tr_lit("Buenos Aires: Flores, Floresta y Caballito"), "ba_colegiales", 0.12f, 18.f, 0.02f, 0.f, 0.f, 0.4f, 0.3f, 0.35f, 0.4f, 8.66f, 1, 3, true},
        {"ba_9dejulio", tr_lit("Buenos Aires: 9 de Julio y el Centro"), "ba_palermo", 0.f, 14.f, 0.15f, 0.f, 0.05f, 0.f, 0.05f, 0.05f, 0.8f, 10.f, 6, 12, true},
        {"brazil", tr_lit("Brasil"), "ba", 0.7f, 20.f, 0.f, 0.f, 0.f, 3.f, 0.85f, 0.6f, 0.25f, 10.f, 1, 2, true},
        {"mexico", tr_lit("México y Centroamérica"), "ba", 0.08f, 12.f, 0.f, 0.f, 0.f, 1.f, 0.6f, 0.55f, 0.3f, 8.f, 1, 2, true},
        {"usa", tr_lit("Estados Unidos y Canadá"), "london", 0.92f, 30.f, 0.f, 0.15f, 0.35f, 7.f, 0.1f, 0.7f, 0.05f, 15.f, 1, 2, false},
        {"london", tr_lit("Londres"), "ireland", 0.95f, 38.f, 0.f, 0.6f, 0.85f, 2.2f, 0.35f, 0.05f, 0.03f, 5.4f, 2, 3, false},
        {"england", tr_lit("Inglaterra, Gales y Escocia"), "london", 0.97f, 38.f, 0.f, 0.4f, 0.85f, 3.2f, 0.3f, 0.1f, 0.f, 5.4f, 2, 2, false},
        {"ireland", tr_lit("Irlanda"), "london", 0.97f, 36.f, 0.f, 0.3f, 0.8f, 5.5f, 0.2f, 0.3f, 0.f, 6.8f, 2, 2, false},
        {"paris", tr_lit("París"), "france", 0.12f, 35.f, 0.8f, 0.f, 0.7f, 0.f, 0.05f, 0.03f, 0.85f, 13.f, 5, 7, false},
        {"france", tr_lit("Francia"), "paris", 0.75f, 38.f, 0.2f, 0.f, 0.6f, 1.f, 0.15f, 0.2f, 0.25f, 9.f, 2, 4, false},
        {"netherlands", tr_lit("Países Bajos y Bélgica"), "london", 0.85f, 45.f, 0.f, 0.35f, 0.6f, 2.5f, 0.15f, 0.12f, 0.1f, 6.f, 2, 3, false},
        {"poland", tr_lit("Polonia y Europa del Este"), "germany", 0.75f, 38.f, 0.f, 0.f, 0.5f, 4.f, 0.85f, 0.4f, 0.35f, 14.f, 1, 2, false},
        {"germany", tr_lit("Alemania, Austria y Suiza"), "poland", 0.9f, 42.f, 0.f, 0.05f, 0.5f, 3.f, 0.35f, 0.35f, 0.3f, 11.f, 2, 3, false},
        {"italy", tr_lit("Italia"), "spain", 0.8f, 19.f, 0.f, 0.f, 0.35f, 1.f, 0.5f, 0.2f, 0.6f, 11.f, 2, 4, false},
        {"spain", tr_lit("España"), "italy", 0.5f, 20.f, 0.f, 0.f, 0.15f, 0.f, 0.2f, 0.2f, 0.7f, 9.f, 2, 4, false},
        {"portugal", tr_lit("Portugal"), "spain", 0.8f, 22.f, 0.f, 0.f, 0.4f, 0.8f, 0.5f, 0.25f, 0.5f, 8.f, 1, 3, false},
    };
    // air conditioners a window, the tanks on the roofs; what is not here has neither
    const std::tuple<const char*, float, char> kCool[] = {{"ba", 0.35f, 'r'}, {"ba_palermo", 0.45f, 'c'}, {"ba_colegiales", 0.4f, 'c'}, {"ba_solano", 0.25f, 'r'}, {"ba_flores", 0.4f, 'r'}, {"ba_9dejulio", 0.5f, 'c'},
                                                           {"brazil", 0.4f, 'c'}, {"mexico", 0.2f, 'r'}, {"usa", 0.12f, 0}, {"france", 0.04f, 0}, {"poland", 0.06f, 0}, {"italy", 0.35f, 0}, {"spain", 0.45f, 0}, {"portugal", 0.25f, 0}};
    std::vector<CityLook> v;
    for (const Row& r : rows) {
        CityLook l;
        l.id = r.id, l.name = r.name, l.fallback = r.fallback;
        l.pitched = r.pitched, l.slope = r.slope, l.mansard = r.mansard, l.bay = r.bay, l.chimneys = r.chimneys, l.setback = r.setback, l.railing = r.railing;
        l.garage = r.garage, l.balcony = r.balcony, l.plot = r.plot, l.storeys_lo = r.lo, l.storeys_hi = r.hi, l.row = r.row;
        l.centre_yellow = r.row || l.id == "usa"; // (the Americas)
        for (const auto& [id, ac, tank] : kCool)
            if (l.id == id) l.ac = ac, l.tank = tank;
        v.push_back(std::move(l));
    }
    add_world(v);
    return v;
}

// ---- where ----

struct Town { // a part of the world with a look of its own: its middle, how far it goes
    const char* id;
    double lat, lon, km;
};
constexpr Town kTowns[] = {
    {"ba_palermo", -34.5850, -58.4280, 2.4},   {"ba_palermo", -34.5990, -58.4400, 1.7}, // Palermo; Villa Crespo
    {"ba_palermo", -34.6100, -58.4180, 1.5},   {"ba_palermo", -34.6220, -58.3710, 1.4}, // Almagro; San Telmo
    {"ba_colegiales", -34.5735, -58.4500, 1.2}, {"ba_colegiales", -34.5660, -58.4660, 1.5}, // Colegiales; Belgrano R
    {"ba_colegiales", -34.5490, -58.4720, 1.5}, {"ba_colegiales", -34.6010, -58.5130, 1.6}, // Núñez, Saavedra; Villa Devoto
    {"ba_colegiales", -34.5250, -58.4800, 3.0}, {"ba_colegiales", -34.4900, -58.5050, 4.0}, // Vicente López; Martínez, Acassuso
    {"ba_colegiales", -34.4600, -58.5300, 4.0}, // San Isidro, Beccar
    {"ba_flores", -34.6290, -58.4640, 1.6},     {"ba_flores", -34.6300, -58.4840, 1.0}, // Flores; Floresta
    {"ba_flores", -34.6190, -58.4420, 1.2},     {"ba_9dejulio", -34.6080, -58.3810, 1.0}, // Caballito; the Obelisk
    {"ba_9dejulio", -34.5955, -58.3820, 0.7},   {"ba_9dejulio", -34.6180, -58.3815, 0.6}, // Retiro; Constitución
    {"london", 51.5074, -0.1278, 30},          {"paris", 48.8566, 2.3422, 9},
};
// The city of Buenos Aires itself; what lies round it, out to 45 km, is its suburbs
constexpr double kCaba[][2] = {{-34.533, -58.460}, {-34.549, -58.501}, {-34.615, -58.531}, {-34.654, -58.529}, {-34.705, -58.461}, {-34.662, -58.420}, {-34.656, -58.368}, {-34.632, -58.335}, {-34.570, -58.370}};

// A place in each country, some in the big ones: what lies nearest says which country it is, near enough for a look.
constexpr Anchor kAnchors[] = {
    {"AR", -34.6f, -58.4f}, {"AR", -31.4f, -64.2f}, {"AR", -32.9f, -68.6f}, {"AR", -26.8f, -65.2f}, {"AR", -24.8f, -65.4f}, {"AR", -27.5f, -58.8f}, {"AR", -27.4f, -55.95f}, {"AR", -38.0f, -57.6f}, {"AR", -38.7f, -62.3f}, {"AR", -38.95f, -68.1f},
    {"AR", -41.1f, -71.0f}, {"AR", -45.9f, -67.5f}, {"AR", -51.6f, -69.2f}, {"AR", -32.9f, -60.7f}, {"UY", -34.85f, -56.1f}, {"UY", -32.3f, -57.0f}, {"PY", -25.3f, -57.5f}, {"PY", -25.5f, -54.8f}, {"CL", -33.45f, -70.7f}, {"CL", -36.8f, -73.0f},
    {"CL", -41.5f, -73.0f}, {"CL", -23.65f, -70.4f}, {"CL", -29.9f, -71.2f}, {"CL", -53.15f, -70.9f}, {"BO", -16.5f, -68.1f}, {"BO", -17.8f, -63.2f}, {"PE", -12.05f, -77.0f}, {"PE", -16.4f, -71.5f}, {"PE", -8.1f, -79.0f}, {"EC", -0.2f, -78.5f},
    {"EC", -2.2f, -79.9f}, {"CO", 4.6f, -74.1f}, {"CO", 10.4f, -75.5f}, {"CO", 3.4f, -76.5f}, {"CO", 6.2f, -75.6f}, {"VE", 10.5f, -66.9f}, {"VE", 10.6f, -71.6f}, {"VE", 8.3f, -62.7f}, {"BR", -23.55f, -46.6f}, {"BR", -22.9f, -43.2f},
    {"BR", -30.0f, -51.2f}, {"BR", -25.4f, -49.3f}, {"BR", -19.9f, -43.9f}, {"BR", -15.8f, -47.9f}, {"BR", -12.95f, -38.5f}, {"BR", -8.05f, -34.9f}, {"BR", -3.7f, -38.5f}, {"BR", -3.1f, -60.0f}, {"BR", -1.45f, -48.5f}, {"BR", -20.45f, -54.6f},
    {"BR", -29.7f, -53.8f}, {"MX", 19.4f, -99.1f}, {"MX", 25.6f, -100.3f}, {"MX", 20.7f, -103.4f}, {"MX", 32.45f, -116.9f}, {"MX", 21.0f, -89.6f}, {"MX", 28.6f, -106.1f}, {"GT", 14.6f, -90.5f}, {"CR", 9.9f, -84.1f}, {"PA", 9.0f, -79.5f},
    {"CU", 23.1f, -82.4f}, {"CU", 20.0f, -75.8f}, {"DO", 18.5f, -69.9f}, {"US", 40.7f, -74.0f}, {"US", 41.9f, -87.6f}, {"US", 34.05f, -118.2f}, {"US", 29.8f, -95.4f}, {"US", 25.8f, -80.2f}, {"US", 33.75f, -84.4f}, {"US", 39.7f, -105.0f},
    {"US", 47.6f, -122.3f}, {"US", 32.7f, -117.15f}, {"US", 33.4f, -112.1f}, {"US", 45.0f, -93.3f}, {"US", 42.4f, -71.1f}, {"US", 27.5f, -99.5f}, {"US", 31.8f, -106.4f}, {"CA", 43.7f, -79.4f}, {"CA", 45.5f, -73.6f}, {"CA", 49.25f, -123.1f},
    {"CA", 51.05f, -114.1f}, {"CA", 49.9f, -97.1f}, {"GB", 51.5f, -0.1f}, {"GB", 53.5f, -2.2f}, {"GB", 55.95f, -3.2f}, {"GB", 51.5f, -3.2f}, {"GB", 54.6f, -5.95f}, {"GB", 50.4f, -4.1f}, {"GB", 57.5f, -4.2f}, {"GB", 51.1f, 1.2f}, {"GB", 54.95f, -1.6f},
    {"IE", 53.35f, -6.25f}, {"IE", 51.9f, -8.5f}, {"IE", 53.3f, -9.05f}, {"IE", 54.3f, -8.5f}, {"IE", 54.95f, -7.75f}, {"IE", 54.0f, -6.45f}, {"IE", 52.3f, -7.1f}, {"FR", 48.85f, 2.35f}, {"FR", 45.75f, 4.85f}, {"FR", 43.3f, 5.4f}, {"FR", 43.6f, 1.45f},
    {"FR", 44.85f, -0.6f}, {"FR", 47.2f, -1.55f}, {"FR", 48.55f, 7.7f}, {"FR", 50.6f, 3.0f}, {"FR", 43.7f, 7.25f}, {"FR", 48.4f, -4.5f}, {"FR", 50.9f, 1.85f}, {"FR", 47.3f, 5.05f}, {"FR", 42.7f, 2.9f}, {"FR", 41.9f, 8.7f}, {"FR", 49.2f, -0.4f},
    {"BE", 50.85f, 4.35f}, {"BE", 51.2f, 3.2f}, {"BE", 50.6f, 5.55f}, {"NL", 52.35f, 4.9f}, {"NL", 51.45f, 5.5f}, {"NL", 53.2f, 6.55f}, {"NL", 51.5f, 3.6f}, {"LU", 49.6f, 6.1f}, {"DE", 52.5f, 13.4f}, {"DE", 53.55f, 10.0f}, {"DE", 48.15f, 11.6f},
    {"DE", 50.1f, 8.7f}, {"DE", 51.2f, 6.8f}, {"DE", 51.05f, 13.7f}, {"DE", 48.8f, 9.2f}, {"DE", 49.45f, 11.1f}, {"DE", 54.3f, 13.1f}, {"DE", 48.0f, 7.85f}, {"DE", 52.4f, 9.75f}, {"CH", 47.35f, 8.55f}, {"CH", 46.2f, 6.15f}, {"CH", 46.0f, 8.95f},
    {"AT", 48.2f, 16.35f}, {"AT", 47.25f, 11.4f}, {"AT", 47.05f, 15.45f}, {"AT", 47.8f, 13.05f}, {"IT", 41.9f, 12.5f}, {"IT", 45.45f, 9.2f}, {"IT", 45.05f, 7.65f}, {"IT", 44.4f, 8.95f}, {"IT", 43.8f, 11.25f}, {"IT", 43.85f, 10.25f},
    {"IT", 44.1f, 9.85f}, {"IT", 43.9f, 8.0f}, {"IT", 45.45f, 12.3f}, {"IT", 40.85f, 14.25f}, {"IT", 41.1f, 16.85f}, {"IT", 38.1f, 13.35f}, {"IT", 39.2f, 9.1f}, {"IT", 45.65f, 13.75f}, {"IT", 46.5f, 11.35f}, {"ES", 40.4f, -3.7f},
    {"ES", 41.4f, 2.15f}, {"ES", 37.4f, -6.0f}, {"ES", 39.45f, -0.4f}, {"ES", 43.25f, -2.95f}, {"ES", 42.2f, -8.7f}, {"ES", 36.7f, -4.4f}, {"ES", 41.65f, -0.9f}, {"ES", 28.1f, -15.4f}, {"ES", 39.55f, 2.65f}, {"PT", 38.7f, -9.15f},
    {"PT", 41.15f, -8.6f}, {"PT", 37.0f, -7.95f}, {"PT", 32.65f, -16.9f}, {"PL", 52.25f, 21.0f}, {"PL", 50.05f, 19.95f}, {"PL", 51.1f, 17.05f}, {"PL", 54.35f, 18.65f}, {"PL", 52.4f, 16.9f}, {"PL", 53.45f, 14.55f}, {"PL", 53.1f, 23.15f},
    {"PL", 51.25f, 22.55f}, {"PL", 50.05f, 22.0f}, {"CZ", 50.1f, 14.4f}, {"CZ", 49.2f, 16.6f}, {"CZ", 49.8f, 18.25f}, {"SK", 48.15f, 17.1f}, {"SK", 48.7f, 21.25f}, {"HU", 47.5f, 19.05f}, {"HU", 47.55f, 21.6f}, {"SI", 46.05f, 14.5f},
    {"HR", 45.8f, 16.0f}, {"HR", 43.5f, 16.45f}, {"RS", 44.8f, 20.45f}, {"BA", 43.85f, 18.4f}, {"RO", 44.45f, 26.1f}, {"RO", 46.75f, 23.6f}, {"BG", 42.7f, 23.3f}, {"GR", 37.95f, 23.7f}, {"GR", 40.65f, 22.95f}, {"TR", 41.0f, 29.0f},
    {"TR", 39.95f, 32.85f}, {"UA", 50.45f, 30.5f}, {"UA", 49.85f, 24.0f}, {"BY", 53.9f, 27.55f}, {"LT", 54.7f, 25.3f}, {"LV", 56.95f, 24.1f}, {"EE", 59.4f, 24.75f}, {"RU", 55.75f, 37.6f}, {"RU", 59.95f, 30.3f}, {"RU", 54.7f, 20.5f},
    {"DK", 55.7f, 12.55f}, {"DK", 56.15f, 10.2f}, {"SE", 59.35f, 18.05f}, {"SE", 57.7f, 11.95f}, {"SE", 55.6f, 13.0f}, {"NO", 59.9f, 10.75f}, {"NO", 60.4f, 5.3f}, {"FI", 60.15f, 24.95f}, {"AU", -33.85f, 151.2f}, {"AU", -37.8f, 145.0f},
    {"AU", -27.5f, 153.0f}, {"AU", -31.95f, 115.85f}, {"NZ", -36.85f, 174.75f}, {"NZ", -41.3f, 174.8f}, {"ZA", -26.2f, 28.05f}, {"ZA", -33.9f, 18.45f}, {"MA", 33.55f, -7.6f}, {"IL", 32.1f, 34.8f}, {"EG", 30.05f, 31.25f},
};

// The look of a country, and of those most like it
const char* look_for(const std::string& cc) {
    static const std::map<std::string, const char*> kBy{
        {"AR", "ba"}, {"UY", "ba"}, {"PY", "ba_solano"}, {"CL", "ba"}, {"BO", "ba_solano"}, {"PE", "ba"}, {"EC", "ba"}, {"CO", "ba"}, {"VE", "ba"}, {"BR", "brazil"},
        {"MX", "mexico"}, {"GT", "mexico"}, {"HN", "mexico"}, {"SV", "mexico"}, {"NI", "mexico"}, {"CR", "mexico"}, {"PA", "mexico"}, {"CU", "mexico"}, {"DO", "mexico"}, {"PR", "mexico"},
        {"US", "usa"}, {"CA", "usa"}, {"GB", "england"}, {"AU", "london"}, {"NZ", "london"}, {"ZA", "london"}, {"IE", "ireland"}, {"FR", "france"}, {"LU", "france"}, {"BE", "netherlands"}, {"NL", "netherlands"},
        {"DE", "germany"}, {"DK", "germany"}, {"SE", "germany"}, {"NO", "germany"}, {"FI", "germany"}, {"PL", "poland"}, {"CZ", "poland"}, {"SK", "poland"}, {"HU", "poland"}, {"SI", "germany"},
        {"HR", "italy"}, {"RS", "poland"}, {"BA", "poland"}, {"ME", "italy"}, {"MK", "poland"}, {"AL", "italy"}, {"RO", "poland"}, {"BG", "poland"}, {"MD", "poland"}, {"UA", "poland"}, {"BY", "poland"}, {"LT", "poland"}, {"LV", "poland"}, {"EE", "poland"}, {"RU", "poland"},
        {"IT", "italy"}, {"SM", "italy"}, {"MT", "italy"}, {"GR", "italy"}, {"CY", "italy"}, {"TR", "italy"}, {"IL", "spain"}, {"ES", "spain"}, {"AD", "spain"}, {"PT", "portugal"}};
    const auto it = kBy.find(cc);
    return it == kBy.end() ? world_look(cc) : it->second;
}
double km_between(double la, double lo, double la2, double lo2) {
    double d = std::fabs(lo - lo2);
    if (d > 180) d = 360 - d;
    const double x = d * std::cos((la + la2) * 0.5 * 0.017453292519943295) * 111.32, y = (la - la2) * 110.95;
    return std::sqrt(x * x + y * y);
}
bool in_caba(double la, double lo) {
    bool in = false;
    const std::size_t n = std::size(kCaba);
    for (std::size_t i = 0, j = n - 1; i < n; j = i++)
        if ((kCaba[i][0] > la) != (kCaba[j][0] > la) && lo < (kCaba[j][1] - kCaba[i][1]) * (la - kCaba[i][0]) / (kCaba[j][0] - kCaba[i][0]) + kCaba[i][1]) in = !in;
    return in;
}

// ---- its files ----

fs::path assets_looks() {
    static const fs::path dir = [] {
        wchar_t b[MAX_PATH * 4];
        const DWORD n = GetModuleFileNameW(nullptr, b, static_cast<DWORD>(std::size(b)));
        if (n == 0 || n >= std::size(b)) return fs::path{};
        std::error_code ec;
        for (fs::path d = fs::path(b).parent_path(); !d.empty(); d = d.parent_path()) { // (beside the program, or the source's own)
            if (fs::is_directory(d / "assets" / "looks", ec)) return d / "assets" / "looks";
            if (d == d.parent_path()) break;
        }
        return fs::path{};
    }();
    return dir;
}

std::vector<LookFront> read_fronts(const fs::path& file) {
    std::vector<LookFront> out;
    std::ifstream in(file, std::ios::binary);
    std::string l;
    int bad = 0;
    while (std::getline(in, l)) {
        while (!l.empty() && (l.back() == '\r' || l.back() == ' ' || l.back() == '\t')) l.pop_back();
        if (l.rfind("\xEF\xBB\xBF", 0) == 0) l.erase(0, 3);
        if (l.empty() || l[0] == '#') continue;
        std::vector<std::string> c(1);
        for (const char ch : l) {
            if (ch == ',' || ch == ';') c.emplace_back();
            else if (ch != ' ' && ch != '"') c.back() += ch;
        }
        if (c[0].empty() || c[0][0] < '0' || c[0][0] > '9') continue; // (the names of the columns)
        const auto num = [&](std::size_t i, double none) { return i < c.size() && !c[i].empty() ? std::strtod(c[i].c_str(), nullptr) : none; };
        const auto whole = [&](std::size_t i, int none) { return static_cast<int>(std::lround(num(i, none))); };
        LookFront f;
        f.sheet = whole(0, 0), f.x = whole(1, 0), f.y = whole(2, 0), f.w = whole(3, 0), f.h = whole(4, 0);
        static const std::map<std::string, LookFront::Kind> kKinds{{"house", LookFront::house}, {"shop", LookFront::shop}, {"flats", LookFront::flats}, {"shed", LookFront::shed}, {"party", LookFront::party}, {"roof", LookFront::roof}};
        const auto k = c.size() > 5 ? kKinds.find(c[5]) : kKinds.end();
        f.width_m = static_cast<float>(num(6, 0)), f.height_m = static_cast<float>(num(7, 0));
        f.storeys = (std::max)(1, whole(8, 1));
        f.garage_x0 = static_cast<float>(num(9, -1)), f.garage_x1 = static_cast<float>(num(10, -1));
        f.text = whole(11, 0) != 0, f.photo = whole(12, -1);
        f.r = whole(13, -1), f.g = whole(14, -1), f.b = whole(15, -1);
        if (k == kKinds.end() || f.sheet < 0 || f.sheet > 25 || f.x < 0 || f.y < 0 || f.w < 8 || f.h < 8 || !(f.width_m > 0.2f) || !(f.height_m > 0.2f)) {
            ++bad;
            continue;
        }
        f.door_x0 = static_cast<float>(num(16, -1)), f.door_x1 = static_cast<float>(num(17, -1));
        f.bay_x0 = static_cast<float>(num(18, -1)), f.bay_x1 = static_cast<float>(num(19, -1));
        for (const auto& [a, b] : {std::pair{&f.garage_x0, &f.garage_x1}, std::pair{&f.door_x0, &f.door_x1}, std::pair{&f.bay_x0, &f.bay_x1}})
            if (!(*b > *a) || *a < 0) *a = *b = -1;
        f.kind = k->second;
        out.push_back(f);
    }
    if (bad) log::warn("routegen: " + path_utf8(file) + ": " + std::to_string(bad) + " lines not understood");
    return out;
}

} // namespace

const std::vector<CityLook>& all_looks() {
    static const std::vector<CityLook> v = make_looks();
    return v;
}

int look_index(const std::string& id) {
    const auto& v = all_looks();
    for (std::size_t i = 0; i < v.size(); ++i)
        if (v[i].id == id) return static_cast<int>(i);
    return -1;
}

std::string country_near(double lat, double lon) {
    double least = 1e18;
    const char* cc = "";
    const auto look = [&](const auto& list) {
        for (const Anchor& a : list)
            if (const double d = km_between(lat, lon, a.lat, a.lon); d < least) least = d, cc = a.cc;
    };
    look(kAnchors), look(kWorldAnchors);
    return cc;
}

const CityLook& look_of(const std::string& cc, double lat, double lon) { return look_of(cc, lat, lon, std::nan("")); }
const CityLook& look_of(const std::string& cc, double lat, double lon, double up) {
    const auto& all = all_looks();
    const auto by = [&](const char* id) -> const CityLook& {
        const int i = id ? look_index(id) : -1;
        return all[static_cast<std::size_t>(i < 0 ? 0 : i)];
    };
    const Town* town = nullptr;
    double best = 1;
    for (const Town& t : kTowns)
        if (const double d = km_between(lat, lon, t.lat, t.lon) / t.km; d < best) best = d, town = &t;
    if (town) return by(town->id);
    if (km_between(lat, lon, -34.6037, -58.3816) < 55 && lon < -57.95) return by(in_caba(lat, lon) ? "ba" : "ba_solano");
    std::string c = cc;
    for (char& ch : c) ch = static_cast<char>(ch >= 'a' && ch <= 'z' ? ch - 32 : ch);
    c = land_there(look_for(c) ? c : country_near(lat, lon), lat, lon);
    return by(alpine(c, lat, lon, up) ? "alpine" : look_for(c));
}

fs::path look_dir(const CityLook& l) {
    const fs::path dir = assets_looks();
    std::error_code ec;
    return dir.empty() || !fs::is_directory(dir / l.id, ec) ? fs::path{} : dir / l.id;
}

// What a look without pictures borrows: "look:photo,photo;look:..."
static std::vector<LookFront> lent_to(const CityLook& l) {
    std::vector<LookFront> out;
    std::istringstream all(l.loans);
    for (std::string part; std::getline(all, part, ';');) {
        const auto colon = part.find(':');
        const int who = colon == std::string::npos ? -1 : look_index(part.substr(0, colon));
        const fs::path dir = who < 0 ? fs::path{} : look_dir(all_looks()[static_cast<std::size_t>(who)]);
        if (dir.empty()) continue;
        std::vector<int> ids;
        std::istringstream in(part.substr(colon + 1));
        for (std::string id; std::getline(in, id, ',');) ids.push_back(std::atoi(id.c_str()));
        for (LookFront f : read_fronts(dir / "fronts.csv"))
            if (std::find(ids.begin(), ids.end(), f.photo) != ids.end()) f.from = who, out.push_back(f);
    }
    return out;
}

fs::path pictures_dir(const CityLook& l) {
    fs::path dir = look_dir(l);
    if (const auto colon = l.loans.find(':'); dir.empty() && colon != std::string::npos)
        if (const int who = look_index(l.loans.substr(0, colon)); who >= 0) dir = look_dir(all_looks()[static_cast<std::size_t>(who)]);
    return dir;
}

const std::vector<LookFront>& fronts_of(const CityLook& l) {
    static std::mutex mu;
    static std::map<std::string, std::vector<LookFront>> kept; // (what a map gives out stays where it is)
    std::lock_guard<std::mutex> lk(mu);
    const auto it = kept.find(l.id);
    if (it != kept.end()) return it->second;
    const fs::path dir = look_dir(l);
    return kept.emplace(l.id, dir.empty() ? lent_to(l) : read_fronts(dir / "fronts.csv")).first->second;
}

std::string look_texture(const CityLook& l, const std::string& stem) { return "asp_" + l.id + "_" + stem + ".dds"; }

} // namespace omsi::routegen

#include "routegen/look_rules.inc.cpp"
