// Maps of Euro Truck Simulator 2, with small files made here: nothing of the game's or of anybody's map.
//   ets2_test                                  the checks
//   ets2_test maps   <.scs/folder>...          the maps in there
//   ets2_test import <omsi root> <map> <maps\folder> <.scs/folder>... [--game <dir>] [--near x z radius]
//   ets2_test export <omsi root> <map dir> <mods dir> <name> [--scs] [--others]
#include "ets2/archive.hpp"
#include "ets2/model.hpp"
#include "ets2/omsi_io.hpp"
#include "ets2/picture.hpp"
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

void test_locked(const fs::path& dir) {
    // a .zip marked as with a password that has none; the last file really is changed
    const std::string text(3000, 'q'), sec = "map/prueba/sec+0001-0002.base";
    mz_zip_archive z{};
    check(mz_zip_writer_init_heap(&z, 0, 0), "zip");
    check(mz_zip_writer_add_mem(&z, sec.c_str(), text.data(), text.size(), MZ_BEST_SPEED) && mz_zip_writer_add_mem(&z, "plain.txt", "hola", 4, 0) && mz_zip_writer_add_mem(&z, "real.txt", text.data(), text.size(), MZ_BEST_SPEED), "zip");
    void* p = nullptr;
    size_t n = 0;
    check(mz_zip_writer_finalize_heap_archive(&z, &p, &n), "zip");
    std::string b(static_cast<const char*>(p), n);
    mz_free(p);
    mz_zip_writer_end(&z);
    for (std::size_t i = 0; (i = b.find("PK\x01\x02", i)) != std::string::npos; ++i) b[i + 8] |= 1;
    for (std::size_t i = 0; (i = b.find("PK\x03\x04", i)) != std::string::npos; ++i) b[i + 6] |= 1;
    const auto at = b.find("real.txt") + 8;
    for (std::size_t i = at; i < at + 12; ++i) b[i] = static_cast<char>(b[i] ^ 0x5a);
    const fs::path zip = dir / "locked.scs";
    check(write_disk(zip, b), "write");
    for (const bool own : {false, true}) {
        Files f;
        f.unlock = own;
        std::string why;
        check(f.add(zip, false, why), "open a marked zip");
        check(f.read(sec).has_value() == own && f.read("plain.txt").has_value() == own, "marked as locked: only when asked");
        check(!own || f.read(sec) == text, "what it says");
        check(!f.read("real.txt"), "really locked stays closed");
        check(f.locked() == (own ? 1 : 3), "counted", f.locked());
    }
    // a HashFS without its list, its definitions scrambled
    const std::string def = "SiiNunit\n{\nroad_look : road.x {\n name: \"x\"\n}\n}\n";
    std::string odd("3nK\x01\0\x29", 6);
    for (std::size_t i = 0; i < def.size(); ++i) {
        const unsigned k = (0x29 + i) & 255, t = (k << 2) ^ (k ^ 255);
        odd += static_cast<char>(static_cast<unsigned char>(def[i]) ^ static_cast<unsigned char>((t << 3) ^ k));
    }
    const std::pair<std::string, std::string> es[] = {{"map/mi_mapa/sec-0003+0004.base", text}, {"def/world/road_look.zz9.sii", odd}};
    Writer w;
    w.out = "SCS#";
    w.put(u16(1));
    w.put(u16(7));
    w.out += "CITY";
    w.put(u32(2));
    w.put(u32(64));
    w.zeros(64 - w.out.size());
    u64 off = 64 + 2 * 32;
    for (const auto& [path, data] : es) {
        w.put(path_hash(path, 7));
        w.put(off);
        w.put(u32(0));
        w.put(u32(0));
        w.put(static_cast<u32>(data.size()));
        w.put(static_cast<u32>(data.size()));
        off += data.size();
    }
    for (const auto& e : es) w.out += e.second;
    const fs::path hid = dir / "Mi_Mapa_v2.scs";
    check(write_disk(hid, w.out), "write");
    for (const bool own : {false, true}) {
        Files f;
        f.unlock = own;
        std::string why;
        check(f.add(hid, false, why), "open one without a list");
        const auto l = f.list("map/mi_mapa");
        check(l.size() == (own ? 1u : 0u) && (!own || l[0].name == "sec-0003+0004.base"), "its sectors found by name");
        int locked = 0;
        const auto u = load_defs(f, "def/world", "road_look", &locked);
        check(u.size() == (own ? 1u : 0u) && (!own || u[0].name == "road.x"), "its definitions by what they say");
    }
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

    // a mod that adds to the game's map has its sectors and no .mbd
    const fs::path adds = dir / "adds";
    fs::create_directories(adds / "map");
    fs::copy(ex.out / "map" / eo.name, adds / "map" / "usa", fs::copy_options::recursive);
    const auto more = list_maps({adds}, {});
    check(more.size() == 1 && more[0].name == "usa" && more[0].addon && !more[0].game && more[0].sectors == maps[0].sectors, "a mod without a map of its own", static_cast<double>(more.size()));
    if (!more.empty()) check(more[0].start_x > more[0].x0 && more[0].start_x < more[0].x1 && more[0].start_z > more[0].z0 && more[0].start_z < more[0].z1, "and where it has streets", more[0].start_x);
    ImportOptions ao;
    ao.omsi_root = root;
    ao.mods = {adds};
    ao.map = "usa";
    ao.folder = "Agregado";
    Progress ap;
    run_import(ao, ap);
    check(ap.ok && fs::exists(ap.out), "it is imported");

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

// ---- models, crossings and pictures

std::string pmg_of(const Mesh& m) { // version 0x15: one piece, with its places, normals and uv one after another
    Writer w;
    w.out = "\x15gmP";
    for (const int v : {1, 1, 0, 0, 0}) w.put(v);
    w.put(u64(0));
    w.f3((m.lo + m.hi) * 0.5);
    w.f(length(m.hi - m.lo) / 2);
    w.f3(m.lo), w.f3(m.hi);
    for (const int v : {0, 0, 0, 112, 0, 0, 0, 0, 0, 0}) w.put(v);
    const i32 verts = 112 + 100, tri = verts + static_cast<i32>(m.points.size()) * 32;
    w.zeros(112 - w.out.size());
    w.put(static_cast<i32>(m.faces.size() * 3));
    w.put(static_cast<i32>(m.points.size()));
    for (const int v : {0, 1, 0}) w.put(v);
    w.f3({}), w.f(1), w.f3(m.lo), w.f3(m.hi);
    for (const i32 v : {-1, verts, verts + 12, verts + 24, -1, -1, -1, -1, -1, tri}) w.put(v);
    w.zeros(static_cast<std::size_t>(verts) - w.out.size());
    for (const auto& p : m.points) {
        for (const float v : p.p) w.f(v);
        for (const float v : p.n) w.f(v);
        for (const float v : p.uv) w.f(v);
    }
    for (const auto& f : m.faces)
        for (const u32 v : {f.a, f.b, f.c}) w.put(static_cast<u16>(v));
    return w.out;
}
std::string pmd_of(const std::string& mat) {
    Writer w;
    for (const int v : {4, 1, 1, 1, 1, 1, 0, 0, 0, 64, 0, 0, 0, 0, 72, 0}) w.put(v);
    w.put(token("default"));
    w.put(u32(76));
    w.out += mat + '\0';
    return w.out;
}
std::string ppd_of(const Crossing& x) {
    Writer w;
    w.put(u32(0x19));
    const u32 n[3] = {static_cast<u32>(x.arms.size()), static_cast<u32>(x.curves.size()), static_cast<u32>(x.lights.size())};
    for (const u32 v : {n[0], n[1], 0u, n[2], 0u, 0u, 0u, 0u, 0u, 0u, 0u}) w.put(v);
    const u32 a = 4 + 11 * 4 + 12 * 4, c = a + n[0] * 104, l = c + n[1] * 132;
    for (const u32 v : {a, c, l, l, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u}) w.put(v);
    const auto rot = [&](const Quat& q) { w.f(q.w), w.f(q.x), w.f(q.y), w.f(q.z); };
    for (const auto& q : x.arms) {
        w.zeros(16);
        w.f3(q.pos), w.f3(q.dir);
        w.zeros(64);
    }
    for (const auto& q : x.curves) {
        w.zeros(16);
        w.f3(q.a), w.f3(q.b);
        rot(q.ra), rot(q.rb);
        w.f(q.length);
        for (const auto* v : {&q.next, &q.prev})
            for (std::size_t i = 0; i < 4; ++i) w.put(i < v->size() ? (*v)[i] : -1);
        w.zeros(8);
        w.put(q.light);
        w.zeros(12);
    }
    for (const auto& q : x.lights) {
        w.f3(q.pos);
        rot(q.rot);
        w.put(q.type), w.put(q.id);
        for (const double v : q.times) w.f(v);
        w.f(q.offset);
        w.zeros(28);
    }
    return w.out;
}
double clockwise(const Mesh& m) { // +1: all its faces are, seen from where their normals look
    double s = 0;
    for (const auto& f : m.faces) {
        const auto at = [&](u32 i) { return V3{m.points[i].p[0], m.points[i].p[1], m.points[i].p[2]}; };
        const auto& n = m.points[f.a].n;
        s += dot(cross(at(f.b) - at(f.a), at(f.c) - at(f.a)), {n[0], n[1], n[2]}) < 0 ? 1 : -1;
    }
    return m.faces.empty() ? 0 : s / static_cast<double>(m.faces.size());
}
std::string zip_of(const std::vector<std::pair<std::string, std::string>>& files) {
    mz_zip_archive z{};
    mz_zip_writer_init_heap(&z, 0, 1 << 16);
    for (const auto& [n, d] : files) mz_zip_writer_add_mem(&z, n.c_str(), d.data(), d.size(), MZ_BEST_SPEED);
    void* p = nullptr;
    std::size_t n = 0;
    mz_zip_writer_finalize_heap_archive(&z, &p, &n);
    std::string o(static_cast<const char*>(p), n);
    mz_free(p);
    mz_zip_writer_end(&z);
    return o;
}

void test_models(const fs::path& dir) {
    Mesh m = box_mesh({-1, 0, -2}, {3, 2.5, 4});
    m.measure();
    check(clockwise(m) == 1, "a box's faces look out", clockwise(m));
    bool locked = false;
    Mesh b;
    check(write_o3d(dir / "caja.o3d", m) && read_o3d(dir / "caja.o3d", b, locked) && !locked, "an .o3d there and back");
    check(b.points.size() == m.points.size() && length(b.lo - m.lo) < 1e-5 && length(b.hi - m.hi) < 1e-5 && clockwise(b) == 1, "the same box", clockwise(b));
    std::string raw;
    check(read_disk(dir / "caja.o3d", raw), "read");
    raw[4] = 5; // a key: its author's lock
    check(write_disk(dir / "cifrado.o3d", raw) && !read_o3d(dir / "cifrado.o3d", b, locked) && locked, "a locked .o3d is left alone");
    for (std::size_t n = 0; n < raw.size(); n += 7) {
        std::string cut = pmg_of(m).substr(0, n);
        check(write_disk(dir / "cut" / "a.pmg", cut), "write");
        Files f;
        std::string why;
        Mesh q;
        if (f.add(dir / "cut", false, why)) check(!read_model(f, "a.pmd", 0, q), "a model cut short", static_cast<double>(n));
    }

    Image im;
    im.w = 8, im.h = 4;
    for (int i = 0; i < 32; ++i)
        for (const int v : {i * 8, 255 - i * 8, i, 128 + i}) im.rgba.push_back(static_cast<u8>(v));
    Image back;
    check(read_image(write_tga(im, true), back) && back.w == 8 && back.rgba == im.rgba, "a .tga there and back");
    std::vector<u8> rgb;
    for (std::size_t i = 0; i < im.rgba.size(); ++i)
        if (i % 4 != 3) rgb.push_back(im.rgba[i]);
    std::string s;
    check(om::write_bmp(dir / "a.bmp", 8, 4, rgb) && read_disk(dir / "a.bmp", s) && read_image(s, back) && back.h == 4 && back.rgba[0] == 0 && back.rgba[1] == 255 && back.rgba[33] == 255 - 64, "a .bmp there and back");
    std::string rows; // a .png whose rows are kept as what each adds to the one above
    for (std::size_t y = 0; y < 4; ++y) {
        rows += '\2';
        for (std::size_t i = 0; i < 32; ++i) rows += static_cast<char>(im.rgba[y * 32 + i] - (y ? im.rgba[y * 32 + i - 32] : 0));
    }
    std::string png = "\x89PNG\r\n\x1a\n";
    const auto chunk = [&](const char* tag, const std::string& data) {
        for (int i = 3; i >= 0; --i) png += static_cast<char>(data.size() >> (8 * i));
        png += tag + data + "crc.";
    };
    chunk("IHDR", std::string("\0\0\0\x08\0\0\0\x04\x08\x06\0\0\0", 13));
    chunk("IDAT", squeeze(rows));
    chunk("IEND", "");
    check(read_image(png, back) && back.rgba == im.rgba, "a .png");
    Writer d; // one DXT1 block of two colours
    d.out = "DDS ";
    for (const u32 v : {124u, 0x1007u, 4u, 4u, 8u, 0u, 1u}) d.put(v);
    d.zeros(44);
    d.put(u32(32)), d.put(u32(4));
    d.out += "DXT1";
    d.zeros(128 - d.out.size());
    d.put(u16(0xf800)), d.put(u16(0x001f)), d.put(u32(0x55555554));
    check(read_image(d.out, back) && back.w == 4 && back.rgba[0] == 255 && back.rgba[2] == 0 && back.rgba[6] == 255, "a .dds");
    Image odd;
    odd.w = 100, odd.h = 3, odd.rgba.assign(1200, 77);
    const Image fit = fit_image(odd);
    check(fit.w == 128 && fit.h == 4 && fit.rgba[5] == 77, "sides that are powers of two", fit.w);
}

Crossing three_ways() { // a T of 18 m arms, one lane each way, with lights
    Crossing x;
    x.arms = {{{0, 0, 18}, {0, 0, -1}}, {{18, 0, 0}, {-1, 0, 0}}, {{0, 0, -18}, {0, 0, 1}}};
    for (int a = 0; a < 3; ++a)
        for (int b = 0; b < 3; ++b) {
            if (a == b) continue;
            const auto &p = x.arms[static_cast<std::size_t>(a)], &q = x.arms[static_cast<std::size_t>(b)];
            Crossing::Curve c;
            c.a = p.pos + V3{-p.dir.z, 0, p.dir.x} * 2.25;
            c.b = q.pos - V3{-q.dir.z, 0, q.dir.x} * 2.25;
            c.ra = quat_along(p.dir), c.rb = quat_along(q.dir * -1.0);
            c.length = way_length(c.a, p.dir, c.b, q.dir * -1.0);
            c.light = a == 1;
            c.from = a, c.to = b;
            x.curves.push_back(c);
        }
    for (u32 i = 0; i < 2; ++i) x.lights.push_back({{6, 0, 18}, {}, 0, i, {15, 2, 23, 2}, i * 21.0});
    return x;
}

void test_things(const fs::path& dir) {
    // a mod with a map: a street into a crossing and one out of it, a house of its own, and a tree, a house and a sign of the game's
    const Crossing x = three_ways();
    Mesh house = box_mesh({-5, 0, -3}, {5, 6, 3}), tree = box_mesh({-2, 0, -2}, {2, 11, 2}), sign = box_mesh({-0.5, 0, -0.05}, {0.5, 3, 0.05});
    for (Mesh* m : {&house, &tree, &sign}) m->measure();
    std::string tga = write_tga(fit_image({4, 4, std::vector<u8>(64, 90)}), false);
    const auto model = [](const char* n, const char* more = "") { return "model_def : model." + std::string(n) + " {\n model_desc: \"/model/" + n + ".pmd\"\n" + more + "}\n"; };
    std::vector<std::pair<std::string, std::string>> mod = {
        {"def/world/model.feria.sii", "SiiNunit\n{\n" + model("casita") + "}\n"},
        {"def/world/prefab.feria.sii", "SiiNunit\n{\nprefab_model : prefab.te {\n model_desc: \"/prefab/te.pmd\"\n prefab_desc: \"/prefab/te.ppd\"\n}\n}\n"},
        {"prefab/te.ppd", ppd_of(x)},
        {"model/casita.pmd", pmd_of("pared.mat")},
        {"model/casita.pmg", pmg_of(house)},
        {"model/pared.mat", "material : \"eut2.dif\"\n{\n\ttexture : \"pared.tobj\"\n\ttexture_name : \"texture_base\"\n}\n"},
        {"model/pared.tobj", "map 2d pared.tga\n"},
        {"model/pared.tga", tga},
    };
    const std::vector<std::pair<std::string, std::string>> game = {
        {"def/world/model.sii", "SiiNunit\n{\n" + model("arbol", " vegetation_model: \"x\"\n") + model("edificio") + "}\n"},
        {"def/world/sign.sii", "SiiNunit\n{\nsign_model : sign.pare {\n model_desc: \"/model/pare.pmd\"\n}\n}\n"},
        {"model/arbol.pmd", pmd_of("a.mat")},      {"model/arbol.pmg", pmg_of(tree)}, {"model/edificio.pmd", pmd_of("a.mat")}, {"model/edificio.pmg", pmg_of(house)},
        {"model/pare.pmd", pmd_of("a.mat")},       {"model/pare.pmg", pmg_of(sign)},
    };
    std::unordered_map<u64, Node> nodes;
    std::vector<Item> items;
    u64 id = 100;
    const auto node = [&](const V3& p, const Quat& q) {
        Node n;
        n.uid = ++id, n.pos = p, n.rot = q;
        nodes[n.uid] = n;
        return n.uid;
    };
    // the crossing turned 30 degrees to the left, at 500, 10, -300
    const Quat turn = quat_yaw_pitch(kPi / 6, 0);
    const V3 zero{500, 10, -300};
    const auto at = [&](const V3& p) { return zero + turn.rotate(p); };
    Item pre;
    pre.type = kPrefab, pre.uid = ++id, pre.name = token("te"), pre.variant = token("default"), pre.origin = 1;
    for (const std::size_t i : {1, 2, 0}) pre.nodes.push_back(node(at(x.arms[i].pos), turn * quat_along(x.arms[i].dir * (i == 1 ? 1.0 : -1.0))));
    const auto road = [&](u64 a, u64 b) {
        Item r;
        r.type = kRoad, r.uid = ++id, r.name = token("ger1"), r.nodes = {a, b}, r.length = length(nodes[b].pos - nodes[a].pos);
        nodes[a].fwd = nodes[b].back = r.uid;
        items.push_back(r);
    };
    road(node(at({118, 0, 0}), turn * quat_along({-1, 0, 0})), pre.nodes[0]);
    road(pre.nodes[2], node(at({0, 0, 118}), turn * quat_along({0, 0, 1})));
    nodes[pre.nodes[0]].fwd = pre.uid;
    nodes[pre.nodes[1]].fwd = pre.uid;
    nodes[pre.nodes[2]].back = pre.uid;
    items.push_back(pre);
    const auto put = [&](const char* n, const V3& p, double yaw) {
        Item o;
        o.type = kModel, o.uid = ++id, o.name = token(n), o.look = o.variant = token("default");
        o.nodes = {node(at(p), quat_yaw_pitch(yaw, 0))};
        items.push_back(o);
    };
    put("casita", {40, 0, 30}, kPi / 2);
    put("arbol", {30, 0, -30}, 0);
    put("edificio", {70, 0, 40}, 0);
    put("edificio", {60, 0, 0}, 0); // over the street: left out
    put("nada", {50, 0, 50}, 0);
    std::vector<const Item*> base, aux;
    for (const Item& i : items) (i.type == kModel ? aux : base).push_back(&i);
    const std::string sec = "map/feria/" + sector_name(0, -1);
    mod.insert(mod.end(), {{"map/feria.mbd", write_mbd({})}, {sec + ".base", write_items(base, nodes)}, {sec + ".aux", write_items(aux, nodes)}, {sec + ".data", write_data(base)}});
    check(write_disk(dir / "feria.scs", zip_of(mod)) && write_disk(dir / "ets" / "base.scs", zip_of(game)), "write");

    const fs::path root = dir / "OMSI 2";
    ImportOptions o;
    o.omsi_root = root;
    o.mods = {dir / "feria.scs"};
    o.game_dir = dir / "ets";
    o.map = "feria";
    o.folder = "Feria";
    Progress pr;
    run_import(o, pr);
    for (const auto& n : pr.notes) std::printf("  %s\n", n.c_str());
    for (const auto& s : pr.skipped) std::printf("  - %d %s: %s\n", s.count, s.what.c_str(), s.why.c_str());
    if (!pr.error.empty()) std::printf("  %s\n", pr.error.c_str());
    check(pr.ok, "import the fair");
    om::Map m;
    std::string why;
    check(om::read_map(root / "maps" / "Feria", m, why), "read it");
    std::string cars;
    check(read_disk(root / "maps" / "Feria" / "ailists.cfg", cars) && cars.find("NormalCars") != std::string::npos && fs::exists(root / "maps" / "Feria" / "unsched_trafficdens.txt"), "who drives there");
    const auto flat = [](const V3& p) { return V3{p.x, -p.z, p.y}; };
    int own = 0, boxes = 0, trees = 0, cross = 0;
    std::vector<std::pair<V3, V3>> lanes; // where each way of the crossing starts and ends on the map
    for (const auto& [k, t] : m.tiles)
        for (const auto& b : t.objects) {
            om::Sco s;
            const fs::path f = om::find_file(root, b.sco);
            if (b.sco.find("entrypoint") != std::string::npos) continue;
            check(!f.empty() && om::read_sco(f, s), "its .sco is there");
            Mesh q;
            bool locked = false;
            if (!s.meshes.empty()) check(read_o3d(s.meshes[0], q, locked) && clockwise(q) == 1, "its model is read");
            if (!s.paths.empty()) {
                ++cross;
                check(s.surface && s.absheight && s.lights.size() == 2 && std::abs(s.cycle - 42) < 0.01, "a crossing one drives on, with lights", s.cycle);
                check(std::hypot(b.x - 500, b.y - 300) < 0.01 && std::abs(b.z - 10) < 0.01 && std::abs(b.rot - 330) < 0.01, "where it was", b.rot);
                check(s.lights[0].phases.front().first == 6 && s.lights[1].phases.front().first == 0, "one green while the other is red", s.lights[1].phases.front().first);
                const double c = std::cos(-b.rot * kPi / 180), n = std::sin(-b.rot * kPi / 180);
                const auto on = [&](const V3& p) { return V3{b.x + p.x * c - p.y * n, b.y + p.x * n + p.y * c, b.z + p.z}; };
                for (const auto& p : s.paths) lanes.emplace_back(on(p.line().at(0)), on(p.line().at(p.length)));
            } else if (b.sco.find("casita") != std::string::npos) {
                ++own;
                check(q.mats[0].texture.ends_with(".tga") && !om::find_file(f.parent_path(), "texture/" + q.mats[0].texture).empty(), "with its picture");
                check(length(V3{b.x, b.y, b.z} - flat(at({40, 0, 30}))) < 0.01 && std::abs(b.rot - 270) < 0.01, "turned as it was", b.rot);
            } else if (b.sco.find("arbol") != std::string::npos || b.sco.find("Trees_MC") != std::string::npos) ++trees;
            else ++boxes, check(std::abs(q.hi.y - 6) < 0.01 && q.mats[0].texture == "feditor_gris.bmp", "a plain box of the same size", q.hi.y);
        }
    check(cross == 1 && own == 1 && trees == 1 && boxes == 1, "each of them once", cross * 1000 + own * 100 + trees * 10 + boxes);
    for (const auto& c : x.curves) {
        double a = 1e9, b = 1e9;
        for (const auto& l : lanes) a = std::min(a, length(l.first - flat(at(c.a)))), b = std::min(b, length(l.second - flat(at(c.b))));
        check(a < 0.05 && b < 0.05, "a lane from end to end", std::max(a, b));
    }
    for (const auto& [k, t] : m.tiles) // the streets' lanes go on in the crossing's
        for (const auto& s : t.splines)
            if (!s.next) {
                om::Profile p;
                check(om::read_sli(om::find_file(root, s.sli), p), "its .sli");
                for (const auto& l : p.lanes) {
                    if (l.dir != 0) continue;
                    double a = 1e9;
                    for (const auto& q : lanes) a = std::min(a, length(q.first - s.at(s.length, l.at)));
                    if (length(s.at(s.length) - flat(at({18, 0, 0}))) < 1) check(a < 0.1, "a street's lane goes on in the crossing", a);
                }
            }
}

void test_goods(const fs::path& dir) { // OMSI's crossing, house and tree to the game
    const fs::path root = dir / "OMSI 2", sc = root / "Sceneryobjects";
    Mesh house = box_mesh({-5, 0, -3}, {5, 6, 3});
    house.mats[0].texture = "pared.bmp";
    check(write_o3d(sc / "feditor_casas" / "model" / "casa.o3d", house) && write_o3d(sc / "Ajeno" / "model" / "casa.o3d", house), "write");
    check(om::write_bmp(sc / "feditor_casas" / "texture" / "pared.bmp", 4, 4, std::vector<u8>(48, 200)), "write");
    for (const char* d : {"feditor_casas", "Ajeno"}) check(write_disk(sc / d / "casa.sco", "[friendlyname]\r\ncasa\r\n\r\n[mesh]\r\ncasa.o3d\r\n\r\n[fixed]\r\n"), "write");
    check(write_disk(sc / "Ajeno" / "arbol.sco", "[tree]\r\npino.tga\r\n5\r\n"), "write");
    std::string cross = "[absheight]\r\n\r\n[surface]\r\n\r\n";
    const Crossing x = three_ways();
    for (const auto& c : x.curves) { // (each way as one arc, or straight)
        const V3 a{c.a.x, -c.a.z, 0}, b{c.b.x, -c.b.z, 0}, d = c.ra.rotate({0, 0, -1});
        const double h = std::atan2(d.x, -d.z), half = std::remainder(std::atan2(b.x - a.x, b.y - a.y) - h, 2 * kPi), len = length(b - a);
        const double r = std::abs(half) < 1e-6 ? 0 : len / (2 * std::sin(half));
        cross += "[path]\r\n" + std::to_string(a.x) + "\r\n" + std::to_string(a.y) + "\r\n0\r\n" + std::to_string(h * 180 / kPi) + "\r\n" + std::to_string(r) + "\r\n" + std::to_string(r ? 2 * half * r : len) +
                 "\r\n0\r\n0\r\n0\r\n3\r\n0\r\n0\r\n[use_traffic_light]\r\n" + std::to_string(c.light) + "\r\n\r\n";
    }
    cross += "[traffic_lights_group]\r\n42\r\n[traffic_light]\r\nUno\r\n[phase]\r\n6\r\n15\r\n[phase]\r\n9\r\n2\r\n[phase]\r\n0\r\n23\r\n[phase]\r\n3\r\n2\r\n"
             "[traffic_light]\r\nDos\r\n[phase]\r\n0\r\n19\r\n[phase]\r\n3\r\n2\r\n[phase]\r\n6\r\n15\r\n[phase]\r\n9\r\n2\r\n[phase]\r\n0\r\n4\r\n";
    check(write_disk(sc / "Ajeno" / "cruce.sco", cross), "write");

    om::Map m;
    m.name = "Cruce";
    m.tiles[{0, 0}];
    int id = 1;
    const auto street = [&](double px, double py, double h) {
        om::Spline s;
        s.sli = "Splines\\Prueba\\calle.sli", s.id = id++, s.x = px, s.y = py, s.heading = h, s.length = 80;
        m.tiles[{0, 0}].splines.push_back(s);
    };
    // the crossing at 150, 150: all three streets leave it, so one has to be gone along the other way
    street(150, 132, 180), street(168, 150, 90), street(150, 168, 0);
    const auto put = [&](const char* s, double px, double py, double r) {
        om::Object o;
        o.sco = std::string("Sceneryobjects\\") + s, o.id = id++, o.x = px, o.y = py, o.rot = r;
        m.tiles[{0, 0}].objects.push_back(o);
    };
    put("Ajeno\\cruce.sco", 150, 150, 0);
    put("feditor_casas\\casa.sco", 200, 200, 90);
    put("Ajeno\\casa.sco", 220, 200, 0);
    put("Ajeno\\arbol.sco", 100, 100, 0);
    put("Ajeno\\cruce.sco", 50, 250, 0); // no street there
    om::write_map(root, root / "maps" / "Cruce", m, "");

    ExportOptions o;
    o.omsi_root = root;
    o.map_dir = root / "maps" / "Cruce";
    o.mods_dir = dir / "mod";
    o.name = "cruce";
    Progress pr;
    run_export(o, pr);
    for (const auto& n : pr.notes) std::printf("  %s\n", n.c_str());
    for (const auto& s : pr.skipped) std::printf("  - %d %s: %s\n", s.count, s.what.c_str(), s.why.c_str());
    if (!pr.error.empty()) std::printf("  %s\n", pr.error.c_str());
    check(pr.ok && pr.models == dir / "feditor_modelos" / "cruce", "export the crossing");
    Files f;
    std::string why;
    check(f.add(pr.out, false, why), "open the mod");
    std::map<std::string, std::string> shape;
    for (const char* kind : {"model", "prefab"})
        for (const Unit& u : load_defs(f, "def/world", kind)) {
            shape[u.name] = u.one("model_desc");
            const std::string stem = u.one("model_desc").substr(1, u.one("model_desc").rfind('.') - 1);
            for (const char* e : {".pim", ".pit"}) check(fs::exists(pr.models / (stem + e)), "its model is there to be converted");
        }
    Sector s;
    for (const auto& e : f.list("map/cruce"))
        if (e.name.ends_with(".base") || e.name.ends_with(".aux")) read_items(s, *f.read("map/cruce/" + e.name), e.name);
    check(s.problems.empty(), "its sectors are read");
    int models = 0, prefabs = 0, joined = 0;
    std::string pip;
    for (const Item& it : s.items) {
        if (it.type == kModel) ++models, check(shape.count("model." + token_text(it.name)) == 1, "each model is defined");
        if (it.type != kPrefab) continue;
        ++prefabs;
        check(it.nodes.size() == 3 && s.nodes[it.nodes[0]].fwd == it.uid && s.nodes[it.nodes[0]].back != 0, "a street arrives at its first end");
        for (const u64 n : it.nodes) {
            const Node& q = s.nodes[n];
            joined += q.fwd != 0 && q.back != 0;
            const V3 in = q.rot.rotate({0, 0, -1}) * (q.fwd == it.uid ? 1.0 : -1.0), mid = V3{s.nodes[it.nodes[0]].pos.x, 0, s.nodes[it.nodes[0]].pos.z};
            (void)mid;
            double near = 1e9;
            for (const auto& a : x.arms) near = std::min(near, length(a.dir - in));
            check(near < 0.01, "each end looks into the crossing", near);
        }
        check(read_disk(pr.models / (shape["prefab." + token_text(it.name)].substr(1, shape["prefab." + token_text(it.name)].rfind('.') - 1) + ".pip"), pip), "its lanes");
    }
    check(models == 4 && prefabs == 1 && joined == 3, "what there is", models * 100 + prefabs * 10 + joined);
    for (const char* t : {"NodeCount: 3\n", "NavCurveCount: 12\n", "SemaphoreCount: 2\n", "MapPointCount: 4\n"}) check(pip.find(t) != std::string::npos, t);
    std::size_t meets = 0;
    for (std::size_t i = 0; (i = pip.find("Intersection {", i)) != std::string::npos; ++i) ++meets;
    check(meets >= 12 && pip.find("IntersectionCount: " + std::to_string(meets) + "\n") != std::string::npos, "where its lanes part, join and cross", static_cast<double>(meets));
    std::string pim; // the house: its four walls and roof as they were
    check(read_disk(pr.models / "model" / "cruce" / "crucem0.pim", pim) || read_disk(pr.models / "model" / "cruce" / "crucem1.pim", pim), "a model");
    check(pim.find("TriangleCount: 10\n") != std::string::npos, "with its faces");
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
        const bool own = v[1] == "--locked";
        std::vector<std::string> notes;
        for (const auto& m : list_maps({v.begin() + 1 + own, v.end()}, {}, &notes, own))
            std::printf("%s%s: %d sectors, version %u, x %.0f..%.0f z %.0f..%.0f, start %.0f %.0f\n", m.name.c_str(), m.addon ? " (adds to it)" : "", m.sectors, m.version, m.x0, m.x1, m.z0, m.z1, m.start_x, m.start_z);
        for (const auto& n : notes) std::printf("! %s\n", n.c_str());
        return 0;
    }
    if (v.size() > 1 && v[0] == "sectors") { // every sector of every map in there: how many things, and what was not understood
        Files f;
        std::string why;
        for (std::size_t i = 1; i < v.size(); ++i)
            if (!f.add(omsi::text_path(v[i]), false, why)) std::printf("! %s: %s\n", v[i].c_str(), why.c_str());
        int sectors = 0, bad = 0;
        std::size_t items = 0;
        for (const auto& d : f.list("map")) {
            if (!d.dir) continue;
            for (const auto& e : f.list("map/" + d.name)) {
                const auto dot = e.name.rfind('.');
                int x = 0, z = 0;
                if (dot == std::string::npos || e.name.substr(dot) != ".base" || !sector_of_name(e.name, x, z)) continue;
                Sector s;
                for (const char* ext : {".base", ".aux", ".data"}) {
                    const auto b = f.read("map/" + d.name + "/" + e.name.substr(0, dot) + ext);
                    if (!b) continue;
                    if (std::string(ext) == ".data") read_data(s, *b);
                    else read_items(s, *b, e.name.substr(0, dot) + ext);
                }
                ++sectors;
                items += s.items.size();
                bad += !s.problems.empty();
                if (!s.problems.empty() && bad < 6) std::printf("  %s/%s (%u): %s\n", d.name.c_str(), e.name.c_str(), s.version, s.problems[0].c_str());
            }
        }
        std::printf("%d sectors, %zu things, %d not whole\n", sectors, items, bad);
        return bad ? 1 : 0;
    }
    if (v.size() > 4 && v[0] == "import") {
        ImportOptions o;
        o.omsi_root = omsi::text_path(v[1]);
        o.map = v[2];
        o.folder = v[3];
        for (std::size_t i = 4; i < v.size(); ++i) {
            if (v[i] == "--locked") o.open_locked = true;
            else if (v[i] == "--game" && i + 1 < v.size()) o.game_dir = omsi::text_path(v[++i]);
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
        for (std::size_t i = 5; i < v.size(); ++i) o.scs = o.scs || v[i] == "--scs", o.others = o.others || v[i] == "--others";
        Progress p;
        run_export(o, p);
        return report(p);
    }
    const fs::path dir = fs::temp_directory_path() / ("ets2_test_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    fs::create_directories(dir);
    try {
        test_archives(dir);
        test_locked(dir);
        test_sector();
        test_both_ways(dir);
        test_models(dir);
        test_things(dir);
        test_goods(dir);
    } catch (const std::exception& e) {
        check(false, e.what());
    }
    std::error_code ec;
    if (!std::getenv("ETS2_TEST_KEEP")) fs::remove_all(dir, ec);
    else std::printf("kept in %s\n", omsi::path_utf8(dir).c_str());
    std::printf("%d of %d checks passed\n", g_all - g_bad, g_all);
    return g_bad ? 1 : 0;
}
