// Maps of Euro Truck Simulator 2, with small files made here: nothing of the game's or of anybody's map.
//   ets2_test                                  the checks
//   ets2_test maps   <.scs/folder>...          the maps in there
//   ets2_test import <omsi root> <map> <maps\folder> <.scs/folder>... [--game <dir>] [--near x z radius]
//   ets2_test export <omsi root> <map dir> <mods dir> <name> [--scs]
#include "ets2/archive.hpp"
#include "ets2/omsi_io.hpp"
#include "ets2/sector.hpp"
#include "ets2/sii.hpp"
#include "omsi/ets2_map.hpp"
#include "omsi/path_utf8.hpp"
#include "ui/i18n.hpp"

#include "../../third_party/miniz/miniz.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>

#ifndef _WIN32 // (the other languages are in a file that needs Windows: out of it this runs in Spanish or English)
namespace omsi::ui::i18n {
const char* from_english(Lang, const char* en) { return en; }
} // namespace omsi::ui::i18n
#endif

using namespace omsi::ets2;
namespace fs = std::filesystem;
namespace om = omsi::ets2::om;

namespace {

int g_bad = 0, g_all = 0;
void check(bool ok, const char* what, double got = 0) {
    ++g_all;
    if (!ok) ++g_bad, std::printf("FAIL %s (%g)\n", what, got);
}

std::string squeeze(const std::string& s) {
    mz_ulong n = mz_compressBound(static_cast<mz_ulong>(s.size()));
    std::string o(n, '\0');
    mz_compress(reinterpret_cast<unsigned char*>(o.data()), &n, reinterpret_cast<const unsigned char*>(s.data()), static_cast<mz_ulong>(s.size()));
    o.resize(n);
    return o;
}

// An archive of version 1 or 2 with one file in one folder (squeezed), one as it is, and one marked as encrypted (1 only)
std::string archive(int version) {
    const std::string big(5000, 'a'), small = "hola";
    const std::string z = squeeze(big);
    Writer w;
    w.out = "SCS#";
    w.put(static_cast<u16>(version));
    w.put(u16(0));
    w.out += "CITY";
    if (version == 1) {
        struct E {
            std::string path, data;
            u32 flags, size;
        };
        const E es[] = {{"", "*def\nsmall.txt\n", 1, 15}, {"def", "big.sii\nsecret.sii\n", 1, 19}, {"def/big.sii", z, 2, 5000}, {"def/secret.sii", small, 8, 4}, {"small.txt", small, 0, 4}};
        w.put(u32(5));
        w.put(u32(64));
        w.zeros(64 - w.out.size());
        u64 at = 64 + 5 * 32;
        for (const E& e : es) {
            w.put(path_hash(e.path, 0));
            w.put(at);
            w.put(e.flags);
            w.put(u32(0));
            w.put(e.size);
            w.put(static_cast<u32>(e.data.size()));
            at += e.data.size();
        }
        for (const E& e : es) w.out += e.data;
        return w.out;
    }
    const auto dir = [](const std::vector<std::string>& n) {
        Writer d;
        d.put(static_cast<u32>(n.size()));
        for (const auto& s : n) d.put(static_cast<u8>(s.size()));
        for (const auto& s : n) d.out += s;
        return d.out;
    };
    struct E {
        std::string path, data;
        u32 how, size;
        bool is_dir;
    };
    const std::string root = dir({"/def", "small.txt"}), def = dir({"big.sii"});
    const E es[] = {{"", root, 0, static_cast<u32>(root.size()), true}, {"def", def, 0, static_cast<u32>(def.size()), true}, {"def/big.sii", z, 1, 5000, false}, {"small.txt", small, 0, 4, false}};
    std::string data;
    Writer table, meta;
    u32 k = 0;
    for (const E& e : es) {
        data.resize((data.size() + 15) / 16 * 16);
        const u32 off = static_cast<u32>((64 + data.size()) / 16);
        table.put(path_hash(e.path, 0));
        table.put(k);
        table.put(u16(1));
        table.put(u8(e.is_dir));
        table.put(u8(0));
        meta.put((e.is_dir ? 129u : 128u) << 24 | (k + 1));
        meta.put(static_cast<u32>(e.data.size()) | e.how << 28);
        meta.put(e.size);
        meta.put(u32(0));
        meta.put(off);
        k += 5;
        data += e.data;
    }
    const std::string t = squeeze(table.out), m = squeeze(meta.out);
    w.put(u32(4));
    w.put(static_cast<u32>(t.size()));
    w.put(static_cast<u32>(meta.out.size() / 4));
    w.put(static_cast<u32>(m.size()));
    w.put(static_cast<u64>(64 + data.size()));
    w.put(static_cast<u64>(64 + data.size() + t.size()));
    w.put(u64(0));
    w.zeros(64 - w.out.size());
    return w.out + data + t + m;
}

void test_archives(const fs::path& dir) {
    check(token("euro2") == 7668833, "token");
    check(token_text(token("ger_sh_15")) == "ger_sh_15", "token back");
    for (const int v : {1, 2}) {
        const fs::path p = dir / ("v" + std::to_string(v) + ".scs");
        check(write_disk(p, archive(v)), "write");
        Files f;
        std::string why;
        check(f.add(p, false, why), "open an archive", v);
        check(f.read("/def/big.sii").value_or("") == std::string(5000, 'a'), "squeezed file", v);
        check(f.read("small.txt").value_or("") == "hola", "plain file", v);
        const auto l = f.list("");
        check(l.size() == 2 && l[0].dir && l[0].name == "def", "folder", v);
        if (v == 1) check(!f.read("def/secret.sii") && f.locked() == 1, "encrypted file left alone");
        std::string cut = archive(v);
        cut.resize(cut.size() * 2 / 3);
        check(write_disk(p, cut), "write");
        Files g;
        if (g.add(p, false, why)) (void)g.read("def/big.sii"); // (whatever it says, without falling)
    }
    const fs::path bad = dir / "bad.scs";
    check(write_disk(bad, std::string(300, 'x')), "write");
    Files f;
    std::string why;
    check(!f.add(bad, false, why) && !why.empty(), "not an archive");

    bool locked = false;
    const auto u = parse_sii("SiiNunit\n{\n# a comment\nroad_look : road.try1 {\n name: \"Dos: manos\" // x\n lanes_left[]: traffic_lane.road.local\n lanes_right[]: traffic_lane.road.local\n lanes_right[]: traffic_lane.road.local\n"
                             " road_offset: &40000000\n v: (1, 2.5, 3)\n}\n/* y */ other : a.b\n{\n k: 1\n}\n}\n", &locked);
    check(u.size() == 2 && u[0].name == "road.try1" && u[0].one("name") == "Dos: manos", "sii", static_cast<double>(u.size()));
    if (u.size() == 2) {
        check(u[0].all("lanes_right").size() == 2 && u[0].num("road_offset") == 2 && u[0].all("v").size() == 3, "sii values");
        check(u[1].num("k") == 1, "sii second unit");
    }
    (void)parse_sii("ScsC....", &locked);
    check(locked, "encrypted sii");
}

void test_sector() {
    std::unordered_map<u64, Node> nodes;
    Node a, b;
    a.uid = 11;
    b.uid = 12;
    a.pos = {0, 1, 0};
    b.pos = {100, 3, -100};
    a.rot = quat_along({0, 0, -1});
    b.rot = quat_along({1, 0, 0});
    a.fwd = b.back = 20;
    nodes[11] = a;
    nodes[12] = b;
    Item r;
    r.type = kRoad;
    r.uid = 20;
    r.name = token("ger1");
    r.nodes = {11, 12};
    r.length = 157.08;
    for (Side& s : r.side) {
        s.size = 11;
        s.grid.materials = {{token("34"), 5}};
        s.grid.colors = {0xffffff};
        s.grid.rows = 5;
        s.grid.cols = 3;
        s.grid.quads.assign(15, 0);
        s.grid.offsets = {{5, 2, {0, -1.5, 0}}};
    }
    Item t = r;
    t.type = kTerrain;
    t.uid = 21;
    Item mo;
    mo.type = kModel;
    mo.uid = 22;
    mo.name = token("casa");
    mo.nodes = {11};
    mo.parts = {token("a"), token("b")};
    Item pf;
    pf.type = kPrefab;
    pf.uid = 23;
    pf.name = token("cruce");
    pf.nodes = {11, 12};
    Sector s;
    read_items(s, write_items({&r, &pf}, nodes), "base");
    read_items(s, write_items({&mo, &t}, nodes), "aux");
    read_data(s, write_data({&pf, &r}));
    check(s.problems.empty() && s.items.size() == 4 && s.nodes.size() == 2, "sector there and back", static_cast<double>(s.items.size()));
    for (const Item& i : s.items) {
        if (i.type == kRoad) check(i.has_data && i.side[1].size == 11 && i.side[0].grid.offsets.size() == 1 && i.side[0].grid.offsets[0].d.y == -1.5 && token_text(i.name) == "ger1", "road there and back");
        if (i.type == kTerrain) check(i.side[1].grid.offsets.size() == 1 && std::abs(i.length - 157.08) < 1e-3, "terrain there and back");
        if (i.type == kModel) check(i.parts.size() == 2 && i.nodes[0] == 11, "model there and back");
    }
    check(length(s.nodes[12].pos - b.pos) < 1e-9 && s.nodes[12].back == 20, "node there and back");
    // an item nobody knows: what is before it and the nodes stay
    std::string raw = write_items({&r, &pf}, nodes);
    const u32 odd = 99;
    const std::size_t second = raw.find(std::string("\x04\0\0\0\x17\0\0\0\0\0\0\0", 12));
    check(second != std::string::npos, "second item");
    if (second != std::string::npos) std::memcpy(raw.data() + second, &odd, 4);
    Sector q;
    read_items(q, raw, "odd");
    check(q.problems.size() == 1 && q.items.size() == 1 && q.nodes.size() == 2, "unknown item");
    for (std::size_t n = 0; n < raw.size(); n += 7) { // cut anywhere: no fall
        Sector c;
        read_items(c, raw.substr(0, n), "cut");
    }
    const std::string data = write_data({&r});
    for (std::size_t n = 0; n < data.size(); n += 5) {
        Sector c = s;
        read_data(c, data.substr(0, n));
    }

    MapHeader h;
    h.id = 77;
    h.start = {1, 2, 3};
    const MapHeader h2 = read_mbd(write_mbd(h));
    check(h2.id == 77 && h2.start.z == 3 && h2.scale == 1 && h2.version == kVersion, "mbd there and back");
    int x = 0, z = 0;
    check(sector_name(-1, 12) == "sec-0001+0012" && sector_of_name("sec-0001+0012.base", x, z) && x == -1 && z == 12, "sector's name");
    // a quarter of a circle of 200 m: the game's editor gives this bend 311.27 m (the circle's would be 314.16)
    a.pos = {0, 0, 0}, b.pos = {200, 0, -200};
    check(std::abs(way_length(a.pos, {0, 0, -1}, b.pos, {1, 0, 0}) - 311.27) < 0.1, "length of a bend", way_length(a.pos, {0, 0, -1}, b.pos, {1, 0, 0}));
}

double hill(double x, double y) { return 12 * std::sin(x / 180) * std::cos(y / 150) + 0.01 * x; }

// A small OMSI: a street that goes straight, bends and climbs, a one-way one of three lanes, on a ground with hills
void small_omsi(const fs::path& root) {
    const char* sli = "[texture]\r\na.bmp\r\n\r\n[profile]\r\n0\r\n\r\n[profilepnt]\r\n-4\r\n0\r\n0\r\n0.1\r\n\r\n[profilepnt]\r\n4\r\n0\r\n1\r\n0.1\r\n\r\n[path]\r\n0\r\n-1.75\r\n0\r\n3.5\r\n1\r\n\r\n[path]\r\n0\r\n1.75\r\n0\r\n3.5\r\n0\r\n";
    check(write_disk(root / "Splines" / "Prueba" / "calle.sli", sli), "write");
    check(write_disk(root / "Splines" / "Prueba" / "vereda.sli", "[path]\r\n1\r\n0\r\n0\r\n2\r\n2\r\n"), "write");
    om::Map m;
    m.name = "Prueba ñandú";
    for (int i = -1; i <= 1; ++i)
        for (int j = 0; j <= 1; ++j) {
            auto& t = m.tiles[{i, j}];
            for (int q = 0; q < om::kSide; ++q)
                for (int p = 0; p < om::kSide; ++p) t.heights.push_back(static_cast<float>(hill(i * 300 + p * 5, j * 300 + q * 5)));
        }
    om::Spline s;
    s.sli = "splines\\prueba\\CALLE.sli";
    s.x = -200, s.y = 100, s.heading = 60;
    s.z = hill(s.x, s.y);
    int id = 1;
    const auto add = [&](double len, double r) {
        s.id = id++;
        s.prev = s.id > 1 ? s.id - 1 : 0;
        s.next = id;
        s.length = len;
        s.radius = r;
        s.has_dz = true;
        const V3 e = s.at(len);
        s.dz = hill(e.x, e.y) - s.z;
        const double h = s.heading_at(len) * kPi / 180;
        s.grad1 = (hill(e.x + std::sin(h), e.y + std::cos(h)) - hill(e.x - std::sin(h), e.y - std::cos(h))) * 50;
        m.tiles[m.key_at(s.x, s.y)].splines.push_back(s);
        const V3 n = s.at(len);
        s.heading = s.heading_at(len);
        s.x = n.x, s.y = n.y, s.z = n.z;
        s.grad0 = s.grad1;
    };
    add(80, 0);
    add(60, 90);
    add(50, -70);
    add(120, 0);
    add(40, 400);
    om::Spline v;
    v.sli = "Splines\\Prueba\\vereda.sli";
    v.id = 50, v.x = 10, v.y = 10, v.length = 30;
    m.tiles[{0, 0}].splines.push_back(v);
    om::Object o;
    o.sco = "Sceneryobjects\\x\\casa.sco", o.id = 60, o.x = 20, o.y = 40, o.labels = {"uno", "", "tres"};
    m.tiles[{0, 0}].objects.push_back(o);
    m.entries.push_back({"Terminal", -190, 105, 5, 60});
    om::write_map(root, root / "maps" / "Prueba", m, "prueba");
}

void test_both_ways(const fs::path& dir) {
    const fs::path root = dir / "OMSI 2";
    small_omsi(root);
    om::Map a;
    std::string why;
    check(om::read_map(root / "maps" / "Prueba", a, why), "read the OMSI map");
    check(a.name == "Prueba ñandú" && a.tiles.size() == 6 && a.entries.size() == 1, "OMSI map there and back", static_cast<double>(a.tiles.size()));
    if (!a.entries.empty()) check(std::hypot(a.entries[0].x + 190, a.entries[0].y - 105) < 0.01 && std::abs(a.entries[0].heading - 60) < 0.01, "entry point", a.entries[0].heading);
    check(a.tiles[{0, 0}].objects.size() == 1 && a.tiles[{0, 0}].objects[0].labels.size() == 3, "labels");

    Progress ex;
    ExportOptions eo;
    eo.omsi_root = root;
    eo.map_dir = root / "maps" / "Prueba";
    eo.mods_dir = dir / "mod";
    eo.name = clean_name(a.name);
    eo.scs = true;
    check(eo.name == "prueba_nandu", "clean name");
    run_export(eo, ex);
    for (const auto& n : ex.notes) std::printf("  %s\n", n.c_str());
    for (const auto& s : ex.skipped) std::printf("  - %d %s: %s\n", s.count, s.what.c_str(), s.why.c_str());
    if (!ex.error.empty()) std::printf("  %s\n", ex.error.c_str());
    check(ex.ok && ex.done && fs::exists(ex.zip), "export");
    Progress again;
    run_export(eo, again);
    check(!again.ok && !again.error.empty() && fs::exists(ex.out), "does not write over a mod");

    const auto maps = list_maps({ex.zip}, {});
    check(maps.size() == 1 && maps[0].name == eo.name && !maps[0].game, "the mod's map", static_cast<double>(maps.size()));

    // each thing where it was: every street's node on OMSI's street
    Files f;
    check(f.add(ex.out, false, why), "open the mod");
    double off = 0;
    int roads = 0, chained = 0;
    for (const auto& e : f.list("map/" + eo.name)) {
        if (e.name.find(".base") == std::string::npos) continue;
        Sector s;
        read_items(s, *f.read("map/" + eo.name + "/" + e.name), e.name);
        check(s.problems.empty(), "its sectors are read");
        for (const Item& it : s.items) {
            if (it.type != kRoad) continue;
            ++roads;
            const Way w(s.nodes[it.nodes[0]], s.nodes[it.nodes[1]], it.length);
            chained += s.nodes[it.nodes[0]].back != 0;
            for (const double t : {0.0, 0.3, 0.7, 1.0}) {
                const V3 p = w.at(t);
                double near = 1e9;
                for (const auto& [k, tile] : a.tiles)
                    for (const auto& sp : tile.splines)
                        if (sp.id < 50)
                            for (double d = 0; d <= sp.length; d += 0.05) {
                                const V3 q = sp.at(d);
                                near = std::min(near, length({q.x - p.x, q.y + p.z, q.z - p.y}));
                            }
                off = std::max(off, near);
            }
        }
    }
    check(roads > 1 && chained == roads - 1, "one street after the other", roads);
    check(off < 0.12, "streets where they were", off);

    Progress im;
    ImportOptions io;
    io.omsi_root = root;
    io.mods = {ex.zip};
    io.map = eo.name;
    io.folder = "Vuelta";
    run_import(io, im);
    for (const auto& n : im.notes) std::printf("  %s\n", n.c_str());
    for (const auto& s : im.skipped) std::printf("  - %d %s: %s\n", s.count, s.what.c_str(), s.why.c_str());
    if (!im.error.empty()) std::printf("  %s\n", im.error.c_str());
    check(im.ok && im.done && fs::exists(im.out), "import");
    om::Map b;
    check(om::read_map(root / "maps" / "Vuelta", b, why), "read what was imported");
    double metres = 0, far = 0, gap = 0;
    std::map<int, const om::Spline*> by;
    for (const auto& [k, t] : b.tiles)
        for (const auto& s : t.splines) {
            by[s.id] = &s;
            metres += s.length;
            check(!om::find_file(root, s.sli).empty(), "its .sli is there");
            for (const double q : {0.0, 0.5, 1.0}) {
                const V3 p = s.at(s.length * q);
                double near = 1e9;
                for (const auto& [k2, tile] : a.tiles)
                    for (const auto& sp : tile.splines)
                        if (sp.id < 50)
                            for (double d = 0; d <= sp.length; d += 0.05) near = std::min(near, length(sp.at(d) - p));
                far = std::max(far, near);
            }
        }
    int joined = 0;
    for (const auto& [id, s] : by)
        if (by.count(s->next)) {
            ++joined;
            gap = std::max(gap, length(s->at(s->length) - V3{by[s->next]->x, by[s->next]->y, by[s->next]->z}));
            gap = std::max(gap, std::abs(std::remainder(s->heading_at(s->length) - by[s->next]->heading, 360)) / 10);
        }
    check(std::abs(metres - 350) < 1.5, "metres of street", metres);
    check(far < 0.25, "streets there and back", far);
    check(joined == static_cast<int>(by.size()) - 1, "all in one chain", joined);
    check(gap < 0.05, "no gap between two splines", gap);
    double worst = 0, sum = 0;
    int n = 0;
    for (double x = -290; x < 590; x += 7)
        for (double y = 10; y < 590; y += 7) {
            double g = 0;
            if (!b.ground(x, y, g)) continue;
            double near = 1e9, h = hill(x, y);
            for (const auto& [k, tile] : a.tiles)
                for (const auto& sp : tile.splines)
                    if (sp.id < 50)
                        for (double d = 0; d <= sp.length; d += 2) near = std::min(near, std::hypot(sp.at(d).x - x, sp.at(d).y - y));
            if (near < 25) { // (beside a street it goes down a little, and never over it)
                if (near < 3) check(g < h + 0.1 && g > h - 2, "ground under a street", g - h);
                continue;
            }
            worst = std::max(worst, std::abs(g - h));
            sum += std::abs(g - h);
            ++n;
        }
    std::printf("  ground there and back: %.3f m on average, %.3f at most, in %d places\n", sum / std::max(n, 1), worst, n);
    check(b.tiles.size() == a.tiles.size(), "no more tiles than there were", static_cast<double>(b.tiles.size()));
    check(n > 1000 && worst < 0.5 && sum / n < 0.08, "ground there and back", worst);
    check(b.entries.size() == 1, "an entry point");

    for (const bool out : {true, false}) { // cancelled: nothing stays
        Progress c;
        c.cancel = true;
        if (out) {
            eo.name = "otro";
            run_export(eo, c);
            check(c.done && !c.ok && c.error.empty() && !fs::exists(dir / "mod" / "otro"), "cancel the export");
        } else {
            io.folder = "Otro";
            run_import(io, c);
            check(c.done && !c.ok && c.error.empty() && !fs::exists(root / "maps" / "Otro"), "cancel the import");
        }
    }
}

int report(Progress& pr) {
    for (const auto& n : pr.notes) std::printf("%s\n", n.c_str());
    for (const auto& s : pr.skipped) std::printf("- %d %s: %s\n", s.count, s.what.c_str(), s.why.c_str());
    if (!pr.error.empty()) std::printf("ERROR %s\n", pr.error.c_str());
    if (!pr.out.empty()) std::printf("-> %s\n", omsi::path_utf8(pr.out).c_str());
    return pr.ok ? 0 : 1;
}

} // namespace

int main(int argc, char** argv) {
    const std::vector<std::string> v(argv + 1, argv + argc);
    if (v.size() > 1 && v[0] == "maps") {
        std::vector<std::string> notes;
        for (const auto& m : list_maps({v.begin() + 1, v.end()}, {}, &notes))
            std::printf("%s: %d sectors, version %u, x %.0f..%.0f z %.0f..%.0f, start %.0f %.0f\n", m.name.c_str(), m.sectors, m.version, m.x0, m.x1, m.z0, m.z1, m.start_x, m.start_z);
        for (const auto& n : notes) std::printf("! %s\n", n.c_str());
        return 0;
    }
    if (v.size() > 4 && v[0] == "import") {
        ImportOptions o;
        o.omsi_root = omsi::text_path(v[1]);
        o.map = v[2];
        o.folder = v[3];
        for (std::size_t i = 4; i < v.size(); ++i) {
            if (v[i] == "--game" && i + 1 < v.size()) o.game_dir = omsi::text_path(v[++i]);
            else if (v[i] == "--near" && i + 3 < v.size()) o.center_x = std::atof(v[i + 1].c_str()), o.center_z = std::atof(v[i + 2].c_str()), o.radius_m = std::atof(v[i + 3].c_str()), i += 3;
            else o.mods.push_back(omsi::text_path(v[i]));
        }
        Progress p;
        run_import(o, p);
        return report(p);
    }
    if (v.size() > 4 && v[0] == "export") {
        ExportOptions o;
        o.omsi_root = omsi::text_path(v[1]);
        o.map_dir = omsi::text_path(v[2]);
        o.mods_dir = omsi::text_path(v[3]);
        o.name = v[4];
        o.scs = v.size() > 5 && v[5] == "--scs";
        Progress p;
        run_export(o, p);
        return report(p);
    }
    const fs::path dir = fs::temp_directory_path() / ("ets2_test_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    fs::create_directories(dir);
    try {
        test_archives(dir);
        test_sector();
        test_both_ways(dir);
    } catch (const std::exception& e) {
        check(false, e.what());
    }
    std::error_code ec;
    if (!std::getenv("ETS2_TEST_KEEP")) fs::remove_all(dir, ec);
    else std::printf("kept in %s\n", omsi::path_utf8(dir).c_str());
    std::printf("%d of %d checks passed\n", g_all - g_bad, g_all);
    return g_bad ? 1 : 0;
}
