// See hong_kong.hpp.
#include "routegen/hong_kong.hpp"
#include "routegen/spline_pack.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <fstream>

#include "routegen/art.hpp"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

namespace omsi::routegen {

namespace fs = std::filesystem;

std::vector<RailPanel> rail_panels(double length, std::vector<std::pair<double, double>> keep) {
    keep.push_back({-1e9, 3.0}), keep.push_back({length - 3.0, 1e9}); // (the crossings at its ends)
    std::sort(keep.begin(), keep.end());
    std::vector<RailPanel> v;
    double from = -1e9;
    for (const auto& [a, b] : keep) {
        if (from > -1e8)
            for (double left = a - from; left >= 4;) {
                const double l = left >= 8 ? 8 : 4;
                v.push_back({from + l / 2, l}), from += l, left -= l;
            }
        from = (std::max)(from, b);
    }
    return v;
}

namespace {

struct Ink { // how much paint there is, 0..255, from the top
    int w, h;
    std::vector<std::uint8_t> a;
    Ink(int W, int H) : w(W), h(H), a(static_cast<std::size_t>(W) * static_cast<std::size_t>(H)) {}
};

// A line of text over that box of the picture, all of it. False: the letters are not on this computer.
bool write_line(Ink& im, const std::wstring& s, const wchar_t* face, int x0, int y0, int x1, int y1) {
    const HDC dc = CreateCompatibleDC(nullptr);
    if (!dc) return false;
    bool ok = false;
    const int tall = y1 - y0;
    const HFONT font = CreateFontW(-tall, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, DEFAULT_PITCH | FF_DONTCARE, face);
    const HGDIOBJ old_font = font ? SelectObject(dc, font) : nullptr;
    wchar_t got[LF_FACESIZE] = {};
    GetTextFaceW(dc, LF_FACESIZE, got);
    std::vector<WORD> glyphs(s.size());
    const bool all = GetGlyphIndicesW(dc, s.c_str(), static_cast<int>(s.size()), glyphs.data(), GGI_MARK_NONEXISTING_GLYPHS) != GDI_ERROR &&
                     std::none_of(glyphs.begin(), glyphs.end(), [](WORD g) { return g == 0xffff; });
    SIZE sz{};
    TEXTMETRICW tm{};
    GetTextExtentPoint32W(dc, s.c_str(), static_cast<int>(s.size()), &sz);
    GetTextMetricsW(dc, &tm);
    BITMAPINFO bi{};
    bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
    bi.bmiHeader.biWidth = im.w, bi.bmiHeader.biHeight = -im.h, bi.bmiHeader.biPlanes = 1, bi.bmiHeader.biBitCount = 32, bi.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    if (const HBITMAP bm = all && sz.cx > 0 ? CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0) : nullptr; bm && bits) {
        const HGDIOBJ old = SelectObject(dc, bm);
        std::fill_n(static_cast<std::uint8_t*>(bits), static_cast<std::size_t>(im.w) * static_cast<std::size_t>(im.h) * 4, std::uint8_t{0});
        SetGraphicsMode(dc, GM_ADVANCED);
        const XFORM fit{static_cast<float>(x1 - x0) / static_cast<float>(sz.cx), 0, 0, 1, static_cast<float>(x0), static_cast<float>(y0)};
        SetWorldTransform(dc, &fit);
        SetBkMode(dc, TRANSPARENT), SetTextColor(dc, RGB(255, 255, 255));
        // (the em square on the box, not what a font leaves above it)
        TextOutW(dc, 0, -tm.tmInternalLeading, s.c_str(), static_cast<int>(s.size()));
        GdiFlush();
        const auto* p = static_cast<const std::uint8_t*>(bits);
        for (std::size_t i = 0; i < im.a.size(); ++i) im.a[i] = (std::max)(im.a[i], p[i * 4 + 1]);
        SelectObject(dc, old);
        DeleteObject(bm);
        ok = true;
    }
    if (old_font) SelectObject(dc, old_font);
    if (font) DeleteObject(font);
    DeleteDC(dc);
    return ok;
}
constexpr const wchar_t *kLatin = L"Arial", *kChinese = L"Microsoft JhengHei";

void arrow(Ink& im, int x0, int y0, int x1, int y1, bool right) {
    const double mid = (y0 + y1) * 0.5, half = (y1 - y0) * 0.5;
    for (int y = y0; y < y1; ++y)
        for (int x = x0; x < x1; ++x) {
            const double u = (right ? x - x0 : x1 - 1 - x) / static_cast<double>(x1 - x0), d = std::fabs(y + 0.5 - mid) / half;
            if (u < 0.58 ? d < 0.26 : d < (1 - u) / 0.42) im.a[static_cast<std::size_t>(y) * static_cast<std::size_t>(im.w) + static_cast<std::size_t>(x)] = 255;
        }
}

bool save(const fs::path& f, const Ink& im, Rgb c, bool worn) { // (.tga: from the foot up)
    std::vector<std::uint8_t> px;
    px.reserve(im.a.size() * 4);
    std::uint32_t seed = 71;
    for (int y = im.h - 1; y >= 0; --y)
        for (int x = 0; x < im.w; ++x) {
            seed = seed * 1664525u + 1013904223u;
            const float n = worn ? static_cast<float>(seed >> 28) - 8.f : 0.f;
            for (const float v : {c.b, c.g, c.r}) px.push_back(static_cast<std::uint8_t>((std::clamp)(v + n, 0.f, 255.f)));
            px.push_back(static_cast<std::uint8_t>(im.a[static_cast<std::size_t>(y) * static_cast<std::size_t>(im.w) + static_cast<std::size_t>(x)] * (worn ? 235 : 255) / 255));
        }
    std::ofstream o(f, std::ios::binary | std::ios::trunc);
    std::uint8_t h[18]{};
    h[2] = 2, h[12] = static_cast<std::uint8_t>(im.w & 255), h[13] = static_cast<std::uint8_t>(im.w >> 8), h[14] = static_cast<std::uint8_t>(im.h & 255), h[15] = static_cast<std::uint8_t>(im.h >> 8), h[16] = 32, h[17] = 8;
    o.write(reinterpret_cast<const char*>(h), 18);
    o.write(reinterpret_cast<const char*>(px.data()), static_cast<std::streamsize>(px.size()));
    return static_cast<bool>(o);
}

struct Corner {
    float x, y, z, u, v;
};
void quad(o3d::WritableMesh& m, const Corner (&c)[4], float nx, float nz) {
    const auto at = static_cast<std::uint32_t>(m.vertices.size());
    for (const auto& q : c) {
        o3d::Vertex v{};
        v.position[0] = q.x, v.position[1] = q.y, v.position[2] = q.z, v.normal[0] = nx, v.normal[2] = nz, v.uv[0] = q.u, v.uv[1] = q.v;
        m.vertices.push_back(v);
    }
    m.triangles.push_back({at, at + 1, at + 2, 0}), m.triangles.push_back({at, at + 2, at + 3, 0});
}
bool write_object(const fs::path& dir, const std::string& stem, const std::string& tex, o3d::WritableMesh m, bool mark) {
    std::error_code ec;
    fs::create_directories(dir / "model", ec);
    m.z_up = true;
    o3d::Material mt{};
    for (float& d : mt.fixed.diffuse) d = 1.f;
    mt.fixed.power = 5.f, mt.texture = tex;
    m.materials.push_back(mt);
    if (!o3d::write_o3d_file(dir / "model" / (stem + ".o3d"), m)) return false;
    std::ofstream s(dir / (stem + ".sco"), std::ios::trunc);
    s << "[friendlyname]\n" << stem << "\n\n[groups]\n2\nFeditor\nCalles\n\n[mesh]\n" << stem << ".o3d\n\n[matl]\n" << tex << "\n0\n\n[matl_alpha]\n" << (mark ? 2 : 1) << "\n\n[fixed]\n\n[absheight]\n\n";
    if (mark) s << "[nocollision]\n\n";
    return static_cast<bool>(s);
}
bool write_flat(const fs::path& dir, const std::string& stem, const std::string& tex, double wide, double tall, float up) { // up: which way along x its top is
    o3d::WritableMesh m;
    const float w = static_cast<float>(wide / 2) * up, t = static_cast<float>(tall / 2) * up;
    quad(m, {{-t, w, 0, 0, 1}, {-t, -w, 0, 1, 1}, {t, -w, 0, 1, 0}, {t, w, 0, 0, 0}}, 0, 1);
    return write_object(dir, stem, tex, std::move(m), true);
}

} // namespace

bool write_hong_kong_scos(const fs::path& dir) {
    std::error_code ec;
    const fs::path to = dir / "texture";
    fs::create_directories(to, ec);
    bool ok = true;
    for (const bool right : {true, false}) {
        Ink im(512, 216);
        const bool zh = write_line(im, right ? L"\u671B\u53F3" : L"\u671B\u5DE6", kChinese, right ? 60 : 262, 4, right ? 250 : 452, 104);
        arrow(im, zh ? right ? 290 : 70 : 170, 24, zh ? right ? 442 : 222 : 342, 88, right);
        ok = write_line(im, right ? L"LOOK RIGHT" : L"LOOK LEFT", kLatin, 6, 116, 506, 206) && ok;
        const std::string tex = right ? "f4_mira_der.tga" : "f4_mira_izq.tga";
        ok = save(to / tex, im, {232, 232, 228}, true) && write_flat(dir, right ? kLookRight : kLookLeft, tex, kLookWide, kLookTall, 1) && ok;
    }
    {
        Ink im(1024, 108);
        const bool zh = write_line(im, L"\u5DF4\u58EB\u7AD9", kChinese, 6, 4, 330, 104);
        ok = write_line(im, L"BUS STOP", kLatin, zh ? 380 : 200, 8, zh ? 1018 : 838, 98) && ok;
        ok = save(to / "f4_parada_hk.tga", im, {236, 190, 46}, true) && write_flat(dir, kStopWords, "f4_parada_hk.tga", kStopWide, kStopTall, -1) && ok;
    }
    { // 4 m of it, 1.1 m high: two panels of upright bars between their posts
        Ink im(512, 128);
        for (int y = 0; y < im.h; ++y)
            for (int x = 0; x < im.w; ++x) {
                const int a = x % 256;
                const bool post = a < 5 || a >= 251, bar = y > 12 && y < 112 && a % 16 < 3, rail = y < 6 || (y > 12 && y < 17) || (y > 106 && y < 112);
                if (post || bar || rail) im.a[static_cast<std::size_t>(y) * static_cast<std::size_t>(im.w) + static_cast<std::size_t>(x)] = 255;
            }
        Rgb of{148, 154, 156};
        if (const auto own = own_rail(to); own.w > 0) { // (the user's: its whole width is 2 m)
            double sum[3]{}, n = 0;
            for (int y = 0; y < im.h; ++y)
                for (int x = 0; x < im.w; ++x) {
                    const auto* q = &own.bgra[(static_cast<std::size_t>(y * own.h / im.h) * own.w + static_cast<std::size_t>((x % 256) * own.w / 256)) * 4];
                    im.a[static_cast<std::size_t>(y) * static_cast<std::size_t>(im.w) + static_cast<std::size_t>(x)] = q[3];
                    if (q[3] > 127) sum[0] += q[2], sum[1] += q[1], sum[2] += q[0], n += 1;
                }
            if (n > 0) of = {static_cast<float>(sum[0] / n), static_cast<float>(sum[1] / n), static_cast<float>(sum[2] / n)};
        }
        ok = save(to / "f4_baranda_hk.tga", im, of, false) && ok;
        for (const float l : {8.f, 4.f}) {
            o3d::WritableMesh m;
            const float h = l / 2, u = l / 4, z = 1.1f;
            quad(m, {{0.01f, -h, 0, 0, 1}, {0.01f, h, 0, u, 1}, {0.01f, h, z, u, 0}, {0.01f, -h, z, 0, 0}}, 1, 0);
            quad(m, {{-0.01f, h, 0, u, 1}, {-0.01f, -h, 0, 0, 1}, {-0.01f, -h, z, 0, 0}, {-0.01f, h, z, u, 0}}, -1, 0);
            ok = write_object(dir, l > 5 ? kRail8 : kRail4, "f4_baranda_hk.tga", std::move(m), false) && ok;
        }
    }
    return ok;
}

} // namespace omsi::routegen
