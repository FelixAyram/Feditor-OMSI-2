// Maps between OMSI 2 and BeamNG.drive from the console:
//   beamng_test                                            tries both ways on a small level of its own (no game needed)
//   beamng_test levels <mod.zip or folder>                 its levels
//   beamng_test in <OMSI> <mod.zip or folder> <new map's folder> [level] [BeamNG's folder]
//   beamng_test out <OMSI> <map> <folder for the .zip> <name> [others]
#include "beamng_convert/cdae.hpp"
#include "beamng_convert/common.hpp"
#include "beamng_convert/lanes.hpp"
#include "beamng_convert/omsi_side.hpp"
#include "beamng_convert/signals.hpp"

#include "beamng/bng_assets.hpp"
#include "beamng/bng_torque.hpp"
#include "beamng/bng_vfs.hpp"
#include "omsi/map_geo_tools.hpp"
#include "omsi/path_utf8.hpp"
#include "omsi/spline_types.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <functional>
#include <sstream>
#include <thread>

using namespace omsi::beamng_map;
namespace fs = std::filesystem;
namespace map = omsi::map;

namespace {
int bad = 0, good = 0;
void check(bool ok, const std::string& what) {
    ok ? ++good : ++bad;
    std::printf("%s %s\n", ok ? "  ok  " : "FAILED", what.c_str());
}
void near_to(double a, double b, double off, const std::string& what) {
    char t[300];
    std::snprintf(t, sizeof(t), "%s: %.3f, wanted %.3f (+-%.3f)", what.c_str(), a, b, off);
    check(std::fabs(a - b) <= off, t);
}
void write(const fs::path& p, const std::string& s) {
    fs::create_directories(p.parent_path());
    std::ofstream(p, std::ios::binary) << s;
}
void report(Progress& p) {
    if (!p.error.empty()) std::printf("ERROR: %s\n", p.error.c_str());
    for (const auto& n : p.notes) std::printf("  - %s\n", n.c_str());
    for (const auto& l : p.lost) std::printf("  x %s %s: %s (%d)\n", l.what.c_str(), l.name.c_str(), l.why.c_str(), l.count);
}

// ---- the level: everything in it is different to the east and to the north ----
double hill(double x, double y) { return 60 + 0.06 * x + 0.025 * y; }
const V3 kThing{-80, 140, hill(-80, 140)};   // the L, turned 30 degrees to the right
constexpr double kTurn = 30;
const V3 kStart{45, -120, hill(45, -120)};   // one looks to 70 degrees (east, a little north)
constexpr double kLook = 70;
const double kRoad[][2] = {{-250, -200}, {-150, -195}, {-60, -150}, {0, -60}, {20, 60}, {90, 150}, {200, 190}}; // it goes to the north-east
const double kBridge[][3] = {{100, -250, 80}, {140, -200, 84}, {200, -170, 86}};
std::string text(double v) { return number(v, 5); }
std::string turned(double right_deg) { // the object's own axes, one after the other, as the game writes them
    const double a = -right_deg * kPi / 180, c = std::cos(a), s = std::sin(a);
    return "[" + text(c) + "," + text(s) + ",0," + text(-s) + "," + text(c) + ",0,0,0,1]";
}
Part box(double x0, double y0, double z0, double x1, double y1, double z1, const std::string& mat) {
    Part p;
    p.material = mat;
    const V3 c[8] = {{x0, y0, z0}, {x1, y0, z0}, {x1, y1, z0}, {x0, y1, z0}, {x0, y0, z1}, {x1, y0, z1}, {x1, y1, z1}, {x0, y1, z1}};
    static constexpr int f[6][4] = {{0, 1, 5, 4}, {1, 2, 6, 5}, {2, 3, 7, 6}, {3, 0, 4, 7}, {4, 5, 6, 7}, {3, 2, 1, 0}};
    for (const auto& q : f) {
        const auto b = static_cast<std::uint32_t>(p.v.size());
        V3 n = cross(c[q[1]] - c[q[0]], c[q[2]] - c[q[0]]);
        n = n * (1 / length(n));
        for (int i = 0; i < 4; ++i) {
            p.v.push_back({static_cast<float>(c[q[i]].x), static_cast<float>(c[q[i]].y), static_cast<float>(c[q[i]].z)});
            p.n.push_back({static_cast<float>(n.x), static_cast<float>(n.y), static_cast<float>(n.z)});
            p.uv.push_back({i == 1 || i == 2 ? 1.f : 0.f, i > 1 ? 0.f : 1.f});
        }
        p.t.push_back({b, b + 1, b + 2}), p.t.push_back({b, b + 2, b + 3});
    }
    return p;
}
// an L with a short arm to its own east and a post on its north end: it is nowhere like its own mirror
std::vector<Part> ell() { return {box(0, 0, 0, 2, 12, 3, "pared"), box(2, 0, 0, 7, 2, 5, "pared"), box(0, 11, 3, 1, 12, 9, "poste")}; }
std::vector<V3> corners(const std::vector<Part>& ps) {
    std::vector<V3> v;
    for (const auto& p : ps)
        for (const auto& q : p.v) v.push_back({q[0], q[1], q[2]});
    return v;
}
V3 in_map(const V3& p, const V3& at, double right_deg) {
    const double a = right_deg * kPi / 180;
    return {at.x + p.x * std::cos(a) + p.y * std::sin(a), at.y - p.x * std::sin(a) + p.y * std::cos(a), at.z + p.z};
}
double farthest(const std::vector<V3>& a, const std::vector<V3>& b) { // of any point of a from the nearest of b
    double w = a.empty() || b.empty() ? 1e9 : 0;
    for (const auto& p : a) {
        double n = 1e9;
        for (const auto& q : b) n = (std::min)(n, length(p - q));
        w = (std::max)(w, n);
    }
    return w;
}
void put_picture(const fs::path& p, std::uint8_t r, std::uint8_t g, std::uint8_t b) {
    const auto v = png_bytes(plain(64, 64, r, g, b, 255, 9));
    write(p, std::string(v.begin(), v.end()));
}
// The lights of the level: one on the road, for who drives along it, and one across it that no road goes with. The first is
// green for 12 s, yellow for 4 and red for the rest of the 33; the other begins when the first is red for a second.
const V3 kLightAt{kRoad[1][0], kRoad[1][1], 0};
V3 light_way() {
    const double h = heading({kRoad[0][0], kRoad[0][1], 0}, {kRoad[2][0], kRoad[2][1], 0}) * kPi / 180;
    return {std::sin(h), std::cos(h), 0};
}
void make_signals(const fs::path& level) {
    const V3 d = light_way();
    const std::string z = text(hill(kLightAt.x, kLightAt.y));
    const auto states = [](int green) { return "[{\"state\":\"greenTrafficLight\",\"duration\":" + std::to_string(green) + "},{\"state\":\"yellowTrafficLight\",\"duration\":4},{\"state\":\"redTrafficLight\",\"duration\":1}]"; };
    write(level / "signals.json", "{\"controllers\":[{\"id\":1,\"name\":\"a\",\"type\":\"lightsBasic\",\"states\":" + states(12) + "},{\"id\":2,\"name\":\"b\",\"type\":\"lightsBasic\",\"states\":" + states(11) + "},"
          "{\"id\":7,\"name\":\"pare\",\"type\":\"signStop\",\"isSimple\":true,\"states\":[{\"state\":\"basicStop\"}]}],"
          "\"sequences\":[{\"id\":3,\"name\":\"s\",\"startTime\":0,\"phases\":[{\"controllerIds\":[1]},{\"controllerIds\":[2]}]}],"
          "\"instances\":[{\"id\":4,\"name\":\"luz a\",\"controllerId\":1,\"sequenceId\":3,\"pos\":[" + text(kLightAt.x) + "," + text(kLightAt.y) + "," + z + "],\"dir\":[" + text(d.x) + "," + text(d.y) + ",0],\"group\":\"g\"},"
          "{\"id\":5,\"name\":\"luz b\",\"controllerId\":2,\"sequenceId\":3,\"pos\":[" + text(kLightAt.x + 3) + "," + text(kLightAt.y) + "," + z + "],\"dir\":[" + text(-d.y) + "," + text(d.x) + ",0],\"group\":\"g\"},"
          "{\"id\":6,\"name\":\"pare 1\",\"controllerId\":7,\"sequenceId\":0,\"pos\":[0,0,0],\"dir\":[1,0,0]}]}");
}
bool light_a(const Cycle& c) { return shown_at(c, 1) == Show::green && shown_at(c, 11.9) == Show::green && shown_at(c, 12.1) == Show::yellow && shown_at(c, 15.9) == Show::yellow && shown_at(c, 16.1) == Show::red && shown_at(c, 32.9) == Show::red; }
bool light_b(const Cycle& c) { return shown_at(c, 1) == Show::red && shown_at(c, 16.9) == Show::red && shown_at(c, 17.1) == Show::green && shown_at(c, 27.9) == Show::green && shown_at(c, 28.1) == Show::yellow && shown_at(c, 32.1) == Show::red; }

void make_level(const fs::path& root) {
    const fs::path l = root / "levels" / "prueba";
    bng::TerrainData t;
    t.size = 512, t.square_size = 2, t.max_height = 200;
    t.origin[0] = -400, t.origin[1] = -350, t.origin[2] = 10;
    for (std::uint32_t y = 0; y < t.size; ++y)
        for (std::uint32_t x = 0; x < t.size; ++x) {
            const double wx = -400 + x * 2.0, wy = -350 + y * 2.0;
            t.heights.push_back(static_cast<std::uint16_t>((hill(wx, wy) - 10) / 200 * 65535 + 0.5));
            t.layers.push_back(wx > 100 && wy > 50 ? 1 : 0); // earth in the north-east only
        }
    t.material_names = {"Pasto", "Tierra"};
    const auto ter = bng::write_ter(t);
    write(l / "prueba.ter", std::string(ter.begin(), ter.end()));
    write(l / "info.json", R"({"title":"Nivel de prueba","size":[1024,1024],"defaultSpawnPointName":"spawn_a","spawnPoints":[{"objectname":"spawn_a","translationId":"Plaza del este"}]})");
    write(l / "main" / "items.level.json", "{\"name\":\"MissionGroup\",\"class\":\"SimGroup\",\"enabled\":\"1\"}\n");
    write(l / "main" / "MissionGroup" / "items.level.json", "{\"name\":\"Cosas\",\"class\":\"SimGroup\",\"__parent\":\"MissionGroup\"}\n");
    std::string s = "{\"class\":\"TerrainBlock\",\"name\":\"theTerrain\",\"__parent\":\"Cosas\",\"position\":[-400,-350,10],\"squareSize\":2,\"maxHeight\":200,\"terrainFile\":\"/levels/prueba/prueba.ter\"}\n";
    s += "{\"class\":\"TSStatic\",\"__parent\":\"Cosas\",\"position\":[" + text(kThing.x) + "," + text(kThing.y) + "," + text(kThing.z) + "],\"rotationMatrix\":" + turned(kTurn) + ",\"shapeName\":\"/levels/prueba/art/shapes/ele.dae\"}\n";
    s += "{\"class\":\"TSStatic\",\"__parent\":\"Cosas\",\"position\":[150,20,70.5],\"scale\":[1,1,2],\"shapeName\":\"/assets/shapes/caja_del_juego.dae\"}\n";
    s += "{\"class\":\"TSStatic\",\"__parent\":\"Cosas\",\"position\":[160,40,70.5],\"shapeName\":\"/assets/shapes/no_esta.dae\"}\n";
    s += "{\"class\":\"SpawnSphere\",\"name\":\"spawn_a\",\"__parent\":\"Cosas\",\"position\":[" + text(kStart.x) + "," + text(kStart.y) + "," + text(kStart.z + 0.5) + "],\"rotationMatrix\":" + turned(kLook + 180) + "}\n";
    s += "{\"class\":\"DecalRoad\",\"__parent\":\"Cosas\",\"material\":\"calle\",\"textureLength\":8,\"renderPriority\":10,\"drivability\":1,\"autoLanes\":false,\"lanesLeft\":0,\"lanesRight\":1,\"oneWay\":true,\"improvedSpline\":true,\"nodes\":[";
    for (const auto& n : kRoad) s += std::string(n == kRoad[0] ? "" : ",") + "[" + text(n[0]) + "," + text(n[1]) + "," + text(hill(n[0], n[1])) + ",6]";
    s += "]}\n{\"class\":\"MeshRoad\",\"__parent\":\"Cosas\",\"topMaterial\":\"calle\",\"sideMaterial\":\"pared\",\"bottomMaterial\":\"pared\",\"textureLength\":5,\"nodes\":[";
    for (const auto& n : kBridge) s += std::string(n == kBridge[0] ? "" : ",") + "[" + text(n[0]) + "," + text(n[1]) + "," + text(n[2]) + ",7,1,0,0,1]";
    s += "]}\n{\"class\":\"WaterBlock\",\"__parent\":\"Cosas\",\"position\":[-250,-150,46],\"scale\":[100,100,20]}\n";
    s += "{\"class\":\"PointLight\",\"__parent\":\"Cosas\",\"position\":[50,200,75],\"radius\":12,\"color\":[1,0.8,0.4,1]}\n";
    s += "{\"class\":\"Forest\",\"name\":\"theForest\",\"__parent\":\"Cosas\"}\n";
    write(l / "main" / "MissionGroup" / "Cosas" / "items.level.json", s);
    make_signals(l);
    write(l / "forest" / "pine_a.forest4.json", "{\"ctxid\":0,\"pos\":[-200,100,50.5],\"rotationMatrix\":[1,0,0,0,1,0,0,0,1],\"scale\":1.5,\"type\":\"pine_a\"}\n");
    write(l / "art" / "forest" / "managedItemData.json", R"({"pine_a":{"name":"pine_a","internalName":"pine_a","class":"TSForestItemData","shapeFile":"/levels/prueba/art/shapes/pine_a.dae"}})");
    write(l / "art" / "shapes" / "ele.dae", dae_text("ele", ell()));
    write(l / "art" / "shapes" / "pine_a.dae", dae_text("pine_a", {box(-1, -1, 0, 1, 1, 8, "pared")}));
    const auto mat = [](const char* n, const char* f) { return std::string("\"") + n + "\":{\"name\":\"" + n + "\",\"mapTo\":\"" + n + "\",\"class\":\"Material\",\"Stages\":[{\"colorMap\":\"/levels/prueba/art/" + f + "\"},{},{},{}]}"; };
    write(l / "art" / "main.materials.json", "{" + mat("calle", "calle.png") + "," + mat("pared", "pared.png") + "," + mat("poste", "poste.png") + "}");
    write(l / "art" / "terrains" / "main.materials.json", R"({"Pasto":{"internalName":"Pasto","class":"TerrainMaterial","baseColorBaseTex":"/levels/prueba/art/pasto.png","baseColorBaseTexSize":10},"Tierra":{"internalName":"Tierra","class":"TerrainMaterial","baseColorBaseTex":"/levels/prueba/art/tierra.png","baseColorBaseTexSize":10}})");
    put_picture(l / "art" / "calle.png", 70, 70, 74), put_picture(l / "art" / "pared.png", 190, 120, 90), put_picture(l / "art" / "poste.png", 40, 90, 160);
    put_picture(l / "art" / "pasto.png", 80, 120, 50), put_picture(l / "art" / "tierra.png", 130, 100, 70);
}
// the same level as the game wrote them until about 2018
void make_old_level(const fs::path& root, const fs::path& from) {
    const fs::path l = root / "levels" / "prueba", f = from / "levels" / "prueba";
    fs::create_directories(l);
    make_signals(l);
    fs::copy(f / "art", l / "art", fs::copy_options::recursive);
    fs::remove(l / "art" / "main.materials.json"), fs::remove_all(l / "art" / "terrains"), fs::remove(l / "art" / "forest" / "managedItemData.json");
    fs::copy_file(f / "prueba.ter", l / "prueba.ter"), fs::copy_file(f / "info.json", l / "info.json");
    const auto p3 = [](const V3& p) { return text(p.x) + " " + text(p.y) + " " + text(p.z); };
    std::string s = "//--- OBJECT WRITE BEGIN ---\nnew SimGroup(MissionGroup) {\n   enabled = \"1\";\n   new SimGroup() {\n";
    s += "new TerrainBlock(Terrain) { terrainFile = \"levels/prueba/prueba.ter\"; squareSize = \"2\"; MaxHeight = \"200\"; position = \"-400 -350 10\"; rotation = \"1 0 0 0\"; };\n";
    s += "new TSStatic() { shapeName = \"levels/prueba/art/shapes/ele.dae\"; note = \"a ; and a } in it\"; position = \"" + p3(kThing) + "\"; rotation = \"0 0 1 " + text(kTurn) + "\"; scale = \"1 1 1\"; };\n";
    s += "new TSStatic() { position = \"150 20 70.5\"; scale = \"1 1 2\"; shapeName = \"assets/shapes/caja_del_juego.dae\"; };\n";
    s += "new SpawnSphere(spawn_a) { position = \"" + p3(kStart + V3{0, 0, 0.5}) + "\"; rotation = \"0 0 -1 " + text(360 - kLook - 180) + "\"; };\n";
    s += "new DecalRoad() { Material = \"calle\"; textureLength = \"8\"; renderPriority = \"10\"; drivability = \"1\"; lanesLeft = \"0\"; lanesRight = \"1\"; oneWay = \"1\";\n";
    for (const auto& n : kRoad) s += "   Node = \"" + p3({n[0], n[1], hill(n[0], n[1])}) + " 6\";\n";
    s += "};\nnew WaterBlock() { position = \"-250 -150 46\"; scale = \"100 100 20\"; };\nnew PointLight() { position = \"50 200 75\"; radius = \"12\"; color = \"1 0.8 0.4 1\"; };\n";
    s += "new Forest(theForest) { dataFile = \"levels/prueba/prueba.forest\"; };\n   };\n};\n//--- OBJECT WRITE END ---\n";
    write(l / "prueba.mis", s);
    write(l / "prueba.forest", "{\"format\":\"Json Forest Data v1\",\"pine_a\":[[-200,100,50.5,0,0,0,1,1.5]]}");
    write(l / "art" / "forest" / "managedItemData.cs", "datablock TSForestItemData(pine_a)\n{\n    internalName = \"pine_a\";\n    shapeFile = \"levels/prueba/art/shapes/pine_a.dae\";\n};\n");
    const auto mat = [](const std::string& n) { return "singleton Material(" + n + ")\n{\n    mapTo = \"" + n + "\";\n    diffuseMap[0] = \"levels/prueba/art/" + n + ".png\";\n    translucentBlendOp = \"None\";\n};\n"; };
    write(l / "art" / "materials.cs", "// comment\n" + mat("calle") + mat("pared") + mat("poste"));
    write(l / "art" / "terrain" / "materials.cs", "new TerrainMaterial()\n{\n    internalName = \"Pasto\";\n    diffuseMap = \"levels/prueba/art/pasto\";\n    diffuseSize = \"10\";\n};\nnew TerrainMaterial() { internalName = \"Tierra\"; diffuseMap = \"levels/prueba/art/tierra\"; diffuseSize = \"10\"; };\n");
}
void check_old(const fs::path& root) {
    bng::Vfs v;
    v.mount_folder(root, 45);
    check(bng::discover_levels(v).empty() && bng::discover_levels(v, true).size() == 1, "old format: found only by who asks for it");
    const auto l = bng::load_level(v, bng::discover_levels(v, true)[0]);
    const auto* m = l->material_for("pared");
    check(m && m->stage0.color_map == "/levels/prueba/art/pared.png" && !m->translucent, "old format: a material of a .cs");
    check(l->terrain_materials.size() == 2 && l->terrain_materials[0].base_color == "/levels/prueba/art/pasto.png", "old format: what the ground is painted with");
    check(l->forest.size() == 1 && l->forest_types[static_cast<std::size_t>(l->forest[0].type)].shape_file == "/levels/prueba/art/shapes/pine_a.dae" && l->forest[0].scale == 1.5f, "old format: a tree");
    // the numbers of a slab of a real ramp, that rises 18.86 m in 25.5 m to the east: it lies along it
    const auto r = bng::mat3_from_torque_rotation(-0.298101f, 0.298101f, 0.906792f, 95.597f);
    near_to((r[2] * 25.5 + r[8] * 18.86) / std::hypot(25.5, 18.86), 0, 0.01, "old format: a thing that leans, leans to its side");
}
void make_game(const fs::path& g) { // a game folder with one thing in it, ours as well
    fs::create_directories(g / "content" / "assets");
    Zip a(g / "gameengine.zip");
    a.add("core/nada.txt", std::string("x")), a.finish();
    Zip z(g / "content" / "assets" / "cosas.zip");
    z.add("assets/shapes/caja_del_juego.dae", dae_text("caja", {box(-3, -1, 0, 3, 1, 4, "secreto"), box(0, 0, 4, 0.5, 0.5, 5, "secreto")})), z.finish();
}
void make_omsi(const fs::path& o) {
    write(o / "template" / "NewMap" / "global.cfg", "[name]\r\nx\r\n\r\n[friendlyname]\r\nx\r\n\r\n[description]\r\nx\r\n[end]\r\n\r\n[version]\r\n14\r\n\r\n[groundtex]\r\nTexture\\a.bmp\r\nTexture\\a.bmp\r\n0\r\n60\r\n60\r\n\r\n[map]\r\n0\r\n0\r\ntile_0_0.map\r\n");
    write(o / "template" / "NewMap" / "tile_0_0.map", "[version]\r\n14\r\n\r\n");
    write(o / "Sceneryobjects" / "Generic" / "entrypoint_bus.sco", "[friendlyname]\nentry\n\n[onlyeditor]\n\n[absheight]\n\n");
}

struct Seen { // what a map of OMSI holds, in the map's own metres
    map::GlobalMap global;
    std::vector<Tile> tiles;
    const Tile* at(double x, double y) const {
        for (const auto& t : tiles)
            if (x >= t.ox && x < t.ox + t.size && y >= t.oy && y < t.oy + t.size) return &t;
        return nullptr;
    }
};
Seen look(const fs::path& omsi, const fs::path& dir) {
    Seen s;
    Progress p;
    Report r{p, {}};
    s.tiles = read_map(omsi, dir, s.global, r);
    return s;
}
std::vector<V3> road_line(double step) {
    std::vector<Node> n;
    for (const auto& q : kRoad) n.push_back({{q[0], q[1], hill(q[0], q[1])}, 6, 0, {0, 0, 1}});
    std::vector<V3> v;
    for (const auto& q : bend(n, false, step)) v.push_back(q.p);
    return v;
}
void check_signals_omsi(const Seen& s, const std::string& who) {
    std::int32_t crossing = 0;
    bool timed = false, one_way = false, joined = false;
    int heads = 0;
    bool looks = false;
    for (const auto& t : s.tiles)
        for (const auto& o : t.d.objects)
            if (const auto* sc = omsi::sco::load_sco(o.sco_path); sc && sc->traffic_lights_group) {
                crossing = o.id;
                const auto g = group_of(*sc->traffic_lights_group);
                timed = std::fabs(g.cycle - 33) < 0.01 && !g.lights.empty() && light_a(g.lights[0]) && (g.lights.size() < 2 || light_b(g.lights[1]));
            }
    const auto ways = lit_ways(s.tiles);
    one_way = ways.size() == 1 && ways[0].light == 0;
    if (one_way) {
        near_to(flat(ways[0].line.front(), kLightAt), 0, 0.5, who + ": vehicles wait where they did");
        near_to(wrap(heading(ways[0].line[0], ways[0].line.back()) - heading({0, 0, 0}, light_way())), 0, 12, who + ": those that come that way");
        joined = join_lanes(car_lanes(s.tiles, false)).size() == 1; // (the lane before, the crossing's and the one after: one way)
    }
    for (const auto& t : s.tiles)
        for (const auto& o : t.d.objects)
            if (const auto* sc = omsi::sco::load_sco(o.sco_path); sc && sc->special == omsi::sco::ScoSpecial::TrafficLight && crossing && o.varparent_id == crossing && lamps_of(*sc).size() >= 3) {
                ++heads;
                if (!o.strings.empty() && o.strings[0] == "0") looks = std::fabs(wrap(o.rotation_deg.x + 180 - heading({0, 0, 0}, light_way()))) < 12 && flat(t.place(o), kLightAt) < 6;
            }
    check(timed, who + ": its lights change when they did");
    check(one_way && joined, who + ": one lane waits, and nothing is cut");
    check(heads >= 1 && looks, who + ": a light stands beside it and looks at who comes");
}
void check_omsi(const fs::path& omsi, const fs::path& cfg, const std::string& who) {
    const Seen s = look(omsi, cfg.parent_path());
    check_signals_omsi(s, who);
    check(s.tiles.size() >= 9, who + ": tiles " + std::to_string(s.tiles.size()));
    double worst = 0;
    for (const auto& [x, y] : {std::pair{-280.0, 250.0}, {250.0, -240.0}, {250.0, 330.0}, {-310.0, -270.0}, {-3.0, 120.0}, {333.0, 7.0}})
        if (const auto* t = s.at(x, y)) worst = (std::max)(worst, std::fabs(t->ground(x - t->ox, y - t->oy) - hill(x, y)));
        else check(false, who + ": no tile there");
    near_to(worst, 0, 0.05, who + ": the ramp's height");

    // the L: each corner where it has to be, and seen from outside
    std::vector<V3> want, have;
    for (const auto& p : corners(ell())) want.push_back(in_map(p, kThing, kTurn));
    double inside = 0, faces = 0;
    bool stand_in = false, missing = true;
    for (const auto& t : s.tiles)
        for (const auto& o : t.d.objects) {
            const auto* sc = omsi::sco::load_sco(o.sco_path);
            if (!sc || sc->meshes.empty()) continue;
            const V3 at = t.place(o);
            const Model m = read_model(*sc, omsi);
            const auto r = bng::editor_euler_to_mat3(o.rotation_deg.x, o.rotation_deg.y, o.rotation_deg.z);
            const auto turn = [&](const std::array<float, 3>& q) { return V3{r[0] * q[0] + r[1] * q[1] + r[2] * q[2], r[3] * q[0] + r[4] * q[1] + r[5] * q[2], r[6] * q[0] + r[7] * q[1] + r[8] * q[2]}; };
            if (flat(at, {150, 20, 0}) < 0.5) stand_in = std::fabs(m.hi.x - 3) < 0.02 && std::fabs(m.hi.z - 10) < 0.02 && std::fabs(m.lo.y + 1) < 0.02 && m.parts.size() == 1 && m.parts[0].shape.t.size() == 12;
            if (flat(at, {160, 40, 0}) < 0.5) missing = false;
            if (flat(at, kThing) > 0.5) continue;
            for (const auto& p : m.parts) {
                for (const auto& v : p.shape.v) have.push_back(turn(v) + at);
                for (const auto& f : p.shape.t) {
                    const V3 a = turn(p.shape.v[f[0]]), b = turn(p.shape.v[f[1]]), c = turn(p.shape.v[f[2]]);
                    faces += 1, inside += dot(cross(b - a, c - a), turn(p.shape.n[f[0]])) < 0 ? 1 : 0;
                }
            }
        }
    near_to(farthest(want, have), 0, 0.03, who + ": the L stands where it did, not mirrored");
    near_to(farthest(have, want), 0, 0.03, who + ": and nothing of it is anywhere else");
    near_to(inside / (std::max)(faces, 1.0), 0, 0.001, who + ": faces that look inwards");
    check(stand_in, who + ": the game's own thing is a plain box of its size");
    check(missing, who + ": what nobody can measure is left out");

    int wet = 0;
    bool light = false;
    for (const auto& t : s.tiles) {
        std::ifstream f(fs::path(t.file).concat(".water"), std::ios::binary);
        std::int32_t v = 0;
        float h[4]{};
        f.read(reinterpret_cast<char*>(&v), 4), f.read(reinterpret_cast<char*>(h), 16);
        std::ifstream m(t.file, std::ios::binary);
        std::string raw((std::istreambuf_iterator<char>(m)), std::istreambuf_iterator<char>());
        std::erase(raw, '\0');
        if (f && v == 1 && raw.find("[water]") != std::string::npos && std::fabs(h[0] - 46) < 0.01 && std::fabs(h[3] - 46) < 0.01 && t.ox == -300 && t.oy == -300) wet += 1;
        else if (f) wet += 100;
        for (const auto& o : t.d.objects)
            if (const auto* sc = omsi::sco::load_sco(o.sco_path); sc && !sc->maplights.empty() && length(t.place(o) - V3{50, 200, 75}) < 0.05) light = true;
    }
    near_to(wet, 1, 0, who + ": water where it was, at its height, and nowhere else");
    check(light, who + ": the light");

    // the road's lane: where, how high and which way
    const auto lanes = join_lanes(car_lanes(s.tiles, false));
    std::vector<V3> pts;
    bool forth = !lanes.empty();
    for (const auto& l : lanes) {
        forth = forth && l.line.back().x > l.line.front().x && !l.both;
        for (std::size_t i = 0; i + 1 < l.line.size(); ++i)
            for (int k = 0; k <= 50; ++k) pts.push_back(l.line[i] + (l.line[i + 1] - l.line[i]) * (k / 50.0));
    }
    near_to(static_cast<double>(lanes.size()), 1, 0, who + ": the lane is one from end to end");
    near_to(farthest(road_line(3), pts), 0, 0.30, who + ": the lane runs along the road");
    check(forth, who + ": and the same way");

    // where one starts
    near_to(static_cast<double>(s.global.entrypoints.size()), 1, 0, who + ": entry points");
    for (const auto& t : s.tiles)
        for (const auto& o : t.d.objects)
            if (!s.global.entrypoints.empty() && o.id == s.global.entrypoints[0].id) {
                const V3 p = t.place(o);
                near_to(length(p - kStart), 0, 0.6, who + ": the entry point's place");
                near_to(wrap(o.rotation_deg.x - kLook), 0, 0.1, who + ": and the way it looks");
            }
    if (!s.global.entrypoints.empty()) check(s.global.entrypoints[0].name == "Plaza del este", who + ": and its name");
}

void check_beamng(const fs::path& zip, const std::string& who) {
    bng::Vfs v;
    check(v.mount_zip(zip, 45), who + ": the .zip opens");
    bool bom = false, lines = true;
    int files = 0;
    for (const auto& f : v.list("/levels/", ".json")) {
        const auto t = v.read_text(f);
        if (!t) continue;
        ++files;
        bom = bom || (t->size() > 2 && static_cast<unsigned char>((*t)[0]) == 0xEF);
        if (f.ends_with("items.level.json") || f.ends_with(".forest4.json")) {
            std::istringstream in(*t);
            for (std::string l; std::getline(in, l);) {
                bng::JsonValue j;
                lines = lines && bng::json_parse(l, j).ok && j.is_object();
            }
        } else {
            bng::JsonValue j;
            lines = lines && bng::json_parse(*t, j).ok;
        }
    }
    check(files > 6 && !bom, who + ": no .json starts with a BOM");
    check(lines, who + ": every .json can be read, one object to a line in the scene's");
    const auto all = bng::discover_levels(v);
    if (all.size() != 1) return check(false, who + ": one level in it");
    const auto l = bng::load_level(v, all[0]);
    if (!l || !l->terrain) return check(false, who + ": the level has its ground");
    double worst = 0;
    for (const auto& [x, y] : {std::pair{-280.0, 250.0}, {250.0, -240.0}, {250.0, 330.0}, {-3.0, 120.0}}) worst = (std::max)(worst, std::fabs(l->terrain->sample_world(static_cast<float>(x), static_cast<float>(y)) - hill(x, y)));
    near_to(worst, 0, 0.05, who + ": the ramp's height");
    const auto layer = [&](double x, double y) {
        const auto& t = *l->terrain;
        const auto i = static_cast<std::size_t>((y - t.origin[1]) / t.square_size) * t.size + static_cast<std::size_t>((x - t.origin[0]) / t.square_size);
        return t.material_names.size() > t.layers[i] ? t.material_names[t.layers[i]] : std::string("-");
    };
    check(layer(250, 200) != layer(-200, 200) && layer(-200, 200) == layer(250, -200) && layer(-200, 200) == layer(-200, -200), who + ": earth in the north-east and only there");

    std::vector<V3> want, have, road;
    for (const auto& p : corners(ell())) want.push_back(in_map(p, kThing, kTurn));
    int lanes = 0;
    bool looks = false;
    double lane_off = 1e9, place = 1e9;
    for (const auto& o : l->objects) {
        const V3 at{o.pos[0], o.pos[1], o.pos[2]};
        if (o.cls == "TSStatic") {
            const auto m = bng::make_ready_mesh(v, *l, nullptr, o.shape, 1);
            if (!m || m->lods.empty()) {
                check(false, who + ": a model that does not open: " + o.shape);
                continue;
            }
            const bool it = flat(at, kThing) < 0.5;
            for (const auto& p : m->lods[0].vertices) {
                const V3 q{p.position[0], p.position[1], p.position[2]};
                const V3 w = V3{o.rot[0] * q.x + o.rot[1] * q.y + o.rot[2] * q.z, o.rot[3] * q.x + o.rot[4] * q.y + o.rot[5] * q.z, o.rot[6] * q.x + o.rot[7] * q.y + o.rot[8] * q.z} + at;
                if (it) have.push_back(w);
                else if (o.shape.find("calles_") != std::string::npos) road.push_back(w);
            }
        } else if (o.cls == "DecalRoad") {
            ++lanes;
            const auto n = read_nodes(o.raw.get("nodes"), false);
            std::vector<V3> p;
            for (const auto& q : bend(n, false, 0.1)) p.push_back(q.p);
            lane_off = farthest(road_line(3), p);
            check(n.front().p.x < n.back().p.x && o.raw.get("lanesRight").as_int() == 1 && o.raw.get("lanesLeft").as_int() == 0, who + ": its traffic goes the same way");
        } else if (o.cls == "WaterBlock") {
            check(flat(at, {-150, -150, 0}) < 0.1 && std::fabs(at.z - 46) < 0.05 && std::fabs(o.scale[0] - 300) < 0.1, who + ": water over its tile, at its height");
        } else if (o.cls == "PointLight") {
            near_to(length(at - V3{50, 200, 75}), 0, 0.05, who + ": the light");
        } else if (o.cls == "SpawnSphere") {
            place = length(at - kStart);
            looks = std::fabs(wrap(180 - bng::mat3_heading(o.rot) * 180 / kPi - kLook)) < 0.1;
        }
    }
    bng::JsonValue sig, def;
    check(bng::json_parse(v.read_text(all[0].dir + "/signals.json").value_or(""), sig).ok, who + ": signals.json");
    const Signals q = read_signals(sig, def);
    check(q.points.size() == 1 && q.points[0].seq == 0 && light_a(q.groups[0].lights[static_cast<std::size_t>(q.points[0].light)]), who + ": its light changes when it did");
    if (q.points.size() == 1) near_to(flat(q.points[0].pos, kLightAt), 0, 0.5, who + ": and it is where it was"), check(dot(q.points[0].dir, light_way()) > 0.97, who + ": for who comes that way");
    int linked = 0;
    for (const auto& o : l->objects) linked += !q.points.empty() && o.raw.get("signalInstance").as_string() == q.points[0].name ? 1 : 0;
    near_to(linked, 1, 0, who + ": lenses linked to it");
    near_to(farthest(want, have), 0, 0.03, who + ": the L stands where it did, not mirrored");
    near_to(farthest(have, want), 0, 0.03, who + ": and nothing of it is anywhere else");
    near_to(lanes, 1, 0, who + ": ways for the traffic");
    near_to(lane_off, 0, 0.35, who + ": and it runs along the road");
    near_to(place, 0, 1.2, who + ": where one starts");
    check(looks, who + ": and the way one looks");
    // the road's own faces: both its edges, 3 m from the middle
    double edge = 0;
    const auto line = road_line(5);
    for (std::size_t i = 2; i + 2 < line.size(); i += 6)
        for (const double side : {-3.0, 3.0}) {
            const double h = heading(line[i - 1], line[i + 1]) * kPi / 180, x = line[i].x + std::cos(h) * side, y = line[i].y - std::sin(h) * side;
            double n = 1e9;
            for (const auto& p : road) n = (std::min)(n, std::hypot(p.x - x, p.y - y) > 8 ? 1e9 : std::fabs(p.z - hill(p.x, p.y)));
            edge = (std::max)(edge, n);
        }
    near_to(edge, 0.02, 0.10, who + ": the road lies on the ramp");
    near_to(static_cast<double>(l->forest.size()), 1, 0, who + ": its tree");
    if (!l->forest.empty()) near_to(std::hypot(l->forest[0].pos[0] + 200.0, l->forest[0].pos[1] - 100.0), 0, 0.05, who + ": where it was");
}

// ---- a compiled model made here: a plate of 3 x 1 m, its node a quarter turn to the left and 10 m to the east ----
void check_phases();
void check_compiled() {
    std::vector<std::uint8_t> b;
    const auto put = [&](const void* p, std::size_t n) { b.insert(b.end(), static_cast<const std::uint8_t*>(p), static_cast<const std::uint8_t*>(p) + n); };
    const auto whole = [&](std::int32_t v) {
        b.push_back(0xd2);
        for (int i = 3; i >= 0; --i) b.push_back(static_cast<std::uint8_t>(static_cast<std::uint32_t>(v) >> (i * 8)));
    };
    const auto bytes = [&](const void* p, std::size_t n) { b.push_back(0xc5), b.push_back(static_cast<std::uint8_t>(n >> 8)), b.push_back(static_cast<std::uint8_t>(n)), put(p, n); };
    const auto many = [&](const auto& v, int each) {
        const auto size = v.size() * sizeof(v[0]);
        whole(static_cast<std::int32_t>(size) / each), whole(each), bytes(v.data(), size);
    };
    const auto name = [&](const std::string& t) { b.push_back(static_cast<std::uint8_t>(0xa0 + t.size())), put(t.data(), t.size()); };
    const std::vector<std::int32_t> none;
    const auto empty = [&](int n) {
        for (int i = 0; i < n; ++i) many(none, 4);
    };
    const float box[6]{};
    for (int i = 0; i < 4; ++i) whole(0);
    bytes(box, 12), bytes(box, 24);
    many(std::vector<std::int32_t>{0, -1, -1, 1, -1, 1, 0, 0, -1, -1}, 20), many(std::vector<std::int32_t>{2, 1, 0, 1, -1, -1}, 24);
    many(std::vector<std::int32_t>{0}, 4), many(std::vector<std::int32_t>{0}, 4), many(std::vector<std::int32_t>{2}, 4), many(std::vector<std::int32_t>{1}, 4);
    many(std::vector<std::int16_t>{0, 0, 0, -32767, 0, 0, 23170, -23170}, 8), many(std::vector<float>{0, 0, 0, 10, 0, 0}, 12);
    empty(10);
    std::vector<std::int32_t> detail(13, 0);
    detail[3] = 0x43480000; // 200 pixels
    many(detail, 52);
    whole(3), name("base00"), name("nodo"), name("placa");
    whole(1), whole(0), whole(1), whole(1), whole(-1), bytes(box, 24), bytes(box, 12), whole(0);
    many(std::vector<float>{0, 0, 0, 3, 0, 0, 0, 1, 0, 3, 1, 0}, 12), many(std::vector<float>{0, 0, 1, 0, 0, 1, 1, 1}, 8);
    empty(1);
    many(std::vector<std::uint8_t>{255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255}, 4), many(std::vector<float>{0, 0, 1, 0, 0, 1, 0, 0, 1, 0, 0, 1}, 12);
    empty(1);
    many(std::vector<std::int32_t>{0, 6, 0x20000001}, 12), many(std::vector<std::int32_t>{0, 2, 1, 1, 2, 3}, 4);
    empty(1);
    whole(4), whole(0), whole(0), whole(2);
    for (const char* m : {"uno", "dos"}) {
        name(m);
        for (int i = 0; i < 6; ++i) whole(0);
    }
    const std::vector<std::uint8_t> head{0x81, 0xab, 'c', 'o', 'm', 'p', 'r', 'e', 's', 's', 'i', 'o', 'n', 0xc2};
    std::vector<std::uint8_t> f{31, 0, 0, 0, static_cast<std::uint8_t>(head.size()), 0, 0, 0};
    f.insert(f.end(), head.begin(), head.end()), f.insert(f.end(), b.begin(), b.end());
    const auto d = read_cdae(f);
    check(d && d->lods.size() == 1 && d->lods[0].submeshes.size() == 1 && d->lods[0].detail_size == 200 && d->lods[0].submeshes[0].material == "dos", ".cdae: its detail and its material");
    if (d && !d->lods.empty()) {
        const auto& m = d->lods[0].submeshes[0];
        std::vector<V3> v;
        for (const auto& q : m.vertices) v.push_back({q.pos[0], q.pos[1], q.pos[2]});
        near_to(farthest({{10, 0, 0}, {10, 3, 0}, {9, 0, 0}, {9, 3, 0}}, v), 0, 0.01, ".cdae: its node's turn and place");
        bool up = m.indices.size() == 6;
        for (std::size_t i = 0; i + 2 < m.indices.size(); i += 3) up = up && cross(v[m.indices[i + 1]] - v[m.indices[i]], v[m.indices[i + 2]] - v[m.indices[i]]).z > 0;
        check(up, ".cdae: its faces look up");
    }
    bool whole_only = true;
    for (std::size_t n = 0; n < f.size(); n += 7) whole_only = whole_only && !read_cdae({f.begin(), f.begin() + static_cast<std::ptrdiff_t>(n)});
    check(whole_only, ".cdae: one cut short is refused");
}

int self_test() {
    check_compiled();
    check_phases();
    const fs::path dir = fs::temp_directory_path() / "feditor_beamng_test";
    std::error_code ec;
    fs::remove_all(dir, ec); // (its own, from the last time)
    make_level(dir / "mod"), make_game(dir / "game"), make_omsi(dir / "omsi");
    { // a model its author locked: its points are 100 m apart, and nobody may find out
        std::string raw("\x84\x19\x07\0\x05\0\0\0\x17\x03\0\0\0", 13);
        for (const float x : {-50.f, 0.f, 50.f}) {
            const float v[8]{x, x, x, 0, 1, 0, 0, 0};
            raw.append(reinterpret_cast<const char*>(v), sizeof v);
        }
        raw += std::string("\x49\x01\0\0\0\0\0\x01\0\x02\0\0\0", 13);
        write(dir / "cerrado" / "model" / "casa.o3d", raw);
        omsi::sco::SceneryObject sc;
        sc.sco_path = dir / "cerrado" / "casa.sco";
        sc.meshes.push_back({.mesh_file = "casa.o3d", .is_o3d = true});
        Model m = read_model(sc, dir);
        check(m.locked == 1 && m.parts.empty() && m.hi.x - m.lo.x == 10 && m.hi.z == 9, "a locked model: as big as its name says");
        sc.has_boundingbox = true, sc.bbox_w = 6, sc.bbox_l = 4, sc.bbox_h = 3, sc.bbox_off_z = 1.5f;
        m = read_model(sc, dir);
        check(m.locked == 1 && m.hi.x == 3 && m.lo.y == -2 && m.lo.z == 0 && m.hi.z == 3, "a locked model: as big as its .sco says");
    }
    { // the ground's textures, one over another: each time the file is written it has to be found again (Windows doubled the \r)
        const fs::path cfg = dir / "suelo.cfg";
        std::ofstream(cfg, std::ios::binary) << "[name]\r\nx\r\n\r\n[groundtex]\r\na.bmp\r\nb.bmp\r\n0\r\n1\r\n1\r\n\r\n[groundtex]\r\nc.bmp\r\nd.bmp\r\n0\r\n1\r\n1\r\n";
        const bool all = omsi::map::delete_global_groundtex_at(cfg, 1) && omsi::map::write_global_groundtex(cfg, 0, "e.dds", "e.dds", 0, 9, 9) && omsi::map::write_global_groundtex(cfg, -1, "f.dds", "f.dds", 0, 9, 9);
        std::stringstream all_of;
        all_of << std::ifstream(cfg, std::ios::binary).rdbuf();
        const std::string now = all_of.str();
        check(all && now.find("\r\r") == std::string::npos && now.find("a.bmp") == std::string::npos && now.find("c.bmp") == std::string::npos && now.find("e.dds") != std::string::npos && now.find("f.dds") != std::string::npos,
              "ground textures: taken out, changed and added, one write after another");
    }
    const auto levels = list_levels(dir / "mod");
    check(levels.size() == 1 && levels[0].name == "prueba" && levels[0].title == "Nivel de prueba", "the level is found");

    std::printf("BeamNG -> OMSI\n");
    Progress a;
    ImportOptions i;
    i.omsi_root = dir / "omsi", i.source = dir / "mod", i.beamng_dir = dir / "game", i.folder = "Prueba BeamNG";
    run_import(i, a);
    report(a);
    check(a.ok && a.done && fs::exists(a.out), "it was imported");
    if (!a.ok) return 1;
    check_omsi(i.omsi_root, a.out, "OMSI");

    std::printf("OMSI -> BeamNG\n");
    Progress b;
    ExportOptions e;
    e.omsi_root = i.omsi_root, e.map_dir = a.out.parent_path(), e.out_dir = dir / "mods", e.name = "vuelta";
    run_export(e, b);
    report(b);
    check(b.ok && fs::exists(b.out), "it was exported");
    if (!b.ok) return 1;
    check_beamng(b.out, "BeamNG");

    std::printf("BeamNG -> OMSI again\n");
    Progress c;
    i.source = b.out, i.folder = "Prueba vuelta", i.beamng_dir.clear();
    run_import(i, c);
    report(c);
    check(c.ok, "what was exported can be imported");
    if (c.ok) check_omsi(i.omsi_root, c.out, "again");

    std::printf("An old BeamNG level -> OMSI\n");
    make_old_level(dir / "old", dir / "mod");
    check_old(dir / "old");
    Progress old;
    i.source = dir / "old", i.folder = "Prueba vieja", i.beamng_dir = dir / "game";
    run_import(i, old);
    report(old);
    check(old.ok, "it was imported");
    if (old.ok) check_omsi(i.omsi_root, old.out, "old");
    i.beamng_dir.clear();

    std::printf("What has to fail\n");
    Progress d;
    i.source = dir / "mod", i.folder = "Cortado";
    std::thread stop([&] {
        while (d.frac < 0.2f && !d.done) std::this_thread::yield();
        d.cancel = true;
    });
    run_import(i, d);
    stop.join();
    check(!d.ok && d.done && d.error.empty() && !fs::exists(i.omsi_root / "maps" / "Cortado") && !fs::exists(i.omsi_root / "Splines" / "feditor_beamng_cortado"), "cancelled: nothing of it stays");
    Progress f;
    f.cancel = true;
    e.name = "cortado";
    run_export(e, f);
    check(!f.ok && !fs::exists(dir / "mods" / "cortado.zip"), "cancelled: no .zip stays");
    Progress g;
    i.source = dir / "game" / "content" / "assets" / "cosas.zip", i.folder = "Del juego";
    run_import(i, g);
    check(!g.ok && !g.error.empty(), "a file of the game itself is refused");
    Progress h;
    i.source = dir / "mod", i.folder = "Prueba BeamNG";
    run_import(i, h);
    check(!h.ok && fs::exists(a.out), "a map that is there already is left alone");
    std::printf("%d good, %d bad\n", good, bad);
    return bad ? 1 : 0;
}
// (as a level of the community has them: phases that overlap, one controller in two of them)
void check_phases() {
    bng::JsonValue j;
    (void)bng::json_parse(R"({"controllers":[{"id":1,"type":"lightsBasic","states":[{"state":"greenTrafficLight","duration":9},{"state":"yellowTrafficLight","duration":4},{"state":"redTrafficLight","duration":1.5}]},
        {"id":2,"type":"lightsBasic","states":[{"state":"greenTrafficLight","duration":12},{"state":"yellowTrafficLight","duration":4},{"state":"redTrafficLight","duration":1.5}]}],
        "sequences":[{"id":3,"startTime":0,"phases":[{"startTime":0,"controllerIds":[1]},{"startTime":7,"controllerIds":[1]},{"startTime":20.5,"controllerIds":[2]}]}],"instances":[]})", j);
    const Signals s = read_signals(j, {});
    if (s.groups.size() != 1 || s.groups[0].lights.size() != 2) return check(false, "phases: two lights");
    const auto &a = s.groups[0].lights[0], &b = s.groups[0].lights[1];
    near_to(s.groups[0].cycle, 38, 0.001, "phases: how long they take");
    check(shown_at(a, 1) == Show::green && shown_at(a, 15.9) == Show::green && shown_at(a, 16.1) == Show::yellow && shown_at(a, 20.1) == Show::red && shown_at(a, 37.9) == Show::red, "phases: one that is started again before its end");
    check(shown_at(b, 1) == Show::red && shown_at(b, 20.4) == Show::red && shown_at(b, 20.6) == Show::green && shown_at(b, 32.6) == Show::yellow && shown_at(b, 36.6) == Show::red, "phases: the one that follows");
}
} // namespace

int main(int argc, char** argv) {
    if (argc < 2) return self_test();
    const std::string what = argv[1];
    Progress pr;
    if (what == "levels" && argc > 2) {
        for (const auto& l : list_levels(argv[2])) std::printf("%-28s %-36s %.0f m\n", l.name.c_str(), l.title.c_str(), l.size_m);
        return 0;
    }
    if (what == "in" && argc > 4) {
        ImportOptions o;
        o.omsi_root = argv[2], o.source = argv[3], o.folder = argv[4];
        if (argc > 5) o.level = argv[5];
        if (argc > 6) o.beamng_dir = argv[6];
        run_import(o, pr);
    } else if (what == "out" && argc > 5) {
        ExportOptions o;
        o.omsi_root = argv[2], o.map_dir = o.omsi_root / "maps" / argv[3], o.out_dir = argv[4], o.name = argv[5], o.others = argc > 6, o.papers_dir = o.out_dir;
        run_export(o, pr);
    } else return std::printf("levels | in | out\n"), 2;
    report(pr);
    std::printf("%s %s\n", pr.ok ? "done:" : "NOT done", omsi::path_utf8(pr.out).c_str());
    return pr.ok ? 0 : 1;
}
