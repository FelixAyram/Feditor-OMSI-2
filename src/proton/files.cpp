#include "proton/files.hpp"

#include "../../third_party/miniz/miniz.h"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <fstream>
#include <iterator>
#include <sstream>

namespace omsi::proton {

namespace fs = std::filesystem;

std::string lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

namespace {
using Bytes = std::string;
template <class T> void put(Bytes& b, T v) { b.append(reinterpret_cast<const char*>(&v), sizeof(T)); }
Bytes chunk(std::uint16_t id, const Bytes& body) {
    Bytes b;
    b.reserve(body.size() + 6);
    put(b, id), put(b, static_cast<std::uint32_t>(body.size() + 6));
    return b += body;
}
Bytes text(const std::string& s) { return s + std::string(1, '\0'); }
template <class T> Bytes one(T v) {
    Bytes b;
    put(b, v);
    return b;
}
} // namespace

bool write_3ds(const fs::path& p, const File3ds& f) {
    Bytes edit = chunk(0x3D3E, one<std::uint32_t>(3));
    for (const auto& m : f.mats) {
        const auto colour = [](std::uint16_t id, std::array<std::uint8_t, 3> c) { return chunk(id, chunk(0x0011, Bytes(reinterpret_cast<const char*>(c.data()), 3))); };
        Bytes b = chunk(0xA000, text(m.name)) + colour(0xA010, m.rgb) + colour(0xA020, m.rgb) + colour(0xA030, {0, 0, 0});
        if (!m.texture.empty()) b += chunk(0xA200, chunk(0x0030, one<std::uint16_t>(100)) + chunk(0xA300, text(m.texture)) + chunk(0xA351, one<std::uint16_t>(0)));
        edit += chunk(0xAFFF, b);
    }
    edit += chunk(0x0100, one(1.f));
    for (const auto& m : f.meshes) {
        if (m.v.empty() || m.t.empty() || m.v.size() > kMost3ds || m.t.size() > kMost3ds) return false;
        Bytes v = one(static_cast<std::uint16_t>(m.v.size()));
        V3 c;
        for (const auto& q : m.v) {
            put(v, static_cast<float>(q.x)), put(v, static_cast<float>(q.y)), put(v, static_cast<float>(q.z));
            c.x += q.x, c.y += q.y, c.z += q.z;
        }
        const double n = static_cast<double>(m.v.size());
        Bytes t = one(static_cast<std::uint16_t>(m.t.size()));
        for (const auto& q : m.t) {
            for (const auto i : q) put(t, static_cast<std::uint16_t>(i));
            put(t, std::uint16_t{7});
        }
        std::map<int, std::vector<std::uint16_t>> of;
        for (std::size_t i = 0; i < m.t.size(); ++i)
            if (i < m.mat.size() && m.mat[i] >= 0) of[m.mat[i]].push_back(static_cast<std::uint16_t>(i));
        for (const auto& [k, l] : of) {
            Bytes g = text(f.mats[static_cast<std::size_t>(k)].name) + one(static_cast<std::uint16_t>(l.size()));
            for (const auto i : l) put(g, i);
            t += chunk(0x4130, g);
        }
        Bytes sm;
        for (std::size_t i = 0; i < m.t.size(); ++i) put(sm, std::uint32_t{1});
        t += chunk(0x4150, sm);
        Bytes b = chunk(0x4110, v);
        if (m.uv.size() == m.v.size()) {
            Bytes u = one(static_cast<std::uint16_t>(m.uv.size()));
            for (const auto& q : m.uv) put(u, q.u), put(u, q.v);
            b += chunk(0x4140, u);
        }
        Bytes x;
        for (const float a : {1.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 1.f}) put(x, a);
        put(x, static_cast<float>(c.x / n)), put(x, static_cast<float>(c.y / n)), put(x, static_cast<float>(c.z / n));
        edit += chunk(0x4000, text(m.name) + chunk(0x4100, b + chunk(0x4160, x) + chunk(0x4120, t)));
    }
    const Bytes all = chunk(0x4D4D, chunk(0x0002, one<std::uint32_t>(3)) + chunk(0x3D3D, edit));
    std::ofstream o(p, std::ios::binary | std::ios::trunc);
    o.write(all.data(), static_cast<std::streamsize>(all.size()));
    return static_cast<bool>(o);
}

namespace {
struct Reader {
    const Bytes& b;
    File3ds& f;
    template <class T> [[nodiscard]] T at(std::size_t o, std::size_t end) const {
        T v{};
        if (o + sizeof(T) <= end) std::memcpy(&v, b.data() + o, sizeof(T));
        return v;
    }
    std::string str(std::size_t& o, std::size_t end) const {
        std::string s;
        while (o < end && b[o]) s += b[o++];
        ++o;
        return s;
    }
    // f(id, body, end) for each chunk between o and end
    template <class F> void each(std::size_t o, std::size_t end, F&& g) const {
        while (o + 6 <= end) {
            const auto id = at<std::uint16_t>(o, end);
            const std::size_t n = at<std::uint32_t>(o + 2, end);
            if (n < 6 || n > end - o) return; // (cut short)
            g(id, o + 6, o + n);
            o += n;
        }
    }
    void material(std::size_t o, std::size_t end) const {
        Mat3 m;
        each(o, end, [&](std::uint16_t id, std::size_t a, std::size_t e) {
            if (id == 0xA000) m.name = str(a, e);
            else if (id == 0xA020)
                each(a, e, [&](std::uint16_t c, std::size_t x, std::size_t y) {
                    for (std::size_t i = 0; i < 3; ++i)
                        if (c == 0x0011 || c == 0x0012) m.rgb[i] = at<std::uint8_t>(x + i, y);
                        else if (c == 0x0010 || c == 0x0013) m.rgb[i] = static_cast<std::uint8_t>((std::clamp)(at<float>(x + i * 4, y), 0.f, 1.f) * 255.f);
                });
            else if (id == 0xA200)
                each(a, e, [&](std::uint16_t c, std::size_t x, std::size_t y) {
                    if (c == 0xA300) m.texture = str(x, y);
                });
        });
        f.mats.push_back(std::move(m));
    }
    void object(std::size_t o, std::size_t end) const {
        const std::string name = str(o, end);
        each(o, end, [&](std::uint16_t id, std::size_t a, std::size_t e) {
            if (id != 0x4100) return;
            Mesh3 m;
            m.name = name;
            std::vector<std::pair<std::string, std::vector<std::uint16_t>>> groups;
            each(a, e, [&](std::uint16_t c, std::size_t x, std::size_t y) {
                const std::size_t n = at<std::uint16_t>(x, y);
                if (c == 0x4110 && x + 2 + n * 12 <= y)
                    for (std::size_t i = 0; i < n; ++i) m.v.push_back({at<float>(x + 2 + i * 12, y), at<float>(x + 6 + i * 12, y), at<float>(x + 10 + i * 12, y)});
                else if (c == 0x4140 && x + 2 + n * 8 <= y)
                    for (std::size_t i = 0; i < n; ++i) m.uv.push_back({at<float>(x + 2 + i * 8, y), at<float>(x + 6 + i * 8, y)});
                else if (c == 0x4120 && x + 2 + n * 8 <= y) {
                    for (std::size_t i = 0; i < n; ++i) m.t.push_back({at<std::uint16_t>(x + 2 + i * 8, y), at<std::uint16_t>(x + 4 + i * 8, y), at<std::uint16_t>(x + 6 + i * 8, y)});
                    each(x + 2 + n * 8, y, [&](std::uint16_t g, std::size_t p, std::size_t q) {
                        if (g != 0x4130) return;
                        const std::string mat = str(p, q);
                        const std::size_t k = at<std::uint16_t>(p, q);
                        std::vector<std::uint16_t> l;
                        for (std::size_t i = 0; i < k && p + 4 + i * 2 <= q; ++i) l.push_back(at<std::uint16_t>(p + 2 + i * 2, q));
                        groups.push_back({mat, std::move(l)});
                    });
                }
            });
            if (m.uv.size() != m.v.size()) m.uv.clear();
            m.mat.assign(m.t.size(), -1);
            for (const auto& [mat, l] : groups) {
                const auto it = std::find_if(f.mats.begin(), f.mats.end(), [&](const Mat3& q) { return q.name == mat; });
                if (it == f.mats.end()) continue;
                for (const auto i : l)
                    if (i < m.mat.size()) m.mat[i] = static_cast<int>(it - f.mats.begin());
            }
            std::size_t w = 0; // (corners that are not there)
            for (std::size_t i = 0; i < m.t.size(); ++i)
                if (m.t[i][0] < m.v.size() && m.t[i][1] < m.v.size() && m.t[i][2] < m.v.size()) m.t[w] = m.t[i], m.mat[w++] = m.mat[i];
            m.t.resize(w), m.mat.resize(w);
            if (!m.v.empty()) f.meshes.push_back(std::move(m));
        });
    }
};
} // namespace

bool read_3ds(const fs::path& p, File3ds& f) {
    std::ifstream in(p, std::ios::binary);
    if (!in) return false;
    const Bytes b((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    const Reader r{b, f};
    bool any = false;
    r.each(0, b.size(), [&](std::uint16_t id, std::size_t o, std::size_t e) {
        if (id != 0x4D4D) return;
        any = true;
        for (const std::uint16_t want : {std::uint16_t{0xAFFF}, std::uint16_t{0x4000}}) // (the materials first: a mesh names them)
            r.each(o, e, [&](std::uint16_t c, std::size_t x, std::size_t y) {
                if (c == 0x3D3D)
                    r.each(x, y, [&](std::uint16_t d, std::size_t u, std::size_t v) {
                        if (d == want) want == 0xAFFF ? r.material(u, v) : r.object(u, v);
                    });
            });
    });
    return any;
}

bool write_png(const fs::path& p, int w, int h, int channels, const std::uint8_t* rgb) {
    std::size_t n = 0;
    void* d = tdefl_write_image_to_png_file_in_memory_ex(rgb, w, h, channels, &n, 6, MZ_FALSE);
    if (!d) return false;
    std::ofstream o(p, std::ios::binary | std::ios::trunc);
    o.write(static_cast<const char*>(d), static_cast<std::streamsize>(n));
    mz_free(d);
    return static_cast<bool>(o);
}

std::string Ini::get(const std::string& section, const std::string& key, const std::string& other) const {
    for (const auto& [n, k] : s)
        if (n == section)
            if (const auto it = k.find(key); it != k.end()) return it->second;
    return other;
}
Ini read_ini(const fs::path& p) {
    Ini r;
    std::ifstream in(p, std::ios::binary);
    std::string l;
    const auto trim = [](std::string s) {
        while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) s.pop_back();
        std::size_t i = 0;
        while (i < s.size() && std::isspace(static_cast<unsigned char>(s[i]))) ++i;
        return s.substr(i);
    };
    for (bool first = true; std::getline(in, l); first = false) {
        if (first && l.starts_with("\xEF\xBB\xBF")) l.erase(0, 3);
        l = trim(l);
        if (l.size() > 2 && l.front() == '[' && l.back() == ']') r.s.push_back({lower(l.substr(1, l.size() - 2)), {}});
        else if (const auto e = l.find('='); e != std::string::npos && !r.s.empty()) r.s.back().second[lower(trim(l.substr(0, e)))] = trim(l.substr(e + 1));
    }
    return r;
}

} // namespace omsi::proton
