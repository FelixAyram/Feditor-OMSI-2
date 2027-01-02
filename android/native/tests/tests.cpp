// Checks of the native part on a PC: feditor_tests <empty work folder>
#include "editor/editor_ground.hpp"
#include "app/app.hpp"
#include "engine/editor.hpp"
#include "engine/etc2.hpp"
#include "omsi/editor_map_workspace.hpp"
#include "tests/egl.hpp"
#include <algorithm>
#include <cmath>
#include <unistd.h>
#include "vfs/vfs.hpp"

#include <cstdio>
#include <thread>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <set>
#include <string>

#include "miniz/miniz.h"

namespace fs = std::filesystem;
namespace vfs = feditor::vfs;

static int g_bad = 0, g_all = 0;
#define CHECK(x) (++g_all, (x) ? (void)0 : (void)(++g_bad, std::printf("FAILED %s:%d  %s\n", __FILE__, __LINE__, #x)))

static void put(const fs::path& p, const std::string& s) {
    fs::create_directories(p.parent_path());
    std::ofstream(p, std::ios::binary) << s;
}
static std::string get(const fs::path& p) {
    std::ifstream f(p, std::ios::binary);
    std::stringstream s;
    s << f.rdbuf();
    return f ? s.str() : "<none>";
}

static void test_vfs(const fs::path& work) {
    fs::remove_all(work);
    const fs::path r = work / "Feditor";
    put(r / "OMSI 2/maps/Demo/global.cfg", "base");
    put(r / "OMSI 2/maps/Demo/tile_0_0.map", "tile");
    put(r / "OMSI 2/Sceneryobjects/Casas/Casa.sco", "casa");
    put(r / "OMSI 2/Splines/a.sli", "sli");
    put(r / "OMSI 2/Vehicles/Bus/bus.bus", "bus");
    put(r / "Mod nuevo/Sceneryobjects/Arboles/arbol.sco", "arbol");
    put(r / "Mod nuevo/Sceneryobjects/Casas/casa.sco", "otra");
    put(r / "proton/Ciudad.map.txt", "x");
    put(r / "cosa.rar", "x");
    mz_zip_archive z{};
    mz_zip_writer_init_file(&z, (r / "calle.zip").string().c_str(), 0);
    const std::string big(300000, 'q');
    mz_zip_writer_add_mem(&z, "Pack/Splines/Calle/calle.sli", "zip!", 4, 6);
    mz_zip_writer_add_mem(&z, "Pack/Splines/Calle/texture/a.bmp", big.data(), big.size(), 6);
    mz_zip_writer_finalize_archive(&z);
    mz_zip_writer_end(&z);
    put(r / "roto.zip", "PKnada");

    vfs::set_cache_dir((work / "cache").string());
    fs::create_directories(work / "cache");
    const auto index = (work / "index.bin").string();
    {
        auto b = vfs::begin(vfs::posix_provider(), r.string());
        vfs::scan_posix(*b);
        CHECK(vfs::count(*b) > 10);
        CHECK(vfs::save_index(*b, index));
    }
    auto b = vfs::begin(vfs::posix_provider(), r.string());
    CHECK(vfs::load_index(*b, index));
    const auto f = vfs::publish(b);
    CHECK(f.roots.size() == 3);
    CHECK(!f.roots.empty() && f.roots[0].game && f.roots[0].path.find("OMSI 2") != std::string::npos);
    CHECK(f.zips_opened.size() == 1);
    CHECK(f.zips_bad.size() == 1);
    CHECK(f.other_archives.size() == 1);
    CHECK(f.proton_maps.size() == 1);

    const fs::path o = "/feditor/omsi";
    CHECK(get(o / "maps/demo/GLOBAL.CFG") == "base"); // any capitals
    CHECK(get(o / "sceneryobjects/casas/casa.sco") == "casa"); // the game wins
    CHECK(get(o / "Sceneryobjects/arboles/arbol.sco") == "arbol");
    CHECK(get(o / "splines/calle/calle.sli") == "zip!");
    CHECK(get(o / "splines/calle/texture/a.bmp") == big);
    CHECK(fs::file_size(o / "splines/calle/texture/a.bmp") == big.size());
    CHECK(fs::exists(o / "maps/Demo/../demo/tile_0_0.map"));
    CHECK(!fs::exists(o / "maps/Demo/tile_9_9.map"));
    int n = 0;
    for (const auto& e : fs::recursive_directory_iterator(o)) n += e.is_regular_file();
    CHECK(n == 8);
    // writing
    put(o / "maps/Demo/tile_1_0.map", "nueva");
    CHECK(get(r / "OMSI 2/maps/Demo/tile_1_0.map") == "nueva");
    CHECK(fs::file_size(o / "maps/Demo/tile_1_0.map") == 5);
    put(o / "maps/Demo/TILE_0_0.map", "tile2");
    CHECK(get(r / "OMSI 2/maps/Demo/tile_0_0.map") == "tile2");
    fs::copy_file(o / "maps/Demo/tile_0_0.map", o / "maps/Demo/copia.bak");
    CHECK(get(r / "OMSI 2/maps/Demo/copia.bak") == "tile2");
    fs::rename(o / "maps/Demo/copia.bak", o / "maps/Demo/copia2.bak");
    CHECK(get(o / "maps/Demo/copia2.bak") == "tile2" && !fs::exists(o / "maps/Demo/copia.bak"));
    CHECK(fs::exists(r / "OMSI 2/maps/Demo/copia2.bak"));
    CHECK(fs::remove(o / "maps/Demo/copia2.bak") && !fs::exists(r / "OMSI 2/maps/Demo/copia2.bak"));
    put(o / "maps/Nuevo/texture/x.txt", "x");
    CHECK(get(r / "OMSI 2/maps/Nuevo/texture/x.txt") == "x");
    {
        std::ofstream a(o / "maps/Nuevo/texture/x.txt", std::ios::app);
        a << "y";
    }
    CHECK(get(o / "maps/Nuevo/texture/x.txt") == "xy");
    CHECK(vfs::read_only("/feditor/omsi/splines/calle/calle.sli"));
    std::error_code ec;
    CHECK(fs::is_empty(work / "cache", ec) || !ec);
    vfs::unmount();
    CHECK(!fs::exists(o / "maps/demo/global.cfg", ec));
}


std::vector<std::string> lines_of(const fs::path& p) {
    std::ifstream f(p, std::ios::binary);
    std::vector<std::string> v;
    for (std::string l; std::getline(f, l);) {
        while (!l.empty() && (l.back() == '\r' || l.back() == ' ')) l.pop_back();
        if (l.empty() || l.rfind("Object Nr", 0) == 0) continue;
        // (numbers by value: "75" and "75.000" are the same)
        char* e = nullptr;
        const double d = std::strtod(l.c_str(), &e);
        if (e && !*e) {
            char b[40];
            std::snprintf(b, sizeof b, "%.3f", d == 0 ? 0.0 : d);
            l = b;
        }
        v.push_back(l);
    }
    return v;
}
int different(const fs::path& a, const fs::path& b) { // lines of one that the other does not have
    auto x = lines_of(a), y = lines_of(b);
    std::sort(x.begin(), x.end()), std::sort(y.begin(), y.end());
    std::vector<std::string> d;
    std::set_symmetric_difference(x.begin(), x.end(), y.begin(), y.end(), std::back_inserter(d));
    for (std::size_t i = 0; i < d.size() && i < 12; ++i) std::printf("   | %s\n", d[i].c_str());
    return static_cast<int>(d.size());
}
using namespace feditor;
namespace vfs = feditor::vfs;
namespace ed = omsi::editor;
void test_etc2() {
    read_caps();
    std::vector<std::uint8_t> px(32 * 32 * 4);
    for (int y = 0; y < 32; ++y)
        for (int x = 0; x < 32; ++x) {
            auto* p = &px[static_cast<std::size_t>(y * 32 + x) * 4];
            p[0] = static_cast<std::uint8_t>(x * 8), p[1] = static_cast<std::uint8_t>(y * 8), p[2] = static_cast<std::uint8_t>(128 + 60 * ((x / 8 + y / 8) % 2)), p[3] = static_cast<std::uint8_t>(x * 8);
        }
    for (const bool alpha : {false, true}) {
        const auto e = encode_etc2(px.data(), 32, 32, alpha);
        CHECK(e.size() == etc2_size(32, 32, alpha));
        GLuint t = 0, f = 0;
        glGenTextures(1, &t), glBindTexture(GL_TEXTURE_2D, t);
        if (caps.es2 && alpha) continue; // (there such a picture goes uncompressed)
        glCompressedTexImage2D(GL_TEXTURE_2D, 0, caps.es2 ? 0x8D64 /* ETC1 */ : alpha ? GL_COMPRESSED_RGBA8_ETC2_EAC : GL_COMPRESSED_RGB8_ETC2, 32, 32, 0, static_cast<GLsizei>(e.size()), e.data());
        CHECK(glGetError() == GL_NO_ERROR);
        double err = 0;
        const std::size_t step = alpha ? 16 : 8;
        for (std::size_t b = 0; b < 64; ++b) {
            std::uint8_t out[64];
            decode_etc2_block(&e[b * step], alpha, out);
            for (int k = 0; k < 16; ++k) {
                const auto* p = &px[((b / 8 * 4 + static_cast<std::size_t>(k / 4)) * 32 + b % 8 * 4 + static_cast<std::size_t>(k % 4)) * 4];
                for (int c = 0; c < (alpha ? 4 : 3); ++c) err += std::fabs(static_cast<double>(p[c]) - out[k * 4 + c]);
            }
        }
        err /= 1024 * (alpha ? 4 : 3);
        std::printf("  etc2 %s: %.2f of 255 a channel\n", alpha ? "rgba" : "rgb", err);
        CHECK(err < 7);
        glDeleteTextures(1, &t);
        (void)f;
    }
}
void wait_ready(Engine& en) {
    for (int i = 0, quiet = 0; i < 3000 && quiet < 4; ++i) en.frame(0.03f, 0), quiet = en.ready() ? quiet + 1 : 0, usleep(1000);
}
void test_editor(const fs::path& work, const fs::path& demo) {
    fs::remove_all(work);
    fs::create_directories(work);
    fs::copy(demo, work / "omsi", fs::copy_options::recursive);
    fs::create_directories(work / "cache");
    auto b = vfs::begin(vfs::posix_provider(), (work / "omsi").string());
    vfs::scan_posix(*b);
    const auto found = vfs::publish(b);
    CHECK(found.roots.size() == 1);
    const fs::path map = "/feditor/omsi/maps/Feditor_Demo", was = demo / "maps/Feditor_Demo";
    Engine en(work / "cache", 2);
    std::string error;
    CHECK(en.gl_start(error));
    CHECK(en.open("/feditor/omsi", map / "global.cfg", error));
    en.size(480, 800);
    Editor ed(en);
    en.fingers = &ed;
    wait_ready(en);
    CHECK(en.renderer().tiles().size() == 9);
    auto& sc = en.scene();
    const TileKey mid{1, 1};
    // a tile read and written is the same tile
    {
        const auto d = sc.data(mid);
        fs::create_directories(work / "same");
        fs::copy_file(was / "tile_1_1.map", work / "same/t.map");
        CHECK(omsi::map::write_tile_map_file(work / "same/t.map", *d, "/feditor/omsi"));
        CHECK(different(work / "same/t.map", was / "tile_1_1.map") == 0);
    }
    // an object found on the screen, dragged with a finger
    const auto d0 = sc.data(mid);
    const auto house = *std::find_if(d0->objects.begin(), d0->objects.end(), [](const auto& o) { return o.sco_path.filename().string().starts_with("casa"); });
    en.orbit = {{300 + house.position.x, 300 + house.position.y, 0}, 0, 55, 70};
    wait_ready(en);
    float x, y;
    const V3 on{300 + house.position.x, 300 + house.position.y, sc.ground_z(300 + house.position.x, 300 + house.position.y) + 2};
    CHECK(en.renderer().project(en.camera, on, x, y));
    en.touch({Touch::down, 1, x, y, 1.0}), en.touch({Touch::up, 1, x, y, 1.1});
    CHECK(ed.selected().id == house.id && ed.selected().movable && ed.selected().kind == Kind::object);
    en.touch({Touch::down, 1, x, y, 2.0});
    for (int i = 1; i <= 10; ++i) en.touch({Touch::move, 1, x + static_cast<float>(i) * 8, y, 2.0 + i * 0.02}), en.frame(0.02f, 0);
    en.touch({Touch::up, 1, x + 80, y, 2.4});
    wait_ready(en);
    const auto moved = ed.selected().at;
    std::printf("  dragged from %.1f %.1f to %.1f %.1f\n", on.x, on.y, moved.x, moved.y);
    CHECK(moved.x > on.x + 3 && std::fabs(moved.y - on.y) < 0.5f);
    CHECK(ed.changed() == 1 && ed.can_undo());
    CHECK(ed.undo());
    CHECK(std::fabs(ed.selected().at.x - on.x) < 0.01f);
    CHECK(ed.redo());
    CHECK(ed.turn_by(30));
    // over the border: it goes to the other tile's file
    CHECK(ed.move_by(0, 300, 0));
    CHECK((ed.selected().tile == TileKey{1, 2}));
    const auto crossed = ed.selected().id;
    // a tree, a street that joins another, one erased
    CHECK(ed.put_object("Sceneryobjects/Feditor_Demo/arbol.sco", 420, 420));
    const auto tree = ed.selected().id;
    CHECK(tree >= 100000);
    CHECK(ed.put_street("Splines/Feditor_Demo/calle.sli", {450, 450, 1}, 45, {500, 480, 1}));
    CHECK(ed.selected().length > 50 && std::fabs(ed.selected().radius) > 1);
    const auto street = ed.selected().id;
    const auto lorry = *std::find_if(d0->objects.begin(), d0->objects.end(), [](const auto& o) { return o.sco_path.filename().string().starts_with("Feditor_camion"); });
    ed.select({Kind::object, lorry.id, mid, {}, 0});
    CHECK(ed.erase());
    // the ground, over a border of tiles
    ed.clear();
    ed.tool = Tool::raise, ed.brush = 25, ed.strength = 3;
    en.orbit = {{600, 440, 0}, 0, 80, 120};
    for (int i = 0; i < 30; ++i) en.frame(0.05f, 0);
    en.touch({Touch::down, 1, 240, 400, 5.0});
    for (int i = 0; i < 20; ++i) en.frame(0.05f, 0);
    en.touch({Touch::up, 1, 240, 400, 6.0});
    const auto hl = *sc.heights(mid), hr = *sc.heights({2, 1});
    CHECK(hl != *ed::load_terrain_heights(was / "tile_1_1.map"));
    bool same_border = true;
    for (std::size_t j = 0; j < 61; ++j) same_border = same_border && std::fabs(hl[j * 61 + 60] - hr[j * 61]) < 1e-3f;
    CHECK(same_border);
    ed.tool = Tool::look;
    wait_ready(en);
    // the draft, and what it brings back
    CHECK(ed.keep_draft(work / "draft"));
    std::string backup;
    CHECK(ed.save(error, backup));
    if (!error.empty()) std::printf("  %s\n", error.c_str());
    CHECK(ed.changed() == 0);
    CHECK(fs::exists(fs::path(backup) / "tile_1_1.map") && different(fs::path(backup) / "tile_1_1.map", was / "tile_1_1.map") == 0);
    CHECK(different(work / "omsi/maps/Feditor_Demo/tile_0_0.map", was / "tile_0_0.map") == 0);
    {
        const auto now = omsi::map::load_map_tile(map / "tile_1_1.map", "/feditor/omsi"), north = omsi::map::load_map_tile(map / "tile_1_2.map", "/feditor/omsi");
        const auto has = [](const auto& v, std::int32_t id) { return std::any_of(v.begin(), v.end(), [&](const auto& o) { return o.id == id; }); };
        CHECK(now && north && has(north->objects, crossed) && !has(now->objects, crossed) && has(now->objects, tree) && has(now->splines, street) && !has(now->objects, lorry.id));
        CHECK(now->objects.size() == d0->objects.size() - 1 && north->objects.size() == d0->objects.size() + 1);
        std::ifstream g(map / "global.cfg");
        std::string all{std::istreambuf_iterator<char>(g), {}};
        CHECK(all.find("[NextIDCode]\r\n100002\r\n") != std::string::npos);
        CHECK(*ed::load_terrain_heights(map / "tile_1_1.map") == hl);
    }
    en.close();
    fs::copy(demo / "maps", work / "omsi/maps", fs::copy_options::recursive | fs::copy_options::overwrite_existing);
    CHECK(en.open("/feditor/omsi", map / "global.cfg", error));
    Editor again(en);
    en.fingers = &again;
    CHECK(again.load_draft(work / "draft"));
    CHECK(again.changed() == 3);
    const auto back = en.scene().data(mid);
    CHECK(std::any_of(back->splines.begin(), back->splines.end(), [&](const auto& s) { return s.id == street; }) && *en.scene().heights(mid) == hl);
    wait_ready(en);
    en.close();
    en.gl_stop();
    vfs::unmount();
}

// The screens' commands, from another thread as on the phone, while this one draws
static void test_app(const fs::path& work, const fs::path& demo) {
    fs::remove_all(work);
    fs::create_directories(work);
    fs::copy(demo, work / "map", fs::copy_options::recursive);
    auto b = vfs::begin(vfs::posix_provider(), (work / "map").string());
    vfs::scan_posix(*b);
    std::string map, error;
    for (int round = 0; round < 2; ++round) { // (the second time: the app was closed with unsaved changes)
        App app(work / "files", work / "cache", 2);
        if (round == 0) app.published(vfs::publish(b), 0.1);
        CHECK(app.gl_start(error));
        app.size(480, 800);
        std::atomic<bool> end{false};
        app.serve(true);
        std::thread t([&] {
            const auto ask = [&](const char* n, const std::string& a = "") { return app.cmd(n, a); };
            const auto has = [](const std::string& s, const char* w) { return s.find(w) != std::string::npos; };
            const auto m = ask("maps");
            const auto at = m.find("\"folder\":\"") + 10;
            map = m.substr(at, m.find('"', at) - at);
            if (round == 0) {
                CHECK(has(ask("found"), "\"maps\":1") && has(ask("found"), "\"missing\":["));
                CHECK(has(ask("check", map), "\"missing\":0"));
                CHECK(has(ask("folder", "Splines"), "\"dirs\":[\""));
                CHECK(has(ask("search", "object|.sco"), ".sco\""));
                CHECK(has(ask("save"), "no map"));
            }
            CHECK(has(ask("open", map), round ? "\"draft\":1" : "\"draft\":0"));
            for (int i = 0; i < 400 && !has(ask("state"), "\"ready\":true"); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(20));
            if (round == 0) {
                ask("view", "60|0");
                for (const float y : {400.f, 430.f, 370.f, 460.f, 340.f}) {
                    for (int i = 0; i < 2; ++i) app.touch({i ? Touch::up : Touch::down, 1, 240, y, i * 0.1});
                    std::this_thread::sleep_for(std::chrono::milliseconds(120));
                    if (has(ask("state"), "\"sel\"")) break;
                }
                CHECK(ask("thumb", "Sceneryobjects/no/no.sco").empty());
                for (const char* f : {"Sceneryobjects/Feditor_Demo/arbol.sco", "Sceneryobjects/Feditor_Demo/casa1.sco", "Sceneryobjects/Feditor_Demo/cruce.sco", "Sceneryobjects/Feditor_Camiones/Feditor_camion_azul.sco", "Splines/Feditor_Demo/calle.sli"}) {
                    const auto px = ask("thumb", f); // the picture of each, to choose it
                    CHECK(px.size() == 128 * 128 * 4);
                    std::set<std::string> colours;
                    for (std::size_t i = 0; i + 4 <= px.size(); i += 4) colours.insert(px.substr(i, 3));
                    CHECK(colours.size() > 60);
                    put(work / (fs::path(f).stem().string() + ".rgba"), px);
                }
                CHECK(has(ask("state"), "\"sel\""));
                CHECK(has(ask("erase"), "true") && has(ask("state"), "\"changed\":1"));
                CHECK(has(ask("pause"), "true") && has(ask("maps"), "\"draft\":true"));
            } else {
                CHECK(has(ask("pause"), "true")); // (not decided yet: it stays)
                CHECK(has(ask("draft", "yes"), "true") && has(ask("state"), "\"changed\":1"));
                CHECK(has(ask("save"), "\"ok\":true") && has(ask("state"), "\"changed\":0") && has(ask("maps"), "\"draft\":false"));
                CHECK(has(ask("close"), "true") && has(ask("state"), "\"open\":false"));
            }
            end = true;
        });
        while (!end) app.work(), app.frame(0.033f, 0), std::this_thread::sleep_for(std::chrono::milliseconds(2));
        t.join();
        app.serve(false);
        app.gl_stop();
    }
}
#ifdef FEDITOR_SIM
// An object with a script, and a timetable, on a copy of the demonstration map
static void test_scripts(const fs::path& work, const fs::path& demo) {
    fs::remove_all(work);
    fs::create_directories(work / "files"), fs::create_directories(work / "cache");
    fs::copy(demo, work / "omsi", fs::copy_options::recursive);
    const auto o = work / "omsi/Sceneryobjects/Feditor_Demo";
    put(o / "reloj.sco", "\n[varnamelist]\n1\nscript\\reloj_v.txt\n\n[stringvarnamelist]\n1\nscript\\reloj_s.txt\n\n[script]\n1\nscript\\reloj.osc\n\n[texttexture]\nT_Text\nFeditor_Cartel\n256\n64\n0\n255\n200\n0\n\n"
                        "[texttexture]\n1\nNo_hay_tal_letra\n256\n64\n0\n255\n200\n0\n\n"
                        "[mesh]\ncasa0.o3d\n\n[visible]\nT_On\n1\n\n[mesh]\ncasa0.o3d\n\n[visible]\nT_On\n0\n\n[mesh]\nparada.o3d\n\n[newanim]\norigin_trans\n0\n0\n0\nanim_rot\nT_Turn\n1\n\n[maplight]\n0\n0\n5\n255\n200\n150\n12\n\n[light_enh]\n0\n0\n5\n255\n200\n150\n0.5\nT_On\n0\n0\n0\n0\n\n");
    put(o / "script/reloj_v.txt", "T_On\nT_Turn\nT_Sum\n"), put(o / "script/reloj_s.txt", "T_Text\nT_Author\n");
    put(o / "script/reloj.osc", "{init}\n\t\"Hola\" (S.$.T_Text)\n{end}\n\n{frame}\n\t(L.L.T_Sum) (L.S.Timegap) + (S.L.T_Sum)\n\t(L.L.T_Sum) 1 > (S.L.T_On)\n\t(L.L.T_Sum) 10 * (S.L.T_Turn)\n{end}\n");
    const auto map = work / "omsi/maps/Feditor_Demo";
    put(map / "tile_1_1.map", get(map / "tile_1_1.map") + "\r\n[object]\r\n0\r\nSceneryobjects\\Feditor_Demo\\reloj.sco\r\n990001\r\n100\r\n100\r\n0\r\n0\r\n0\r\n0\r\n2\r\n\r\nPlaza\r\n\r\n");
    // somebody to wait at the stops (with the shape of a sign: what counts is that they get on)
    const auto h = work / "omsi/Humans/Feditor";
    put(h / "uno.hum", "[model]\nmodel\\uno.cfg\n\n[seatheight]\n0.45\n\n[humangeom]\n0.1\n1.75\n\n[links]\n0.09\n0\n0.92\n0.09\n-0.03\n0.53\n0.02\n1.17\n0.18\n-0.05\n1.43\n0.44\n-0.04\n1.41\n-0.02\n1.55\n0.69\n-0.03\n1.43\n0.9\n-0.03\n1.43\n\n[mass]\n75\n");
    put(h / "model/uno.cfg", "[mesh]\nuno.o3d\n"), put(h / "model/uno.o3d", get(o / "model/parada.o3d")), put(h / "texture/parada.png", get(o / "texture/parada.png")), put(h / "texture/hormigon_calle.jpg", get(o / "texture/hormigon_calle.jpg"));
    put(map / "TTData/Uno.ttr", "[track_entry]\n162\n0\n0\n0\n138\n0\n\n[track_entry]\n164\n0\n0\n0\n12\n0\n\n[track_entry]\n165\n0\n0\n0\n69\n0\n\n[track_entry]\n217\n0\n0\n0\n69\n0\n\n[track_entry]\n211\n0\n0\n0\n12\n0\n\n[track_entry]\n212\n0\n0\n0\n138\n0\n");
    put(map / "TTData/Ida.ttp", "[trip]\nUno\nPlaza\n42\n\n[station]\n209\n0\nSur\n0\n0\n0\n0\n0\n\n[station]\n259\n5\nNorte\n0\n300\n0\n0\n0\n\n[profile]\nstandard\n5\n");
    put(map / "TTData/L42.ttl", "[newtour]\n1\nFeditor\n\n\n[addtrip]\nIda\n0\n480\n\n[addtrip]\nIda\n0\n540\n");
    auto b = vfs::begin(vfs::posix_provider(), (work / "omsi").string());
    vfs::scan_posix(*b);
    App app(work / "files", work / "cache", 3);
    app.published(vfs::publish(b), 0.1);
    std::string error;
    CHECK(app.gl_start(error));
    app.size(200, 120);
    app.cmd("open", "Feditor_Demo");
    auto& e = app.engine();
    e.look_at({400, 400, 0}, 80);
    const auto wait = [&](double s, auto&& done) {
        for (int i = 0; i < s * 50 && !done(); ++i) app.frame(0.02f, 0), std::this_thread::sleep_for(std::chrono::milliseconds(20));
        return done();
    };
    const auto it = [&]() -> const Live* {
        static std::shared_ptr<const LiveMap> keep;
        keep = e.scripts()->live();
        if (!keep) return nullptr;
        const auto f = keep->find(990001);
        return f == keep->end() ? nullptr : &f->second;
    };
    CHECK(wait(20, [&] { const auto* l = it(); return l && l->texts.size() == 2 && l->texts[0]; }));
    const auto* l = it();
    CHECK(l && l->shown.size() == 3 && l->shown[2] && l->shown[0] != l->shown[1]);
    CHECK(wait(5, [&] { const auto* q = it(); return q && q->shown[0] && !q->shown[1]; })); // (after a second the script turns them round)
    CHECK(wait(5, [&] { const auto* q = it(); return q && q->texts[1]; }));                  // (what the map's author wrote, in letters of the phone)
    l = it();
    CHECK(l && l->meshes.size() == 3 && std::fabs(l->meshes[2].m[1][1] - 1.f) > 1e-3f && std::fabs(l->meshes[0].m[1][1] - 1.f) < 1e-5f);
    // the timetable: a trip, and its way on the map
    CHECK(wait(20, [&] { return app.cmd("places", "").find("\"percent\":100") != std::string::npos; }));
    const auto places = app.cmd("places", "");
    CHECK(places.find("\"line\":\"42\"") != std::string::npos && places.find("\"first\":\"Sur\"") != std::string::npos && places.find("\"tours\":2") != std::string::npos);
    Plan plan(e.scene(), {0, 0, 0});
    for (int i = 0; i < 500 && plan.percent() < 100; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(10));
    const auto r = plan.route(0);
    CHECK(r && r->stops.size() == 2 && !plan.route(1));
    if (r && r->stops.size() == 2) {
        std::printf("  trip: %zu points, %.0f m, stops at %.0f and %.0f\n", r->way.size(), r->length, r->stops[0].along, r->stops[1].along);
        CHECK(std::fabs(r->stops[1].along - r->stops[0].along - 300) < 8 && r->length > 420 && r->length < 460 && r->way.back().y > r->way.front().y);
    }
    const auto pic = plan.picture();
    std::int32_t head[3];
    std::memcpy(head, pic.data(), sizeof head);
    CHECK(head[1] == 100 && head[2] > 50);
#ifdef FEDITOR_SIM
    CHECK(app.cmd("drive", "start|Vehicles/Feditor_Transporte/trolebus.bus|trip|0").find("\"ok\":true") != std::string::npos);
    auto& d = app.drive();
    for (int i = 0; i < 3000 && d.state() != Drive::State::driving && d.state() != Drive::State::failed; ++i) app.frame(0.033f, 0), std::this_thread::sleep_for(std::chrono::milliseconds(5));
    for (int i = 0; i < 30; ++i) app.frame(0.033f, 0);
    auto q = d.report();
    std::printf("  at the first stop: %.1f %.1f heading %.1f, next %d %s in %.0f m\n", q.x, q.y, q.heading, q.next, q.stop.c_str(), q.stop_m);
    CHECK(d.state() == Drive::State::driving && std::hypot(q.x - 377, q.y - 120) < 4 && std::fabs(std::remainder(q.heading, 360.f)) < 3 && q.next >= 0);
    // the people of that stop get on, for the trip takes them where they want to go
    for (int i = 0; i < 3000 && d.report().people < 1; ++i) app.frame(0.033f, 0), std::this_thread::sleep_for(std::chrono::milliseconds(3));
    for (const char* k : {"door_1", "door_2"}) app.key(k, true), app.frame(0.033f, 0), app.frame(0.033f, 0), app.key(k, false);
    for (int i = 0; i < 3000 && d.report().riders < 2; ++i) app.frame(0.033f, 0), std::this_thread::sleep_for(std::chrono::milliseconds(1));
    std::printf("  people: %d round the bus, %d in it\n", d.report().people, d.report().riders);
    CHECK(d.report().riders >= 1);
    for (const char* k : {"door_1", "door_2"}) app.key(k, true), app.frame(0.033f, 0), app.frame(0.033f, 0), app.key(k, false);
    d.put(376.5f, 300, 0);
    for (int i = 0; i < 30; ++i) app.frame(0.033f, 0);
    q = d.report();
    CHECK(q.next == 1 && q.stop == "Norte" && std::fabs(q.stop_m - 120) < 8 && q.off_m < 5);
    app.cmd("drive", "go|at|100|78");
    for (int i = 0; i < 2000 && (i < 3 || d.state() == Drive::State::roads); ++i) app.frame(0.033f, 0), std::this_thread::sleep_for(std::chrono::milliseconds(5));
    for (int i = 0; i < 30; ++i) app.frame(0.033f, 0);
    q = d.report();
    std::printf("  taken to %.1f %.1f heading %.1f\n", q.x, q.y, q.heading);
    CHECK(d.state() == Drive::State::driving && std::hypot(q.x - 100, q.y - 75) < 8 && std::fabs(std::fabs(std::remainder(q.heading, 360.f)) - 90) < 5);
    CHECK(app.cmd("drive", "way").find("Norte") != std::string::npos && app.cmd("drive", "state|200").find("\"round\":[") != std::string::npos);
    // a departure, its timetable, and the lights by night
    CHECK(app.cmd("departures", "0").find("\"at\":480") != std::string::npos);
    const auto timed = plan.route(0, 1);
    CHECK(timed && timed->stops.size() == 2 && timed->stops[0].due == 540.f && std::fabs(timed->stops[1].due - 545.f) < 0.01f);
    app.cmd("drive", "trip|0|0"), app.cmd("drive", "date|2024|12|25"), app.cmd("drive", "hour|8");
    for (int i = 0; i < 40; ++i) app.frame(0.033f, 0);
    q = d.report();
    CHECK(q.timed && std::fabs(q.late) < 400);
    app.cmd("drive", "hour|23");
    d.put(376.5f, 390, 0);
    app.key("kw_scheinwerfer_toggle", true);
    for (int i = 0; i < 60; ++i) app.frame(0.033f, 0), std::this_thread::sleep_for(std::chrono::milliseconds(3));
    app.key("kw_scheinwerfer_toggle", false);
    CHECK(std::count_if(e.scripts()->lit()->begin(), e.scripts()->lit()->end(), [](const Lamp& l) { return l.object == 990001; }) >= 1);
    CHECK(d.report().dipped && std::any_of(e.lamps.begin(), e.lamps.end(), [](const Lamp& l) { return l.glow > 0; }) && std::any_of(e.lamps.begin(), e.lamps.end(), [](const Lamp& l) { return l.reach > 0; }));
    app.cmd("drive", "stop");
#endif
    CHECK(app.cmd("close", "").find("true") != std::string::npos);
    app.gl_stop();
}
static void test_drive(const fs::path& work, const fs::path& demo) {
    fs::remove_all(work);
    fs::create_directories(work / "files"), fs::create_directories(work / "cache");
    auto b = vfs::begin(vfs::posix_provider(), demo.string());
    vfs::scan_posix(*b);
    App app(work / "files", work / "cache", 3);
    app.published(vfs::publish(b), 0.1);
    std::string error;
    CHECK(app.gl_start(error));
    app.size(200, 120);
    app.cmd("profile", "0");
    app.cmd("open", "Feditor_Demo");
    CHECK(app.cmd("buses", "").find("trolebus.bus") != std::string::npos);
    CHECK(app.cmd("drive", "start|Vehicles/no/no.bus").find("\"ok\":true") == std::string::npos);
    app.cmd("drive", "traffic|8|1");
    CHECK(app.cmd("drive", "start|Vehicles/Feditor_Transporte/trolebus.bus").find("\"ok\":true") != std::string::npos);
    auto& d = app.drive();
    for (int i = 0; i < 3000 && d.state() != Drive::State::driving && d.state() != Drive::State::failed; ++i) app.frame(0.033f, 0), std::this_thread::sleep_for(std::chrono::milliseconds(5));
    CHECK(d.state() == Drive::State::driving);
    if (d.state() != Drive::State::driving) return;
    const auto run = [&](double s) {
        for (int i = 0; i < s * 30; ++i) app.frame(1.f / 30, 0);
        return d.report();
    };
    auto r = run(4);
    CHECK(r.engine && std::fabs(r.kmh) < 1);
    const auto went = [](const Drive::Report& a, const Drive::Report& b) { return std::hypot(a.x - b.x, a.y - b.y); };
    const auto turned = [](const Drive::Report& a, const Drive::Report& b) { return std::remainder(b.heading - a.heading, 360.f); };
    auto was = r;
    app.axes(0, 0.6f, 0), r = run(6);
    std::printf("  drove %.1f m, %.0f km/h, turned %.1f\n", went(was, r), r.kmh, turned(was, r));
    CHECK(went(was, r) > 8 && r.kmh > 8 && std::fabs(turned(was, r)) < 4 && r.lanes > 100 && r.cars > 0);
    app.axes(0, 0, 1), r = run(5);
    CHECK(std::fabs(r.kmh) < 1);
    for (const float s : {1.f, -1.f}) { // to the right the heading grows
        d.put(375, 300, 0), app.axes(0, 0, 1), run(1);
        was = d.report(), app.axes(s, 0.4f, 0), r = run(6);
        std::printf("  steering %+.0f: turned %.1f in %.1f m\n", s, turned(was, r), went(was, r));
        CHECK(turned(was, r) * s > 15);
    }
    for (const float x : {405.f, 432.f, 459.f, 486.f}) { // a house in front, 20 m on (some with a box, others with a mesh)
        d.put(x, 362, 0), app.axes(0, 0, 1), run(1);
        was = d.report(), app.axes(0, 0.7f, 0), r = run(9);
        std::printf("  against a house: y %.1f -> %.1f, %.1f km/h\n", was.y, r.y, r.kmh);
        CHECK(r.y > was.y + 5 && r.y < 380);
    }
    app.axes(0, 0, 1), run(1);
    app.cmd("drive", "pause|1"), was = run(0.2), r = run(1);
    CHECK(went(was, r) < 0.01f);
    app.cmd("drive", "pause|0"), app.cmd("drive", "road"), r = run(1);
    CHECK(app.cmd("drive", "stop").find("\"off\"") != std::string::npos && app.cmd("close", "").find("true") != std::string::npos);
    app.gl_stop();
}
#endif
int main(int argc, char** argv) {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    const fs::path work = argc > 1 ? argv[1] : "sample";
    const bool driving = argc > 3 && std::string(argv[3]) == "drive", only = argc > 3 && std::string(argv[3]) == "scripts", scripts = argc == 3 || only; // (parts that can run side by side)
    if (!driving && !only) test_vfs(work / "vfs");
    if (egl(480, 800)) {
#ifdef FEDITOR_SIM
        if (driving) test_drive(work / "drive", argv[2]);
#endif
        if (!driving && !only) test_etc2();
        if (!driving && !only && argc > 2) {
            test_editor(work / "editor", argv[2]);
            test_app(work / "app", argv[2]);
        }
        if (scripts) {
            test_scripts(work / "scripts", argv[2]);
        }
    } else std::puts("no OpenGL here: the drawing and the editor are not tested"), ++g_bad;
    std::printf("%d checks, %d failed\n", g_all, g_bad);
    std::fflush(stdout);
    _exit(g_bad != 0); // (the PC's font reader has a thread that waits for ever)
}
