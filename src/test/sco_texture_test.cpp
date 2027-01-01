// sco_texture_tools without the editor.
//   sco_texture_test                                     made-up objects, in the temporary folder
//   sco_texture_test real <OMSI> <out> <every> <from>    one of every so many .sco of the user's, each baked and looked at
//   sco_texture_test bake <OMSI> <out> <name> <.sco>...  those, to one texture
//   sco_texture_test edit <OMSI> <out> <.sco>            its first texture changed in several ways
// Only reads OMSI's folder.
#include "gfx/dx12/dx12_texture.hpp"
#include "omsi/path_utf8.hpp"
#include "omsi/sco_texture_tools.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <map>
#include <string>

#undef far // (windows.h)
#undef near

namespace fs = std::filesystem;
namespace st = omsi::sco_texture;
namespace o3d = omsi::o3d;

static int g_bad = 0;
static void check(bool ok, const char* what) {
    std::printf("%s %s\n", ok ? "ok  " : "MAL ", what);
    if (!ok) ++g_bad;
}

static std::string out_names(const omsi::sco_texture::BakeOut& r) {
    std::string t;
    for (const auto& m : r.made) t += m.second.filename().string() + " ";
    return t;
}
struct Diff {
    double mean = 0, share = 0; // of the picture: how far apart, and how much of it clearly is
};
static Diff differ(const st::Picture& a, const st::Picture& b) {
    Diff d;
    std::size_t n = 0, far = 0;
    for (std::size_t i = 0; i + 3 < a.rgba.size(); i += 4) {
        int most = 0;
        for (std::size_t c = 0; c < 3; ++c) {
            const int k = std::abs(a.rgba[i + c] - b.rgba[i + c]);
            most = (std::max)(most, k), d.mean += k / 3.0;
        }
        ++n, far += most > 48;
    }
    d.mean /= static_cast<double>(n), d.share = static_cast<double>(far) / static_cast<double>(n);
    return d;
}
static st::Picture side_by_side(const st::Picture& a, const st::Picture& b) {
    st::Picture o;
    o.w = a.w + b.w, o.h = (std::max)(a.h, b.h);
    o.rgba.assign(static_cast<std::size_t>(o.w) * static_cast<std::size_t>(o.h) * 4, 255);
    const auto put = [&](const st::Picture& p, int x) {
        for (int y = 0; y < p.h; ++y)
            std::memcpy(&o.rgba[(static_cast<std::size_t>(y) * static_cast<std::size_t>(o.w) + static_cast<std::size_t>(x)) * 4], &p.rgba[static_cast<std::size_t>(y) * static_cast<std::size_t>(p.w) * 4],
                        static_cast<std::size_t>(p.w) * 4);
    };
    put(a, 0), put(b, a.w);
    return o;
}
static Diff compare(const fs::path& was, const fs::path& now, const fs::path& omsi, st::Pictures& files, bool sharp, const fs::path& keep = {}) {
    const auto a = st::scene_of(st::read_object(was, omsi), files), b = st::scene_of(st::read_object(now, omsi), files);
    Diff worst;
    st::Picture sheet;
    for (const auto& [yaw, pitch] : {std::pair{35.f, 20.f}, std::pair{215.f, 35.f}}) {
        const auto p = st::look(a, yaw, pitch, 1.f, 256, 256, sharp ? 1 : 2, sharp), q = st::look(b, yaw, pitch, 1.f, 256, 256, sharp ? 1 : 2, sharp);
        const Diff d = differ(p, q);
        worst.mean = (std::max)(worst.mean, d.mean), worst.share = (std::max)(worst.share, d.share);
        if (!keep.empty()) sheet = sheet.ok() ? side_by_side(sheet, side_by_side(p, q)) : side_by_side(p, q);
    }
    if (!keep.empty()) st::write_tga(keep, sheet);
    return worst;
}

static st::Picture checks(int n, int cells, const int a[3], const int b[3]) {
    st::Picture p;
    p.w = p.h = n;
    p.rgba.resize(static_cast<std::size_t>(n) * static_cast<std::size_t>(n) * 4, 255);
    for (int y = 0; y < n; ++y)
        for (int x = 0; x < n; ++x) {
            const int* c = (x * cells / n + y * cells / n) % 2 ? a : b;
            for (int k = 0; k < 3; ++k) // (darker to the left: turned round, it shows)
                p.rgba[(static_cast<std::size_t>(y) * static_cast<std::size_t>(n) + static_cast<std::size_t>(x)) * 4 + static_cast<std::size_t>(k)] = static_cast<std::uint8_t>(c[k] * (n + x) / (2 * n));
        }
    return p;
}
struct Made {
    std::vector<o3d::Vertex> v;
    std::vector<o3d::TriangleU16> t;
    void wall(float x0, float y0, float x1, float y1, float h, float u0, float u1, float v0, float v1, int mat) {
        const float nx = y1 - y0, ny = -(x1 - x0), l = std::hypot(nx, ny);
        const auto i = static_cast<std::uint16_t>(v.size());
        v.push_back({{x0, y0, 0}, {nx / l, ny / l, 0}, {u0, v1}});
        v.push_back({{x1, y1, 0}, {nx / l, ny / l, 0}, {u1, v1}});
        v.push_back({{x1, y1, h}, {nx / l, ny / l, 0}, {u1, v0}});
        v.push_back({{x0, y0, h}, {nx / l, ny / l, 0}, {u0, v0}});
        const auto k = [&](int q) { return static_cast<std::uint16_t>(i + q); };
        t.push_back({k(0), k(1), k(2), static_cast<std::uint16_t>(mat)});
        t.push_back({k(0), k(2), k(3), static_cast<std::uint16_t>(mat)});
    }
    void save(const fs::path& f, const std::vector<std::string>& tex) const {
        std::ofstream o(f, std::ios::binary);
        const auto put = [&](const void* p, std::size_t n) { o.write(static_cast<const char*>(p), static_cast<std::streamsize>(n)); };
        const std::uint16_t magic = o3d::kMagic, nm = static_cast<std::uint16_t>(tex.size());
        const std::uint32_t key = o3d::kNoEncryption, nv = static_cast<std::uint32_t>(v.size()), nt = static_cast<std::uint32_t>(t.size());
        put(&magic, 2), o.put(4), o.put(0), put(&key, 4);
        o.put(static_cast<char>(o3d::kChunkVertices)), put(&nv, 4), put(v.data(), v.size() * 32);
        o.put(static_cast<char>(o3d::kChunkTriangles)), put(&nt, 4), put(t.data(), t.size() * 8);
        o.put(static_cast<char>(o3d::kChunkMaterials)), put(&nm, 2);
        for (const auto& s : tex) {
            o3d::MaterialFixed m{};
            m.diffuse[0] = m.diffuse[1] = m.diffuse[2] = m.diffuse[3] = 1.f, m.power = 10.f;
            put(&m, sizeof(m));
            o.put(static_cast<char>(s.size())), put(s.data(), s.size());
        }
    }
};
static std::string text_of(const fs::path& f) {
    std::ifstream i(f, std::ios::binary);
    return {std::istreambuf_iterator<char>(i), std::istreambuf_iterator<char>()};
}
static bool has(const std::string& s, const char* what) { return s.find(what) != std::string::npos; }

static int made_up() {
    const fs::path root = fs::temp_directory_path() / "sco_texture_test", dir = root / "Sceneryobjects" / "Prueba", out = root / "Sceneryobjects" / "Copias";
    std::error_code ec;
    fs::remove_all(root, ec);
    for (const char* d : {"model", "texture", "texture/night", "texture/WinterSnow", "script", "sound"}) fs::create_directories(dir / d);
    const int red[3] = {200, 60, 40}, white[3] = {230, 230, 220}, green[3] = {40, 160, 60}, blue[3] = {40, 70, 200}, black[3] = {20, 20, 20}, snow[3] = {250, 250, 255};
    st::write_dds(dir / "texture/ladrillo.dds", checks(256, 8, red, white), false);
    st::write_dds(dir / "texture/puerta.dds", checks(128, 4, green, black), false);
    st::write_dds(dir / "texture/cartel.dds", checks(64, 2, blue, white), false);
    st::write_dds(dir / "texture/piso.dds", checks(64, 2, black, white), false);
    st::Picture glass = checks(64, 4, blue, blue);
    for (std::size_t i = 3; i < glass.rgba.size(); i += 4) glass.rgba[i] = 120;
    st::write_dds(dir / "texture/vidrio.dds", glass, true);
    st::write_dds(dir / "texture/night/puerta.dds", checks(128, 4, white, black), false);
    st::write_dds(dir / "texture/WinterSnow/ladrillo.dds", checks(256, 8, snow, white), false);
    std::ofstream(dir / "texture/piso.dds.cfg") << "[terrainmapping]\n";
    std::ofstream(dir / "script/luz.osc") << "{macro:x}\n{end}\n";
    std::ofstream(dir / "sound/sonido.cfg") << "[sound]\ntimbre.wav\n1\n";
    std::ofstream(dir / "sound/timbre.wav") << "RIFF";

    // walls: bricks over and over, a door that starts at -3, glass, a script's sign; and a floor with its own .cfg
    Made casa_m, kiosco_m;
    casa_m.wall(0, 0, 10, 0, 6, 0.3f, 7.8f, 0.f, 4.5f, 0);
    casa_m.wall(10, 0, 10, 8, 6, 100.f, 106.f, 0.f, 4.5f, 0);
    casa_m.wall(10, 8, 0, 8, 6, 0.f, 1.f, 0.f, 1.f, 1);
    casa_m.wall(0, 8, 0, 0, 6, -3.f, -2.f, 0.f, 1.f, 1);
    casa_m.wall(2, -0.1f, 4, -0.1f, 2, 0.f, 1.f, 0.f, 1.f, 2);
    casa_m.wall(6, -0.1f, 8, -0.1f, 2, 0.f, 1.f, 0.f, 1.f, 3);
    casa_m.wall(0, -3, 10, -3, 0.3f, 0.f, 1.f, 0.f, 1.f, 4);
    casa_m.save(dir / "model/casa.o3d", {"ladrillo.bmp", "puerta.bmp", "vidrio.tga", "cartel.bmp", "piso.bmp"});
    kiosco_m.wall(0, 0, 4, 0, 3, 0.f, 0.5f, 0.f, 0.5f, 0);
    kiosco_m.wall(4, 0, 0, 0, 3, 0.f, 200.f, 0.f, 200.f, 1); // (too many repeats)
    kiosco_m.save(dir / "model/kiosco.o3d", {"puerta.bmp", "ladrillo.bmp"});
    std::ofstream(dir / "casa.sco") << "[friendlyname]\nCasa\n\n[groups]\n1\nPrueba\n\n[script]\n1\nscript\\luz.osc\n\n[sound]\nsound\\sonido.cfg\n\n[mesh]\ncasa.o3d\n\n"
                                       "[matl]\nladrillo.bmp\n0\n\n[matl]\nvidrio.tga\n0\n\n[matl_alpha]\n2\n\n[matl_change]\ncartel.bmp\n0\nluz\n\n[matl_item]\n\n[matl_nightmap]\npuerta.bmp\n\n[fixed]\n";
    std::ofstream(dir / "kiosco.sco") << "[friendlyname]\nKiosco\n\n[mesh]\nkiosco.o3d\n";
    std::ofstream(dir / "arbol.sco") << "[friendlyname]\nArbol\n\n[tree]\nx.tga\n10\n12\n0.8\n0.9\n";

    st::Pictures files;
    st::BakeIn in;
    in.objects = {dir / "casa.sco", dir / "kiosco.sco", dir / "arbol.sco"};
    in.omsi_root = root, in.folder = out, in.name = "Dos juntos";
    const std::string before = text_of(dir / "model/casa.o3d") + text_of(dir / "casa.sco");
    const auto r = st::bake(in, files);
    std::printf("     %s %d x %d, escala %.2f, lleno %.0f %%, %d texturas, materiales %d -> %d, caras %zu -> %zu\n", r.error.c_str(), r.w, r.h, r.scale, r.full * 100, r.textures,
                r.materials_before, r.materials_after, r.triangles_before, r.triangles_after);
    check(r.error.empty() && r.made.size() == 2, "dos objetos horneados");
    check(r.refused.size() == 1, "el arbol queda afuera");
    const auto left = [&](const char* tex, st::Why w) { return std::any_of(r.left.begin(), r.left.end(), [&](const auto& l) { return l.texture == tex && l.why == w; }); };
    check(left("cartel.bmp", st::Why::script), "el cartel del script queda afuera");
    check(left("piso.bmp", st::Why::ground), "el piso con .cfg queda afuera");
    check(left("ladrillo.bmp", st::Why::repeats), "lo que se repite 200 veces queda afuera");
    check(r.left.size() == 3, "nada mas queda afuera");
    check(before == text_of(dir / "model/casa.o3d") + text_of(dir / "casa.sco"), "los originales no cambian");
    if (r.made.size() == 2) {
        const fs::path to = r.made[0].second.parent_path();
        const std::string sco = text_of(r.made[0].second);
        check(has(sco, "[matl]\r\ndos_juntos.dds\r\n1\r\n") && has(sco, "[matl_alpha]\r\n2"), "el vidrio sigue siendo vidrio, segundo material de la hoja");
        check(!has(sco, "ladrillo") && has(sco, "[matl_change]\r\ncartel.bmp\r\n0\r\nluz"), "el .sco nombra la hoja y deja el cartel");
        for (const char* f : {"texture/dos_juntos.dds", "texture/night/dos_juntos.dds", "texture/WinterSnow/dos_juntos.dds", "texture/cartel.dds", "texture/piso.dds", "texture/piso.dds.cfg",
                              "script/luz.osc", "sound/sonido.cfg", "sound/timbre.wav"})
            check(fs::exists(to / f), f);
        check(!fs::exists(to / "texture/vidrio.dds"), "lo horneado no se copia suelto");
        for (std::size_t i = 0; i < r.made.size(); ++i) {
            const Diff d = compare(r.made[i].first, r.made[i].second, root, files, true, root / ("casa_" + std::to_string(i) + ".tga")), e = compare(r.made[i].first, r.made[i].second, root, files, false);
            std::printf("     diferencia: %.2f de 255, %.2f %% de los puntos; de lejos %.2f, %.2f %%\n", d.mean, d.share * 100, e.mean, e.share * 100);
            check(d.mean < 1.5 && d.share < 0.01, "se ve igual");
        }
        const auto again = st::bake(in, files);
        check(again.error.empty() && again.made.size() == 2 && again.made[0].second.parent_path().filename() == "Dos_juntos_2", "otra vez: otra carpeta");
        check(out_names(again) == "casa_Dos_juntos_2.sco kiosco_Dos_juntos_2.sco ", "cada copia con su nombre");
        auto more = in;
        more.objects = {again.made[0].second, again.made[1].second};
        more.name = "otro";
        check(out_names(st::bake(more, files)) == "casa_otro.sco kiosco_otro.sco ", "hornear lo horneado no alarga el nombre");
    }

    const auto casa = st::read_object(dir / "casa.sco", root);
    st::Edit e;
    e.hue = 120.f, e.place.size = 2.f;
    e.layers.push_back({});
    e.layers.back().text = "\xC2\xA1\xC3\x91" "and\xC3\xBA!";
    const auto s = st::save_edited(casa, {{dir / "texture/ladrillo.dds", e}}, out, "Casa verde", root, files);
    check(s.error.empty() && s.sco == out / "Casa_verde" / "Casa_verde.sco", "copia con la textura cambiada");
    check(st::save_edited(casa, {{dir / "texture/ladrillo.dds", e}}, out, "casa", root, files).sco == out / "casa" / "casa_tex.sco", "nunca se llama como el original");
    if (s.error.empty()) {
        const auto c = st::read_object(s.sco, root);
        check(c.meshes.size() == 1 && c.meshes[0].t.size() == casa.meshes[0].t.size(), "las mismas caras");
        const auto uv = [](const st::Object& o) { return std::fabs(o.meshes[0].v[1].uv[0] - o.meshes[0].v[0].uv[0]); };
        check(std::fabs(uv(casa) / uv(c) - 2.f) < 1e-3f, "el doble de grande");
        check(fs::exists(out / "Casa_verde/texture/WinterSnow/ladrillo.dds"), "tambien con nieve");
        check(!st::save_edited(casa, {}, out, "Nada", root, files).error.empty() && !fs::exists(out / "Nada"), "sin cambios no hay copia");
        const std::vector<st::Dress> dress{{dir / "texture/ladrillo.dds", std::make_shared<st::Picture>(st::apply(*files.get(dir / "texture/ladrillo.dds"), e, files)), e.place}};
        const Diff d = differ(st::look(st::scene_of(casa, files, dress), 35, 20, 1, 256, 256, 1, true), st::look(st::scene_of(c, files), 35, 20, 1, 256, 256, 1, true));
        std::printf("     lo que se muestra y lo que se guarda: %.2f de 255, %.2f %%\n", d.mean, d.share * 100);
        check(d.mean < 2.0 && d.share < 0.02, "la vista previa es lo que sale");
    }
    if (g_bad) std::printf("%d mal\n", g_bad);
    else std::printf("todo bien\n");
    return g_bad ? 1 : 0;
}

static int real(const fs::path& omsi, const fs::path& out, int every, int from) {
    std::vector<fs::path> all;
    std::error_code ec;
    for (const auto& folder : fs::directory_iterator(omsi / "Sceneryobjects", ec)) {
        if (!folder.is_directory(ec)) continue;
        for (const auto& f : fs::directory_iterator(folder.path(), ec))
            if (f.path().extension() == ".sco") all.push_back(f.path());
    }
    std::sort(all.begin(), all.end());
    st::Pictures files(128u << 20);
    std::map<std::string, int> whys;
    int made = 0, refused = 0, failed = 0, off = 0, whole = 0, mats = 0, mats2 = 0;
    std::size_t tris = 0, tris2 = 0;
    const auto t0 = std::chrono::steady_clock::now();
    for (std::size_t i = static_cast<std::size_t>(from); i < all.size(); i += static_cast<std::size_t>(every)) {
        if (std::chrono::steady_clock::now() - t0 > std::chrono::seconds(70)) {
            std::printf("(hasta el %zu de %zu)\n", i, all.size());
            break;
        }
        st::BakeIn in;
        in.objects = {all[i]}, in.omsi_root = omsi, in.folder = out, in.name = "p" + std::to_string(i);
        const auto r = st::bake(in, files);
        for (const auto& l : r.left) ++whys[st::why_text(l.why)];
        if (!r.refused.empty()) {
            ++refused, ++whys["OBJETO: " + r.refused[0].second];
            continue;
        }
        const auto name = omsi::path_utf8(all[i].lexically_relative(omsi));
        if (!r.error.empty()) {
            ++failed, std::printf("%zu %s: %s\n", i, name.c_str(), r.error.c_str());
            continue;
        }
        ++made, whole += r.left.empty(), mats += r.materials_before, mats2 += r.materials_after, tris += r.triangles_before, tris2 += r.triangles_after;
        const Diff d = compare(r.made[0].first, r.made[0].second, omsi, files, true), e = compare(r.made[0].first, r.made[0].second, omsi, files, false);
        if (d.mean > 2.5 || d.share > 0.02 || e.mean > 2.5) {
            ++off;
            std::printf("%zu %s: %.2f, %.2f %%; de lejos %.2f (escala %.2f, %d x %d, caras %zu -> %zu)\n", i, name.c_str(), d.mean, d.share * 100, e.mean, r.scale, r.w, r.h, r.triangles_before, r.triangles_after);
            (void)compare(r.made[0].first, r.made[0].second, omsi, files, false, out / ("mira_" + std::to_string(i) + ".tga"));
        }
        fs::remove_all(r.made[0].second.parent_path(), ec); // (ours: made a moment ago)
    }
    std::printf("%d horneados (%d enteros), %d afuera, %d con error, %d que no se ven igual; materiales %d -> %d, caras %zu -> %zu\n", made, whole, refused, failed, off, mats, mats2, tris, tris2);
    for (const auto& [w, n] : whys) std::printf("  %5d  %s\n", n, w.c_str());
    return failed || off ? 1 : 0;
}

// Where a placed object's pictures are looked for: by its .o3d as ever, and only what is not there by its .sco.
static void lookups() {
    using omsi::gfx::dx12::resolve_object_texture;
    using omsi::gfx::dx12::resolve_texture_path;
    std::error_code ec;
    const fs::path root = fs::temp_directory_path(ec) / "sco_texture_lookups", so = root / "Sceneryobjects";
    fs::remove_all(root, ec);
    const auto put = [&](const fs::path& p) {
        fs::create_directories(p.parent_path(), ec);
        std::ofstream(p, std::ios::binary) << "x";
        return p.lexically_normal();
    };
    const auto is = [&](const std::optional<fs::path>& a, const fs::path& b) { return a && fs::equivalent(*a, b, ec); };
    fs::create_directories(root / "maps", ec), put(root / "texture" / "del_juego.bmp");
    // all in one folder, no texture folder
    const auto a = put(so / "junto" / "a.sco"), ao = put(so / "junto" / "a.o3d"), at = put(so / "junto" / "Pared.bmp");
    check(!resolve_texture_path(ao, "Pared.bmp") && is(resolve_object_texture(ao, a, "Pared.bmp"), at), "buscar: .sco, .o3d e imagen en una misma carpeta");
    // the usual layout: the same answer as without the .sco
    const auto b = put(so / "comun" / "b.sco"), bo = put(so / "comun" / "model" / "b.o3d"), bt = put(so / "comun" / "texture" / "t.bmp");
    check(is(resolve_texture_path(bo, "t.bmp"), bt) && is(resolve_object_texture(bo, b, "t.bmp"), bt), "buscar: model y texture, como siempre");
    // the .o3d in another object's folder: what is there comes first
    const auto c = put(so / "otro" / "c.sco"), own = put(so / "otro" / "texture" / "t.bmp"), only = put(so / "otro" / "texture" / "solo.bmp");
    check(is(resolve_object_texture(bo, c, "t.bmp"), bt) && !is(resolve_object_texture(bo, c, "t.bmp"), own), "buscar: la del .o3d gana siempre");
    check(!resolve_texture_path(bo, "solo.bmp") && is(resolve_object_texture(bo, c, "solo.bmp"), only), "buscar: el .o3d en la carpeta de otro objeto");
    put(so / "otro" / "texture" / "del_juego.bmp");
    check(is(resolve_object_texture(bo, c, "del_juego.bmp"), root / "texture" / "del_juego.bmp"), "buscar: la general del juego, antes que la del .sco");
    const auto deep = put(so / "junto" / "fotos" / "f.bmp");
    check(is(resolve_object_texture(ao, a, "fotos\\f.bmp"), deep), "buscar: en una subcarpeta junto al .sco");
    check(!resolve_object_texture(ao, a, "no_esta.bmp") && !resolve_object_texture(ao, a, "") && !resolve_object_texture(ao, {}, "Pared.bmp"), "buscar: lo que no esta, no esta");
    fs::remove_all(root, ec);
}

int main(int argc, char** argv) {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    if (argc < 2) return lookups(), made_up();
    const std::string what = argv[1];
    if (what == "real" && argc >= 6) return real(argv[2], argv[3], std::atoi(argv[4]), std::atoi(argv[5]));
    st::Pictures files;
    if (what == "bake" && argc >= 6) {
        st::BakeIn in;
        in.omsi_root = argv[2], in.folder = argv[3], in.name = argv[4];
        for (int i = 5; i < argc; ++i) in.objects.push_back(argv[i]);
        const auto t0 = std::chrono::steady_clock::now();
        const auto r = st::bake(in, files);
        const double s = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
        std::printf("%s%d x %d en %.1f s, escala %.2f, lleno %.0f %%, %d texturas, materiales %d -> %d, caras %zu -> %zu, noche %d, estaciones %d, alfa %d\n", r.error.c_str(), r.w, r.h, s, r.scale,
                    r.full * 100, r.textures, r.materials_before, r.materials_after, r.triangles_before, r.triangles_after, r.night, r.seasons, r.alpha);
        for (const auto& l : r.left) std::printf("  afuera: %s, %s: %s\n", l.object.c_str(), l.texture.c_str(), st::why_text(l.why));
        for (const auto& [o, w] : r.refused) std::printf("  no entra: %s: %s\n", o.c_str(), w.c_str());
        int k = 0;
        for (const auto& [a, b] : r.made) {
            const Diff d = compare(a, b, in.omsi_root, files, false, fs::path(argv[3]) / (std::string(argv[4]) + "_" + std::to_string(k++) + ".tga"));
            std::printf("  %s: %.2f, %.2f %%\n", omsi::path_utf8(b.filename()).c_str(), d.mean, d.share * 100);
        }
        if (const auto sheet = files.get(r.texture)) st::write_tga(fs::path(argv[3]) / (std::string(argv[4]) + "_hoja.tga"), *sheet);
        return r.error.empty() ? 0 : 1;
    }
    if (what == "edit" && argc >= 5) {
        const auto o = st::read_object(argv[4], argv[2]);
        const auto all = o.textures();
        std::printf("%s%zu texturas\n", o.why.c_str(), all.size());
        if (all.empty()) return 1;
        std::size_t best = 0, faces = 0; // the one on most faces
        for (std::size_t i = 0; i < all.size(); ++i) {
            std::size_t n = 0;
            for (const auto& m : o.meshes)
                for (const auto& t : m.t) n += m.slots[t.material].texture == all[i];
            if (n > faces) faces = n, best = i;
        }
        const fs::path tex = all[best];
        std::printf("%s, %zu caras\n", omsi::path_utf8(tex.filename()).c_str(), faces);
        st::Edit tone, dirt, sign, turned;
        tone.tint_amount = 0.8f, tone.tint[0] = 0.2f, tone.tint[1] = 0.45f, tone.tint[2] = 0.75f;
        dirt.dirt = 1.f, dirt.grain = 0.4f, dirt.sharpen = 0.5f;
        sign.layers.resize(1), sign.layers[0].text = "Panader\xC3\xAD" "a", sign.layers[0].size = 0.6f, sign.layers[0].turn = -8.f, sign.layers[0].colour[1] = 0.8f, sign.layers[0].colour[2] = 0.f;
        turned.place.size = 2.f, turned.place.turn = 45.f;
        st::Picture sheet = st::look(st::scene_of(o, files), 35, 20, 1, 360, 360);
        for (const st::Edit& e : {tone, dirt, sign, turned}) {
            const std::vector<st::Dress> d{{tex, std::make_shared<st::Picture>(st::apply(*files.get(tex), e, files)), e.place}};
            sheet = side_by_side(sheet, st::look(st::scene_of(o, files, d), 35, 20, 1, 360, 360));
        }
        st::write_tga(fs::path(argv[3]) / "edicion.tga", sheet);
        tone.dirt = 0.6f, tone.layers = sign.layers;
        const auto s = st::save_edited(o, {{tex, tone}}, argv[3], "edicion", argv[2], files);
        std::printf("%s %s, %d archivos, %.1f MB\n", s.error.c_str(), omsi::path_utf8(s.sco).c_str(), s.files, static_cast<double>(s.bytes) / 1048576.0);
        return s.error.empty() ? 0 : 1;
    }
    return 2;
}
