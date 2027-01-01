#include "omsi/online/shape.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>

namespace omsi::online {
namespace {

struct Cell {
    float x0 = 1e9f, x1 = -1e9f; // how wide it is there
    [[nodiscard]] bool full() const { return x1 > x0; }
    void take(float a, float b) { x0 = (std::min)(x0, a), x1 = (std::max)(x1, b); }
};

// The part's outline seen from above, cut to y0..y1: its width there
bool width_at(const std::array<std::array<float, 2>, 4>& c, float y0, float y1, float& lo, float& hi) {
    lo = 1e9f, hi = -1e9f;
    for (int i = 0; i < 4; ++i) {
        const auto &a = c[static_cast<std::size_t>(i)], &b = c[static_cast<std::size_t>((i + 1) % 4)];
        if (a[1] >= y0 && a[1] <= y1) lo = (std::min)(lo, a[0]), hi = (std::max)(hi, a[0]);
        for (const float y : {y0, y1})
            if ((a[1] - y) * (b[1] - y) < 0.f) {
                const float x = a[0] + (b[0] - a[0]) * (y - a[1]) / (b[1] - a[1]);
                lo = (std::min)(lo, x), hi = (std::max)(hi, x);
            }
    }
    return hi >= lo;
}

std::vector<Part> boxes(const std::vector<Cell>& g, int ny, int nz, float y0, float z0, float dy, float dz, float slack) {
    std::vector<Part> out;
    std::vector<char> used(g.size(), 0);
    const auto at = [&](int y, int z) { return static_cast<std::size_t>(y * nz + z); };
    const auto like = [&](const Cell& a, const Cell& b) { return b.full() && std::fabs(a.x0 - b.x0) <= slack && std::fabs(a.x1 - b.x1) <= slack; };
    for (int y = 0; y < ny; ++y)
        for (int z = 0; z < nz; ++z) {
            if (used[at(y, z)] || !g[at(y, z)].full()) continue;
            const Cell first = g[at(y, z)];
            const auto fits = [&](int b, int c) { return !used[at(b, c)] && like(first, g[at(b, c)]); };
            // the larger of: along first then up, up first then along
            int best_y = 1, best_z = 1;
            for (const bool along : {true, false}) {
                int ly = 1, lz = 1;
                const auto grow_y = [&] {
                    for (; y + ly < ny; ++ly)
                        for (int c = z; c < z + lz; ++c)
                            if (!fits(y + ly, c)) return;
                };
                const auto grow_z = [&] {
                    for (; z + lz < nz; ++lz)
                        for (int b = y; b < y + ly; ++b)
                            if (!fits(b, z + lz)) return;
                };
                if (along) grow_y(), grow_z();
                else grow_z(), grow_y();
                if (ly * lz > best_y * best_z) best_y = ly, best_z = lz;
            }
            Cell all;
            for (int b = y; b < y + best_y; ++b)
                for (int c = z; c < z + best_z; ++c) used[at(b, c)] = 1, all.take(g[at(b, c)].x0, g[at(b, c)].x1);
            Part p;
            p.x = (all.x0 + all.x1) * 0.5f, p.hx = (std::max)(0.02f, (all.x1 - all.x0) * 0.5f);
            p.hy = dy * static_cast<float>(best_y) * 0.5f, p.y = y0 + dy * static_cast<float>(y) + p.hy;
            p.hz = dz * static_cast<float>(best_z) * 0.5f, p.z = z0 + dz * static_cast<float>(z) + p.hz;
            out.push_back(p);
        }
    return out;
}

} // namespace

std::vector<Part> shape_of(const std::vector<Part>& parts) {
    struct Seen {
        std::array<std::array<float, 2>, 4> c;
        float y0, y1, z0, z1;
    };
    std::vector<Seen> v;
    float y0 = 1e9f, y1 = -1e9f, z0 = 1e9f, z1 = -1e9f;
    for (const auto& p : parts) {
        bool fine = p.hx >= 0.f && p.hy >= 0.f && p.hz >= 0.f;
        for (const float k : {p.x, p.y, p.z, p.hx, p.hy, p.hz, p.turn}) fine = fine && std::isfinite(k) && std::fabs(k) < 1000.f;
        if (!fine || std::fabs(p.x) + p.hx > 20.f || std::fabs(p.y) + p.hy > 30.f || std::fabs(p.z) + p.hz > 20.f) continue; // (no vehicle is so large)
        const float a = p.turn * 0.0174532925f, s = std::sin(a), c = std::cos(a);
        Seen q{};
        q.y0 = 1e9f, q.y1 = -1e9f;
        const float sx[4] = {1, -1, -1, 1}, sy[4] = {1, 1, -1, -1};
        for (int i = 0; i < 4; ++i) {
            const float dx = sx[i] * p.hx, dy = sy[i] * p.hy;
            q.c[static_cast<std::size_t>(i)] = {p.x + dx * c + dy * s, p.y - dx * s + dy * c};
            q.y0 = (std::min)(q.y0, q.c[static_cast<std::size_t>(i)][1]), q.y1 = (std::max)(q.y1, q.c[static_cast<std::size_t>(i)][1]);
        }
        q.z0 = p.z - p.hz, q.z1 = p.z + p.hz;
        y0 = (std::min)(y0, q.y0), y1 = (std::max)(y1, q.y1), z0 = (std::min)(z0, q.z0), z1 = (std::max)(z1, q.z1);
        v.push_back(q);
    }
    if (v.empty()) return {};
    y1 = (std::max)(y1, y0 + 0.05f), z1 = (std::max)(z1, z0 + 0.05f);
    std::vector<Part> out;
    float cell_y = 0.35f, cell_z = 0.25f, slack = 0.06f;
    for (int go = 0; go < 24; ++go, cell_y *= 1.15f, cell_z *= 1.15f, slack *= 1.3f) {
        const int ny = (std::clamp)(static_cast<int>(std::ceil((y1 - y0) / cell_y)), 1, 200), nz = (std::clamp)(static_cast<int>(std::ceil((z1 - z0) / cell_z)), 1, 200);
        const float dy = (y1 - y0) / static_cast<float>(ny), dz = (z1 - z0) / static_cast<float>(nz);
        std::vector<Cell> g(static_cast<std::size_t>(ny * nz));
        for (const auto& q : v) {
            const int b0 = (std::clamp)(static_cast<int>((q.y0 - y0) / dy), 0, ny - 1), b1 = (std::clamp)(static_cast<int>((q.y1 - y0) / dy - 1e-3f), b0, ny - 1);
            const int c0 = (std::clamp)(static_cast<int>((q.z0 - z0) / dz + 1e-3f), 0, nz - 1), c1 = (std::clamp)(static_cast<int>((q.z1 - z0) / dz - 1e-3f), c0, nz - 1);
            for (int b = b0; b <= b1; ++b) {
                float lo = 0.f, hi = 0.f;
                if (!width_at(q.c, y0 + dy * static_cast<float>(b), y0 + dy * static_cast<float>(b + 1), lo, hi)) continue;
                for (int c = c0; c <= c1; ++c) g[static_cast<std::size_t>(b * nz + c)].take(lo, hi + 1e-3f);
            }
        }
        // (the faces are only a shell: what is between the lowest and the highest of a slice is filled)
        for (int b = 0; b < ny; ++b) {
            int a = -1, e = -1;
            for (int c = 0; c < nz; ++c)
                if (g[static_cast<std::size_t>(b * nz + c)].full()) a = a < 0 ? c : a, e = c;
            for (int c = a + 1; a >= 0 && c < e; ++c) {
                auto& q = g[static_cast<std::size_t>(b * nz + c)];
                const auto& under = g[static_cast<std::size_t>(b * nz + c - 1)];
                if (!q.full()) q = under;
            }
        }
        out = boxes(g, ny, nz, y0, z0, dy, dz, slack);
        if (out.size() <= kParts) return out;
    }
    Cell all; // (it never comes to this: one box)
    for (const auto& q : v)
        for (const auto& c : q.c) all.take(c[0], c[0]);
    return {{(all.x0 + all.x1) * 0.5f, (y0 + y1) * 0.5f, (z0 + z1) * 0.5f, (std::max)(0.05f, (all.x1 - all.x0) * 0.5f), (y1 - y0) * 0.5f, (z1 - z0) * 0.5f, 0.f}};
}

double volume_of(const std::vector<Part>& b) {
    double v = 0;
    for (const auto& p : b) v += 8.0 * p.hx * p.hy * p.hz;
    return v;
}

std::uint64_t print_of(std::string_view bytes, std::uint64_t h) {
    for (const char c : bytes) h = (h ^ static_cast<unsigned char>(c)) * 0x100000001b3ull;
    return h;
}

std::uint64_t print_of_vehicle(const std::filesystem::path& bus, const std::filesystem::path& model) {
    std::uint64_t h = 0xcbf29ce484222325ull;
    bool first = true;
    for (const auto* f : {&bus, &model}) {
        if (f->empty()) continue;
        std::ifstream in(*f, std::ios::binary);
        if (!in) {
            if (first) return 0;
            continue;
        }
        std::string s;
        char buf[65536];
        while (s.size() < (8u << 20) && (in.read(buf, sizeof buf), in.gcount() > 0)) s.append(buf, static_cast<std::size_t>(in.gcount()));
        std::erase(s, '\r'); // (the same file passed through a program that changes the line ends)
        h = print_of(s, h), h = print_of(std::string_view("|", 1), h);
        first = false;
    }
    return first ? 0 : h == 0 ? 1 : h;
}

Match match(const Card& c, bool there, std::uint64_t mine) {
    if (!there || c.file.empty() || mine == 0) return Match::missing;
    return c.print == mine ? Match::same : Match::other;
}

} // namespace omsi::online
