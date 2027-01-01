#include "omsi/sco_texture_tools.hpp"

#include "editor/sco_texture_detail.hpp"
#include "gfx/dx12/dx12_texture.hpp"
#include "o3d/o3d_loader.hpp"
#include "omsi/path_utf8.hpp"
#include "omsi/pbr_maps.hpp"
#include "omsi/x_mesh.hpp"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstring>
#include <fstream>
#include <thread>
#include <unordered_map>

namespace omsi::sco_texture {

namespace fs = std::filesystem;
using namespace detail;

// ---------------------------------------------------------------- texts and names

namespace detail {

std::string lower(std::string_view s) {
    std::string o(s);
    for (char& c : o) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return o;
}
std::string trimmed(std::string_view s) {
    const auto a = s.find_first_not_of(" \t\r\n");
    if (a == std::string_view::npos) return {};
    return std::string(s.substr(a, s.find_last_not_of(" \t\r\n") - a + 1));
}
std::string file_part(std::string_view name) {
    const auto k = name.find_last_of("/\\");
    return std::string(k == std::string_view::npos ? name : name.substr(k + 1));
}
fs::path path_of(const std::string& bytes) {
    if (bytes.empty()) return {};
    const auto wide = [&](UINT page, DWORD how) {
        const int n = MultiByteToWideChar(page, how, bytes.data(), static_cast<int>(bytes.size()), nullptr, 0);
        std::wstring w(static_cast<std::size_t>((std::max)(0, n)), L'\0');
        if (n > 0) MultiByteToWideChar(page, how, bytes.data(), static_cast<int>(bytes.size()), w.data(), n);
        return w;
    };
    return fs::path(wide(1252, 0));
}
std::string bytes_of(const fs::path& p) {
    const std::wstring w = p.native();
    if (w.empty()) return {};
    const int n = WideCharToMultiByte(1252, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    std::string s(static_cast<std::size_t>((std::max)(0, n)), '\0');
    if (n > 0) WideCharToMultiByte(1252, 0, w.data(), static_cast<int>(w.size()), s.data(), n, nullptr, nullptr);
    return s;
}
fs::path key_of(const fs::path& p) {
    std::wstring w = p.lexically_normal().native();
    if (!w.empty()) CharLowerBuffW(w.data(), static_cast<DWORD>(w.size()));
    for (wchar_t& c : w)
        if (c == L'/') c = L'\\';
    return fs::path(std::move(w));
}
// (as OMSI: a keyword starts its line; with blanks before it is a comment)
bool is_tag(std::string_view line) { return line.size() > 2 && line.front() == '[' && line.back() == ']'; }

std::vector<std::string> read_lines(const fs::path& file) {
    std::ifstream f(file, std::ios::binary);
    std::string b((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    const auto at = [&](std::size_t i) { return static_cast<unsigned char>(b[i]); };
    if (b.size() >= 2 && at(0) == 0xFF && at(1) == 0xFE) { // UTF-16: to the PC's page
        std::wstring w((b.size() - 2) / 2, L'\0');
        std::memcpy(w.data(), b.data() + 2, w.size() * 2);
        b = bytes_of(fs::path(w));
    } else if (b.size() >= 3 && at(0) == 0xEF && at(1) == 0xBB && at(2) == 0xBF) {
        b.erase(0, 3);
    }
    std::vector<std::string> out;
    for (std::size_t i = 0; i <= b.size();) {
        auto e = b.find('\n', i);
        if (e == std::string::npos) e = b.size();
        std::string l = b.substr(i, e - i);
        while (!l.empty() && (l.back() == '\r' || l.back() == ' ' || l.back() == '\t')) l.pop_back();
        out.push_back(std::move(l));
        i = e + 1;
    }
    return out;
}
bool write_lines(const fs::path& file, const std::vector<std::string>& lines) {
    std::error_code ec;
    fs::create_directories(file.parent_path(), ec);
    std::ofstream f(file, std::ios::binary | std::ios::trunc);
    for (const auto& l : lines) f << l << "\r\n";
    return static_cast<bool>(f);
}

fs::path beside(const fs::path& texture, const char* folder) {
    if (texture.empty()) return {};
    std::error_code ec;
    const fs::path dir = texture.parent_path() / folder;
    for (const fs::path& name : {texture.filename(), fs::path(texture.stem().native() + L".dds"), fs::path(texture.stem().native() + L".tga"),
                                 fs::path(texture.stem().native() + L".bmp")})
        if (fs::is_regular_file(dir / name, ec)) return dir / name;
    return {};
}

bool write_o3d(const fs::path& file, const std::vector<o3d::Vertex>& v, const std::vector<o3d::TriangleU32>& t,
               const std::vector<o3d::Material>& mats, const o3d::TransformBlock* axes) {
    if (v.empty() || t.empty() || mats.empty()) return false;
    std::error_code ec;
    fs::create_directories(file.parent_path(), ec);
    std::ofstream out(file, std::ios::binary | std::ios::trunc);
    const auto put = [&](const void* p, std::size_t n) { out.write(static_cast<const char*>(p), static_cast<std::streamsize>(n)); };
    const bool wide = v.size() > 65535u;
    const std::uint16_t magic = o3d::kMagic;
    const std::uint32_t key = o3d::kNoEncryption, nv = static_cast<std::uint32_t>(v.size()), nt = static_cast<std::uint32_t>(t.size());
    const std::uint16_t nm = static_cast<std::uint16_t>(mats.size());
    put(&magic, 2);
    out.put(4); // the version, and whether the indices are long
    out.put(wide ? 1 : 0);
    put(&key, 4);
    out.put(static_cast<char>(o3d::kChunkVertices));
    put(&nv, 4);
    put(v.data(), v.size() * sizeof(o3d::Vertex));
    out.put(static_cast<char>(o3d::kChunkTriangles));
    put(&nt, 4);
    if (wide) {
        put(t.data(), t.size() * sizeof(o3d::TriangleU32));
    } else {
        for (const auto& q : t) {
            const o3d::TriangleU16 s{static_cast<std::uint16_t>(q.i0), static_cast<std::uint16_t>(q.i1), static_cast<std::uint16_t>(q.i2), q.material};
            put(&s, sizeof(s));
        }
    }
    out.put(static_cast<char>(o3d::kChunkMaterials));
    put(&nm, 2);
    for (const auto& m : mats) {
        put(&m.fixed, sizeof(m.fixed));
        const auto n = (std::min)(m.texture.size(), static_cast<std::size_t>(255));
        out.put(static_cast<char>(static_cast<std::uint8_t>(n)));
        put(m.texture.data(), n);
    }
    if (axes) {
        out.put(static_cast<char>(o3d::kChunkTransform));
        put(axes, sizeof(*axes));
    }
    return static_cast<bool>(out);
}

bool Room::open(const fs::path& folder, const std::string& name) {
    std::error_code ec;
    fs::create_directories(folder, ec);
    for (int k = 1; k < 1000; ++k) {
        last = folder / (k == 1 ? name : name + "_" + std::to_string(k));
        part = last;
        part += ".parte";
        if (fs::exists(last, ec) || fs::exists(part, ec)) continue;
        return open_ = fs::create_directory(part, ec);
    }
    return false;
}
bool Room::close() {
    std::error_code ec;
    for (int k = 0; k < 10; ++k) { // (an antivirus still reading what was written)
        fs::rename(part, last, ec);
        if (!ec) return open_ = false, true;
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
    return false;
}
Room::~Room() {
    std::error_code ec;
    if (open_) fs::remove_all(part, ec);
}

void Carrier::count(const fs::path& written) {
    std::error_code ec;
    ++files;
    if (const auto n = fs::file_size(written, ec); !ec) bytes += n;
}
bool Carrier::copy(const fs::path& a, const fs::path& b) {
    std::error_code ec;
    fs::create_directories(b.parent_path(), ec);
    std::ifstream in(a, std::ios::binary); // (its own times and attributes: a read-only original must not make a read-only copy)
    std::ofstream out(b, std::ios::binary | std::ios::trunc);
    if (!in || !out) return !(failed = true);
    if (in.peek() != std::ifstream::traits_type::eof()) out << in.rdbuf();
    out.close();
    if (!out) return !(failed = true);
    count(b);
    return true;
}
std::string Carrier::free_name(const std::string& sub, const std::string& want) {
    const auto dot = want.find_last_of('.');
    const std::string stem = want.substr(0, dot), ext = dot == std::string::npos ? "" : want.substr(dot);
    // (textures by their stem: x.bmp and x.dds are the same one for OMSI)
    const auto id = [&](const std::string& s) { return lower(sub) + "\\" + lower(s) + (lower(sub) == "texture" ? "" : lower(ext)); };
    for (int k = 1;; ++k) {
        const std::string s = k == 1 ? stem : stem + "_" + std::to_string(k);
        if (taken_.insert(id(s)).second) return s + ext;
    }
}
std::optional<std::string> Carrier::texture(const fs::path& src, const std::string& said) {
    const auto named = file_part(said);
    const auto dot = named.find_last_of('.');
    const std::string ext = dot == std::string::npos ? "" : named.substr(dot);
    const fs::path key = key_of(src);
    if (const auto it = textures_.find(key); it != textures_.end()) return it->second + ext;
    if (const fs::path game = key_of(omsi_ / "texture"); !omsi_.empty() && key.parent_path() == game) return said; // the game's own: found from anywhere
    const std::string stem = free_name("texture", bytes_of(src.stem()));
    textures_[key] = stem;
    const fs::path to = to_ / "texture", as = path_of(stem);
    const auto name = [&](const fs::path& f) { return fs::path(as.native() + f.extension().native()); };
    if (!copy(src, to / name(src))) return std::nullopt;
    std::error_code ec;
    for (const char* s : kSeasons)
        if (const auto f = beside(src, s); !f.empty()) (void)copy(f, to / s / name(f));
    if (const auto f = beside(src, "night"); !f.empty()) (void)copy(f, to / "night" / name(f));
    // what goes with the picture: kind of ground, and the relief made here or for openOMSI
    for (const fs::path& orig : {src.filename(), path_of(named)}) {
        fs::path cfg = src.parent_path() / orig;
        cfg += ".cfg";
        fs::path out = to / fs::path(as.native() + orig.extension().native());
        out += ".cfg";
        if (fs::is_regular_file(cfg, ec) && !fs::exists(out, ec)) (void)copy(cfg, out);
    }
    for (int m = 0; m < material::kMapCount; ++m)
        for (const wchar_t* e : {L".png", L".dds"}) {
            const fs::path f = src.parent_path() / (src.stem().native() + fs::path(material::map_suffix(m)).native() + e);
            if (fs::is_regular_file(f, ec)) (void)copy(f, to / (as.native() + fs::path(material::map_suffix(m)).native() + e));
        }
    return stem + ext;
}
fs::path Carrier::file(const fs::path& src, const fs::path& base) {
    const fs::path key = key_of(src);
    if (const auto it = files_.find(key); it != files_.end()) return it->second;
    fs::path rel = src.lexically_normal().lexically_relative(base.lexically_normal());
    if (rel.empty() || *rel.begin() == "..") rel = fs::path("otros") / src.filename();
    const std::string sub = bytes_of(rel.parent_path()), name = free_name(sub, bytes_of(rel.filename()));
    const fs::path to = rel.parent_path() / path_of(name);
    files_[key] = to;
    const std::string ext = lower(bytes_of(src.extension()));
    if (ext == ".cfg" || ext == ".txt") { // (a sound.cfg names its sounds)
        std::vector<Line> lines;
        for (auto& l : read_lines(src)) lines.push_back({std::move(l), false});
        const auto out = carry(lines, src, base);
        if (!write_lines(to_ / to, out)) return failed = true, fs::path{};
        count(to_ / to);
        return to;
    }
    return copy(src, to_ / to) ? to : fs::path{};
}
std::vector<std::string> Carrier::carry(const std::vector<Line>& lines, const fs::path& from, const fs::path& base) {
    static const std::set<std::string> pictures{".bmp", ".tga", ".jpg", ".jpeg", ".png", ".dds"},
        others{".o3d", ".x", ".osc", ".txt", ".cfg", ".wav", ".ogg", ".mp3"};
    std::vector<std::string> out;
    out.reserve(lines.size());
    std::error_code ec;
    for (const auto& [text, ready] : lines) {
        out.push_back(text);
        const std::string said = trimmed(text);
        const auto dot = said.find_last_of('.');
        if (ready || dot == std::string::npos || said.front() == '[' || said.size() > 200) continue;
        const std::string ext = lower(said.substr(dot));
        if (pictures.count(ext)) {
            if (const auto f = gfx::dx12::resolve_texture_path_day(base / "x.sco", said, omsi_))
                if (const auto n = texture(*f, said)) out.back() = *n;
            continue;
        }
        if (!others.count(ext) || said.find_first_of("\"<>|*?") != std::string::npos) continue;
        for (const fs::path& root : {from.parent_path(), base, base / "model", base / "script", base / "sound"}) {
            const fs::path f = (root / path_of(said)).lexically_normal();
            if (!fs::is_regular_file(f, ec)) continue;
            const fs::path to = file(f, base);
            if (to.empty()) break;
            fs::path at = root.lexically_normal().lexically_relative(base.lexically_normal()); // that folder, in the copy
            if (at.empty() || *at.begin() == "..") at = files_.count(key_of(from)) ? files_[key_of(from)].parent_path() : fs::path(".");
            const std::string now = bytes_of(to.lexically_normal().lexically_relative(at.lexically_normal()));
            if (lower(now) != lower(bytes_of(path_of(said).lexically_normal()))) out.back() = now;
            break;
        }
    }
    return out;
}

} // namespace detail

std::string plain_name(const std::string& s) {
    static const std::pair<const char*, char> k[] = {{"á", 'a'}, {"é", 'e'}, {"í", 'i'}, {"ó", 'o'}, {"ú", 'u'}, {"ü", 'u'}, {"ñ", 'n'}, {"ç", 'c'}, {"ã", 'a'},
                                                     {"ö", 'o'}, {"ä", 'a'}, {"à", 'a'}, {"è", 'e'}, {"ő", 'o'}, {"ű", 'u'}, {"Á", 'A'}, {"É", 'E'}, {"Í", 'I'},
                                                     {"Ó", 'O'}, {"Ú", 'U'}, {"Ñ", 'N'}, {"Ö", 'O'}, {"Ä", 'A'}, {"Ü", 'U'}, {"ß", 's'}};
    std::string o;
    for (std::size_t i = 0; i < s.size();) {
        const auto c = static_cast<unsigned char>(s[i]);
        if (c < 128) {
            o += std::isalnum(c) || c == '-' ? static_cast<char>(c) : '_';
            ++i;
            continue;
        }
        for (const auto& [from, t] : k)
            if (s.compare(i, 2, from) == 0) o += t;
        for (++i; i < s.size() && (static_cast<unsigned char>(s[i]) & 0xC0) == 0x80;) ++i;
    }
    while (!o.empty() && o.back() == '_') o.pop_back();
    while (!o.empty() && o.front() == '_') o.erase(0, 1);
    if (o.size() > 50) o.resize(50);
    return o;
}

const char* why_text(Why w) {
    switch (w) {
    case Why::none: return "";
    case Why::x_model: return "la malla es un .x";
    case Why::locked: return "la malla está cifrada por su autor";
    case Why::skinned: return "la malla se deforma con huesos";
    case Why::no_texture: return "es sólo un color, sin textura";
    case Why::missing: return "falta la textura o no se puede leer";
    case Why::script: return "un script le cambia la textura";
    case Why::text: return "muestra un texto";
    case Why::moves: return "un script le mueve la textura";
    case Why::mask: return "usa una segunda imagen (máscara o relieve) con las mismas UV";
    case Why::paint: return "es una pintura que se elige";
    case Why::ground: return "la textura dice qué tipo de piso es";
    case Why::repeats: return "repite la textura demasiadas veces";
    case Why::bad_uv: return "tiene UV rotas";
    case Why::unsure: return "tiene dos materiales para la misma textura";
    case Why::chosen: return "la dejaste afuera";
    case Why::clash: return "otra textura se llama igual";
    }
    return "";
}

// ---------------------------------------------------------------- pictures

static Picture halved(const Picture& a) {
    Picture o;
    o.w = (std::max)(1, a.w / 2), o.h = (std::max)(1, a.h / 2);
    o.rgba.resize(static_cast<std::size_t>(o.w) * static_cast<std::size_t>(o.h) * 4);
    const auto at = [&](int x, int y) { return &a.rgba[(static_cast<std::size_t>((std::min)(y, a.h - 1)) * static_cast<std::size_t>(a.w) + static_cast<std::size_t>((std::min)(x, a.w - 1))) * 4]; };
    for (int y = 0; y < o.h; ++y)
        for (int x = 0; x < o.w; ++x) {
            const std::uint8_t *p = at(2 * x, 2 * y), *q = at(2 * x + 1, 2 * y), *r = at(2 * x, 2 * y + 1), *s = at(2 * x + 1, 2 * y + 1);
            std::uint8_t* d = &o.rgba[(static_cast<std::size_t>(y) * static_cast<std::size_t>(o.w) + static_cast<std::size_t>(x)) * 4];
            for (int c = 0; c < 4; ++c) d[c] = static_cast<std::uint8_t>((p[c] + q[c] + r[c] + s[c] + 2) / 4);
        }
    return o;
}

PicturePtr Pictures::get(const fs::path& file) {
    if (file.empty()) return nullptr;
    const fs::path key = key_of(file);
    {
        std::lock_guard<std::mutex> lk(mu_);
        for (std::size_t i = kept_.size(); i-- > 0;)
            if (kept_[i].file == key) {
                std::rotate(kept_.begin() + static_cast<std::ptrdiff_t>(i), kept_.begin() + static_cast<std::ptrdiff_t>(i) + 1, kept_.end());
                return kept_.back().pic;
            }
    }
    auto img = gfx::dx12::load_image_cpu_rgba(file);
    if (!img || !img->width || !img->height || img->rgba.size() < static_cast<std::size_t>(img->width) * img->height * 4) return nullptr;
    auto p = std::make_shared<Picture>();
    p->w = static_cast<int>(img->width), p->h = static_cast<int>(img->height);
    p->rgba = std::move(img->rgba);
    while (longest_ > 0 && (std::max)(p->w, p->h) > longest_ && (std::min)(p->w, p->h) > 4) *p = halved(*p);
    std::lock_guard<std::mutex> lk(mu_);
    bytes_ += p->rgba.size();
    kept_.push_back({key, p});
    while (bytes_ > most_ && kept_.size() > 1) bytes_ -= kept_.front().pic->rgba.size(), kept_.erase(kept_.begin());
    return p;
}

namespace {

// Another size: the mean of what each pixel covers, or (larger) a smooth curve through the pixels. The edges join, as OMSI repeats it.
Picture resized(const Picture& a, int w, int h) {
    if (a.w == w && a.h == h) return a;
    const auto one = [](const Picture& in, int n, bool wide) { // one direction at a time
        const int from = wide ? in.w : in.h, other = wide ? in.h : in.w;
        Picture o;
        o.w = wide ? n : in.w, o.h = wide ? in.h : n;
        o.rgba.resize(static_cast<std::size_t>(o.w) * static_cast<std::size_t>(o.h) * 4);
        const float k = static_cast<float>(from) / static_cast<float>(n);
        std::vector<std::pair<int, float>> w8;
        for (int i = 0; i < n; ++i) {
            w8.clear();
            if (k > 1.f) {
                const float a0 = static_cast<float>(i) * k, a1 = a0 + k;
                for (int x = static_cast<int>(a0); x < from && static_cast<float>(x) < a1; ++x)
                    w8.push_back({x, ((std::min)(a1, static_cast<float>(x) + 1.f) - (std::max)(a0, static_cast<float>(x))) / k});
            } else {
                const float x = (static_cast<float>(i) + 0.5f) * k - 0.5f;
                const int x0 = static_cast<int>(std::floor(x));
                const float f = x - static_cast<float>(x0);
                const float c[4] = {-0.5f * f + f * f - 0.5f * f * f * f, 1.f - 2.5f * f * f + 1.5f * f * f * f, 0.5f * f + 2.f * f * f - 1.5f * f * f * f, -0.5f * f * f + 0.5f * f * f * f};
                for (int q = 0; q < 4; ++q) w8.push_back({((x0 - 1 + q) % from + from) % from, c[q]});
            }
            for (int j = 0; j < other; ++j) {
                float s[4]{};
                for (const auto& [x, g] : w8) {
                    const std::uint8_t* p = &in.rgba[(static_cast<std::size_t>(wide ? j : x) * static_cast<std::size_t>(in.w) + static_cast<std::size_t>(wide ? x : j)) * 4];
                    for (int c = 0; c < 4; ++c) s[c] += g * static_cast<float>(p[c]);
                }
                std::uint8_t* d = &o.rgba[(static_cast<std::size_t>(wide ? j : i) * static_cast<std::size_t>(o.w) + static_cast<std::size_t>(wide ? i : j)) * 4];
                for (int c = 0; c < 4; ++c) d[c] = static_cast<std::uint8_t>((std::clamp)(s[c] + 0.5f, 0.f, 255.f));
            }
        }
        return o;
    };
    return one(one(a, w, true), h, false);
}

void sample(const Picture& p, float x, float y, float out[4]) { // between its pixels, clear outside
    const int x0 = static_cast<int>(std::floor(x)), y0 = static_cast<int>(std::floor(y));
    const float fx = x - static_cast<float>(x0), fy = y - static_cast<float>(y0);
    out[0] = out[1] = out[2] = out[3] = 0.f;
    float all = 0.f;
    for (int j = 0; j < 2; ++j)
        for (int i = 0; i < 2; ++i) {
            const int X = x0 + i, Y = y0 + j;
            if (X < 0 || Y < 0 || X >= p.w || Y >= p.h) continue;
            const float g = (i ? fx : 1.f - fx) * (j ? fy : 1.f - fy);
            const std::uint8_t* c = &p.rgba[(static_cast<std::size_t>(Y) * static_cast<std::size_t>(p.w) + static_cast<std::size_t>(X)) * 4];
            const float a = g * static_cast<float>(c[3]) / 255.f;
            for (int k = 0; k < 3; ++k) out[k] += a * static_cast<float>(c[k]) / 255.f;
            all += a;
        }
    if (all > 1e-4f)
        for (int k = 0; k < 3; ++k) out[k] /= all;
    out[3] = all;
}

// Words in Segoe UI, just as big as they are.
Picture words(const std::string& utf8, const float colour[3], bool bold) {
    Picture o;
    const int n = MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0);
    if (n <= 0) return o;
    std::wstring w(static_cast<std::size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), w.data(), n);
    HDC dc = CreateCompatibleDC(nullptr);
    HFONT font = CreateFontW(-96, 0, 0, 0, bold ? FW_BOLD : FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, DEFAULT_PITCH, L"Segoe UI");
    const HGDIOBJ old_font = SelectObject(dc, font);
    RECT r{};
    DrawTextW(dc, w.c_str(), n, &r, DT_CALCRECT | DT_CENTER | DT_NOPREFIX);
    const int W = (std::clamp)(static_cast<int>(r.right) + 8, 1, 8192), H = (std::clamp)(static_cast<int>(r.bottom), 1, 4096);
    BITMAPINFO bi{};
    bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
    bi.bmiHeader.biWidth = W, bi.bmiHeader.biHeight = -H, bi.bmiHeader.biPlanes = 1, bi.bmiHeader.biBitCount = 32;
    void* px = nullptr;
    if (HBITMAP bmp = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &px, nullptr, 0); bmp && px) {
        const HGDIOBJ old = SelectObject(dc, bmp);
        std::memset(px, 0, static_cast<std::size_t>(W) * static_cast<std::size_t>(H) * 4);
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, RGB(255, 255, 255));
        RECT in{4, 0, W - 4, H};
        DrawTextW(dc, w.c_str(), n, &in, DT_CENTER | DT_NOPREFIX);
        GdiFlush();
        o.w = W, o.h = H;
        o.rgba.resize(static_cast<std::size_t>(W) * static_cast<std::size_t>(H) * 4);
        const auto* s = static_cast<const std::uint8_t*>(px);
        for (std::size_t i = 0; i < o.rgba.size(); i += 4) {
            for (std::size_t c = 0; c < 3; ++c) o.rgba[i + c] = static_cast<std::uint8_t>((std::clamp)(colour[c], 0.f, 1.f) * 255.f + 0.5f);
            o.rgba[i + 3] = s[i + 1];
        }
        SelectObject(dc, old);
        DeleteObject(bmp);
    }
    SelectObject(dc, old_font);
    DeleteObject(font);
    DeleteDC(dc);
    return o;
}

float hash01(int x, int y, int seed) {
    std::uint32_t h = static_cast<std::uint32_t>(x) * 374761393u + static_cast<std::uint32_t>(y) * 668265263u + static_cast<std::uint32_t>(seed) * 2246822519u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return static_cast<float>((h ^ (h >> 16)) & 0xFFFFFFu) / 16777215.f;
}
// Soft spots, `cells` across the texture; its edges join.
float spots(float u, float v, int cells, int seed) {
    const float x = u * static_cast<float>(cells), y = v * static_cast<float>(cells);
    const int x0 = static_cast<int>(std::floor(x)), y0 = static_cast<int>(std::floor(y));
    float fx = x - static_cast<float>(x0), fy = y - static_cast<float>(y0);
    fx = fx * fx * (3.f - 2.f * fx), fy = fy * fy * (3.f - 2.f * fy);
    const auto at = [&](int i, int j) { return hash01(((x0 + i) % cells + cells) % cells, ((y0 + j) % cells + cells) % cells, seed); };
    return (at(0, 0) * (1 - fx) + at(1, 0) * fx) * (1 - fy) + (at(0, 1) * (1 - fx) + at(1, 1) * fx) * fy;
}

} // namespace

void Place::apply(float& uu, float& vv) const {
    if (shaped()) {
        float x = (uu - 0.5f) / (std::max)(size, 0.01f), y = (vv - 0.5f) / (std::max)(size, 0.01f);
        const float a = turn * 0.01745329252f, c = std::cos(a), s = std::sin(a);
        const float X = x * c + y * s, Y = -x * s + y * c;
        uu = (flip_u ? -X : X) + 0.5f, vv = (flip_v ? -Y : Y) + 0.5f;
    }
    uu -= u, vv -= v;
}

Picture apply(const Picture& was, const Edit& e, Pictures& files, int longest) {
    Picture p = was;
    const auto fit = [&](int w, int h) { // the size to work at
        const int k = (std::max)(w, h);
        return longest > 0 && k > longest ? std::pair<int, int>{(std::max)(1, w * longest / k), (std::max)(1, h * longest / k)} : std::pair<int, int>{w, h};
    };
    if (!e.replace.empty())
        if (const auto other = files.get(e.replace)) {
            const auto [w, h] = fit(other->w, other->h);
            Picture now = resized(*other, w, h);
            if (e.keep_alpha && was.ok()) {
                const Picture a = resized(was, w, h);
                for (std::size_t i = 3; i < now.rgba.size(); i += 4) now.rgba[i] = a.rgba[i];
            }
            p = std::move(now);
        }
    if (!p.ok()) return p;
    {
        int w = p.w, h = p.h;
        if (e.enlarge > 1) {
            const int k = (std::min)(e.enlarge, (std::max)(1, 4096 / (std::max)(w, h)));
            w *= k, h *= k;
        }
        const auto [fw, fh] = fit(w, h);
        if (fw != p.w || fh != p.h) p = resized(p, fw, fh);
    }
    const auto n = static_cast<std::size_t>(p.w) * static_cast<std::size_t>(p.h);
    if (e.sharpen > 0.f) {
        const Picture s = p;
        const auto at = [&](int x, int y, int c) { return static_cast<int>(s.rgba[(static_cast<std::size_t>((y + s.h) % s.h) * static_cast<std::size_t>(s.w) + static_cast<std::size_t>((x + s.w) % s.w)) * 4 + static_cast<std::size_t>(c)]); };
        for (int y = 0; y < p.h; ++y)
            for (int x = 0; x < p.w; ++x)
                for (int c = 0; c < 3; ++c) {
                    const float mean = static_cast<float>(at(x - 1, y - 1, c) + 2 * at(x, y - 1, c) + at(x + 1, y - 1, c) + 2 * at(x - 1, y, c) + 4 * at(x, y, c) + 2 * at(x + 1, y, c) + at(x - 1, y + 1, c) + 2 * at(x, y + 1, c) + at(x + 1, y + 1, c)) / 16.f;
                    const float v = static_cast<float>(at(x, y, c));
                    p.rgba[(static_cast<std::size_t>(y) * static_cast<std::size_t>(p.w) + static_cast<std::size_t>(x)) * 4 + static_cast<std::size_t>(c)] = static_cast<std::uint8_t>((std::clamp)(v + (v - mean) * 2.f * e.sharpen, 0.f, 255.f));
                }
    }
    if (e.tone() || e.grain > 0.f || e.dirt > 0.f) {
        const float a = e.hue * 0.01745329252f, ca = std::cos(a), sa = std::sin(a);
        const auto luma = [](const float* c) { return 0.299f * c[0] + 0.587f * c[1] + 0.114f * c[2]; };
        const float oy = luma(e.only_colour), ob = e.only_colour[2] - oy, orr = e.only_colour[0] - oy;
        for (std::size_t i = 0; i < n; ++i) {
            std::uint8_t* q = &p.rgba[i * 4];
            float c[3] = {static_cast<float>(q[0]) / 255.f, static_cast<float>(q[1]) / 255.f, static_cast<float>(q[2]) / 255.f};
            if (e.tone()) {
                float t[3];
                const float y = luma(c);
                const float I = 0.596f * c[0] - 0.274f * c[1] - 0.322f * c[2], Q = 0.211f * c[0] - 0.523f * c[1] + 0.312f * c[2]; // turned about the grey axis
                const float i2 = (I * ca - Q * sa) * e.saturation, q2 = (I * sa + Q * ca) * e.saturation;
                t[0] = y + 0.956f * i2 + 0.621f * q2, t[1] = y - 0.272f * i2 - 0.647f * q2, t[2] = y - 1.106f * i2 + 1.703f * q2;
                for (int k = 0; k < 3; ++k) {
                    t[k] = (t[k] - 0.5f) * e.contrast + 0.5f;
                    t[k] = e.light >= 0.f ? t[k] + (1.f - t[k]) * e.light : t[k] * (1.f + e.light);
                }
                if (e.tint_amount > 0.f) {
                    const float l = (std::clamp)(luma(t), 0.f, 1.f), ty = (std::max)(0.15f, luma(e.tint));
                    for (int k = 0; k < 3; ++k) { // the colour, as light or dark as it was
                        const float in = l <= ty ? e.tint[k] * l / ty : e.tint[k] + (1.f - e.tint[k]) * (l - ty) / (std::max)(0.01f, 1.f - ty);
                        t[k] += (in - t[k]) * e.tint_amount;
                    }
                }
                float w = 1.f;
                if (e.only) {
                    const float dy = (y - oy) * 0.45f, db = c[2] - y - ob, dr = c[0] - y - orr;
                    const float d = std::sqrt(dy * dy + db * db + dr * dr), r = (std::max)(0.01f, e.only_range);
                    w = 1.f - (std::clamp)((d - r * 0.7f) / (r * 0.6f), 0.f, 1.f);
                }
                for (int k = 0; k < 3; ++k) c[k] += (t[k] - c[k]) * w;
            }
            const int x = static_cast<int>(i % static_cast<std::size_t>(p.w)), y = static_cast<int>(i / static_cast<std::size_t>(p.w));
            const float u = (static_cast<float>(x) + 0.5f) / static_cast<float>(p.w), v = (static_cast<float>(y) + 0.5f) / static_cast<float>(p.h);
            if (e.grain > 0.f) {
                const float g = (spots(u, v, 512, 1) + spots(u, v, 180, 2) - 1.f) * 0.35f * e.grain;
                for (float& k : c) k += g;
            }
            if (e.dirt > 0.f) { // blotches, and streaks that run down
                const float b = 0.55f * spots(u, v, 5, 3) + 0.3f * spots(u, v, 13, 4) + 0.15f * spots(u, v, 47, 5);
                const float s = spots(u, v * 0.12f + 0.4f, 60, 6) * spots(u, v, 4, 7);
                const float k = (std::clamp)((b - 0.42f) * 2.2f, 0.f, 1.f) * 0.75f + s * 0.5f;
                const float g = (std::clamp)(k * e.dirt, 0.f, 0.9f), mud[3] = {0.20f, 0.17f, 0.13f};
                for (int q3 = 0; q3 < 3; ++q3) c[q3] += (mud[q3] * (0.5f + c[q3]) - c[q3]) * g;
            }
            for (int k = 0; k < 3; ++k) q[k] = static_cast<std::uint8_t>((std::clamp)(c[k], 0.f, 1.f) * 255.f + 0.5f);
        }
    }
    for (const Layer& l : e.layers) {
        Picture own;
        PicturePtr kept;
        if (!l.text.empty()) own = words(l.text, l.colour, l.bold);
        else if (!l.file.empty()) kept = files.get(l.file);
        const Picture* s = kept ? kept.get() : &own;
        if (!s->ok() || l.size <= 0.f) continue;
        const float W = l.size * static_cast<float>(p.w), H = W * static_cast<float>(s->h) / static_cast<float>(s->w);
        while (static_cast<float>(s->w) > 2.f * W && s->w > 2 && s->h > 2) own = halved(*s), s = &own; // (shrunk by halves: no loose pixels)
        const float a = l.turn * 0.01745329252f, ca = std::cos(a), sa = std::sin(a);
        const float cx = l.x * static_cast<float>(p.w), cy = l.y * static_cast<float>(p.h);
        const float rx = 0.5f * (std::fabs(W * ca) + std::fabs(H * sa)) + 1.f, ry = 0.5f * (std::fabs(W * sa) + std::fabs(H * ca)) + 1.f;
        for (int y = (std::max)(0, static_cast<int>(cy - ry)); y < (std::min)(p.h, static_cast<int>(cy + ry) + 1); ++y)
            for (int x = (std::max)(0, static_cast<int>(cx - rx)); x < (std::min)(p.w, static_cast<int>(cx + rx) + 1); ++x) {
                const float dx = static_cast<float>(x) + 0.5f - cx, dy = static_cast<float>(y) + 0.5f - cy;
                const float lx = (dx * ca + dy * sa) / W + 0.5f, ly = (-dx * sa + dy * ca) / H + 0.5f;
                float c[4];
                sample(*s, lx * static_cast<float>(s->w) - 0.5f, ly * static_cast<float>(s->h) - 0.5f, c);
                const float k = c[3] * (std::clamp)(l.opacity, 0.f, 1.f);
                if (k <= 0.f) continue;
                std::uint8_t* d = &p.rgba[(static_cast<std::size_t>(y) * static_cast<std::size_t>(p.w) + static_cast<std::size_t>(x)) * 4];
                for (int q = 0; q < 3; ++q) {
                    const float b = static_cast<float>(d[q]) / 255.f;
                    const float in = l.mode == 1 ? b * c[q] : l.mode == 2 ? 1.f - (1.f - b) * (1.f - c[q]) : c[q];
                    d[q] = static_cast<std::uint8_t>((std::clamp)(b + (in - b) * k, 0.f, 1.f) * 255.f + 0.5f);
                }
            }
    }
    return p;
}

// ---------------------------------------------------------------- .dds and .tga

namespace {

// A block's colours on a line through their mean, and its two ends.
void colour_block(const std::uint8_t px[16][4], std::uint8_t* o) {
    float b[16][3], mid[3]{}, cov[6]{};
    for (int i = 0; i < 16; ++i)
        for (int k = 0; k < 3; ++k) b[i][k] = static_cast<float>(px[i][k]), mid[k] += b[i][k] / 16.f;
    for (const auto& p : b) {
        const float d[3] = {p[0] - mid[0], p[1] - mid[1], p[2] - mid[2]};
        cov[0] += d[0] * d[0], cov[1] += d[0] * d[1], cov[2] += d[0] * d[2], cov[3] += d[1] * d[1], cov[4] += d[1] * d[2], cov[5] += d[2] * d[2];
    }
    float a[3] = {1, 1, 1};
    for (int i = 0; i < 5; ++i) {
        const float v[3] = {cov[0] * a[0] + cov[1] * a[1] + cov[2] * a[2], cov[1] * a[0] + cov[3] * a[1] + cov[4] * a[2], cov[2] * a[0] + cov[4] * a[1] + cov[5] * a[2]};
        const float n = (std::max)({std::fabs(v[0]), std::fabs(v[1]), std::fabs(v[2])});
        if (n < 1e-4f) break;
        for (int k = 0; k < 3; ++k) a[k] = v[k] / n;
    }
    const float l2 = a[0] * a[0] + a[1] * a[1] + a[2] * a[2];
    float lo = 1e9f, hi = -1e9f;
    for (const auto& p : b) {
        const float t = ((p[0] - mid[0]) * a[0] + (p[1] - mid[1]) * a[1] + (p[2] - mid[2]) * a[2]) / l2;
        lo = (std::min)(lo, t), hi = (std::max)(hi, t);
    }
    const auto to565 = [](const float* c) {
        const auto q = [](float v, float m) { return static_cast<int>((std::clamp)(v, 0.f, 255.f) * m / 255.f + 0.5f); };
        return static_cast<std::uint16_t>(q(c[0], 31.f) << 11 | q(c[1], 63.f) << 5 | q(c[2], 31.f));
    };
    const auto from565 = [](std::uint16_t v, float* c) {
        const int r = v >> 11, g = v >> 5 & 63, bl = v & 31;
        c[0] = static_cast<float>(r << 3 | r >> 2), c[1] = static_cast<float>(g << 2 | g >> 4), c[2] = static_cast<float>(bl << 3 | bl >> 2);
    };
    std::uint32_t best_bits = 0;
    std::uint16_t best0 = 0, best1 = 0;
    float best_err = 1e30f;
    // (the ends as they are, for blocks that came out of one of these files, and a little inside for the rest)
    for (const float in : {0.f, (hi - lo) / 32.f}) {
        float c[4][3];
        for (int k = 0; k < 3; ++k) c[0][k] = mid[k] + a[k] * (hi - in), c[1][k] = mid[k] + a[k] * (lo + in);
        std::uint16_t e0 = to565(c[0]), e1 = to565(c[1]);
        if (e0 < e1) std::swap(e0, e1);
        from565(e0, c[0]), from565(e1, c[1]);
        for (int k = 0; k < 3; ++k) c[2][k] = (2 * c[0][k] + c[1][k]) / 3.f, c[3][k] = (c[0][k] + 2 * c[1][k]) / 3.f;
        std::uint32_t bits = 0;
        float err = 0.f;
        for (int i = 0; i < 16; ++i) {
            int best = 0;
            float least = 1e9f;
            for (int q = 0; q < (e0 == e1 ? 1 : 4); ++q) {
                const float x = b[i][0] - c[q][0], y = b[i][1] - c[q][1], z = b[i][2] - c[q][2];
                if (const float d = x * x + y * y + z * z; d < least) least = d, best = q;
            }
            err += least;
            bits |= static_cast<std::uint32_t>(best) << (2 * i);
        }
        if (err < best_err) best_err = err, best_bits = bits, best0 = e0, best1 = e1;
    }
    o[0] = static_cast<std::uint8_t>(best0), o[1] = static_cast<std::uint8_t>(best0 >> 8), o[2] = static_cast<std::uint8_t>(best1), o[3] = static_cast<std::uint8_t>(best1 >> 8);
    for (int i = 0; i < 4; ++i) o[4 + i] = static_cast<std::uint8_t>(best_bits >> (8 * i));
}
void alpha_block(const std::uint8_t px[16][4], std::uint8_t* o) {
    int lo = 255, hi = 0, lo2 = 255, hi2 = 0; // (the second pair: without the wholly clear and the wholly solid)
    for (int i = 0; i < 16; ++i) {
        const int a = px[i][3];
        lo = (std::min)(lo, a), hi = (std::max)(hi, a);
        if (a != 0 && a != 255) lo2 = (std::min)(lo2, a), hi2 = (std::max)(hi2, a);
    }
    const bool six = lo2 <= hi2 && (lo == 0 || hi == 255);
    const int a0 = six ? lo2 : hi, a1 = six ? hi2 : lo;
    int c[8] = {a0, a1};
    if (six) {
        for (int k = 1; k < 5; ++k) c[1 + k] = ((5 - k) * a0 + k * a1) / 5;
        c[6] = 0, c[7] = 255;
    } else {
        for (int k = 1; k < 7; ++k) c[1 + k] = ((7 - k) * a0 + k * a1) / 7;
    }
    o[0] = static_cast<std::uint8_t>(a0), o[1] = static_cast<std::uint8_t>(a1);
    std::uint64_t bits = 0;
    if (hi != lo)
        for (int i = 0; i < 16; ++i) {
            int best = 0, least = 1 << 20;
            for (int q = 0; q < 8; ++q)
                if (const int d = (px[i][3] - c[q]) * (px[i][3] - c[q]); d < least) least = d, best = q;
            bits |= static_cast<std::uint64_t>(best) << (3 * i);
        }
    for (int i = 0; i < 6; ++i) o[2 + i] = static_cast<std::uint8_t>(bits >> (8 * i));
}

} // namespace

bool write_dds(const fs::path& file, const Picture& im, bool alpha) {
    if (!im.ok() || (im.w & 3) || (im.h & 3)) return false;
    const std::size_t block = alpha ? 16 : 8;
    int levels = 1;
    while ((im.w | im.h) >> levels) ++levels;
    std::uint32_t h[32]{};
    h[0] = 0x20534444, h[1] = 124, h[2] = 0xA1007; // caps, height, width, pixel format, smaller versions, size
    h[3] = static_cast<std::uint32_t>(im.h), h[4] = static_cast<std::uint32_t>(im.w);
    h[5] = static_cast<std::uint32_t>(static_cast<std::size_t>(im.w / 4) * static_cast<std::size_t>(im.h / 4) * block), h[7] = static_cast<std::uint32_t>(levels);
    h[19] = 32, h[20] = 4, h[21] = alpha ? 0x35545844 : 0x31545844; // "DXT5", "DXT1"
    h[27] = 0x401008;
    std::error_code ec;
    fs::create_directories(file.parent_path(), ec);
    std::ofstream o(file, std::ios::binary | std::ios::trunc);
    o.write(reinterpret_cast<const char*>(h), sizeof(h));
    Picture less;
    for (const Picture* p = &im;;) {
        const int bw = (std::max)(1, (p->w + 3) / 4), bh = (std::max)(1, (p->h + 3) / 4);
        std::vector<std::uint8_t> out(static_cast<std::size_t>(bw) * static_cast<std::size_t>(bh) * block);
        const auto rows = [&](int from, int to) {
            for (int y = from; y < to; ++y)
                for (int x = 0; x < bw; ++x) {
                    std::uint8_t px[16][4];
                    for (int i = 0; i < 16; ++i) {
                        const int X = (std::min)(x * 4 + i % 4, p->w - 1), Y = (std::min)(y * 4 + i / 4, p->h - 1);
                        std::memcpy(px[i], &p->rgba[(static_cast<std::size_t>(Y) * static_cast<std::size_t>(p->w) + static_cast<std::size_t>(X)) * 4], 4);
                    }
                    std::uint8_t* d = &out[(static_cast<std::size_t>(y) * static_cast<std::size_t>(bw) + static_cast<std::size_t>(x)) * block];
                    if (alpha) alpha_block(px, d), d += 8;
                    colour_block(px, d);
                }
        };
        const int hands = bw * bh > 4096 ? (std::clamp)(static_cast<int>(std::thread::hardware_concurrency()) / 2, 1, 8) : 1;
        std::vector<std::thread> crew;
        for (int k = 1; k < hands; ++k) crew.emplace_back(rows, bh * k / hands, bh * (k + 1) / hands);
        rows(0, bh / hands);
        for (auto& t : crew) t.join();
        o.write(reinterpret_cast<const char*>(out.data()), static_cast<std::streamsize>(out.size()));
        if (p->w == 1 && p->h == 1) break;
        less = halved(*p);
        p = &less;
    }
    return static_cast<bool>(o);
}

bool write_tga(const fs::path& file, const Picture& p) {
    if (!p.ok() || p.w > 65535 || p.h > 65535) return false;
    std::uint8_t h[18]{};
    h[2] = 2, h[12] = static_cast<std::uint8_t>(p.w), h[13] = static_cast<std::uint8_t>(p.w >> 8), h[14] = static_cast<std::uint8_t>(p.h), h[15] = static_cast<std::uint8_t>(p.h >> 8);
    h[16] = 32, h[17] = 0x28; // 8 bits of alpha, from the top
    std::vector<std::uint8_t> b = p.rgba;
    for (std::size_t i = 0; i + 3 < b.size(); i += 4) std::swap(b[i], b[i + 2]);
    std::ofstream o(file, std::ios::binary | std::ios::trunc);
    o.write(reinterpret_cast<const char*>(h), sizeof(h));
    o.write(reinterpret_cast<const char*>(b.data()), static_cast<std::streamsize>(b.size()));
    return static_cast<bool>(o);
}

// ---------------------------------------------------------------- the object

const Block::Mod* Block::mod(const char* tag) const {
    for (const auto& m : mods)
        if (m.tag == tag) return &m;
    return nullptr;
}

namespace {

// How many lines of its own each modifier of a [matl] has; -1: not one of them. (99: up to a blank)
int values_of(const std::string& tag) {
    static const std::unordered_map<std::string, int> k{
        {"[matl_alpha]", 1},      {"[matl_nozwrite]", 0},  {"[matl_nozcheck]", 0},      {"[matl_nozread]", 0},       {"[matl_nightmap]", 1},  {"[matl_envmap]", 2},
        {"[matl_envmaprealtime]", 2}, {"[matl_envmap_mask]", 1}, {"[matl_bumpmap]", 2}, {"[matl_transmap]", 1},      {"[matl_lightmap]", 2},  {"[matl_allcolor]", 14},
        {"[matl_item]", 0},       {"[matl_freetex]", 2},   {"[matl_zbias]", 1},         {"[matl_texadress_border]", 4}, {"[usetexttexture]", 1}, {"[usescripttexture]", 1},
        {"[texcoordtransx]", 1},  {"[texcoordtransy]", 1}, {"[alphascale]", 1}};
    if (const auto it = k.find(tag); it != k.end()) return it->second;
    return tag.rfind("[matl_", 0) == 0 ? 99 : -1;
}

} // namespace

Object read_object(const fs::path& sco, const fs::path& omsi_root) {
    Object o;
    o.sco = sco;
    o.lines = read_lines(sco);
    const fs::path base = sco.parent_path();
    std::error_code ec;
    if (o.lines.size() < 2) return o.why = "No se pudo leer el .sco.", o;

    float lod = 1.f;
    int lod_index = 0;
    bool any_lod = false;
    Block* cur = nullptr;
    const int n = static_cast<int>(o.lines.size());
    const auto line = [&](int i) { return trimmed(o.lines[static_cast<std::size_t>(i)]); };
    const auto value = [&](int from) { // the next line with something, unless a keyword comes first
        for (int i = from; i < n; ++i)
            if (const auto t = line(i); !t.empty()) return t.front() == '[' ? -1 : i;
        return -1;
    };
    for (int i = 0; i < n; ++i) {
        const std::string& raw = o.lines[static_cast<std::size_t>(i)];
        if (!is_tag(raw)) continue;
        const std::string tag = lower(raw);
        if (tag == "[model]") o.why = "Es un vehículo: su modelo está en un .cfg aparte.";
        else if (tag == "[tree]") o.why = "Es un árbol: no tiene malla.";
        else if (tag == "[ctc]") o.all_textures = true;
        else if (tag == "[ctctexture]") {
            if (const int a = value(i + 1); a >= 0)
                if (const int b = value(a + 1); b >= 0) o.paints.push_back(lower(file_part(line(b))));
        } else if (tag == "[lod]") {
            if (any_lod) ++lod_index;
            any_lod = true;
            const int v = value(i + 1);
            lod = v >= 0 ? std::strtof(line(v).c_str(), nullptr) : 0.f;
        }
        if (tag == "[mesh]") {
            cur = nullptr;
            Mesh m;
            m.value_line = value(i + 1);
            m.lod = lod, m.lod_index = lod_index;
            if (m.value_line >= 0) {
                const fs::path rel = path_of(line(m.value_line));
                m.file = base / rel;
                if (!fs::is_regular_file(m.file, ec)) m.file = base / "model" / rel;
                if (!fs::is_regular_file(m.file, ec)) m.file.clear();
            }
            o.meshes.push_back(std::move(m));
            continue;
        }
        if (tag == "[matl]" || tag == "[matl_change]") {
            Block b;
            b.from = i, b.mesh = static_cast<int>(o.meshes.size()) - 1, b.change = tag == "[matl_change]";
            b.to = i + 1;
            if (const int t = value(i + 1); t >= 0) {
                b.texture = line(t), b.to = t + 1;
                if (const int k = value(t + 1); k >= 0) {
                    b.nth_line = k, b.to = k + 1;
                    try {
                        b.nth = std::stoi(line(k));
                    } catch (...) {
                    }
                    if (b.change)
                        if (const int v = value(k + 1); v >= 0) b.to = v + 1;
                }
            }
            i = b.to - 1;
            o.blocks.push_back(std::move(b));
            cur = &o.blocks.back();
            continue;
        }
        const int k = values_of(tag);
        if (k < 0 || !cur) {
            cur = nullptr;
            continue;
        }
        Block::Mod m;
        m.tag = tag;
        int at = i + 1;
        if (tag == "[matl_transmap]" || tag == "[matl_lightmap]") { // (a [matl_transmap] may have no file: only what follows at once)
            for (; at < n && static_cast<int>(m.values.size()) < k && !line(at).empty() && line(at).front() != '['; ++at) m.values.push_back(line(at));
        } else {
            for (int v; static_cast<int>(m.values.size()) < (std::min)(k, 14) && (v = value(at)) >= 0; at = v + 1) m.values.push_back(line(v));
        }
        cur->mods.push_back(std::move(m));
        cur->to = at;
        if (tag == "[matl_freetex]") o.all_textures = true;
        i = at - 1;
    }
    if (o.meshes.empty() && o.why.empty()) o.why = "No tiene ninguna malla.";

    for (std::size_t mi = 0; mi < o.meshes.size(); ++mi) {
        Mesh& m = o.meshes[mi];
        if (m.file.empty()) {
            m.why = Why::missing;
            continue;
        }
        if (lower(bytes_of(m.file.extension())) == ".x") {
            m.why = Why::x_model, m.x_file = true;
            if (const auto x = xfile::load_x_file(m.file))
                for (const auto& part : x->parts) {
                    const auto first = static_cast<std::uint32_t>(m.v.size());
                    m.v.insert(m.v.end(), part.vertices.begin(), part.vertices.end());
                    for (std::size_t i = 0; i + 2 < part.indices.size(); i += 3)
                        m.t.push_back({first + part.indices[i], first + part.indices[i + 1], first + part.indices[i + 2], static_cast<std::uint16_t>(m.mats.size())});
                    o3d::Material mat;
                    for (int k = 0; k < 4; ++k) mat.fixed.diffuse[k] = part.diffuse_rgba[k];
                    mat.texture = part.texture_filename;
                    m.mats.push_back(std::move(mat));
                }
        } else if (const auto f = o3d::load_mapped(m.file); f && f->valid()) {
            const auto& mesh = f->mesh();
            if (mesh.encrypted) m.why = Why::locked;
            else if (mesh.bones_raw.size > 0) m.why = Why::skinned;
            m.has_axes = !mesh.transform_span().empty();
            if (m.has_axes) m.axes = mesh.transform_span()[0];
            if (o3d::o3d_needs_vertex_decrypt(mesh)) m.v = o3d::decrypt_o3d_vertices(mesh);
            else m.v.assign(mesh.vertex_span().begin(), mesh.vertex_span().end());
            if (mesh.long_triangle_indices) m.t.assign(mesh.triangle_u32_span().begin(), mesh.triangle_u32_span().end());
            else
                for (const auto& t : mesh.triangle_u16_span()) m.t.push_back({t.i0, t.i1, t.i2, t.material});
            m.mats = mesh.parse_materials();
            const auto nv = static_cast<std::uint32_t>(m.v.size());
            std::erase_if(m.t, [&](const o3d::TriangleU32& t) { return t.i0 >= nv || t.i1 >= nv || t.i2 >= nv; });
            if (m.mats.empty() || m.v.empty() || m.t.empty()) m.why = m.why == Why::none ? Why::no_texture : m.why;
        } else {
            m.why = Why::missing;
        }
        std::unordered_map<std::string, int> seen; // (which of the materials with the same texture)
        for (const auto& mat : m.mats) {
            Slot s;
            s.name = mat.texture;
            s.why = m.why;
            const std::string name = lower(s.name);
            const int nth = seen[name]++;
            const auto say = [&](Why w) {
                if (s.why == Why::none) s.why = w;
            };
            if (trimmed(s.name).empty()) {
                say(Why::no_texture);
            } else {
                for (const fs::path& from : {m.file, sco})
                    if (s.texture.empty())
                        if (const auto r = gfx::dx12::resolve_texture_path_day(from, s.name, omsi_root)) s.texture = *r;
                if (s.texture.empty()) say(Why::missing);
            }
            int found = 0, loose = 0;
            for (std::size_t k = 0; k < o.blocks.size(); ++k) {
                const Block& b = o.blocks[k];
                if (b.mesh != static_cast<int>(mi) || lower(file_part(b.texture)) != file_part(name)) continue;
                if (b.nth != nth) {
                    ++loose;
                    continue;
                }
                if (found++ == 0) s.block = static_cast<int>(k);
                if (b.change || b.mod("[matl_freetex]") || b.mod("[usescripttexture]") || b.mod("[matl_item]")) say(Why::script);
                if (b.mod("[usetexttexture]")) say(Why::text);
                if (b.mod("[texcoordtransx]") || b.mod("[texcoordtransy]") || b.mod("[alphascale]")) say(Why::moves);
                if (b.mod("[matl_transmap]") || b.mod("[matl_bumpmap]") || b.mod("[matl_envmap_mask]") || b.mod("[matl_lightmap]")) say(Why::mask);
                for (const auto& md : b.mods)
                    if (md.tag == "[matl_texadress_border]" || values_of(md.tag) == 99) say(Why::unsure);
            }
            if (found > 1 || (!found && loose && loose >= seen[name])) say(Why::unsure);
            if (std::find(o.paints.begin(), o.paints.end(), file_part(name)) != o.paints.end()) say(Why::paint);
            if (!s.texture.empty()) {
                for (fs::path cfg : {s.texture, s.texture.parent_path() / path_of(file_part(s.name))}) {
                    cfg += ".cfg";
                    if (fs::is_regular_file(cfg, ec)) say(Why::ground);
                }
            }
            m.slots.push_back(std::move(s));
        }
        for (auto& t : m.t)
            if (t.material >= m.mats.size()) t.material = 0;
    }
    return o;
}

std::vector<fs::path> Object::textures() const {
    std::vector<fs::path> out;
    std::set<fs::path> seen;
    for (const auto& m : meshes)
        for (const auto& s : m.slots)
            if (!s.texture.empty() && seen.insert(key_of(s.texture)).second) out.push_back(s.texture);
    return out;
}
bool Object::writes_all(const fs::path& texture) const {
    for (const auto& m : meshes)
        for (const auto& s : m.slots)
            if (!s.texture.empty() && key_of(s.texture) == key_of(texture) && m.why != Why::none) return false;
    return true;
}

// ---------------------------------------------------------------- the copy with its pictures changed

Saved save_edited(const Object& o, const std::vector<std::pair<fs::path, Edit>>& edits, const fs::path& folder, const std::string& name,
                  const fs::path& omsi_root, Pictures& files) {
    Saved out;
    if (!o.why.empty()) return out.error = o.why, out;
    std::map<fs::path, const Edit*> by;
    for (const auto& [t, e] : edits)
        if (e.any()) by[key_of(t)] = &e;
    if (by.empty()) return out.error = "No cambiaste nada todavía.", out;
    const std::string stem = plain_name(name).empty() ? "objeto" : plain_name(name);
    const fs::path base = o.sco.parent_path();
    std::error_code ec;
    if (o.all_textures) { // the pictures are chosen by name: all of them, if that is reasonable
        std::uint64_t all = 0;
        for (const auto& f : fs::directory_iterator(base / "texture", ec))
            if (f.is_regular_file(ec)) all += f.file_size(ec);
        if (all > (150ull << 20)) return out.error = "Este objeto elige sus texturas por nombre entre todas las de su carpeta, que es muy grande para copiarla.", out;
    }
    Room room;
    if (!room.open(folder, stem)) return out.error = "No se pudo escribir en la carpeta de OMSI.", out;
    Carrier c(room.part, omsi_root);

    // the pictures changed keep their names, so the meshes that cannot be written find them too
    const auto edge = [](int k) {
        int s = 4;
        while (s < 4096 && s * 3 / 2 <= k) s *= 2;
        return s;
    };
    std::set<fs::path> dark; // those that lose their night
    for (const auto& t : o.textures()) {
        const auto it = by.find(key_of(t));
        if (it == by.end()) continue;
        const Edit& e = *it->second;
        const bool rolls = e.place.moved() && !o.writes_all(t); // moved in the picture itself
        if (!e.paints() && !rolls && !e.drop_night) continue;
        const std::string as = c.free_name("texture", bytes_of(t.stem()));
        c.have_texture(t, as);
        const auto make = [&](const fs::path& from, const fs::path& to, bool replaced) {
            const auto was = files.get(from);
            if (!was) return false;
            Edit how = e;
            if (!replaced) how.replace.clear();
            Picture now = apply(*was, how, files);
            now = resized(now, edge(now.w), edge(now.h));
            if (rolls) {
                const Picture s = now;
                const int dx = static_cast<int>(std::lround(e.place.u * static_cast<float>(s.w))), dy = static_cast<int>(std::lround(e.place.v * static_cast<float>(s.h)));
                for (int y = 0; y < s.h; ++y)
                    for (int x = 0; x < s.w; ++x) {
                        const int X = ((x - dx) % s.w + s.w) % s.w, Y = ((y - dy) % s.h + s.h) % s.h;
                        std::memcpy(&now.rgba[(static_cast<std::size_t>(y) * static_cast<std::size_t>(s.w) + static_cast<std::size_t>(x)) * 4],
                                    &s.rgba[(static_cast<std::size_t>(Y) * static_cast<std::size_t>(s.w) + static_cast<std::size_t>(X)) * 4], 4);
                    }
            }
            bool clear = false;
            for (std::size_t i = 3; i < now.rgba.size() && !clear; i += 4) clear = now.rgba[i] < 250;
            if (!write_dds(to, now, clear)) return false;
            c.count(to);
            return true;
        };
        const fs::path to = room.part / "texture", file = path_of(as + ".dds");
        if (!make(t, to / file, true)) return out.error = "No se pudo leer la textura", out;
        // the seasons with the same change; with another picture in its place, the same all year round
        if (e.replace.empty())
            for (const char* s : kSeasons)
                if (const auto f = beside(t, s); !f.empty()) (void)make(f, to / s / file, false);
        if (e.drop_night) dark.insert(key_of(t));
        else if (const auto f = beside(t, "night"); !f.empty()) {
            const fs::path n = to / "night" / fs::path(path_of(as).native() + f.extension().native());
            fs::create_directories(n.parent_path(), ec);
            std::ifstream in(f, std::ios::binary);
            std::ofstream(n, std::ios::binary | std::ios::trunc) << in.rdbuf();
            c.count(n);
        }
    }

    std::vector<Carrier::Line> lines;
    lines.push_back({"Copia hecha con Feditor. Original: " + bytes_of(o.sco.lexically_relative(omsi_root).empty() ? o.sco.filename() : o.sco.lexically_relative(omsi_root)), true});
    lines.push_back({"", true});
    std::vector<char> gone(o.lines.size(), 0);
    std::map<int, std::string> now; // lines that say something else
    std::map<fs::path, std::string> written; // a mesh rewritten: once
    for (std::size_t mi = 0; mi < o.meshes.size(); ++mi) {
        const Mesh& m = o.meshes[mi];
        if (m.value_line < 0 || m.file.empty()) continue;
        bool placed = false;
        std::vector<const Place*> place(m.slots.size(), nullptr);
        std::vector<o3d::Material> mats = m.mats;
        for (std::size_t s = 0; s < m.slots.size(); ++s) {
            if (m.slots[s].texture.empty()) continue;
            const auto it = by.find(key_of(m.slots[s].texture));
            if (it != by.end()) {
                const bool whole = o.writes_all(m.slots[s].texture);
                if (whole && (it->second->place.moved() || it->second->place.shaped())) place[s] = &it->second->place, placed = true;
                if (it->second->drop_night && m.slots[s].block >= 0) {
                    const Block& b = o.blocks[static_cast<std::size_t>(m.slots[s].block)];
                    for (int i = b.from; i < b.to; ++i)
                        if (lower(trimmed(o.lines[static_cast<std::size_t>(i)])) == "[matl_nightmap]")
                            for (int j = i; j < b.to && (j == i || !is_tag(o.lines[static_cast<std::size_t>(j)])); ++j) gone[static_cast<std::size_t>(j)] = 1;
                }
            }
            if (!c.texture(m.slots[s].texture, m.slots[s].name)) return out.error = "No se pudo escribir en la carpeta de OMSI.", out;
        }
        if (!placed) continue; // (carried as it is, by its line)
        auto& done = written[key_of(m.file)];
        if (done.empty()) {
            // a vertex of two materials moves only with the one that moves
            std::vector<o3d::Vertex> v = m.v;
            std::vector<int> owner(v.size(), -1);
            std::vector<o3d::TriangleU32> t = m.t;
            std::map<std::pair<std::uint32_t, int>, std::uint32_t> twin;
            for (auto& q : t)
                for (std::uint32_t* i : {&q.i0, &q.i1, &q.i2}) {
                    const int mine = q.material;
                    const std::uint32_t orig = *i;
                    if (owner[orig] == -1) {
                        owner[orig] = mine;
                    } else if (owner[orig] != mine) {
                        const auto [it, fresh] = twin.try_emplace({orig, mine}, static_cast<std::uint32_t>(v.size()));
                        if (fresh) v.push_back(m.v[orig]), owner.push_back(mine);
                        *i = it->second;
                    }
                }
            for (std::size_t i = 0; i < v.size(); ++i)
                if (owner[i] >= 0 && place[static_cast<std::size_t>(owner[i])]) place[static_cast<std::size_t>(owner[i])]->apply(v[i].uv[0], v[i].uv[1]);
            done = "model\\" + c.free_name("model", plain_name(bytes_of(m.file.stem())) + ".o3d");
            const fs::path to = room.part / path_of(done);
            if (!write_o3d(to, v, t, mats, m.has_axes ? &m.axes : nullptr)) return out.error = "No se pudo escribir en la carpeta de OMSI.", out;
            c.count(to);
        }
        now[m.value_line] = done;
    }
    for (std::size_t i = 0; i < o.lines.size(); ++i) {
        if (gone[i]) continue;
        const auto it = now.find(static_cast<int>(i));
        lines.push_back(it != now.end() ? Carrier::Line{it->second, true} : Carrier::Line{o.lines[i], false});
    }
    // (their night pictures too: those of the texture that goes dark are not asked for by anybody else)
    if (o.all_textures) {
        for (const auto& f : fs::directory_iterator(base / "texture", ec))
            if (f.is_regular_file(ec) && lower(bytes_of(f.path().extension())) != ".cfg") (void)c.texture(f.path(), bytes_of(f.path().filename()));
        for (std::size_t i = 0; i + 2 < o.lines.size(); ++i) { // the paints' folders
            if (lower(o.lines[i]) != "[ctc]") continue;
            const fs::path dir = base / path_of(trimmed(o.lines[i + 2]));
            for (const auto& f : fs::recursive_directory_iterator(dir, ec))
                if (f.is_regular_file(ec)) (void)c.file(f.path(), base);
        }
    }
    // (called as its folder, never as the original: the editor tells what it has drawn by the .sco's name, and so does whoever
    //  looks for it in the catalogue)
    std::string own = bytes_of(room.last.filename());
    if (key_of(path_of(own)) == key_of(o.sco.stem())) own += "_tex";
    const fs::path sco = room.part / (own + ".sco");
    if (!write_lines(sco, c.carry(lines, o.sco, base)) || c.failed) return out.error = "No se pudo escribir en la carpeta de OMSI.", out;
    c.count(sco);
    if (!room.close()) return out.error = "No se pudo escribir en la carpeta de OMSI.", out;
    out.sco = room.last / (own + ".sco");
    out.files = c.files, out.bytes = c.bytes;
    return out;
}

// ---------------------------------------------------------------- a look at it

Scene scene_of(const Object& o, Pictures& files, const std::vector<Dress>& dress, bool every_lod) {
    Scene s;
    float best = -1.f;
    for (const auto& m : o.meshes)
        if (!m.t.empty()) best = (std::max)(best, m.lod);
    std::map<fs::path, int> known;
    const auto picture = [&](const fs::path& t, const Dress* d) {
        if (t.empty()) return -1;
        const auto [it, fresh] = known.try_emplace(key_of(t), -1);
        if (!fresh) return it->second;
        const PicturePtr p = d && d->picture ? d->picture : files.get(t);
        if (!p) return -1;
        std::vector<Picture> all{*p};
        while (all.back().w > 4 && all.back().h > 4 && all.size() < 9) all.push_back(halved(all.back()));
        s.pics.push_back(std::move(all));
        return it->second = static_cast<int>(s.pics.size()) - 1;
    };
    float lo[3]{1e30f, 1e30f, 1e30f}, hi[3]{-1e30f, -1e30f, -1e30f};
    for (const auto& m : o.meshes) {
        if (m.t.empty() || (!every_lod && m.lod < best)) continue;
        struct Look {
            int pic = -1;
            std::uint8_t alpha = 0;
            const Dress* d = nullptr;
        };
        std::vector<Look> looks(m.mats.size());
        for (std::size_t i = 0; i < m.slots.size(); ++i) {
            for (const auto& d : dress)
                if (!m.slots[i].texture.empty() && key_of(d.texture) == key_of(m.slots[i].texture)) looks[i].d = &d;
            looks[i].pic = picture(m.slots[i].texture, looks[i].d);
            if (m.slots[i].block >= 0)
                if (const auto* a = o.blocks[static_cast<std::size_t>(m.slots[i].block)].mod("[matl_alpha]"); a && !a->values.empty())
                    looks[i].alpha = static_cast<std::uint8_t>((std::clamp)(std::atoi(a->values[0].c_str()), 0, 2));
        }
        float move[3]{};
        if (m.has_axes) {
            const auto root = o3d::o3d_unity_root_transform(m.axes.rows);
            for (int k = 0; k < 3; ++k) move[k] = root.m[3][k];
        }
        const float sun[3] = {-0.42f, -0.55f, 0.72f};
        for (const auto& t : m.t) {
            Scene::Tri q;
            const Look& l = looks[t.material];
            q.pic = l.pic, q.alpha = l.alpha, q.both = m.x_file;
            for (int k = 0; k < 3; ++k) q.colour[k] = m.mats[t.material].fixed.diffuse[k];
            // (made in Blender: the axes swapped, and the faces' turn with them)
            const std::uint32_t ix[3] = {t.i0, m.has_axes ? t.i2 : t.i1, m.has_axes ? t.i1 : t.i2};
            bool fine = true;
            for (int k = 0; k < 3; ++k) {
                o3d::Vertex v = m.v[ix[k]];
                if (m.has_axes) std::swap(v.position[1], v.position[2]), std::swap(v.normal[1], v.normal[2]);
                float dot = 0.f, len = 1e-9f;
                for (int a = 0; a < 3; ++a) {
                    q.p[k][a] = v.position[a] + move[a];
                    fine = fine && std::isfinite(q.p[k][a]);
                    dot += v.normal[a] * sun[a], len += v.normal[a] * v.normal[a];
                }
                q.light[k] = 0.66f + 0.34f * (std::clamp)(dot / std::sqrt(len), -1.f, 1.f);
                q.uv[k][0] = v.uv[0], q.uv[k][1] = v.uv[1];
                fine = fine && std::isfinite(q.uv[k][0]) && std::isfinite(q.uv[k][1]);
                if (l.d) l.d->place.apply(q.uv[k][0], q.uv[k][1]);
            }
            if (!fine) continue;
            for (const auto& p : q.p)
                for (int a = 0; a < 3; ++a) lo[a] = (std::min)(lo[a], p[a]), hi[a] = (std::max)(hi[a], p[a]);
            s.tris.push_back(q);
        }
    }
    if (s.tris.empty()) return s;
    float r = 0.f;
    for (int a = 0; a < 3; ++a) s.mid[a] = 0.5f * (lo[a] + hi[a]), r += (hi[a] - lo[a]) * (hi[a] - lo[a]);
    s.radius = (std::max)(0.01f, 0.5f * std::sqrt(r));
    return s;
}

Picture look(const Scene& s, float yaw, float pitch, float zoom, int w, int h, int fine, bool sharp) {
    fine = (std::clamp)(fine, 1, 4);
    const int W = w * fine, H = h * fine;
    std::vector<float> depth(static_cast<std::size_t>(W) * static_cast<std::size_t>(H), 1e30f);
    std::vector<float> rgb(depth.size() * 3);
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x) {
            const float k = static_cast<float>(y) / static_cast<float>(H);
            float* c = &rgb[(static_cast<std::size_t>(y) * static_cast<std::size_t>(W) + static_cast<std::size_t>(x)) * 3];
            c[0] = 0.33f + 0.10f * k, c[1] = 0.37f + 0.10f * k, c[2] = 0.43f + 0.08f * k;
        }
    const float a = yaw * 0.01745329252f, b = pitch * 0.01745329252f;
    const float f[3] = {std::sin(a) * std::cos(b), std::cos(a) * std::cos(b), -std::sin(b)}; // the way it looks
    const float r[3] = {std::cos(a), -std::sin(a), 0.f};
    const float u[3] = {r[1] * f[2] - r[2] * f[1], r[2] * f[0] - r[0] * f[2], r[0] * f[1] - r[1] * f[0]};
    const float k = zoom * 0.5f * static_cast<float>((std::min)(W, H)) / (s.radius * 1.02f);
    for (const auto& t : s.tris) {
        float X[3], Y[3], Z[3];
        for (int i = 0; i < 3; ++i) {
            const float d[3] = {t.p[i][0] - s.mid[0], t.p[i][1] - s.mid[1], t.p[i][2] - s.mid[2]};
            X[i] = (d[0] * r[0] + d[1] * r[1] + d[2] * r[2]) * k + 0.5f * static_cast<float>(W);
            Y[i] = -(d[0] * u[0] + d[1] * u[1] + d[2] * u[2]) * k + 0.5f * static_cast<float>(H);
            Z[i] = d[0] * f[0] + d[1] * f[1] + d[2] * f[2];
        }
        const float area = (X[1] - X[0]) * (Y[2] - Y[0]) - (X[2] - X[0]) * (Y[1] - Y[0]);
        if (std::fabs(area) < 1e-9f || (area > 0.f && !t.both)) continue; // (y goes down here: the front turns the other way)
        const std::vector<Picture>* pics = t.pic >= 0 ? &s.pics[static_cast<std::size_t>(t.pic)] : nullptr;
        const Picture* p = nullptr;
        if (pics) {
            std::size_t level = 0;
            if (!sharp) { // texels a pixel
                const auto& g = (*pics)[0];
                const float ta = std::fabs((t.uv[1][0] - t.uv[0][0]) * (t.uv[2][1] - t.uv[0][1]) - (t.uv[2][0] - t.uv[0][0]) * (t.uv[1][1] - t.uv[0][1])) * static_cast<float>(g.w) * static_cast<float>(g.h);
                const float per = std::sqrt(ta / std::fabs(area));
                while (level + 1 < pics->size() && per > 1.5f * static_cast<float>(1u << level)) ++level;
            }
            p = &(*pics)[level];
        }
        const int x0 = (std::max)(0, static_cast<int>(std::ceil((std::min)({X[0], X[1], X[2]}) - 0.5f))), x1 = (std::min)(W - 1, static_cast<int>(std::floor((std::max)({X[0], X[1], X[2]}) - 0.5f)));
        const int y0 = (std::max)(0, static_cast<int>(std::ceil((std::min)({Y[0], Y[1], Y[2]}) - 0.5f))), y1 = (std::min)(H - 1, static_cast<int>(std::floor((std::max)({Y[0], Y[1], Y[2]}) - 0.5f)));
        for (int y = y0; y <= y1; ++y)
            for (int x = x0; x <= x1; ++x) {
                const float px = static_cast<float>(x) + 0.5f, py = static_cast<float>(y) + 0.5f;
                const float A = ((X[1] - px) * (Y[2] - py) - (X[2] - px) * (Y[1] - py)) / area;
                const float B = ((X[2] - px) * (Y[0] - py) - (X[0] - px) * (Y[2] - py)) / area;
                const float C = 1.f - A - B;
                if (A < 0.f || B < 0.f || C < 0.f) continue;
                const float z = A * Z[0] + B * Z[1] + C * Z[2];
                const std::size_t at = static_cast<std::size_t>(y) * static_cast<std::size_t>(W) + static_cast<std::size_t>(x);
                if (z >= depth[at]) continue;
                float c[3] = {t.colour[0], t.colour[1], t.colour[2]}, al = 1.f;
                if (p) {
                    float U = A * t.uv[0][0] + B * t.uv[1][0] + C * t.uv[2][0], V = A * t.uv[0][1] + B * t.uv[1][1] + C * t.uv[2][1];
                    U -= std::floor(U), V -= std::floor(V);
                    const int tx = (std::min)(p->w - 1, static_cast<int>(U * static_cast<float>(p->w))), ty = (std::min)(p->h - 1, static_cast<int>(V * static_cast<float>(p->h)));
                    const std::uint8_t* q = &p->rgba[(static_cast<std::size_t>(ty) * static_cast<std::size_t>(p->w) + static_cast<std::size_t>(tx)) * 4];
                    for (int i = 0; i < 3; ++i) c[i] = static_cast<float>(q[i]) / 255.f;
                    if (t.alpha) al = static_cast<float>(q[3]) / 255.f;
                    if (t.alpha == 1 && al < 0.5f) continue;
                    if (t.alpha == 1) al = 1.f;
                    if (al < 0.01f) continue;
                }
                const float li = A * t.light[0] + B * t.light[1] + C * t.light[2];
                depth[at] = z;
                for (int i = 0; i < 3; ++i) rgb[at * 3 + static_cast<std::size_t>(i)] += (c[i] * li - rgb[at * 3 + static_cast<std::size_t>(i)]) * al;
            }
    }
    Picture o;
    o.w = w, o.h = h;
    o.rgba.resize(static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * 4, 255);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
            for (std::size_t c = 0; c < 3; ++c) {
                float all = 0.f;
                for (int j = 0; j < fine; ++j)
                    for (int i = 0; i < fine; ++i) all += rgb[(static_cast<std::size_t>(y * fine + j) * static_cast<std::size_t>(W) + static_cast<std::size_t>(x * fine + i)) * 3 + c];
                o.rgba[(static_cast<std::size_t>(y) * static_cast<std::size_t>(w) + static_cast<std::size_t>(x)) * 4 + c] = static_cast<std::uint8_t>((std::clamp)(all / static_cast<float>(fine * fine), 0.f, 1.f) * 255.f + 0.5f);
            }
    return o;
}

} // namespace omsi::sco_texture
