// Checks of the native part on a PC: feditor_tests <empty work folder>
#include "vfs/vfs.hpp"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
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

int main(int argc, char** argv) {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    const fs::path work = argc > 1 ? argv[1] : "sample";
    test_vfs(work / "vfs");
    std::printf("%d checks, %d failed\n", g_all, g_bad);
    return g_bad != 0;
}
