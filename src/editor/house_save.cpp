// A house of house_gen as objects of the map: .sco, .o3d and the textures in the colours of its walls.
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <map>
#include <vector>

#include "omsi/house_gen.hpp"
#include "omsi/o3d_writer.hpp"

namespace omsi::house {

namespace {

std::uint16_t tinted(std::uint16_t c, std::uint32_t tint) {
    const unsigned r = (c >> 11 & 31u) * (tint >> 16 & 255u) / 255u, g = (c >> 5 & 63u) * (tint >> 8 & 255u) / 255u, b = (c & 31u) * (tint & 255u) / 255u;
    return static_cast<std::uint16_t>(r << 11 | g << 5 | b);
}

// A DXT1 .dds in another colour: the two ends of each block are multiplied, its drawing stays
bool tint_dds(const std::filesystem::path& from, const std::filesystem::path& to, std::uint32_t tint) {
    std::ifstream f(from, std::ios::binary);
    std::vector<char> b((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    if (b.size() < 136 || std::memcmp(b.data(), "DDS ", 4) != 0 || std::memcmp(b.data() + 84, "DXT1", 4) != 0) return false;
    for (std::size_t i = 128; i + 8 <= b.size(); i += 8) {
        std::uint16_t c[2];
        std::uint32_t k;
        std::memcpy(c, b.data() + i, 4), std::memcpy(&k, b.data() + i + 4, 4);
        const bool four = c[0] > c[1];
        c[0] = tinted(c[0], tint), c[1] = tinted(c[1], tint);
        if (four && c[0] < c[1]) std::swap(c[0], c[1]), k ^= 0x55555555u; // (the order says how the block is read)
        else if (four && c[0] == c[1]) k = 0u;
        std::memcpy(b.data() + i, c, 4), std::memcpy(b.data() + i + 4, &k, 4);
    }
    std::ofstream o(to, std::ios::binary | std::ios::trunc);
    o.write(b.data(), static_cast<std::streamsize>(b.size()));
    return o.good();
}

std::string texture_name(const Mesh& m) {
    if (m.tint == 0xFFFFFF) return m.texture;
    char c[16];
    std::snprintf(c, sizeof c, "_%06X", static_cast<unsigned>(m.tint & 0xFFFFFFu));
    const auto dot = m.texture.rfind('.');
    return m.texture.substr(0, dot) + c + (dot == std::string::npos ? std::string() : m.texture.substr(dot));
}

bool write_sco(const std::filesystem::path& folder, const std::string& name, const std::vector<std::vector<const Mesh*>>& parts) {
    std::string sco = "Casa del modo Historia (Feditor, house_gen)\n\n[friendlyname]\n" + name + "\n\n[noterrainadd]\n\n";
    for (std::size_t p = 0; p < parts.size(); ++p) {
        o3d::WritableMesh w;
        w.z_up = true;
        std::string matl;
        std::map<std::string, int> times;
        for (const Mesh* m : parts[p]) {
            if (m->idx.empty()) continue;
            const auto at = static_cast<std::uint32_t>(w.vertices.size());
            for (const auto& v : m->v) w.vertices.push_back({{v.x, v.y, v.z}, {v.nx, v.ny, v.nz}, {v.u, v.v}});
            const auto mat = static_cast<std::uint16_t>(w.materials.size());
            for (std::size_t i = 0; i + 2 < m->idx.size(); i += 3) w.triangles.push_back({at + m->idx[i], at + m->idx[i + 1], at + m->idx[i + 2], mat});
            o3d::Material q;
            for (int k = 0; k < 4; ++k) q.fixed.diffuse[k] = 1.f;
            const bool shine = m->surface == Surface::Glass || m->surface == Surface::Metal;
            for (int k = 0; k < 3; ++k) q.fixed.specular[k] = shine ? 0.5f : 0.06f;
            q.fixed.power = shine ? 60.f : 12.f;
            q.texture = texture_name(*m);
            matl += "[matl]\n" + q.texture + "\n" + std::to_string(times[q.texture]++) + "\n\n";
            if (m->texture == "casa_vidrio.dds") matl += "[matl_alpha]\n2\n\n";
            w.materials.push_back(std::move(q));
        }
        if (w.triangles.empty()) continue;
        const std::string file = name + (parts.size() > 1 ? "_" + std::to_string(p) : std::string()) + ".o3d";
        if (!o3d::write_o3d_file(folder / "model" / file, w)) return false;
        sco += "[mesh]\n" + file + "\n\n" + matl;
    }
    std::ofstream f(folder / (name + ".sco"), std::ios::binary | std::ios::trunc);
    for (const char c : sco) {
        if (c == '\n') f.put('\r');
        f.put(c);
    }
    return f.good();
}

} // namespace

bool save(const House& h, const std::filesystem::path& folder, const std::string& name, const std::filesystem::path& textures, const std::vector<std::int64_t>& paint) {
    if (!h.ok) return false;
    std::error_code ec;
    std::filesystem::create_directories(folder / "model", ec), std::filesystem::create_directories(folder / "texture", ec);
    std::vector<Mesh> all = h.meshes;
    for (auto& m : all)
        if (m.surface == Surface::Wall && m.room >= 0 && static_cast<std::size_t>(m.room) < paint.size() && paint[static_cast<std::size_t>(m.room)] >= 0)
            m.tint = static_cast<std::uint32_t>(paint[static_cast<std::size_t>(m.room)]) & 0xFFFFFFu;
    // outside, then each room; the glass the last: it is seen through
    std::vector<std::vector<const Mesh*>> parts(h.rooms.size() + 2);
    for (const auto& m : all) parts[m.texture == "casa_vidrio.dds" ? parts.size() - 1 : static_cast<std::size_t>(m.room + 1)].push_back(&m);
    bool ok = write_sco(folder, name, parts);
    for (std::size_t i = 0; i < h.doors.size(); ++i) ok = write_sco(folder, name + "_p" + std::to_string(i), {{&h.doors[i].leaf}}) && ok;
    std::vector<const Mesh*> used;
    for (const auto& m : all) used.push_back(&m);
    for (const auto& d : h.doors) used.push_back(&d.leaf);
    for (const Mesh* m : used) {
        const auto to = folder / "texture" / texture_name(*m);
        if (std::filesystem::exists(to, ec)) continue;
        if (m->tint == 0xFFFFFF) ok = std::filesystem::copy_file(textures / m->texture, to, ec) && ok;
        else ok = tint_dds(textures / m->texture, to, m->tint) && ok;
    }
    return ok;
}

} // namespace omsi::house
