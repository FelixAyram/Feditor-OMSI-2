// See name_plates.hpp.
#include "routegen/name_plates.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <initializer_list>
#include <mutex>

#include "routegen/signs.hpp"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

namespace omsi::routegen {

namespace fs = std::filesystem;

namespace {

std::wstring wide_of(const std::string& u8) {
    const int n = MultiByteToWideChar(CP_UTF8, 0, u8.data(), static_cast<int>(u8.size()), nullptr, 0);
    std::wstring s(static_cast<std::size_t>((std::max)(0, n)), L'\0');
    if (n > 0) MultiByteToWideChar(CP_UTF8, 0, u8.data(), static_cast<int>(u8.size()), s.data(), n);
    return s;
}
std::string utf8_of(const std::wstring& s) {
    const int n = WideCharToMultiByte(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0, nullptr, nullptr);
    std::string o(static_cast<std::size_t>((std::max)(0, n)), '\0');
    if (n > 0) WideCharToMultiByte(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), o.data(), n, nullptr, nullptr);
    return o;
}
bool one_of(const std::string& cc, std::initializer_list<const char*> l) {
    return std::any_of(l.begin(), l.end(), [&](const char* c) { return cc == c; });
}
// Latin, Greek and Cyrillic letters stand on the line and are measured by their capitals
bool lettered(wchar_t c) { return c < 0x0590 || (c >= 0x10A0 && c < 0x1100) || (c >= 0x1E00 && c < 0x2C00); }
bool is_latin(const std::string& u8) {
    const auto s = wide_of(u8);
    return std::all_of(s.begin(), s.end(), [](wchar_t c) { return c < 0x0250 || (c >= 0x1E00 && c < 0x2100); });
}

// A line as large as it is needed several times over: how much ink there is, from the top.
struct Shape {
    int w = 0, h = 0;
    std::vector<std::uint8_t> a;
    int base = 0, cap = 0; // the line it stands on and the height of its capitals, rows (of other letters: the box of their ink)
    bool lettered = true;
};
class Pen {
public:
    Pen(const std::wstring& s, Letters face, const std::string& cc, int em) : s_(s) {
        dc_ = CreateCompatibleDC(nullptr);
        if (!dc_ || s.empty()) return;
        std::vector<const wchar_t*> v;
        if (face == Letters::din) v = {L"Bahnschrift", L"Arial"};
        else v = {L"Arial"};
        if (cc == "JP") v.insert(v.end(), {L"Yu Gothic", L"Meiryo"});
        if (one_of(cc, {"HK", "TW", "MO"})) v.push_back(L"Microsoft JhengHei");
        v.insert(v.end(), {L"Segoe UI", L"Microsoft YaHei", L"Microsoft JhengHei", L"Yu Gothic", L"Malgun Gothic", L"Leelawadee UI", L"Nirmala UI", L"Ebrima", L"Gadugi", L"MS Gothic", L"SimSun"});
        std::vector<WORD> g(s.size());
        for (const wchar_t* f : v) {
            const HFONT font = CreateFontW(-em, 0, 0, 0, face == Letters::plain ? FW_NORMAL : FW_BOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, DEFAULT_PITCH | FF_DONTCARE, f);
            if (!font) continue;
            const HGDIOBJ was = SelectObject(dc_, font);
            wchar_t got[LF_FACESIZE] = {};
            GetTextFaceW(dc_, LF_FACESIZE, got);
            if (_wcsicmp(got, f) == 0 && GetGlyphIndicesW(dc_, s.c_str(), static_cast<int>(s.size()), g.data(), GGI_MARK_NONEXISTING_GLYPHS) != GDI_ERROR &&
                std::none_of(g.begin(), g.end(), [](WORD q) { return q == 0xffff; })) {
                font_ = font, old_ = was;
                break;
            }
            SelectObject(dc_, was);
            DeleteObject(font);
        }
        if (!font_) return;
        GetTextExtentPoint32W(dc_, s.c_str(), static_cast<int>(s.size()), &size_);
        GetTextMetricsW(dc_, &tm_);
        GLYPHMETRICS gm{};
        const MAT2 same{{0, 1}, {0, 0}, {0, 0}, {0, 1}};
        lettered_ = std::all_of(s.begin(), s.end(), [](wchar_t c) { return lettered(c); });
        cap_ = GetGlyphOutlineW(dc_, L'H', GGO_METRICS, &gm, 0, nullptr, &same) != GDI_ERROR && gm.gmBlackBoxY > 0 ? static_cast<int>(gm.gmBlackBoxY) : em * 7 / 10;
    }
    ~Pen() {
        if (old_) SelectObject(dc_, old_);
        if (font_) DeleteObject(font_);
        if (dc_) DeleteDC(dc_);
    }
    Pen(const Pen&) = delete;
    Pen& operator=(const Pen&) = delete;
    [[nodiscard]] bool ok() const { return font_ && size_.cx > 0; }
    [[nodiscard]] double per_cap() const { return static_cast<double>(size_.cx) / (lettered_ ? cap_ : cap_ * 0.95); } // how long it is, in heights of its capitals
    [[nodiscard]] Shape shape() const {
        Shape o;
        const int pad = tm_.tmHeight / 3;
        o.w = size_.cx + pad * 2, o.h = tm_.tmHeight + pad;
        BITMAPINFO bi{};
        bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
        bi.bmiHeader.biWidth = o.w, bi.bmiHeader.biHeight = -o.h, bi.bmiHeader.biPlanes = 1, bi.bmiHeader.biBitCount = 32, bi.bmiHeader.biCompression = BI_RGB;
        void* bits = nullptr;
        const HBITMAP bm = CreateDIBSection(dc_, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
        if (!bm || !bits) return {};
        const HGDIOBJ was = SelectObject(dc_, bm);
        const std::size_t n = static_cast<std::size_t>(o.w) * static_cast<std::size_t>(o.h);
        std::fill_n(static_cast<std::uint8_t*>(bits), n * 4, std::uint8_t{0});
        SetBkMode(dc_, TRANSPARENT), SetTextColor(dc_, RGB(255, 255, 255));
        TextOutW(dc_, pad, pad / 2, s_.c_str(), static_cast<int>(s_.size()));
        GdiFlush();
        o.a.resize(n);
        int top = o.h, foot = -1, left = o.w, right = -1;
        for (std::size_t i = 0; i < n; ++i) {
            o.a[i] = static_cast<const std::uint8_t*>(bits)[i * 4 + 1];
            if (o.a[i] < 100) continue;
            const int y = static_cast<int>(i / static_cast<std::size_t>(o.w)), x = static_cast<int>(i % static_cast<std::size_t>(o.w));
            top = (std::min)(top, y), foot = (std::max)(foot, y), left = (std::min)(left, x), right = (std::max)(right, x);
        }
        SelectObject(dc_, was);
        DeleteObject(bm);
        if (foot < top) return {};
        o.lettered = lettered_;
        o.base = lettered_ ? pad / 2 + tm_.tmAscent : foot + 1, o.cap = lettered_ ? cap_ : foot + 1 - top;
        // (cut to its ink: what a font leaves at its sides would put it off the middle)
        Shape c = o;
        c.w = right - left + 1;
        c.a.resize(static_cast<std::size_t>(c.w) * static_cast<std::size_t>(c.h));
        for (int y = 0; y < c.h; ++y) std::copy_n(&o.a[static_cast<std::size_t>(y) * static_cast<std::size_t>(o.w) + static_cast<std::size_t>(left)], c.w, &c.a[static_cast<std::size_t>(y) * static_cast<std::size_t>(c.w)]);
        return c;
    }

private:
    std::wstring s_;
    HDC dc_ = nullptr;
    HFONT font_ = nullptr;
    HGDIOBJ old_ = nullptr;
    SIZE size_{};
    TEXTMETRICW tm_{};
    int cap_ = 1;
    bool lettered_ = true;
};

void fill(Image& im, int x0, int y0, int x1, int y1, Rgb c) {
    for (int y = (std::max)(0, y0); y < (std::min)(im.h, y1); ++y)
        for (int x = (std::max)(0, x0); x < (std::min)(im.w, x1); ++x) {
            auto* p = &im.bgr[(static_cast<std::size_t>(y) * static_cast<std::size_t>(im.w) + static_cast<std::size_t>(x)) * 3];
            p[0] = static_cast<std::uint8_t>(c.b), p[1] = static_cast<std::uint8_t>(c.g), p[2] = static_cast<std::uint8_t>(c.r);
        }
}
void blend(Image& im, int x, int y, Rgb c, double k) {
    if (x < 0 || y < 0 || x >= im.w || y >= im.h || k <= 0) return;
    auto* p = &im.bgr[(static_cast<std::size_t>(y) * static_cast<std::size_t>(im.w) + static_cast<std::size_t>(x)) * 3];
    const float ink[3] = {c.b, c.g, c.r};
    for (int i = 0; i < 3; ++i) p[i] = static_cast<std::uint8_t>((std::clamp)(p[i] + (ink[i] - p[i]) * (std::min)(1.0, k) + 0.5, 0.0, 255.0));
}
// An arrow along the plate in the box, heads: 1 to the right, -1 to the left, 2 both.
void draw_flow(Image& im, int x, int y, int w, int h, int heads, Rgb c) {
    const double mid = y + h * 0.5, half = h * 0.5, head = (std::min)(static_cast<double>(h), w * (heads == 2 ? 0.42 : 0.6));
    for (int q = y; q < y + h; ++q)
        for (int p = x; p < x + w; ++p) {
            int in = 0;
            for (int k = 0; k < 16; ++k) {
                const double u = p + (k % 4 + 0.5) / 4 - x, d = std::fabs(q + (k / 4 + 0.5) / 4 - mid);
                const bool l = heads != 1 && u < head, r = heads != -1 && w - u < head;
                in += l ? d < half * u / head : r ? d < half * (w - u) / head : d < half * 0.34;
            }
            blend(im, p, q, c, in / 16.0);
        }
}

// The words of the North American streets as their plates have them.
std::string shortened(const std::string& name) {
    static const std::pair<const char*, const char*> kEnds[] = {{"Street", "St"}, {"Avenue", "Ave"}, {"Boulevard", "Blvd"}, {"Road", "Rd"}, {"Drive", "Dr"}, {"Lane", "Ln"}, {"Place", "Pl"}, {"Court", "Ct"},
        {"Parkway", "Pkwy"}, {"Highway", "Hwy"}, {"Terrace", "Ter"}, {"Circle", "Cir"}, {"Square", "Sq"}, {"Expressway", "Expy"}, {"Crescent", "Cres"}, {"Trail", "Trl"}};
    static const std::pair<const char*, const char*> kWays[] = {{"North", "N"}, {"South", "S"}, {"East", "E"}, {"West", "W"}, {"Northeast", "NE"}, {"Northwest", "NW"}, {"Southeast", "SE"}, {"Southwest", "SW"}};
    std::vector<std::string> v{""};
    for (const char c : name) {
        if (c == ' ') v.emplace_back();
        else v.back() += c;
    }
    std::erase(v, std::string{});
    std::size_t last = v.size();
    for (const auto& [a, b] : kWays) // (West 34th Street; Lake Street North)
        if (v.size() > 2 && v.front() == a) {
            v.front() = b;
            break;
        }
    for (const auto& [a, b] : kWays)
        if (v.size() > 2 && v.back() == a) {
            v.back() = b, --last;
            break;
        }
    if (last > 1)
        for (const auto& [a, b] : kEnds)
            if (v[last - 1] == a) v[last - 1] = b;
    std::string o;
    for (const auto& w : v) o += (o.empty() ? "" : " ") + w;
    return o;
}
// "Avenida Corrientes": "Av. Corrientes"
std::string spanish_short(const std::string& name) {
    static const std::pair<const char*, const char*> kFirst[] = {{"Avenida ", "Av. "}, {"Boulevard ", "Bv. "}, {"Bulevar ", "Bv. "}, {"Pasaje ", "Pje. "}, {"Diagonal ", "Diag. "}, {"Calle ", ""}};
    for (const auto& [a, b] : kFirst)
        if (name.rfind(a, 0) == 0 && name.size() > std::string(a).size() + 1) return (std::string(a) == "Calle " && name[6] >= '0' && name[6] <= '9') ? name : b + name.substr(std::string(a).size());
    return name;
}
// a long line in two, at the space nearest to its middle
std::vector<std::string> broken(const std::string& s, std::size_t most) {
    const auto w = wide_of(s);
    if (w.size() <= most) return {s};
    std::size_t at = std::wstring::npos;
    const auto off = [&](std::size_t i) { return i > w.size() / 2 ? i - w.size() / 2 : w.size() / 2 - i; };
    for (std::size_t i = 1; i + 1 < w.size(); ++i)
        if ((w[i] == L' ' || w[i] == L'-') && (at == std::wstring::npos || off(i) < off(at))) at = i;
    if (at == std::wstring::npos) return {s};
    return {utf8_of(w.substr(0, w[at] == L'-' ? at + 1 : at)), utf8_of(w.substr(at + 1))};
}

void quad(o3d::WritableMesh& m, const std::array<std::array<double, 3>, 4>& p, V2d n, double nz, PlateSheet::Uv t) { // its corners from the lower left on, as it is seen
    const auto at = static_cast<std::uint32_t>(m.vertices.size());
    for (int i = 0; i < 4; ++i) {
        o3d::Vertex v{};
        const auto& q = p[static_cast<std::size_t>(i)];
        v.position[0] = static_cast<float>(q[0]), v.position[1] = static_cast<float>(q[1]), v.position[2] = static_cast<float>(q[2]);
        v.normal[0] = static_cast<float>(n.x), v.normal[1] = static_cast<float>(n.y), v.normal[2] = static_cast<float>(nz);
        v.uv[0] = i == 1 || i == 2 ? t.u1 : t.u0, v.uv[1] = i > 1 ? t.v0 : t.v1;
        m.vertices.push_back(v);
    }
    m.triangles.push_back({at, at + 1, at + 2, 0}), m.triangles.push_back({at, at + 2, at + 3, 0});
}

} // namespace

bool fit_text(Image& im, int x, int y, int w, int h, const std::string& utf8, Rgb ink, Letters face, int align, const std::string& cc) {
    const auto s = wide_of(utf8);
    if (s.empty() || w <= 0 || h <= 0 || !im.ok()) return false;
    const Pen pen(s, face, cc, (std::clamp)(h * 6, 48, 220));
    if (!pen.ok()) return false;
    const Shape f = pen.shape();
    if (f.w <= 0 || f.cap <= 0) return false;
    double ky = (f.lettered ? 1.0 : s[0] >= 0x2E80 ? 1.25 : 1.5) * h / f.cap, kx = ky; // (Chinese, Arabic: larger than capitals)
    if (f.w * kx > w) {
        kx = static_cast<double>(w) / f.w;
        if (kx < ky * 0.66) ky = kx / 0.66;
    }
    const double wide = f.w * kx, x0 = align < 0 ? x : align > 0 ? x + w - wide : x + (w - wide) * 0.5;
    const double y0 = y + h * 0.5 - (f.base - f.cap * 0.5) * ky; // (where the picture's first row comes)
    for (int q = (std::max)(0, static_cast<int>(std::floor(y0))); q < (std::min)(im.h, static_cast<int>(std::ceil(y0 + f.h * ky))); ++q)
        for (int p = (std::max)(0, static_cast<int>(std::floor(x0))); p < (std::min)(im.w, static_cast<int>(std::ceil(x0 + wide))); ++p) {
            // the mean of the ink that comes to this point
            const double a0 = (std::max)(0.0, (p - x0) / kx), a1 = (std::min)(static_cast<double>(f.w), (p + 1 - x0) / kx), b0 = (std::max)(0.0, (q - y0) / ky), b1 = (std::min)(static_cast<double>(f.h), (q + 1 - y0) / ky);
            double sum = 0;
            for (int b = static_cast<int>(b0); b < b1; ++b) {
                const double hb = (std::min)(b1, b + 1.0) - (std::max)(b0, static_cast<double>(b));
                for (int a = static_cast<int>(a0); a < a1; ++a)
                    sum += hb * ((std::min)(a1, a + 1.0) - (std::max)(a0, static_cast<double>(a))) * f.a[static_cast<std::size_t>(b) * static_cast<std::size_t>(f.w) + static_cast<std::size_t>(a)];
            }
            blend(im, p, q, ink, sum * kx * ky / 255.0);
        }
    return true;
}

double text_wide(const std::string& utf8, double tall, Letters face, const std::string& cc) {
    const Pen pen(wide_of(utf8), face, cc, 100);
    return pen.ok() ? pen.per_cap() * tall * 1.0 : 0.0;
}

std::string capitals(const std::string& utf8, const std::string& cc) {
    auto s = wide_of(utf8);
    if (s.empty()) return utf8;
    for (std::size_t i = 0; i < s.size(); ++i)
        if (s[i] == 0xDF) s.replace(i, 1, L"SS"); // (sharp s: few fonts have its capital)
    std::wstring o(s.size() * 2, L'\0');
    const int n = LCMapStringEx(one_of(cc, {"TR", "AZ"}) ? L"tr-TR" : LOCALE_NAME_INVARIANT, LCMAP_UPPERCASE | LCMAP_LINGUISTIC_CASING, s.c_str(), static_cast<int>(s.size()), o.data(), static_cast<int>(o.size()), nullptr, nullptr, 0);
    if (n <= 0) return utf8;
    o.resize(static_cast<std::size_t>(n));
    return utf8_of(o);
}

// As far as is known here; where a country has no row, the commonest one: white letters on blue.
PlateLook plate_look(const std::string& cc, double lat, double lon) {
    PlateLook l;
    l.cc = cc;
    const Rgb white{240, 240, 236}, black{26, 26, 28}, green{0, 98, 62}, none{-1, -1, -1};
    if (one_of(cc, {"US", "CA", "PR"})) { // two blades on the post's top
        l.ground = green, l.rim = white, l.tall = 0.23f, l.cap = 0.125f, l.across = l.brief = true, l.most = 1.2f, l.top = 3.0f;
    } else if (cc == "AR") { // black ones, with their arrow
        l.ground = black, l.tall = 0.27f, l.cap = 0.105f, l.upper = l.flow = l.brief = true, l.top = 2.8f, l.most = 1.05f, l.least = 0.85f;
    } else if (one_of(cc, {"MX", "CO", "PE", "GT", "HN", "SV", "NI", "CR", "PA", "EC", "BO", "DO"})) {
        l.ground = green, l.rim = white, l.upper = l.brief = true;
    } else if (one_of(cc, {"BR", "UY", "CL", "PY", "VE", "CU"})) {
        l.ground = {10, 62, 132}, l.upper = true, l.brief = cc != "BR";
    } else if (one_of(cc, {"GB", "IM", "JE", "GG"})) { // low, on two legs
        l.how = PlateLook::low, l.ground = {236, 236, 230}, l.ink = l.rim = black, l.tall = 0.2f, l.cap = 0.098f, l.least = 0.75f, l.most = 1.5f, l.upper = true;
    } else if (cc == "IE") {
        l.how = PlateLook::wall, l.ground = {14, 62, 104}, l.rim = white, l.upper = true;
    } else if (one_of(cc, {"AU", "NZ", "ZA"})) {
        l.ground = {236, 236, 230}, l.ink = black, l.tall = 0.2f, l.cap = 0.11f, l.upper = cc != "ZA", l.brief = cc != "ZA", l.top = 2.8f;
    } else if (cc == "DE") { // blue ones; Berlin's are white
        l.face = Letters::din, l.rim = white, l.tall = 0.22f, l.cap = 0.105f, l.top = 2.75f;
        if (lat > 52.33 && lat < 52.68 && lon > 13.08 && lon < 13.77) l.ground = {238, 238, 233}, l.ink = black, l.rim = black;
    } else if (one_of(cc, {"PL"})) {
        l.ground = {238, 238, 233}, l.ink = black, l.rim = {20, 60, 130}, l.top = 2.75f;
    } else if (one_of(cc, {"FR", "MC"})) { // enamel on the walls; Paris': a green frame
        l.how = PlateLook::wall, l.ground = {24, 52, 124}, l.rim = white, l.tall = 0.34f, l.cap = 0.105f, l.most = 0.95f;
        if (lat > 48.80 && lat < 48.91 && lon > 2.22 && lon < 2.47) l.rim = {30, 104, 62};
    } else if (one_of(cc, {"IT", "SM", "VA", "MT"})) { // stone
        l.how = PlateLook::wall, l.ground = {224, 220, 208}, l.ink = {38, 38, 44}, l.rim = {110, 108, 104}, l.tall = 0.36f, l.cap = 0.09f, l.most = 0.9f, l.face = Letters::plain, l.upper = true;
    } else if (cc == "PT") {
        l.how = PlateLook::wall, l.ground = {232, 230, 222}, l.ink = l.rim = {30, 44, 92}, l.tall = 0.34f, l.cap = 0.085f, l.most = 0.85f, l.upper = true;
    } else if (one_of(cc, {"CZ", "SK"})) {
        l.how = PlateLook::wall, l.ground = {178, 24, 32}, l.rim = white, l.tall = 0.32f, l.cap = 0.095f, l.most = 1.0f;
    } else if (cc == "HU") {
        l.how = PlateLook::wall, l.ground = {238, 238, 233}, l.ink = l.rim = black, l.tall = 0.3f, l.cap = 0.09f;
    } else if (one_of(cc, {"ES", "AD", "AT", "CH", "LI", "BE", "LU", "NL", "GR", "CY", "RO", "BG", "RS", "HR", "SI", "BA", "ME", "MK", "AL", "XK", "RU", "UA", "BY", "MD", "SE", "NO", "DK", "FI", "EE", "LV", "LT", "TR", "MA", "DZ", "TN"})) {
        l.how = PlateLook::wall, l.rim = white, l.tall = 0.27f, l.cap = 0.1f, l.most = 1.05f;
        l.second = one_of(cc, {"MA", "DZ", "TN"});
    } else if (cc == "CN") {
        l.ground = {0, 76, 160}, l.rim = white, l.second = true, l.tall = 0.32f, l.cap = 0.11f, l.top = 2.8f;
    } else if (one_of(cc, {"HK", "MO"})) {
        l.ground = {238, 238, 233}, l.ink = black, l.rim = cc == "MO" ? Rgb{20, 60, 140} : none, l.second = true, l.tall = 0.32f, l.cap = 0.095f, l.how = cc == "MO" ? PlateLook::wall : PlateLook::post;
        if (cc == "MO") l.ink = l.rim;
    } else if (one_of(cc, {"TW", "SG", "PH", "ID", "IN", "PK", "BD", "LK", "NP", "KE", "UG", "TZ", "NG", "GH", "ZM", "ZW", "BW", "NA", "ET"})) {
        l.ground = green, l.rim = white, l.second = true, l.tall = cc == "TW" ? 0.32f : 0.26f;
    } else if (one_of(cc, {"JP", "KR", "TH", "VN", "KH", "LA", "MM", "IL", "PS", "JO", "LB", "SY", "IQ", "IR", "SA", "AE", "QA", "KW", "BH", "OM", "YE", "EG", "LY", "SD", "MY", "GE", "AM", "AZ", "KZ", "UZ", "MN"})) {
        l.rim = white, l.second = true, l.tall = 0.32f;
    }
    return l;
}

std::vector<std::string> plate_lines(const Tags& t, const std::string& name, const PlateLook& l) {
    std::string n = name;
    if (const auto cut = n.find(';'); cut != std::string::npos) n.resize(cut); // (two names at once: the first)
    while (!n.empty() && n.back() == ' ') n.pop_back();
    if (n.empty()) return {};
    std::vector<std::string> v;
    const auto dress = [&](std::string s) {
        if (l.brief) s = one_of(l.cc, {"US", "CA", "AU", "NZ", "PR"}) ? shortened(s) : spanish_short(s);
        return l.upper ? capitals(s, l.cc) : s;
    };
    const auto split = [&](const std::string& by) { // one name in each of two languages
        const auto at = n.find(by);
        if (at == std::string::npos || at < 4 || n.size() - at - by.size() < 4 || n.find(by, at + 1) != std::string::npos) return false;
        v = {dress(n.substr(0, at)), dress(n.substr(at + by.size()))};
        return true;
    };
    if (one_of(l.cc, {"BE", "CH", "IT", "ES", "GB", "FI", "IE"}) && (split(" - ") || split(" / "))) return v;
    if (one_of(l.cc, {"HK", "MO"})) { // (the Chinese name, then the English one)
        const auto w = wide_of(n);
        std::size_t i = 0;
        while (i < w.size() && !lettered(w[i])) ++i;
        while (i > 0 && i < w.size() && w[i] == L' ') ++i;
        if (i > 1 && i < w.size()) return {utf8_of(w.substr(0, w[i - 1] == L' ' ? i - 1 : i)), utf8_of(w.substr(i))};
    }
    const std::string& en = tag(t, "name:en");
    if (const Pen p(wide_of(n), l.face, l.cc, 40); !p.ok()) { // (no letters for it on this computer: as it is read)
        for (const char* k : {"name:en", "int_name", "name:latin", "name:fr"})
            if (const std::string& o = tag(t, k); !o.empty() && is_latin(o)) return broken(dress(o), 24);
        return {};
    }
    if (l.second && !is_latin(n) && !en.empty() && en != n && is_latin(en)) return {n, en};
    if (const std::string& ga = tag(t, "name:ga"); l.cc == "IE" && !ga.empty() && ga != n) return {ga, dress(n)};
    if (const std::string& sv = tag(t, "name:sv"); l.cc == "FI" && !sv.empty() && sv != n) return {n, sv};
    return broken(dress(n), l.how == PlateLook::wall ? 20 : 26);
}

int PlateSheet::add(const std::vector<std::string>& lines, int flow) {
    if (lines.empty()) return -1;
    for (std::size_t i = 0; i < cells_.size(); ++i)
        if (!cells_[i].way && cells_[i].lines == lines && cells_[i].flow == flow) return static_cast<int>(i);
    Cell c;
    c.lines = lines, c.flow = flow;
    double w = 0;
    for (std::size_t i = 0; i < lines.size(); ++i) w = (std::max)(w, text_wide(lines[i], look_.cap * (lines.size() > 1 ? (look_.second && i ? 0.62 : 0.88) : 1.0), look_.face, look_.cc));
    if (w <= 0) return -1;
    c.wide = (std::clamp)(w + look_.cap * 1.5, static_cast<double>(look_.least), static_cast<double>(look_.most));
    c.tall = lines.size() > 1 ? (std::max)(static_cast<double>(look_.tall), look_.cap * 3.1 + (flow ? look_.cap * 1.1 : 0.0)) : static_cast<double>(look_.tall);
    cells_.push_back(std::move(c));
    return static_cast<int>(cells_.size()) - 1;
}

int PlateSheet::add_way(bool left, const std::string& word, bool white) {
    for (std::size_t i = 0; i < cells_.size(); ++i)
        if (cells_[i].way == (left ? 2 : 1)) return static_cast<int>(i);
    Cell c;
    c.lines = {word}, c.way = left ? 2 : 1, c.white = white, c.wide = 0.9, c.tall = 0.3;
    cells_.push_back(std::move(c));
    return static_cast<int>(cells_.size()) - 1;
}

PlateSheet::Uv PlateSheet::plain(Plain p) const {
    const float u = (static_cast<float>(p) * 16 + 8) / static_cast<float>(w_), v = 8.f / static_cast<float>(h_);
    return {u, v, u, v};
}
PlateSheet::Uv PlateSheet::uv(int i) const {
    const Cell& c = cells_[static_cast<std::size_t>(i)];
    return {static_cast<float>(c.x) / static_cast<float>(w_), static_cast<float>(c.y) / static_cast<float>(h_), static_cast<float>(c.x + c.w) / static_cast<float>(w_), static_cast<float>(c.y + c.h) / static_cast<float>(h_)};
}

bool PlateSheet::draw(Image& im) {
    if (cells_.empty()) return false;
    std::vector<std::size_t> by(cells_.size());
    for (std::size_t i = 0; i < by.size(); ++i) by[i] = i;
    std::stable_sort(by.begin(), by.end(), [&](std::size_t a, std::size_t b) { return cells_[a].tall > cells_[b].tall; });
    constexpr int kGap = 4;
    w_ = cells_.size() < 8 ? 512 : 1024;
    for (double k = 236;; k *= 0.8) { // (pixels a metre, as many as there is room for)
        int x = PlateSheet::plains * 16 + kGap, y = kGap / 2, row = 16;
        for (const std::size_t i : by) {
            Cell& c = cells_[i];
            c.w = (std::min)(w_ - kGap, static_cast<int>(std::lround(c.wide * k))), c.h = static_cast<int>(std::lround(c.tall * k));
            if (x + c.w + kGap > w_) x = kGap / 2, y += row + kGap, row = 0;
            c.x = x, c.y = y, x += c.w + kGap, row = (std::max)(row, c.h);
        }
        const int need = y + row + kGap;
        for (h_ = 64; h_ < need; h_ *= 2) {}
        if (h_ <= 1024) break;
    }
    im.w = w_, im.h = h_;
    im.bgr.assign(static_cast<std::size_t>(w_) * static_cast<std::size_t>(h_) * 3, 0);
    const bool dark_post = look_.cc == "AR";
    fill(im, 0, 0, w_, h_, look_.ground);
    fill(im, 0, 0, 16, 18, dark_post ? Rgb{44, 45, 48} : Rgb{146, 150, 153}), fill(im, 16, 0, 32, 18, {132, 136, 139}), fill(im, 32, 0, 48, 18, {40, 41, 44});
    bool ok = true;
    for (const Cell& c : cells_) {
        const double k = c.h / c.tall;
        if (c.way) {
            const std::string word = c.lines[0];
            fill(im, c.x - 2, c.y - 2, c.x + c.w + 2, c.y + c.h + 2, c.white ? Rgb{24, 24, 26} : Rgb{232, 232, 226});
            ok = paint_board(im, c.x, c.y, c.w, c.h, c.white ? board_way_across_white : board_way_across, (c.way == 2 ? "<" : "") + std::string(word.empty() ? "" : "   "), c.wide, c.tall) && ok;
            if (!word.empty()) {
                const double from = c.way == 2 ? 0.27 : 0.08;
                fit_text(im, c.x + static_cast<int>(c.w * from), c.y + static_cast<int>(c.h * 0.36), static_cast<int>(c.w * 0.65), static_cast<int>(c.h * 0.29), word, c.white ? Rgb{236, 236, 230} : Rgb{24, 24, 26}, Letters::bold);
            }
            continue;
        }
        const bool framed = look_.rim.r >= 0;
        const int line = (std::max)(2, static_cast<int>(std::lround(k * (look_.cc == "FR" && look_.rim.r < 100 ? 0.028 : 0.011)))), in = framed && look_.how != PlateLook::low && look_.rim.r > 200 ? 2 : 0;
        fill(im, c.x - 2, c.y - 2, c.x + c.w + 2, c.y + c.h + 2, in ? look_.ground : framed ? look_.rim : look_.ground);
        if (framed) fill(im, c.x + in, c.y + in, c.x + c.w - in, c.y + c.h - in, look_.rim), fill(im, c.x + in + line, c.y + in + line, c.x + c.w - in - line, c.y + c.h - in - line, look_.ground);
        const int side = (std::max)(in + line + 2, static_cast<int>(look_.cap * k * 0.5)), room = c.w - side * 2;
        // the lines, and the arrow under them
        const int cap = static_cast<int>(std::lround(look_.cap * k)), arrow = c.flow ? static_cast<int>(std::lround(cap * 0.62)) : 0;
        const auto tall = [&](std::size_t i) { return c.lines.size() < 2 ? cap : static_cast<int>(std::lround(cap * (look_.second && i ? 0.62 : 0.88))); };
        int used = 0;
        for (std::size_t i = 0; i < c.lines.size(); ++i) used += tall(i);
        const int parts = static_cast<int>(c.lines.size()) + (c.flow ? 1 : 0), space = (c.h - (in + line) * 2 - used - arrow) / (parts + 1);
        int y = c.y + in + line + space;
        for (std::size_t i = 0; i < c.lines.size(); ++i) {
            fit_text(im, c.x + side, y, room, tall(i), c.lines[i], look_.ink, look_.face, 0, look_.cc); // (a line no font has is left empty: the others stay)
            y += tall(i) + space;
        }
        if (c.flow) {
            const int w = static_cast<int>(arrow * (c.flow == 2 ? 3.6 : 3.0));
            draw_flow(im, c.flow == 2 ? c.x + (c.w - w) / 2 : c.flow > 0 ? c.x + c.w - side - w : c.x + side, y, w, arrow, c.flow, look_.ink);
        }
    }
    return ok;
}

void PlateMesh::post(V2d p, double z0, double z1, double r) {
    constexpr int N = 6;
    const auto uv = sheet->plain(PlateSheet::steel);
    const auto at = static_cast<std::uint32_t>(m.vertices.size());
    for (int i = 0; i < N; ++i)
        for (const double z : {z0, z1}) {
            o3d::Vertex v{};
            const double a = i * 6.283185307179586 / N;
            v.position[0] = static_cast<float>(p.x + std::cos(a) * r), v.position[1] = static_cast<float>(p.y + std::sin(a) * r), v.position[2] = static_cast<float>(z);
            v.normal[0] = static_cast<float>(std::cos(a)), v.normal[1] = static_cast<float>(std::sin(a)), v.uv[0] = uv.u0, v.uv[1] = uv.v0;
            m.vertices.push_back(v);
        }
    for (std::uint32_t i = 0; i < N; ++i) {
        const std::uint32_t a = at + i * 2, b = at + (i + 1) % N * 2;
        m.triangles.push_back({a, b, b + 1, 0}), m.triangles.push_back({a, b + 1, a + 1, 0});
    }
    for (std::uint32_t i = 1; i + 1 < N; ++i) m.triangles.push_back({at + 1, at + i * 2 + 1, at + (i + 1) * 2 + 1, 0}); // (its top)
}

void PlateMesh::plate(V2d c, double z, V2d d, int front, int behind) {
    const int size = front >= 0 ? front : behind;
    if (size < 0) return;
    const double w = sheet->wide(size) / 2, h = sheet->tall(size) / 2;
    const V2d n = right_of(d), out = n * 0.009;
    const auto face = [&](V2d along, V2d side, int cell) {
        const V2d a = c + side * 0.009 - along * w, b = c + side * 0.009 + along * w;
        quad(m, {{{a.x, a.y, z - h}, {b.x, b.y, z - h}, {b.x, b.y, z + h}, {a.x, a.y, z + h}}}, side, 0, cell >= 0 ? sheet->uv(cell) : sheet->plain(PlateSheet::back));
    };
    face(d, n, front), face(d * -1.0, n * -1.0, behind);
    const auto rim = sheet->plain(PlateSheet::back); // its edges: the ends and the top
    for (const double s : {-1.0, 1.0}) {
        const V2d e = c + d * (s * w), p = e - out * s, q = e + out * s; // (seen from outside: from the left to the right)
        quad(m, {{{q.x, q.y, z - h}, {p.x, p.y, z - h}, {p.x, p.y, z + h}, {q.x, q.y, z + h}}}, d * s, 0, rim);
    }
    const V2d a = c - d * w, b = c + d * w;
    quad(m, {{{a.x + out.x, a.y + out.y, z + h}, {b.x + out.x, b.y + out.y, z + h}, {b.x - out.x, b.y - out.y, z + h}, {a.x - out.x, a.y - out.y, z + h}}}, {0, 0}, 1, rim);
}

bool write_plates_sco(const fs::path& dir, const std::string& stem, const std::string& texture, o3d::WritableMesh m, double metres) {
    std::error_code ec;
    fs::create_directories(dir / "model", ec);
    o3d::Material mt{};
    for (float& d : mt.fixed.diffuse) d = 1.f;
    mt.fixed.power = 5.f, mt.texture = texture;
    m.materials = {mt}, m.z_up = true;
    double far_ = 0;
    for (const auto& v : m.vertices) far_ = (std::max)(far_, std::sqrt(static_cast<double>(v.position[0]) * v.position[0] + static_cast<double>(v.position[1]) * v.position[1] + static_cast<double>(v.position[2]) * v.position[2]));
    if (m.triangles.empty() || !o3d::write_o3d_file(dir / "model" / (stem + ".o3d"), m)) return false;
    // (the last level is always drawn: a speck at the object's place)
    static std::mutex mu;
    {
        std::lock_guard<std::mutex> lk(mu);
        if (!fs::exists(dir / "model" / "placas_nada.o3d", ec)) {
            o3d::WritableMesh none;
            none.z_up = true, none.materials = {mt};
            for (int i = 0; i < 3; ++i) {
                o3d::Vertex v{};
                v.position[0] = i == 1 ? 0.005f : 0.f, v.position[1] = i == 2 ? 0.005f : 0.f, v.normal[2] = 1.f;
                none.vertices.push_back(v);
            }
            none.triangles.push_back({0, 1, 2, 0});
            if (!o3d::write_o3d_file(dir / "model" / "placas_nada.o3d", none)) return false;
        }
    }
    char near_[32];
    std::snprintf(near_, sizeof(near_), "%.3f", 2 * far_ / (metres * 1.047)); // (its size on the screen from there on, of 60 degrees)
    std::ofstream s(dir / (stem + ".sco"), std::ios::trunc);
    s << "[friendlyname]\n" << stem << "\n\n[groups]\n2\nFeditor\nCalles\n\n[LOD]\n" << near_ << "\n\n[mesh]\n" << stem << ".o3d\n\n[LOD]\n0\n\n[mesh]\nplacas_nada.o3d\n\n[fixed]\n\n[absheight]\n\n[nocollision]\n\n";
    return static_cast<bool>(s);
}

} // namespace omsi::routegen
