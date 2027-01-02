// What a texture shows, by its name and its picture (surface_kind.cpp), and the depth read out of it with that known
// (relief_finder.hpp). Made-up textures and names, no Windows:
//   src/test/linux_tests.sh surface        surface_kind_test [folder for .ppm pictures]

#include "gfx/relief_finder.hpp"
#include "omsi/surface_kind.hpp"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <functional>
#include <string>
#include <vector>

using namespace omsi::surface;
namespace {

int bad = 0;
void check(bool ok, const std::string& what) {
    if (!ok) ++bad, std::printf("WRONG  %s\n", what.c_str());
}

constexpr int N = 512;
struct Picture {
    std::vector<std::uint8_t> px = std::vector<std::uint8_t>(static_cast<std::size_t>(N * N * 4), 255);
};
std::uint32_t dice = 88172645u;
float rnd() {
    dice ^= dice << 13, dice ^= dice >> 17, dice ^= dice << 5;
    return static_cast<float>(dice & 0xFFFFu) / 65535.f;
}
float hash(int a, int b) {
    std::uint32_t h = static_cast<std::uint32_t>(a) * 374761393u + static_cast<std::uint32_t>(b) * 668265263u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return static_cast<float>((h ^ (h >> 16)) & 0xFFFFu) / 65535.f;
}
struct C { float r, g, b, a = 1.f; };
Picture paint(const std::function<C(int, int)>& f) {
    Picture p;
    for (int y = 0; y < N; ++y)
        for (int x = 0; x < N; ++x) {
            const C c = f(x, y);
            const float v[4] = {c.r, c.g, c.b, c.a};
            for (int q = 0; q < 4; ++q) p.px[static_cast<std::size_t>((y * N + x) * 4 + q)] = static_cast<std::uint8_t>(std::min(1.f, std::max(0.f, v[q])) * 255.f);
        }
    return p;
}
C grey(float v) { return {v, v, v * 0.98f}; }

Picture brick(float mortar) {
    return paint([=](int x, int y) {
        const int row = y / 16, xx = x + (row & 1) * 16;
        if (y % 16 < 2 || xx % 32 < 2) return grey(mortar + 0.05f * rnd());
        const float t = 0.85f + 0.25f * hash(row, (xx / 32) % 16) + 0.06f * rnd();
        return C{0.62f * t, 0.34f * t, 0.26f * t};
    });
}
Picture cobbles() {
    return paint([](int x, int y) {
        float a = 1e9f, b = 1e9f;
        int id = 0;
        for (int j = -1; j <= 1; ++j)
            for (int i = -1; i <= 1; ++i) {
                const int cx = x / 32 + i, cy = y / 32 + j, wx = (cx + 16) % 16, wy = (cy + 16) % 16;
                const float px = (static_cast<float>(cx) + 0.2f + 0.6f * hash(wx, wy)) * 32.f, py = (static_cast<float>(cy) + 0.2f + 0.6f * hash(wy + 99, wx)) * 32.f;
                const float d = std::hypot(static_cast<float>(x) - px, static_cast<float>(y) - py);
                if (d < a) b = a, a = d, id = wx * 31 + wy;
                else if (d < b) b = d;
            }
        const float gap = std::min(1.f, (b - a) / 6.f);
        return grey((0.38f + 0.18f * hash(id, 5)) * (0.25f + 0.75f * gap) + 0.05f * rnd());
    });
}
Picture noise(float mean, float amount, C tint) {
    return paint([=](int, int) { const float v = mean + amount * (rnd() - 0.5f); return C{v * tint.r, v * tint.g, v * tint.b}; });
}
Picture gravel() { // stones of some six texels, each with a light and a dark side
    return paint([](int x, int y) { return grey(0.25f + 0.45f * hash(x / 6, y / 6) + 0.10f * rnd()); });
}
Picture slabs() {
    return paint([](int x, int y) { return grey(x % 64 < 2 || y % 64 < 2 ? 0.25f : 0.60f + 0.05f * hash(x / 64, y / 64) + 0.04f * rnd()); });
}
Picture roof() {
    return paint([](int x, int y) {
        const int in = y % 32;
        const float t = in > 28 ? 0.35f : 0.75f + 0.25f * static_cast<float>(in) / 28.f - (x % 24 < 2 ? 0.15f : 0.f) + 0.04f * rnd();
        return C{0.62f * t, 0.30f * t, 0.22f * t};
    });
}
Picture sign() { // a blue board with white bars for letters
    return paint([](int x, int y) {
        const bool letter = y % 128 > 40 && y % 128 < 90 && x > 40 && x < 470 && ((x / 12) % 3 != 2) && ((x / 12) % 5 != 1 || y % 128 < 60);
        return letter ? C{1, 1, 1} : C{0.05f, 0.20f, 0.55f};
    });
}
Picture tree() {
    return paint([](int x, int y) { return hash(x / 20, y / 20) > 0.5f ? C{0.2f + 0.1f * rnd(), 0.42f + 0.1f * rnd(), 0.12f, 1.f} : C{0, 0, 0, 0}; });
}

void save(const char* dir, const std::string& name, const Picture& p, const omsi::gfx::ReliefMap& m) {
    if (!dir) return;
    std::ofstream f(std::string(dir) + "/" + name + ".ppm", std::ios::binary);
    f << "P6 " << N * 2 << " " << N << " 255\n";
    for (int y = 0; y < N; ++y) {
        for (int x = 0; x < N; ++x) f.write(reinterpret_cast<const char*>(&p.px[static_cast<std::size_t>((y * N + x) * 4)]), 3);
        for (int x = 0; x < N; ++x) {
            int v = 255;
            if (m.width > 0) v = m.rgba[static_cast<std::size_t>((y * m.height / N * m.width + x * m.width / N) * 4 + 2)];
            const char c = static_cast<char>(std::max(0, 255 - (255 - v) * 4)); // (64 mm from white to black)
            f.put(c), f.put(c), f.put(c);
        }
    }
}

} // namespace

int main(int argc, char** argv) {
    const char* const dir = argc > 1 ? argv[1] : nullptr;
    // names, as maps in several languages have them
    const struct { const char* path; Kind kind; bool relief; } names[] = {
        {"Splines/Marcel/texture/Kopfsteinpflaster_alt.jpg", Kind::Cobbles, true},
        {"Splines\\ADDON\\Texture\\str_asphalt01.bmp", Kind::Asphalt, true},
        {"Splines/x/texture/Gehwegplatten.dds", Kind::Slabs, true},
        {"Splines/x/texture/GehwegPlatten2.dds", Kind::Slabs, true},
        {"Splines/x/texture/Bordstein_hell.dds", Kind::Kerb, true},
        {"Splines/PL/texture/krawężnik_02.png", Kind::Kerb, true},
        {"Splines/PL/texture/kostka_brukowa.png", Kind::Cobbles, true},
        {"Splines/CZ/texture/dlažba.png", Kind::Cobbles, true},
        {"Splines/CZ/texture/obrubník.png", Kind::Kerb, true},
        {"Splines/AR/texture/adoquín_viejo.jpg", Kind::Cobbles, true},
        {"Splines/AR/texture/vereda_baldosa.jpg", Kind::Slabs, true},
        {"Splines/AR/texture/ripio.jpg", Kind::Gravel, true},
        {"Splines/x/texture/Gleisschotter.jpg", Kind::Gravel, true},
        {"Splines/x/texture/gras_03.bmp", Kind::Grass, true},
        {"Splines/PL/texture/trawnik.bmp", Kind::Grass, true},
        {"Splines/x/texture/Fahrbahnmarkierung.tga", Kind::Marking, false},
        {"Splines/x/texture/straße_markierung.tga", Kind::Marking, false},
        {"Sceneryobjects/Haus/texture/dachziegel_rot.jpg", Kind::RoofTiles, true},
        {"Sceneryobjects/Haus/texture/Dach.jpg", Kind::RoofTiles, true},
        {"Sceneryobjects/Haus/texture/czerwona_cegła.jpg", Kind::Brick, true},
        {"Sceneryobjects/Haus/texture/cihlová.jpg", Kind::Brick, true},
        {"Sceneryobjects/Haus/texture/RedBrickWall.jpg", Kind::Brick, true},
        {"Sceneryobjects/Haus/texture/Sandstein.jpg", Kind::Stone, true},
        {"Sceneryobjects/Haus/texture/Gullydeckel.jpg", Kind::Grate, true},
        {"Sceneryobjects/Schilder/texture/VKZ_205.tga", Kind::Sign, false},
        {"Sceneryobjects/Verkehrszeichen/texture/283.tga", Kind::Sign, false},
        {"Sceneryobjects/Trees_MC/texture/birke.tga", Kind::Foliage, false},
        {"Sceneryobjects/x/texture/Fensterscheibe.tga", Kind::Glass, false},
        {"Vehicles/MAN_SD200/texture/blech.bmp", Kind::Vehicle, false},
        {"Humans/Mann01/texture/stein.bmp", Kind::People, false},
        {"Sceneryobjects/x/texture/tex_0017.jpg", Kind::Unknown, true},
        {"Sceneryobjects/x/texture/Einstein_Logo.jpg", Kind::Sign, false},
    };
    for (const auto& n : names) {
        const Verdict v = classify(n.path);
        check(v.kind == n.kind && v.relief == n.relief, std::string(n.path) + ": " + name_of(v.kind) + ", not " + name_of(n.kind));
    }

    // pictures, without a name that helps, and with one
    const Picture pics[] = {brick(0.22f), cobbles(), noise(0.35f, 0.16f, {1, 1, 1}), gravel(), slabs(), roof(), sign(), tree(), noise(0.4f, 0.3f, {0.75f, 1.f, 0.45f}), brick(0.66f)};
    const char* const what[] = {"brick", "cobbles", "asphalt", "gravel", "slabs", "roof", "sign", "tree", "grass", "pale"};
    Look looks[10];
    for (int i = 0; i < 10; ++i) {
        const Look& l = looks[i] = look_at(pics[i].px.data(), N, N);
        const Verdict v = classify("Sceneryobjects/x/texture/tex_0017.jpg", &l);
        std::printf("%-8s -> %-9s %.2f   light %.2f contrast %.2f grain %.2f red %+.2f green %+.2f flat %.2f ink %.3f holes %.2f rows %.2f cols %.2f net %.2f\n", what[i], name_of(v.kind), static_cast<double>(v.sure),
                    static_cast<double>(l.light), static_cast<double>(l.contrast), static_cast<double>(l.grain), static_cast<double>(l.red), static_cast<double>(l.green), static_cast<double>(l.flat), static_cast<double>(l.ink),
                    static_cast<double>(l.holes), static_cast<double>(l.rows), static_cast<double>(l.cols), static_cast<double>(l.net));
    }
    const auto seen = [&](int i, Use u = {}) { return classify("Sceneryobjects/x/texture/tex_0017.jpg", &looks[i], u); };
    check(seen(0).kind == Kind::Brick, "brick by its look");
    check(seen(9).kind == Kind::Brick, "brick with light mortar by its look");
    check(seen(1).kind == Kind::Cobbles, "cobbles by their look");
    check(seen(4).kind == Kind::Slabs, "slabs by their look");
    check(!seen(6).relief, "a sign by its look");
    check(!seen(7, {.cutout = true}).relief, "a tree by its look");
    check(seen(8).kind == Kind::Grass, "grass by its look");
    check(seen(2).kind == Kind::Asphalt || seen(2).kind == Kind::Unknown, "asphalt by its look");
    // a street that is cobbled although its file only says "street"; a cobbled name on a board with letters
    check(classify("Splines/x/texture/strasse_01.jpg", &looks[1]).kind == Kind::Cobbles, "a cobbled street");
    check(classify("Splines/x/texture/strasse_01.jpg", &looks[2]).kind == Kind::Asphalt, "a plain street");
    check(classify("Splines/x/texture/asphalt.jpg", &looks[4]).kind == Kind::Asphalt, "a sure name stands");

    // depth with that known: as deep as the kind, none for a sign
    const auto relief = [&](int i, const char* name, bool told = true) {
        const Verdict v = classify(name, &looks[i]);
        omsi::gfx::ReliefHint h;
        if (told) h = {true, v.kind == Kind::Cobbles, v.joints, v.joint, v.uneven, v.grain, v.step};
        omsi::gfx::ReliefMap m;
        if (v.relief) m = omsi::gfx::find_relief(pics[i].px.data(), N, N, nullptr, 0, 0, {}, 0, h);
        save(dir, std::string(what[i]) + (told ? "" : "_before"), pics[i], m);
        return m;
    };
    const auto deep = [](const omsi::gfx::ReliefMap& m, std::size_t per_mille) { // mm
        if (m.width == 0) return 0.f;
        std::vector<std::uint8_t> v;
        for (std::size_t i = 2; i < m.rgba.size(); i += 4) v.push_back(m.rgba[i]);
        std::sort(v.begin(), v.end());
        return static_cast<float>(255 - v[v.size() * (1000 - per_mille) / 1000]) / 2.f;
    };
    const struct { int i; const char* name; float least, most; } depths[] = {
        {0, "ziegelwand.jpg", 6.f, 15.f}, {9, "ladrillo.jpg", 6.f, 15.f}, {1, "kopfsteinpflaster.jpg", 14.f, 36.f}, {2, "asphalt.jpg", 0.f, 1.f}, {3, "schotter.jpg", 12.f, 24.f},
        {4, "gehwegplatten.jpg", 4.f, 12.f}, {5, "dachziegel.jpg", 30.f, 55.f}, {6, "schild.jpg", 0.f, 0.f}, {8, "wiese.jpg", 0.f, 1.f}};
    for (const auto& d : depths) {
        const float now = deep(relief(d.i, d.name), 990), was = deep(relief(d.i, d.name, false), 990);
        std::printf("%-22s %5.1f mm deep (%.1f before)\n", d.name, static_cast<double>(now), static_cast<double>(was));
        check(now >= d.least && now <= d.most, std::string(d.name) + " is " + std::to_string(now) + " mm deep");
    }

    // what a tyre hears
    const auto tyre = [](const char* n) { return tyre_surface(classify(n)); };
    check(tyre("asphalt.jpg") == 0 && tyre("beton.jpg") == 1 && tyre("adoquin.jpg") == 2 && tyre("tierra.jpg") == 3 && tyre("cesped.jpg") == 4 && tyre("ripio.jpg") == 5 && tyre("schnee.jpg") == 6 &&
              tyre("riffelblech.jpg") == 8 && tyre("holz.jpg") == 9 && tyre("gehwegplatten.jpg") == 10 && tyre("gully.jpg") == 11 && tyre("tex17.jpg") == -1, "what a tyre hears");
    // nothing odd breaks it
    for (const char* n : {"", "/", "\\", ".", "a/", "\xC3", "\xE2\x82", "....jpg"}) (void)classify(n, &looks[0]);
    (void)look_at(nullptr, 64, 64);
    std::printf(bad == 0 ? "surface kinds: all right\n" : "surface kinds: %d wrong\n", bad);
    return bad == 0 ? 0 : 1;
}
