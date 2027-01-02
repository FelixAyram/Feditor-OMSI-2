// Part of route_map_gen.cpp: the houses. The ones on the map as they are drawn there (and as route_map_gen_prints.inc.cpp
// leaves them); where nobody has drawn them and the photo shows roofs, lots along the streets: houses of our own and, out
// of Latin America, some of the game's among them. What a house is and how high follows OpenAgus (src/zone/plan.rs).

// Buildings every OMSI 2 has (Sceneryobjects\Buildings_MC, made for its own maps), so a map can be handed on: plain
// blocks and shops of the 1950s to 80s with blind side walls. No town halls, churches, stations nor 19th century Berlin.
// front: the side with the door, in the object's own frame (0: +x, 3: -y). Their sizes are read from the model.
namespace {

std::vector<std::string> hk_csv_fields(std::string_view line) {
    if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
    std::vector<std::string> fields;
    std::string field;
    bool quoted = false;
    for (std::size_t i = 0; i < line.size(); ++i) {
        const char c = line[i];
        if (c == '"') {
            if (quoted && i + 1 < line.size() && line[i + 1] == '"') field.push_back('"'), ++i;
            else quoted = !quoted;
        } else if (c == ',' && !quoted) {
            fields.push_back(std::move(field));
            field.clear();
        } else field.push_back(c);
    }
    fields.push_back(std::move(field));
    return fields;
}

bool hk_number(std::string_view text, double& value) {
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value, std::chars_format::general);
    return error == std::errc{} && end == text.data() + text.size() && std::isfinite(value);
}

fs::path hk_path(std::string_view text) {
    std::u8string utf8;
    utf8.reserve(text.size());
    for (const unsigned char c : text) utf8.push_back(static_cast<char8_t>(c));
    return fs::path(utf8);
}

bool hk_sheet_name(std::string_view name) {
    return !name.empty() && std::all_of(name.begin(), name.end(), [](unsigned char c) {
        return std::isalnum(c) || c == '-';
    });
}

bool hk_obj_index(std::string_view text, std::size_t count, std::size_t& index) {
    if (text.empty()) return false;
    int value = 0;
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
    if (error != std::errc{} || end != text.data() + text.size() || value == 0) return false;
    const long long resolved = value > 0 ? static_cast<long long>(value - 1) : static_cast<long long>(count) + value;
    if (resolved < 0 || static_cast<unsigned long long>(resolved) >= count) return false;
    index = static_cast<std::size_t>(resolved);
    return true;
}

struct HkObjCorner {
    std::size_t position = 0;
    std::size_t uv = 0;
    std::size_t normal = 0;
    bool has_uv = false, has_normal = false;
};
struct HkObjTriangle {
    HkObjCorner corners[3];
    std::string material;
};

bool hk_obj_corner(std::string_view token, std::size_t positions, std::size_t uvs, std::size_t normals, HkObjCorner& out) {
    const std::size_t first = token.find('/');
    const std::size_t second = first == std::string_view::npos ? std::string_view::npos : token.find('/', first + 1);
    if (!hk_obj_index(token.substr(0, first), positions, out.position)) return false;
    if (first == std::string_view::npos) return true;
    const std::size_t uv_end = second == std::string_view::npos ? token.size() : second;
    if (uv_end > first + 1) {
        if (!hk_obj_index(token.substr(first + 1, uv_end - first - 1), uvs, out.uv)) return false;
        out.has_uv = true;
    }
    if (second != std::string_view::npos && second + 1 < token.size()) {
        if (!hk_obj_index(token.substr(second + 1), normals, out.normal)) return false;
        out.has_normal = true;
    }
    return true;
}

bool hk_triangulate_face(const std::vector<HkObjCorner>& source, const std::vector<std::array<double, 3>>& positions,
                         const std::string& material, std::vector<HkObjTriangle>& output) {
    std::vector<HkObjCorner> face;
    face.reserve(source.size());
    const auto same_position = [&](const HkObjCorner& a, const HkObjCorner& b) {
        if (a.position == b.position) return true;
        const auto& p = positions[a.position];
        const auto& q = positions[b.position];
        const double x = p[0] - q[0], y = p[1] - q[1], z = p[2] - q[2];
        return x * x + y * y + z * z <= 1e-20;
    };
    for (const auto& corner : source)
        if (face.empty() || !same_position(face.back(), corner)) face.push_back(corner);
    if (face.size() > 2 && same_position(face.front(), face.back())) face.pop_back();
    if (face.size() < 3) return false;

    std::array<double, 3> newell{};
    for (std::size_t i = 0; i < face.size(); ++i) {
        const auto& a = positions[face[i].position];
        const auto& b = positions[face[(i + 1) % face.size()].position];
        newell[0] += (a[1] - b[1]) * (a[2] + b[2]);
        newell[1] += (a[2] - b[2]) * (a[0] + b[0]);
        newell[2] += (a[0] - b[0]) * (a[1] + b[1]);
    }
    const int drop = std::fabs(newell[0]) > std::fabs(newell[1])
                         ? (std::fabs(newell[0]) > std::fabs(newell[2]) ? 0 : 2)
                         : (std::fabs(newell[1]) > std::fabs(newell[2]) ? 1 : 2);
    const auto project = [&](const HkObjCorner& corner) {
        const auto& p = positions[corner.position];
        if (drop == 0) return V2d{p[1], p[2]};
        if (drop == 1) return V2d{p[0], p[2]};
        return V2d{p[0], p[1]};
    };
    const auto cross2 = [](V2d a, V2d b, V2d c) { return (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x); };
    double area = 0, lo_x = 1e300, lo_y = 1e300, hi_x = -1e300, hi_y = -1e300;
    for (std::size_t i = 0; i < face.size(); ++i) {
        const V2d a = project(face[i]), b = project(face[(i + 1) % face.size()]);
        area += a.x * b.y - b.x * a.y;
        lo_x = (std::min)(lo_x, a.x), hi_x = (std::max)(hi_x, a.x);
        lo_y = (std::min)(lo_y, a.y), hi_y = (std::max)(hi_y, a.y);
    }
    const double span = (std::max)(hi_x - lo_x, hi_y - lo_y);
    const double epsilon = (std::max)(1e-12, span * span * 1e-12);
    if (!std::isfinite(area) || std::fabs(area) <= epsilon) return false;

    std::vector<std::size_t> ring(face.size());
    std::iota(ring.begin(), ring.end(), 0);
    bool changed = true;
    while (changed && ring.size() > 3) {
        changed = false;
        for (std::size_t i = 0; i < ring.size(); ++i) {
            const auto prev = ring[(i + ring.size() - 1) % ring.size()], cur = ring[i], next = ring[(i + 1) % ring.size()];
            if (std::fabs(cross2(project(face[prev]), project(face[cur]), project(face[next]))) <= epsilon) {
                ring.erase(ring.begin() + static_cast<std::ptrdiff_t>(i));
                changed = true;
                break;
            }
        }
    }
    if (ring.size() < 3) return false;
    const double direction = area > 0 ? 1.0 : -1.0;
    std::vector<HkObjTriangle> result;
    result.reserve(ring.size() - 2);
    while (ring.size() > 3) {
        bool clipped = false;
        for (std::size_t i = 0; i < ring.size(); ++i) {
            const auto prev = ring[(i + ring.size() - 1) % ring.size()], cur = ring[i], next = ring[(i + 1) % ring.size()];
            const V2d a = project(face[prev]), b = project(face[cur]), c = project(face[next]);
            if (direction * cross2(a, b, c) <= epsilon) continue;
            bool contains_vertex = false;
            for (const auto candidate : ring) {
                if (candidate == prev || candidate == cur || candidate == next) continue;
                const V2d p = project(face[candidate]);
                if (direction * cross2(a, b, p) >= -epsilon && direction * cross2(b, c, p) >= -epsilon &&
                    direction * cross2(c, a, p) >= -epsilon) {
                    contains_vertex = true;
                    break;
                }
            }
            if (contains_vertex) continue;
            result.push_back({{face[prev], face[cur], face[next]}, material});
            ring.erase(ring.begin() + static_cast<std::ptrdiff_t>(i));
            clipped = true;
            break;
        }
        if (!clipped) return false;
    }
    if (direction * cross2(project(face[ring[0]]), project(face[ring[1]]), project(face[ring[2]])) <= epsilon) return false;
    result.push_back({{face[ring[0]], face[ring[1]], face[ring[2]]}, material});
    output.insert(output.end(), result.begin(), result.end());
    return true;
}

bool hk_within(const fs::path& root, const fs::path& path) {
    const fs::path relative = path.lexically_relative(root);
    return !relative.empty() && !relative.is_absolute() && *relative.begin() != "..";
}

bool hk_building_obj_path(const fs::path& relative) {
    if (relative.empty()) return false;
    if (!relative.has_parent_path()) return true;
    std::string category = path_utf8(*relative.begin());
    std::transform(category.begin(), category.end(), category.begin(),
                   [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
    return category == "BUILDING";
}

// At another size, each pixel the mean of those it covers.
Image hk_scaled(const Image& im, int w, int h) {
    if (w == im.w && h == im.h) return im;
    Image o;
    o.w = w, o.h = h, o.bgr.resize(static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * 3);
    const auto at = [](int i, int n, int of) { return static_cast<int>(static_cast<long long>(i) * of / n); };
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const int x0 = at(x, w, im.w), x1 = (std::max)(x0 + 1, at(x + 1, w, im.w)), y0 = at(y, h, im.h), y1 = (std::max)(y0 + 1, at(y + 1, h, im.h));
            unsigned sum[3]{};
            for (int v = y0; v < y1; ++v)
                for (int u = x0; u < x1; ++u)
                    for (int c = 0; c < 3; ++c) sum[c] += im.bgr[(static_cast<std::size_t>(v) * static_cast<std::size_t>(im.w) + static_cast<std::size_t>(u)) * 3 + static_cast<std::size_t>(c)];
            const unsigned n = static_cast<unsigned>((x1 - x0) * (y1 - y0));
            for (int c = 0; c < 3; ++c) o.bgr[(static_cast<std::size_t>(y) * static_cast<std::size_t>(w) + static_cast<std::size_t>(x)) * 3 + static_cast<std::size_t>(c)] = static_cast<std::uint8_t>(sum[c] / n);
        }
    return o;
}

bool write_hk_obj_sco(const fs::path& sheet_dir, const fs::path& obj_path, const fs::path& sco_dir, const std::string& stem,
                      V2d placement, const std::function<bool(V2d)>& on_road) {
    using Position = std::array<double, 3>;
    using Uv = std::array<double, 2>;
    std::vector<Position> positions, normals;
    std::vector<Uv> uvs;
    std::vector<HkObjTriangle> triangles;
    std::vector<fs::path> libraries;
    std::string material_name;
    std::ifstream obj(obj_path);
    if (!obj) return false;
    std::string line;
    while (std::getline(obj, line)) {
        std::istringstream input(line);
        std::string kind;
        input >> kind;
        if (kind == "v") {
            Position point{};
            if (!(input >> point[0] >> point[1] >> point[2]) ||
                !std::all_of(point.begin(), point.end(), [](double value) { return std::isfinite(value); })) return false;
            positions.push_back(point);
        } else if (kind == "vt") {
            Uv uv{};
            if (!(input >> uv[0] >> uv[1]) || !std::isfinite(uv[0]) || !std::isfinite(uv[1])) return false;
            uv[0] = std::clamp(uv[0], 0.0001, 0.9999);
            uv[1] = std::clamp(uv[1], 0.0001, 0.9999);
            uvs.push_back(uv);
        } else if (kind == "vn") {
            Position normal{};
            if (!(input >> normal[0] >> normal[1] >> normal[2]) ||
                !std::all_of(normal.begin(), normal.end(), [](double value) { return std::isfinite(value); })) return false;
            normals.push_back(normal);
        } else if (kind == "mtllib") {
            std::string library;
            while (input >> library) libraries.push_back(hk_path(library));
        } else if (kind == "usemtl") {
            input >> material_name;
        } else if (kind == "f") {
            std::vector<HkObjCorner> face;
            std::string token;
            while (input >> token && !token.starts_with('#')) {
                HkObjCorner corner;
                if (!hk_obj_corner(token, positions.size(), uvs.size(), normals.size(), corner)) return false;
                face.push_back(corner);
            }
            // Ear clipping keeps concave footprints inside their outline; a fan can create long ribbons.
            std::vector<HkObjTriangle> clipped;
            if (hk_triangulate_face(face, positions, material_name, clipped))
                for (auto& triangle : clipped) {
                    // The OBJ-to-mesh axis swap reverses handedness, so reverse each face's winding.
                    std::swap(triangle.corners[1], triangle.corners[2]);
                    triangles.push_back(std::move(triangle));
                }
        }
    }
    if (positions.empty() || triangles.empty()) return false;

    std::vector<o3d::Material> materials(1);
    materials[0].fixed.diffuse[0] = materials[0].fixed.diffuse[1] = materials[0].fixed.diffuse[2] = materials[0].fixed.diffuse[3] = 1.f;
    materials[0].fixed.power = 5.f;
    std::map<std::string, std::size_t> material_ids{{"", 0}};
    std::map<std::size_t, fs::path> textures;
    std::size_t current = 0;
    for (const auto& library : libraries) {
        if (library.is_absolute() || std::any_of(library.begin(), library.end(), [](const fs::path& part) { return part == ".."; })) return false;
        std::ifstream mtl(obj_path.parent_path() / library);
        if (!mtl) {
            log::warn("routegen: missing HK building MTL: " + path_utf8(obj_path.parent_path() / library));
            continue;
        }
        while (std::getline(mtl, line)) {
            std::istringstream input(line);
            std::string kind;
            input >> kind;
            if (kind == "newmtl") {
                std::string name;
                input >> name;
                const auto [it, inserted] = material_ids.try_emplace(name, materials.size());
                if (inserted) {
                    materials.emplace_back();
                    auto& material = materials.back();
                    material.fixed.diffuse[0] = material.fixed.diffuse[1] = material.fixed.diffuse[2] = material.fixed.diffuse[3] = 1.f;
                    material.fixed.power = 5.f;
                }
                current = it->second;
            } else if (current < materials.size() && (kind == "Kd" || kind == "Ks" || kind == "Ke")) {
                float values[3]{};
                if (!(input >> values[0] >> values[1] >> values[2])) continue;
                if (kind == "Kd") {
                    for (int i = 0; i < 3; ++i)
                        materials[current].fixed.diffuse[i] = std::isfinite(values[i]) ? std::clamp(values[i], 0.25f, 1.f) : 1.f;
                    materials[current].fixed.diffuse[3] = 1.f;
                } else if (kind == "Ks") {
                    for (int i = 0; i < 3; ++i)
                        materials[current].fixed.specular[i] = std::isfinite(values[i]) ? std::clamp(values[i], 0.f, 0.12f) : 0.f;
                } else {
                    materials[current].fixed.emission[0] = materials[current].fixed.emission[1] = materials[current].fixed.emission[2] = 0.f;
                }
            } else if (current < materials.size() && kind == "Ns") {
                float power = 5.f;
                if (input >> power) materials[current].fixed.power = std::isfinite(power) ? std::clamp(power, 1.f, 24.f) : 5.f;
            } else if (current < materials.size() && kind == "map_Kd") {
                std::string reference, token;
                while (input >> token) reference = token;
                if (!reference.empty()) textures[current] = obj_path.parent_path() / library.parent_path() / hk_path(reference);
            }
        }
    }
    for (const auto& triangle : triangles) {
        if (!triangle.material.empty() && !material_ids.count(triangle.material)) {
            material_ids[triangle.material] = materials.size();
            materials.emplace_back();
            auto& material = materials.back();
            material.fixed.diffuse[0] = material.fixed.diffuse[1] = material.fixed.diffuse[2] = material.fixed.diffuse[3] = 1.f;
            material.fixed.power = 5.f;
        }
    }

    std::error_code ec;
    const fs::path sheet_root = fs::weakly_canonical(sheet_dir, ec);
    if (ec) return false;
    for (const auto& [id, source] : textures) {
        const fs::path texture_source = fs::weakly_canonical(source, ec);
        if (ec || !hk_within(sheet_root, texture_source) || !fs::is_regular_file(texture_source, ec)) {
            log::warn("routegen: unsafe or missing HK building texture for " + path_utf8(obj_path));
            return false;
        }
        const std::string texture_name = stem + "_m" + std::to_string(id) + ".dds";
        const fs::path texture_output = sco_dir / "texture" / hk_path(texture_name);
        Image image = load_image(texture_source);
        if (image.ok()) { // (the game wants them in powers of two)
            const auto side = [](int n) { return static_cast<int>((std::min)(2048u, (std::max)(4u, std::bit_floor(static_cast<unsigned>(n) + static_cast<unsigned>(n) / 2)))); };
            image = hk_scaled(image, side(image.w), side(image.h));
        }
        if (!image.ok() || !save_dds(texture_output, image)) {
            log::warn("routegen: could not convert HK building texture: " + path_utf8(texture_source));
            return false;
        }
        materials[id].texture = texture_name;
    }

    std::vector<HkObjTriangle> valid_triangles;
    valid_triangles.reserve(triangles.size());
    std::vector<bool> used_positions(positions.size());
    for (const auto& source : triangles) {
        const auto local_point = [&](const HkObjCorner& corner) {
            const auto& v = positions[corner.position];
            return Position{v[0], v[2], v[1]};
        };
        const Position p0 = local_point(source.corners[0]), p1 = local_point(source.corners[1]), p2 = local_point(source.corners[2]);
        const Position a{p1[0] - p0[0], p1[1] - p0[1], p1[2] - p0[2]}, b{p2[0] - p0[0], p2[1] - p0[1], p2[2] - p0[2]};
        const Position cross{a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
        const double area2 = cross[0] * cross[0] + cross[1] * cross[1] + cross[2] * cross[2];
        if (!std::isfinite(area2) || area2 <= 1e-20) continue;
        valid_triangles.push_back(source);
        for (const auto& corner : source.corners) used_positions[corner.position] = true;
    }
    triangles = std::move(valid_triangles);
    if (triangles.empty()) return false;

    double min_x = std::numeric_limits<double>::infinity(), max_x = -min_x;
    double min_n = min_x, max_n = -min_x;
    double min_height = std::numeric_limits<double>::infinity();
    for (std::size_t i = 0; i < positions.size(); ++i) {
        if (!used_positions[i]) continue;
        const auto& point = positions[i];
        min_x = (std::min)(min_x, point[0]);
        max_x = (std::max)(max_x, point[0]);
        min_n = (std::min)(min_n, point[2]);
        max_n = (std::max)(max_n, point[2]);
        min_height = (std::min)(min_height, point[1]);
    }
    const double center_x = (min_x + max_x) * 0.5, center_n = (min_n + max_n) * 0.5;
    o3d::WritableMesh mesh;
    mesh.z_up = true;
    mesh.materials = std::move(materials);
    std::map<std::pair<std::size_t, std::size_t>, Position> normal_sums;
    std::vector<std::pair<std::size_t, std::size_t>> normal_keys;
    std::vector<Position> fallback_normals;
    std::size_t flat_normal_group = 0;
    for (const auto& source : triangles) {
        const auto material = material_ids.find(source.material);
        const std::uint16_t material_id = static_cast<std::uint16_t>(material == material_ids.end() ? 0 : material->second);
        o3d::TriangleU32 triangle{};
        triangle.material = material_id;
        Position face_normal{};
        auto point = [&](const HkObjCorner& corner) {
            const auto& v = positions[corner.position];
            return Position{v[0] - center_x, v[2] - center_n, v[1]};
        };
        HkObjTriangle oriented = source;
        Position p0 = point(oriented.corners[0]), p1 = point(oriented.corners[1]), p2 = point(oriented.corners[2]);
        // Keep imported geometry out of generated street and sidewalk surfaces.
        if (on_road) {
            const V2d samples[] = {
                {p0[0], p0[1]}, {p1[0], p1[1]}, {p2[0], p2[1]},
                {(p0[0] + p1[0]) * 0.5, (p0[1] + p1[1]) * 0.5},
                {(p1[0] + p2[0]) * 0.5, (p1[1] + p2[1]) * 0.5},
                {(p2[0] + p0[0]) * 0.5, (p2[1] + p0[1]) * 0.5},
                {(p0[0] + p1[0] + p2[0]) / 3.0, (p0[1] + p1[1] + p2[1]) / 3.0},
            };
            if (std::all_of(std::begin(samples), std::end(samples), [&](V2d point) { return on_road(placement + point); })) continue;
        }
        const auto recalculate_face_normal = [&] {
            const Position a{p1[0] - p0[0], p1[1] - p0[1], p1[2] - p0[2]}, b{p2[0] - p0[0], p2[1] - p0[1], p2[2] - p0[2]};
            face_normal = {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
            return std::sqrt(face_normal[0] * face_normal[0] + face_normal[1] * face_normal[1] + face_normal[2] * face_normal[2]);
        };
        double normal_length = recalculate_face_normal();
        if (!std::isfinite(normal_length) || normal_length <= 1e-10) continue;
        Position imported_normal{};
        int imported_normal_count = 0;
        for (const auto& corner : oriented.corners) {
            if (!corner.has_normal) continue;
            const auto& normal = normals[corner.normal];
            imported_normal[0] += normal[0], imported_normal[1] += normal[2], imported_normal[2] += normal[1];
            ++imported_normal_count;
        }
        const double imported_length = std::sqrt(imported_normal[0] * imported_normal[0] + imported_normal[1] * imported_normal[1] +
                                                 imported_normal[2] * imported_normal[2]);
        if (imported_normal_count && std::isfinite(imported_length) && imported_length > 1e-10 &&
            imported_normal[0] * face_normal[0] + imported_normal[1] * face_normal[1] + imported_normal[2] * face_normal[2] < 0) {
            std::swap(oriented.corners[1], oriented.corners[2]);
            p1 = point(oriented.corners[1]), p2 = point(oriented.corners[2]);
            normal_length = recalculate_face_normal();
            if (!std::isfinite(normal_length) || normal_length <= 1e-10) continue;
        }
        if (normal_length > 1e-12)
            for (double& value : face_normal) value /= normal_length;
        std::uint32_t* indices[] = {&triangle.i0, &triangle.i1, &triangle.i2};
        const std::size_t flat_group = normals.size() + flat_normal_group++;
        for (int i = 0; i < 3; ++i) {
            const auto& corner = oriented.corners[i];
            const auto& v = positions[corner.position];
            o3d::Vertex vertex{};
            vertex.position[0] = static_cast<float>(v[0] - center_x);
            vertex.position[1] = static_cast<float>(v[2] - center_n);
            // The object instance sits on local terrain, so store height above the model's base.
            vertex.position[2] = static_cast<float>(v[1] - min_height);
            if (corner.has_normal) {
                const auto& normal = normals[corner.normal];
                Position local_normal{normal[0], normal[2], normal[1]};
                double length = std::sqrt(local_normal[0] * local_normal[0] + local_normal[1] * local_normal[1] + local_normal[2] * local_normal[2]);
                if (std::isfinite(length) && length > 1e-10) {
                    for (double& value : local_normal) value /= length;
                    const double alignment = local_normal[0] * face_normal[0] + local_normal[1] * face_normal[1] + local_normal[2] * face_normal[2];
                    if (alignment < 0) for (double& value : local_normal) value = -value;
                    if (std::fabs(alignment) > 0.05) {
                        for (int k = 0; k < 3; ++k) vertex.normal[k] = static_cast<float>(local_normal[k]);
                    } else {
                        for (int k = 0; k < 3; ++k) vertex.normal[k] = static_cast<float>(face_normal[k]);
                    }
                } else {
                    for (int k = 0; k < 3; ++k) vertex.normal[k] = static_cast<float>(face_normal[k]);
                }
            } else {
                for (int k = 0; k < 3; ++k) vertex.normal[k] = static_cast<float>(face_normal[k]);
            }
            if (corner.has_uv) {
                vertex.uv[0] = static_cast<float>(uvs[corner.uv][0]);
                // Open3Dhk OBJ UVs use a bottom-left image origin; WIC/DDS rows
                // are top-down, so invert V before sampling the converted texture.
                vertex.uv[1] = static_cast<float>(1.0 - uvs[corner.uv][1]);
            }
            const auto normal_key = std::pair{corner.position, corner.has_normal ? corner.normal : flat_group};
            auto& sum = normal_sums[normal_key];
            for (int k = 0; k < 3; ++k) sum[k] += face_normal[k] * normal_length;
            *indices[i] = static_cast<std::uint32_t>(mesh.vertices.size());
            mesh.vertices.push_back(vertex);
            normal_keys.push_back(normal_key);
            fallback_normals.push_back(face_normal);
        }
        mesh.triangles.push_back(triangle);
    }
    for (std::size_t i = 0; i < mesh.vertices.size(); ++i) {
        Position normal = normal_sums[normal_keys[i]];
        double length = std::sqrt(normal[0] * normal[0] + normal[1] * normal[1] + normal[2] * normal[2]);
        if (!std::isfinite(length) || length <= 1e-10) normal = fallback_normals[i];
        else for (double& value : normal) value /= length;
        const auto& fallback = fallback_normals[i];
        if (normal[0] * fallback[0] + normal[1] * fallback[1] + normal[2] * fallback[2] < 0)
            for (double& value : normal) value = -value;
        for (int k = 0; k < 3; ++k) mesh.vertices[i].normal[k] = static_cast<float>(normal[k]);
    }
    return write_house_sco(sco_dir, stem, std::move(mesh), true, true);
}

} // namespace

struct StockName {
    const char* name;
    int front;
};
constexpr StockName kStock[] = {
    {"bw_50s_05", 0},    {"bw_50s_06B", 0},   {"bw_50s_09", 3},    {"bw_50s_11", 0},    {"bw_50s_16", 0},   {"bw_50s_17", 0},
    {"bw_50s_18", 0},    {"bw_50s_24", 0},    {"bw_70s_07", 0},    {"bw_80s_05", 0},    {"bw_row50s_03", 0}, {"bw_row50s_04", 0},
    {"bw_row50s_06", 0}, {"bw_row50s_07", 0}, {"bw_row80s_04", 0}, {"bw_row80s_07", 0}, {"bw_row80s_08", 0}, {"bw_row80s_09", 0},
    {"bw_row80s_10", 0}, {"bw_row80s_11A", 0}, {"bw_row80s_11B", 0}, {"bw_row80s_16", 0},
    // (over the roofs)
    {"bw_50s_03A", 0},   {"bw_50s_04", 0},    {"bw_50s_06A", 0},   {"bw_60s_02A", 0},   {"bw_70s_02A", 0},  {"bw_70s_04A", 0},
    {"bw_hoch_12", 0},
};

[[nodiscard]] bool quads_meet(const std::vector<V2d>& a, const std::vector<V2d>& b, double slack) {
    for (const auto* s : {&a, &b})
        for (std::size_t i = 0; i < s->size(); ++i) {
            const V2d n = right_of(norm((*s)[(i + 1) % s->size()] - (*s)[i]));
            double a0 = 1e18, a1 = -1e18, b0 = 1e18, b1 = -1e18;
            for (const auto& p : a) a0 = (std::min)(a0, dot(p, n)), a1 = (std::max)(a1, dot(p, n));
            for (const auto& p : b) b0 = (std::min)(b0, dot(p, n)), b1 = (std::max)(b1, dot(p, n));
            if (a1 < b0 + slack || b1 < a0 + slack) return false;
        }
    return true;
}


// The stock buildings that are there, with the size of their models.
void Gen::load_stock() {
    read_listed();
    std::vector<std::pair<fs::path, int>> files;
    const auto& own = mine[static_cast<std::size_t>(ObjectKind::house)];
    for (const auto& o : own) files.push_back({opt.omsi_root / fs::u8path(o.path), o.face < 0 ? 0 : o.face});
    if (own.empty())
        for (const auto& n : kStock) files.push_back({opt.omsi_root / "Sceneryobjects" / "Buildings_MC" / (std::string(n.name) + ".sco"), n.front});
    std::vector<std::optional<Stock>> got(files.size()); // (a disk with a hundred models to read: some at a time)
    parallel(static_cast<int>(files.size()), workers(), job, [&](int fi) {
        const auto& [file, front] = files[static_cast<std::size_t>(fi)];
        const fs::path dir = file.parent_path();
        std::ifstream in(file, std::ios::binary);
        if (!in) return;
        Stock s;
        s.sco = file;
        s.front = front;
        double lo[3] = {1e9, 1e9, 1e9}, hi[3] = {-1e9, -1e9, -1e9};
        std::string l;
        bool ok = true, any = false;
        const auto line = [&] {
            if (!std::getline(in, l)) return false;
            while (!l.empty() && (l.back() == '\r' || l.back() == ' ' || l.back() == '\t')) l.pop_back();
            return true;
        };
        while (line()) {
            if (l != "[mesh]" || !line()) continue;
            const auto m = o3d::load_mapped(dir / "model" / text_path(l)); // (its name is in the user's code page, as the game reads it)
            if (!m) {
                ok = false;
                break;
            }
            std::vector<o3d::Vertex> v;
            o3d::prepare_o3d_mesh_vertices_for_gpu(m->mesh(), v);
            for (const auto& q : v)
                for (int k = 0; k < 3; ++k) lo[k] = (std::min)(lo[k], static_cast<double>(q.position[k])), hi[k] = (std::max)(hi[k], static_cast<double>(q.position[k]));
            any |= !v.empty();
        }
        if (!ok || !any) return;
        const bool x = front == 0 || front == 2; // (its front looks along its own x)
        s.width = x ? hi[1] - lo[1] : hi[0] - lo[0];
        s.depth = x ? hi[0] - lo[0] : hi[1] - lo[1];
        s.height = hi[2];
        s.mid = {(lo[0] + hi[0]) * 0.5, (lo[1] + hi[1]) * 0.5};
        if (own.empty() ? s.width < 6 || s.width > 34 || s.depth < 6 || s.depth > 24 || s.height < 3 || lo[2] < -1.5
                        : s.width < 3 || s.width > 70 || s.depth < 3 || s.depth > 50 || s.height < 2) return;
        got[static_cast<std::size_t>(fi)] = std::move(s);
    });
    for (auto& g : got)
        if (g) stock.push_back(std::move(*g));
    log::info("routegen: " + std::to_string(stock.size()) + " of " + std::to_string(files.size()) + " stock buildings");
}

// How far the nearest street's paving is, looked for as far as `most` (road_gap sees 40 m).
double Gen::street_within(V2d p, double most) const {
    double best = 1e9;
    const auto c = cell(p);
    for (int r = 0; (r - 1) * 40.0 - 15 < (std::min)(best, most); ++r)
        for (int a = -r; a <= r; ++a)
            for (int b = -r; b <= r; b += (a == -r || a == r || r == 0) ? 1 : 2 * r)
                if (const auto it = rs_grid.find({c.first + a, c.second + b}); it != rs_grid.end())
                    for (const int i : it->second) best = (std::min)(best, len(p - rs[static_cast<std::size_t>(i)].p) - rs[static_cast<std::size_t>(i)].half);
    return best;
}

// Whether a house of so many floors can be seen from a street that is there: only the line's own streets are made, so
// what lies behind the first row stays out, but for towers over its roofs.
bool Gen::house_shows(const std::vector<V2d>& poly, int floors) const {
    if (!opt.only_route) return true;
    const double most = floors >= 8 ? 160.0 : 60.0;
    V2d c{};
    double r = 0;
    for (const auto& p : poly) c = c + p * (1.0 / static_cast<double>(poly.size()));
    for (const auto& p : poly) r = (std::max)(r, len(p - c));
    const double g = street_within(c, most + r);
    if (g <= most) return true;
    if (g > most + r) return false;
    return std::any_of(poly.begin(), poly.end(), [&](V2d p) { return street_within(p, most) <= most; });
}

// The asphalt's usual colour along a street, as its photo has it (cars and shadows left out: the middle one).
Rgb Gen::street_tone(const Edge& e) const {
    std::vector<Rgb> v;
    for (double s = 2; s < e.length; s += 4) {
        const Spot o = spot(e, s);
        if (!has_aerial(o.p)) continue;
        for (const double q : {-1.6, 0.0, 1.6}) v.push_back(color(o.p + right_of(o.d) * q, 0));
    }
    if (v.empty()) return {0, 0, 0};
    std::nth_element(v.begin(), v.begin() + static_cast<std::ptrdiff_t>(v.size() / 2), v.end(),
                     [](Rgb a, Rgb b) { return a.r + a.g + a.b < b.r + b.g + b.b; });
    return v[v.size() / 2];
}

// lot: front left, front right, back right, back left
Gen::Look Gen::look_at(const std::vector<V2d>& lot, Rgb street) const {
    Look o;
    const V2d u = lot[1] - lot[0], v = lot[3] - lot[0];
    const int nu = (std::max)(3, static_cast<int>(len(u) / 1.0)), nv = (std::max)(3, static_cast<int>(len(v) / 1.0));
    std::vector<double> l(static_cast<std::size_t>(nu * nv));
    double sum = 0, sq = 0;
    const double sl = (street.r + street.g + street.b) / 3.0;
    for (int j = 0; j < nv; ++j)
        for (int i = 0; i < nu; ++i) {
            const Rgb c = color(lot[0] + u * ((i + 0.5) / nu) + v * ((j + 0.5) / nv), 0);
            const double q = (c.r + c.g + c.b) / 3.0;
            l[static_cast<std::size_t>(j * nu + i)] = q;
            sum += q, sq += q * q;
            o.green += green(c);
            o.dark += q < 45;
            o.light += q > 150;
            o.red += c.r > c.b + 28 && c.r > c.g + 14;
            o.street += std::fabs(q - sl) < 14 && std::fabs((c.r - c.b) - (street.r - street.b)) < 10;
        }
    for (int j = 0; j < nv; ++j)
        for (int i = 0; i < nu; ++i) {
            const double q = l[static_cast<std::size_t>(j * nu + i)];
            const double a = i + 1 < nu ? std::fabs(l[static_cast<std::size_t>(j * nu + i + 1)] - q) : 0;
            const double b = j + 1 < nv ? std::fabs(l[static_cast<std::size_t>((j + 1) * nu + i)] - q) : 0;
            o.edges += (std::max)(a, b) > 22;
        }
    const double n = nu * nv;
    o.green /= n, o.street /= n, o.dark /= n, o.light /= n, o.red /= n, o.edges /= n;
    o.spread = std::sqrt((std::max)(0.0, sq / n - (sum / n) * (sum / n)));
    return o;
}

// Whether the photo has houses there. Measured on the aerials of Buenos Aires: a roof is seldom of one colour (lit and
// shaded faces, tanks, yards), lawn and asphalt are: the first test holds for 82 of 100 lots with a mapped building, 19
// in parks, 5 on asphalt. A square with its trees, paving and parked cars passes that one, so what lies round and
// behind the lot counts too: in a block little of it is green or bright paving, and tiles are red (93 of 100 lots in
// blocks, 7 in squares). In the middle of a block that is enough by itself: a roof all in shade, one of plain sheet.
// A strip between two streets is no block.
bool Gen::roofs_there(const std::vector<V2d>& q, Rgb street) const {
    const V2d u = norm(q[1] - q[0]) * 8.0, out = norm(q[3] - q[0]), mid = (q[0] + q[1]) * 0.5;
    for (double d = 8; d < 17; d += 2)
        if (road_gap(mid + out * d) <= 0) return false;
    const Look l = look_at(q, street);
    if (l.green >= 0.75) return false;
    const Look b = look_at({q[0] - u, q[1] + u, q[1] + u + out * 28.0, q[0] - u + out * 28.0}, street);
    const double open = b.green + 0.5 * b.light - 3.0 * b.red;
    if (open < 0.28) return true;
    return open < 0.42 && (l.green < 0.5 || l.light > 0.08) && l.street < 0.3 && l.spread >= 20 && l.edges >= 0.2;
}

namespace {
// A colour as the map writes it: "#aabbcc" or its name (r < 0: none)
Rgb colour_said(const std::string& s) {
    if (s.size() == 7 && s[0] == '#')
        if (const long v = std::strtol(s.c_str() + 1, nullptr, 16); v > 0) return {static_cast<float>(v >> 16 & 255), static_cast<float>(v >> 8 & 255), static_cast<float>(v & 255)};
    static const std::map<std::string, Rgb> kNamed{{"white", {228, 226, 220}}, {"grey", {150, 150, 150}}, {"gray", {150, 150, 150}}, {"red", {170, 80, 66}}, {"brown", {140, 98, 72}}, {"yellow", {222, 194, 110}}, {"beige", {216, 200, 168}},
                                                   {"orange", {210, 138, 84}}, {"green", {132, 156, 118}}, {"blue", {116, 142, 176}}, {"pink", {216, 164, 156}}, {"black", {62, 62, 64}}, {"cream", {230, 218, 186}}, {"brick", {168, 92, 70}}};
    const auto it = kNamed.find(s);
    return it == kNamed.end() ? Rgb{-1, -1, -1} : it->second;
}
} // namespace

// The houses as they will be built: a front a step off the sidewalk's edge comes up to it (the outlines are drawn from
// photos, a metre or three off), what each wall looks onto, the cut corner of a house where two streets meet, and
// photographs that no neighbour has.
void Gen::dress_houses() {
    const bool photos = latin(); // (outlines drawn from photos)
    double la = 0, lo = 0;
    fr.to_latlon({0, 0}, la, lo);
    const bool cut_corners = la < -17 && la > -56 && lo < -53 && lo > -76; // (the "ochava": the law in the River Plate and Chile)
    const bool spanish = lo < -30 && says_y(land); // (the words over the shops of our photographs)
    std::vector<Lot*> all;
    for (auto& [k, v] : lots)
        for (auto& l : v)
            if (l.stock < 0) all.push_back(&l);
    find_series(all);
    std::map<std::pair<int, int>, std::vector<const Lot*>> filled; // by 40 m: the lots of our own, for their neighbours
    for (const Lot* l : all)
        if (l->out.x != 0 || l->out.y != 0) filled[cell(l->c)].push_back(l);
    std::map<std::pair<int, int>, std::vector<const Lot*>> games;
    for (const auto& [k, v] : lots)
        for (const auto& l : v)
            if (l.stock >= 0) games[cell(l.c)].push_back(&l);
    std::atomic<int> moved{0}, corners{0};
    std::vector<std::vector<V2d>> poly(all.size()); // (the others are looked at as they were)
    std::vector<std::vector<Wall>> sides(all.size());
    parallel(static_cast<int>(all.size()), workers(), job, [&](int i) {
        const Lot& l = *all[static_cast<std::size_t>(i)];
        const bool ours = l.out.x != 0 || l.out.y != 0;
        std::vector<V2d> p;
        for (const auto& q : l.h.poly)
            if (p.empty() || len(q - p.back()) > 0.3) p.push_back(q);
        while (p.size() > 1 && len(p.front() - p.back()) < 0.3) p.pop_back();
        double area = 0;
        for (std::size_t k = 0; k < p.size(); ++k) area += cross(p[k], p[(k + 1) % p.size()]);
        if (p.size() < 3 || std::fabs(area) < 24) return;
        if (area < 0) std::reverse(p.begin(), p.end());
        const auto other = [&](V2d q) { // another house there
            if (const auto it = area_grid.find(cell(q, 100)); it != area_grid.end())
                for (const int ai : it->second)
                    if (const auto& a = areas[static_cast<std::size_t>(ai)]; a.kind == 0 && !area_out[static_cast<std::size_t>(ai)] && in_area(a, q) && (ours || len((a.lo + a.hi) * 0.5 - l.c) > 0.01) && !(ours ? false : hash_of(a.id) == l.h.seed)) return true;
            const auto c = cell(q);
            for (const auto* of : {&filled, &games})
                for (int x = -1; x <= 1; ++x)
                    for (int y = -1; y <= 1; ++y)
                        if (const auto it = of->find({c.first + x, c.second + y}); it != of->end())
                            for (const Lot* o : it->second)
                                if (o != &l && in_ring(o->h.poly, q)) return true;
            return false;
        };
        const auto look = [&] {
            std::vector<Wall> s(p.size(), Wall::back);
            for (std::size_t k = 0; k < p.size(); ++k) {
                const V2d a = p[k], b = p[(k + 1) % p.size()], out = right_of(norm(b - a));
                int next = 0, street = 0;
                for (const double t : {0.2, 0.5, 0.8}) {
                    const V2d q = a + (b - a) * t;
                    next += other(q + out * 1.0) || other(q + out * 0.4);
                    // (walked to: the nearest street of a corner house's side is the one before it)
                    for (double d = 0.3; d < 16; d += 1.2) {
                        const V2d o = q + out * d;
                        if (d > 1 && other(o)) break;
                        if (beside(o).gap > 0.3 && !on_promenade(o, 3)) continue;
                        ++street;
                        break;
                    }
                }
                s[k] = next >= 2 ? Wall::party : street >= 2 ? Wall::front : Wall::back;
            }
            if (ours && s.size() == 4 && p.size() == l.h.poly.size() && area > 0) s[0] = Wall::front; // (quad(): its front first)
            return s;
        };
        auto s = look();
        // (none near: its widest open side is the front; but not of a hut at the back of a plot)
        if (!ours && photos && std::none_of(s.begin(), s.end(), [](Wall w) { return w == Wall::front; }) && std::fabs(area) >= 90) {
            double best = 0;
            std::size_t at = p.size();
            bool crowded = true;
            for (std::size_t k = 0; k < p.size(); ++k) {
                const V2d a = p[k], b = p[(k + 1) % p.size()], out = right_of(norm(b - a));
                const double l = len(b - a);
                double open = 0.4;
                while (open < 16 && !other((a + b) * 0.5 + out * open) && !in_ring(p, (a + b) * 0.5 + out * open)) open += 0.4;
                crowded &= open < 15.5 || l < 2.5;
                if (const double worth = open * 4 + (std::min)(l, 12.0); open >= 7 && l >= 2.5 && worth > best) best = worth, at = k;
            }
            if (at < p.size() && !crowded) s[at] = Wall::front;
        }
        if (!ours && l.more.empty())
            for (std::size_t k = 0; k < p.size(); ++k) {
                if (s[k] != Wall::front) continue;
                V2d &a = p[k], &b = p[(k + 1) % p.size()];
                const V2d out = right_of(norm(b - a));
                const double L = len(b - a);
                if (L < 3) continue;
                double least = 1e9, most = -1e9, green_ = 0, n = 0;
                bool walk = true;
                for (double t = 0.1; t < 0.95; t += 0.2) {
                    const V2d q = a + (b - a) * t;
                    const Beside by = beside(q);
                    walk &= by.walk && by.edge >= 0;
                    least = (std::min)(least, by.gap), most = (std::max)(most, by.gap);
                    if (by.gap > 5) break; // (too far to be brought there: a house with no street near has 1e9)
                    for (double d = 0.5; d < by.gap; d += 1) green_ += green(color(q + out * d, 0)), n += 1;
                }
                // (a front garden stays; a wall askew to the street has a corner near it only)
                if (l.yard > 0 || !walk || most - least > 1.6 || least < -1.5 || least > 3.2 || std::fabs(least - 0.05) < 0.1 || (n > 0 && green_ > n * 0.35)) continue;
                const V2d by = out * (least - 0.05);
                if (least > 0 && (other(a + by * 0.9 + norm(b - a) * 0.4) || other(b + by * 0.9 - norm(b - a) * 0.4))) continue;
                a = a + by, b = b + by;
                ++moved;
            }
        if (cut_corners && l.more.empty() && l.h.kind != Built::shed && l.h.kind != Built::drawn && !l.h.gable)
            for (std::size_t k = 0; k < p.size() && p.size() < 40; ++k) {
                const std::size_t before = (k + p.size() - 1) % p.size(), after = (k + 1) % p.size();
                if (s[before] != Wall::front || s[k] != Wall::front) continue;
                const V2d u = p[before] - p[k], v = p[after] - p[k];
                const double lu = len(u), lv = len(v), c = dot(u, v) / (lu * lv);
                if (lu < 6 || lv < 6 || std::fabs(c) > 0.5 || cross(v, u) <= 0) continue; // (about square, and pointing out)
                const Beside x = beside(p[k] - norm(v) * 5), y = beside(p[k] - norm(u) * 5); // (over the one street, and over the other)
                if (beside(p[k]).gap > 5 || (x.edge == y.edge && x.edge >= 0)) continue;
                const V2d q0 = p[k] + norm(u) * 2.8, q1 = p[k] + norm(v) * 2.8;
                p[k] = q0;
                p.insert(p.begin() + static_cast<std::ptrdiff_t>(k + 1), q1);
                s.insert(s.begin() + static_cast<std::ptrdiff_t>(k), Wall::front); // (the cut itself, then the wall that began here)
                ++corners;
                ++k;
            }
        poly[static_cast<std::size_t>(i)] = std::move(p);
        sides[static_cast<std::size_t>(i)] = std::move(s);
    });
    if (job.cancelled()) return;
    const int twins = join_series(all, poly, sides);
    std::map<int, unsigned> kin_look; // by series: the front its first house has
    std::map<std::pair<int, int>, std::vector<std::pair<V2d, std::vector<int>>>> seen; // by 26 m
    int with = 0, plain = 0;
    int shaped = 0;
    std::array<int, 4> kinds{}; // by Built
    std::map<int, int> by_look;
    for (std::size_t i = 0; i < all.size(); ++i) {
        House& h = all[i]->h;
        if (poly[i].empty()) {
            h.kind = Built::drawn;
            continue;
        }
        if (poly[i].size() != h.poly.size()) h.plain_mask = 0;
        h.poly = std::move(poly[i]), h.sides = std::move(sides[i]);
        const CityLook& city = all_looks()[static_cast<std::size_t>(h.city)];
        if (h.kind != Built::drawn && h.floors == 1 && all[i]->more.empty() && h.poly.size() < 31 && area_size(h.poly) < 26 &&
            std::none_of(h.sides.begin(), h.sides.end(), [](Wall w) { return w == Wall::party; })) { // (a booth or a shed by itself: the picture of a house does not fit on it)
            std::size_t wide = 0;
            const auto side = [&](std::size_t k) { return len(h.poly[(k + 1) % h.poly.size()] - h.poly[k]) + (k < h.sides.size() && h.sides[k] == Wall::front ? 100.0 : 0.0); };
            for (std::size_t k = 1; k < h.poly.size(); ++k)
                if (side(k) > side(wide)) wide = k;
            h.kind = Built::drawn, h.height = (std::min)(h.height, 2.7), h.plain_mask = ((1 << h.poly.size()) - 1) & ~(1 << wide);
        }
        if (h.kind == Built::drawn) { // (blind walls towards the neighbours)
            if (all[i]->out.x == 0 && all[i]->out.y == 0)
                for (std::size_t k = 0; k < h.sides.size() && k < 31; ++k)
                    if (h.sides[k] == Wall::party) h.plain_mask |= 1 << k;
            if (all[i]->more.empty()) all[i]->shape = plan_shape(h, city);
            ++plain;
            continue;
        }
        ++with;
        if (all[i]->may_sell && all[i]->kin < 0) { // one front in eight is a shop's, on a corner two and a half times as many
            int streets = 0;
            double broad = 0;
            for (std::size_t k = 0; k < h.sides.size(); ++k)
                if (const double l = len(h.poly[(k + 1) % h.poly.size()] - h.poly[k]); h.sides[k] == Wall::front) broad += l, streets += l > 4;
            if (broad >= 3 && hash_of(h.seed, 5) % 1000 < (streets > 1 ? 300u : 120u)) h.kind = Built::shop;
        }
        ++kinds[static_cast<std::size_t>(h.kind)];
        if (all[i]->more.empty()) all[i]->shape = plan_shape(h, city); // (before its front is chosen: a pitched roof has no parapet)
        shaped += all[i]->shape.mine;
        ++by_look[h.city];
        h.words = spanish;
        if (h.tint.r < 0 && h.roof >= 4 && h.roof <= 7) h.tint = {196, 150, 118}; // (under tiles the walls are warm more often than not)
        const V2d c = all[i]->c;
        const auto at = cell(c, 26);
        const unsigned first = h.seed;
        double least = 1e18;
        unsigned best = first;
        std::vector<int> mine;
        const auto alike = kin_look.find(all[i]->kin);
        const bool as_they = alike != kin_look.end() && (h.kind == Built::flats || h.own % 11 != 0); // (one in eleven has been done up since)
        for (unsigned t = 0; t < (as_they ? 1u : 14u); ++t) {
            h.look = as_they ? alike->second : first + t * 0x9E3779B9u;
            const Shown q = shown_by(h);
            double bad = q.off * 0.6; // (the nearer the one alike, the worse)
            for (int x = -1; x <= 1; ++x)
                for (int y = -1; y <= 1; ++y)
                    if (const auto it = seen.find({at.first + x, at.second + y}); it != seen.end())
                        for (const auto& [p, had] : it->second)
                            if (const double d = len(p - c); d < 26)
                                for (const int f : had)
                                    if (std::binary_search(q.photos.begin(), q.photos.end(), f)) bad += 26 - d;
            if (bad < least) least = bad, best = h.look, mine = q.photos;
            if (bad < 0.01) break;
        }
        h.look = best;
        if (all[i]->kin >= 0) kin_look.emplace(all[i]->kin, best);
        if (!mine.empty()) seen[at].push_back({c, std::move(mine)});
    }
    log::info("routegen: houses: " + std::to_string(with) + " with photographed fronts (" + std::to_string(kinds[0]) + " homes, " + std::to_string(kinds[1]) + " shops, " + std::to_string(kinds[2]) + " flats, " + std::to_string(kinds[3]) + " works), " + std::to_string(plain) + " drawn, " + std::to_string(moved.load()) + " fronts put to the sidewalk's edge, " + std::to_string(corners.load()) + " cut corners, " + std::to_string(shaped) + " roofs of their own, " + std::to_string(twins) + " in series");
    std::string of;
    for (const auto& [k, n] : by_look) of += (of.empty() ? "" : ", ") + all_looks()[static_cast<std::size_t>(k)].id + " " + std::to_string(n) + (fronts_of(all_looks()[static_cast<std::size_t>(k)]).empty() && !has_fronts(sco_dir / "texture") ? " (from the like)" : "");
    if (!of.empty()) log::info("routegen: houses: looks: " + of);
    lot_at.clear();
    for (const auto& [k, v] : lots)
        for (const auto& l : v) lot_at[cell(l.c)].push_back(&l);
}

// The pictures of the looks there are on the map, made while the crossings are arranged: every tile waited for them.
void Gen::start_looks() {
    if (looks_asked || !opt.buildings || cross_only) return;
    looks_asked = true;
    std::set<int> here;
    for (const auto& [k, n] : tile_order) {
        const V2d o = fr.tile_origin(k.first, k.second);
        for (double y = 0.1; y < 1; y += 0.2)
            for (double x = 0.1; x < 1; x += 0.2) here.insert(city_at(o + V2d{x, y} * fr.tile_span()));
    }
    looks_made = std::async(std::launch::async, [this, here = std::move(here), dir = sco_dir / "texture", from = sco_dir.parent_path() / "texture"] {
        std::set<int> done;
        try {
            const auto t0 = std::chrono::steady_clock::now();
            for (const int i : here)
                if (has_look(i) && write_look(i, dir, from, opt.textures, opt.omsi_root, [this] { return job.cancelled(); })) done.insert(i);
            write_shape_textures(dir);
            log::info("routegen: houses: pictures made in " + std::to_string(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count()) + " ms");
        } catch (const std::exception& e) {
            log::warn(std::string("routegen: houses: pictures: ") + e.what());
        }
        return done;
    });
}

// All the houses of the map, before the first tile is written: a lot must know its neighbours over a tile's edge too.
void Gen::plan_houses() {
    load_stock();
    index_bare();
    area_out.assign(areas.size(), 0);
    std::map<std::pair<int, int>, std::pair<double, int>> storeys; // per 60 m: the mapped houses' floors, how many
    int n_map = 0, n_far = 0, n_own = 0, n_stock = 0;
    start_looks(); // (long since, as a rule)
    if (looks_made.valid()) faced = looks_made.get();
    const auto vary = [](unsigned seed, int what) { return hash_of(seed, what) % 1000 * 0.001; };
    std::map<std::pair<int, int>, std::vector<V2d>> mapped_at; // by 40 m: corners and middles of the houses that are drawn
    std::map<std::pair<int, int>, std::vector<V2d>> shop_at; // by 40 m
    for (const auto& [id, n] : osm.nodes) {
        if (n.tags.empty()) continue;
        const std::string& am = tag(n.tags, "amenity");
        if (tag(n.tags, "shop").empty() && am != "restaurant" && am != "cafe" && am != "bar" && am != "fast_food" && am != "pharmacy" && am != "bank" && am != "ice_cream") continue;
        const V2d p = fr.to_plane(n.lat, n.lon);
        shop_at[cell(p)].push_back(p);
    }
    for (const auto& s : shops_known())
        if (s.sure < 1) shop_at[cell(s.p)].push_back(s.p); // (Overture's: the others are among them already)
    auto keep = [&](Lot l) {
        TileKey k;
        fr.tile_of(l.c, k.first, k.second);
        if (!tile_order.count(k)) return;
        ++(l.stock >= 0 ? n_stock : l.out.x != 0 || l.out.y != 0 ? n_own : n_map);
        lots[k].push_back(std::move(l));
    };
    const auto on_path = [&](V2d p) { // on a bike path of its own
        const auto at = cell(p);
        for (int x = -1; x <= 1; ++x)
            for (int y = -1; y <= 1; ++y)
                if (const auto it = rs_grid.find({at.first + x, at.second + y}); it != rs_grid.end())
                    for (const int i : it->second)
                        if (const auto& r = rs[static_cast<std::size_t>(i)]; static_cast<std::size_t>(i) >= rs_streets && len(p - r.p) < r.half) return true;
        return false;
    };
    // (OMSI_HOUSE_DUMP=<file>: every outline there is and what became of it, to look at over the photo)
    std::ofstream dump;
    if (const char* f = std::getenv("OMSI_HOUSE_DUMP")) dump.open(f);
    const auto tell = [&](const char* what, const std::vector<V2d>& p) {
        if (!dump) return;
        dump << what;
        for (const V2d q : p) {
            double la = 0, lo = 0;
            fr.to_latlon(q, la, lo);
            dump << ' ' << std::setprecision(9) << la << ',' << lo;
        }
        dump << '\n';
    };
    std::set<int> bus_edges; // the streets some line drives along
    for (const auto& r : routes)
        for (const auto& st : r.steps) bus_edges.insert(st.edge);
    // A wall that goes right across a street: its corners may all stand clear of it, one on either side. 1: only across a
    // driveway - a shopping centre with the ramps of its car park going in (Budapest's Etele Plaza was left out for them,
    // and small houses made up all round where it stands) -, 2: across a street.
    const auto across = [&](const std::vector<V2d>& o) {
        int found = 0;
        for (std::size_t i = 0; i < o.size(); ++i) {
            const V2d q0 = o[i], d = o[(i + 1) % o.size()] - q0;
            const int n = (std::max)(1, static_cast<int>(std::ceil(len(d))));
            for (int k = 0; k < n; ++k) {
                const V2d p = q0 + d * (static_cast<double>(k) / n);
                const auto at = cell(p);
                for (int x = -1; x <= 1; ++x)
                    for (int y = -1; y <= 1; ++y)
                        if (const auto it = rs_grid.find({at.first + x, at.second + y}); it != rs_grid.end())
                            for (const int j : it->second)
                                if (const auto& r = rs[static_cast<std::size_t>(j)]; static_cast<std::size_t>(j) < rs_streets && r.lv == 0 && r.road > 1.5 &&
                                                                                    std::fabs(cross(r.d, p - r.p)) < r.road * 0.5 && std::fabs(dot(r.d, p - r.p)) < 2.5) {
                                    if (r.edge < 0 || bus_edges.count(r.edge)) return 2;
                                    const auto& e = net.edges[static_cast<std::size_t>(r.edge)];
                                    if (e.highway != "service" || e.on_route || e.cls.bus_lane || !tag(e.tags, "bus").empty() || !tag(e.tags, "psv").empty()) return 2;
                                    found = 1;
                                }
            }
        }
        return found;
    };
    // How far its walls come into a carriageway: a lane with a wall on a third of it is no lane (the check above only
    // tells those that reach the middle).
    const auto into_road = [&](const std::vector<V2d>& o) {
        double deep = 0;
        for (std::size_t i = 0; i < o.size(); ++i) {
            const V2d q0 = o[i], d = o[(i + 1) % o.size()] - q0;
            const int n = (std::max)(1, static_cast<int>(std::ceil(len(d) / 10)));
            for (int k = 0; k < n; ++k) {
                const V2d a = q0 + d * (static_cast<double>(k) / n), b = q0 + d * (static_cast<double>(k + 1) / n);
                const auto at = cell((a + b) * 0.5);
                for (int x = -1; x <= 1; ++x)
                    for (int y = -1; y <= 1; ++y)
                        if (const auto it = rs_grid.find({at.first + x, at.second + y}); it != rs_grid.end())
                            for (const int j : it->second)
                                if (const auto& r = rs[static_cast<std::size_t>(j)]; static_cast<std::size_t>(j) < rs_streets && r.lv == 0 && r.road > 1.5 && r.edge >= 0)
                                    deep = (std::max)(deep, ground::into(a, b, r.p, r.d, r.road, 2.0));
            }
        }
        return deep;
    };
    const auto bite = [&](const std::vector<V2d>& o) { // (what nothing else gets out of the street)
        V2d lo = o[0], hi = o[0];
        for (const V2d q : o) lo = {(std::min)(lo.x, q.x), (std::min)(lo.y, q.y)}, hi = {(std::max)(hi.x, q.x), (std::max)(hi.y, q.y)};
        std::vector<ground::Strip> on;
        const auto c0 = cell(lo), c1 = cell(hi);
        for (int x = c0.first - 1; x <= c1.first + 1; ++x)
            for (int y = c0.second - 1; y <= c1.second + 1; ++y)
                if (const auto it = rs_grid.find({x, y}); it != rs_grid.end())
                    for (const int j : it->second)
                        if (const auto& r = rs[static_cast<std::size_t>(j)]; static_cast<std::size_t>(j) < rs_streets && r.lv == 0 && r.road > 1.5 && r.edge >= 0) on.push_back({r.p, r.d, r.road, 3.0});
        return LineUp::clean(ground::bitten(o, on), 0.1, 3);
    };
    constexpr double kInRoad = 0.35; // (the map's outlines are not better than that)
    std::vector<std::vector<V2d>> yards; // of bus stations, building sites...
    for (const auto& [id, w] : osm.ways) {
        if (w.nodes.size() < 4 || w.nodes.front() != w.nodes.back() || !ground::open_ground(w.tags)) continue;
        std::vector<V2d> v;
        for (const auto n : w.nodes)
            if (const auto it = osm.nodes.find(n); it != osm.nodes.end()) v.push_back(fr.to_plane(it->second.lat, it->second.lon));
        if (v.size() > 3) yards.push_back(std::move(v));
    }
    const auto in_yard = [&](V2d p) { return std::any_of(yards.begin(), yards.end(), [&](const auto& y) { return in_ring(y, p); }); };
    std::map<std::pair<int, int>, int> drawn_near; // by 100 m: the houses OpenStreetMap itself has
    int n_across = 0, n_back = 0, n_road = 0, n_road_back = 0, n_yard = 0;
    std::unique_ptr<LineUp> up;
    const auto in_street = [&](const std::vector<V2d>& p, V2d c) {
        int on = 0;
        for (const auto& q : p) on += road_gap(q) < -1.2;
        return road_gap(c) < 0 || on * 3 > static_cast<int>(p.size());
    };
    const bool listed_only = opt.objects.only_these_houses && opt.fill_houses && !mine[static_cast<std::size_t>(ObjectKind::house)].empty() && !stock.empty();
    static const std::set<std::string> kPlainOnes{"church", "cathedral", "chapel", "mosque", "synagogue", "temple", "greenhouse", "stadium", "grandstand", "train_station", "silo", "storage_tank", "ruins", "castle", "school", "hospital"};
    for (std::size_t ai = 0; ai < areas.size(); ++ai) {
        const auto& a = areas[ai];
        if (a.kind != 0) continue;
        if (of_station.count(a.id)) { // (plan_stations has it)
            area_out[ai] = 2;
            continue;
        }
        V2d c{};
        for (const auto& p : a.p) c = c + p;
        c = c * (1.0 / static_cast<double>(a.p.size()));
        double area = 0;
        for (std::size_t i = 0; i < a.p.size(); ++i) area += cross(a.p[i], a.p[(i + 1) % a.p.size()]);
        area = std::fabs(area) * 0.5;
        // (streets go under it: a roof, or a station the buses drive into. Middlesbrough's was left out for that, whole)
        if (places::is_bus_hall(*a.tags) && may_build(a.p) && (tag(*a.tags, "building") == "roof" || (area >= 150 && across(a.p) == 2)) && make_place(ai, true)) {
            area_out[ai] = 2;
            continue;
        }
        int crossed = area >= 15 ? across(a.p) : 0;
        // (a roof over its bays, a parked bus: the photo's readers take them for houses)
        if (!tag(*a.tags, "overture").empty() && area < 600 && in_yard(c)) {
            area_out[ai] = 1, ++n_yard;
            tell("yard", a.p);
            continue;
        }
        const bool in_lane = !crossed && area >= 15 && into_road(a.p) > kInRoad;
        // (a wall on the sidewalk, or a little in the street: that wall goes back, the building is not lost for it. The
        // middle of any town was full of holes where its largest buildings stand.)
        if (area >= 40 && ai < told.size() && !told[ai].placed && (crossed == 2 || (crossed == 1 && area < 150) || in_lane || (!crossed && in_street(a.p, c)))) {
            if (!up) up = std::make_unique<LineUp>(*this);
            std::vector<V2d> p = up->drawn_back(a.p);
            if (p.size() >= 3 && (across(p) || in_street(p, LineUp::middle_of(p)))) p = up->fit(std::move(p), 0.4);
            const auto fits = [&] { return p.size() >= 3 && std::fabs(LineUp::area(p)) >= 0.4 * area && !across(p) && !in_street(p, LineUp::middle_of(p)) && into_road(p) <= kInRoad; };
            if (!fits() && in_lane && !in_street(a.p, c))
                if (p = bite(a.p); p.size() < 3 || !LineUp::simple(p)) p.clear();
            if (fits()) {
                ++n_back, n_road_back += in_lane;
                auto& b = areas[ai];
                b.p = std::move(p), told[ai].skins.clear();
                c = LineUp::middle_of(b.p), area = std::fabs(LineUp::area(b.p)), crossed = 0;
                b.lo = b.hi = b.p[0];
                for (const V2d q : b.p) b.lo = {(std::min)(b.lo.x, q.x), (std::min)(b.lo.y, q.y)}, b.hi = {(std::max)(b.hi.x, q.x), (std::max)(b.hi.y, q.y)};
            }
        }
        const bool driven_in = crossed == 1 && area >= 150;
        if (crossed && !driven_in) {
            area_out[ai] = 1;
            ++n_across;
            if (dump) tell("across", a.p);
            continue;
        }
        if (in_lane && into_road(a.p) > kInRoad) {
            area_out[ai] = 1, ++n_road;
            tell("road", a.p);
            continue;
        }
        // on the street: the street wins (the map's outlines are a few metres off here and there)
        int on = 0;
        for (const auto& p : a.p) on += road_gap(p) < -1.2;
        const std::string& kind = tag(*a.tags, "building");
        const std::string& group = tag(*a.tags, "overture");
        const Told said = ai < told.size() ? told[ai] : Told{};
        static const std::set<std::string> kLandmarks{"obelisk", "lighthouse", "chimney", "water_tower", "silo", "storage_tank", "gasometer"};
        // (what the decoration draws as what it is: no house there)
        const bool canopy = kind == "roof" || kind == "carport" || (opt.decor > 0 && !far_lacking && !adding && (kLandmarks.count(tag(*a.tags, "man_made")) || (decor::cooling_tower(*a.tags) && area > decor::kCoolingLeast))); // (a petrol station's: no house, nor room for one)
        if (area < 15 || canopy || (said.placed ? on_path(c) || std::any_of(a.p.begin(), a.p.end(), on_path) : !driven_in && (road_gap(c) < 0 || on * 3 > static_cast<int>(a.p.size()))) || !may_build(a.p)) {
            area_out[ai] = canopy ? 2 : 1;
            tell(area < 15 ? "small" : canopy ? "canopy" : !may_build(a.p) ? "edits" : said.placed ? "path" : "street", a.p);
            continue;
        }
        if (kind == "train_station" && make_place(ai, false)) {
            area_out[ai] = 2;
            continue;
        }
        if (listed_only && area < 700 && group != "civic" && !kPlainOnes.count(kind)) { // (one of the list goes in its place)
            area_out[ai] = 1;
            continue;
        }
        for (const V2d p : a.p) mapped_at[cell(p)].push_back(p);
        mapped_at[cell(c)].push_back(c);
        if (group.empty()) ++drawn_near[cell(c, 100)];
        House h;
        h.poly = a.p;
        h.seed = hash_of(a.id);
        h.city = city_at(c);
        const CityLook& city = all_looks()[static_cast<std::size_t>(h.city)];
        const bool photos = faced.count(h.city) > 0, local_fronts = photos && city.row; // (as in Buenos Aires)
        double fl = std::atof(tag(*a.tags, "building:levels").c_str());
        double hm = std::atof(tag(*a.tags, "height").c_str());
        if (hm <= 2 && fl <= 0) hm = said.height, fl = said.floors;
        const TagOf of_it = [&](const char* k) -> const std::string& { return tag(*a.tags, k); };
        h.told = roof_told(of_it), h.use = use_of(of_it);
        hm = eaves_of(hm, fl, h.told);
        // its floors and its height up to the roof: measured or counted, guessed from space (that tells one storey from
        // three, not 3 m from 3.4), or the usual
        const double edge_ = local_fronts ? kParapet : 0.0;
        const bool measured = hm > 2, guessed = !measured && fl <= 0 && said.estimate > 0;
        if (measured && fl <= 0) fl = hm < 4.8 ? 1.0 : (std::max)(1.0, std::round(hm / 3.0));
        if (guessed) {
            fl = said.estimate < 5.2 ? 1.0 : (std::max)(2.0, std::round(said.estimate / 3.05));
            if (area < 45) fl = (std::min)(fl, 2.0);
        }
        const bool usual = fl <= 0;
        if (usual) fl = usual_storeys(city, area, use_of(kind, area), h.seed); // (0: a look without such a rule)
        if (usual && local_fronts && kind != "apartments") {
            const bool front = std::any_of(a.p.begin(), a.p.end(), [&](V2d p) { return road_gap(p) < 3; });
            fl = front && area > 40 && vary(h.seed, 3) < 0.25 ? 2 : 1;
            if (front && area > 60 && city.storeys_lo >= 3) fl = city.storeys_lo + static_cast<int>((h.seed >> 4) % static_cast<unsigned>((std::max)(1, city.storeys_hi - city.storeys_lo + 1))); // (the middle of a big city)
        }
        if (fl <= 0 && !local_fronts && area <= 900 && kind != "apartments" && kind != "garage" && kind != "garages" && kind != "shed" && kind != "roof" && kind != "kiosk" && kind != "hut" && kind != "service" && area > 35)
            fl = city.storeys_lo + static_cast<int>((h.seed >> 4) % static_cast<unsigned>((std::max)(1, city.storeys_hi - city.storeys_lo + 1)));
        if (fl <= 0) {
            if (kind == "house" || kind == "detached" || kind == "bungalow" || kind == "semidetached_house") fl = 1 + (h.seed >> 4) % 2;
            else if (kind == "apartments") fl = 4 + (h.seed >> 4) % 5;
            else if (kind == "garage" || kind == "garages" || kind == "shed" || kind == "roof" || kind == "kiosk") fl = 1;
            else if (area > 900) fl = 2;
            else fl = 1 + ((h.seed >> 4) % 3 == 0 ? 1 : 0);
        }
        h.floors = (std::clamp)(static_cast<int>(fl + 0.5), 1, 60);
        if (area > 40) {
            auto& s = storeys[cell(c, 60)];
            s.first += h.floors;
            ++s.second;
        }
        if (!house_shows(h.poly, h.floors)) {
            ++n_far;
            tell("far", a.p);
            continue;
        }
        h.height = measured ? (std::max)(hm - edge_, h.floors * 2.6) : local_fronts ? h.floors * 2.95 + 0.1 + (guessed ? 0.35 : 0.4) * vary(h.seed, 4) : h.floors * 3.0 + 0.4;
        if (measured && h.floors >= 3 && (h.height / h.floors < 2.7 || h.height / h.floors > 3.5)) h.floors = (std::clamp)(static_cast<int>(std::lround((h.height - 0.4) / 3.0)), 3, 60); // (counted and measured do not agree: storeys as high as they are built)
        if (usual && local_fronts && area < 40 && h.floors == 1 && road_gap(c) > 12) h.height = 2.6; // (a shed behind the house)
        h.facade = static_cast<int>((h.seed >> 8) % kFacades);
        h.roof = has_aerial(c) ? nearest_roof(color(c, 2)) : static_cast<int>(h.seed % 6);
        if (const Rgb c = colour_said(tag(*a.tags, "roof:colour")); c.r >= 0) h.roof = nearest_roof(c);
        h.gable = h.told.pitched(); // (plan_shape has the last word)
        // what it is: its fronts follow from that
        static const std::set<std::string> kSheds{"industrial", "warehouse", "factory", "hangar", "manufacture", "depot", "works", "barn", "garages"},
            kShops{"retail", "commercial", "supermarket", "kiosk", "shop", "store"},
            kPlain{"church", "cathedral", "chapel", "mosque", "synagogue", "temple", "greenhouse", "stadium", "grandstand", "train_station", "silo", "storage_tank", "ruins", "castle", "monastery"}; // (no front of a house or a shop is theirs)
        const auto shop_in = [&] {
            const auto c0 = cell(a.lo), c1 = cell(a.hi);
            for (int x = c0.first; x <= c1.first; ++x)
                for (int y = c0.second; y <= c1.second; ++y)
                    if (const auto it = shop_at.find({x, y}); it != shop_at.end())
                        for (const V2d p : it->second)
                            if (in_area(a, p)) return true;
            return false;
        };
        const std::string& used_as = tag(*a.tags, "building:use");
        const bool untold = (kind.empty() || kind == "yes") && (group.empty() || group == "yes");
        const bool sells = kShops.count(kind) || group == "commercial" || !tag(*a.tags, "shop").empty() || shop_in();
        if (!photos || kPlain.count(kind)) h.kind = Built::drawn;
        else if (kSheds.count(kind) || used_as == "industrial" || group == "industrial") h.kind = Built::shed;
        else if (h.floors >= 4 || (h.floors >= 2 && (kind == "apartments" || kind == "office" || kind == "hotel"))) h.kind = Built::flats;
        else if (sells) h.kind = area > 900 ? Built::shed : Built::shop;
        else if (untold && area > 700) h.kind = Built::shed;
        else h.kind = Built::house;
        // (what a guess from space makes 3 m of is no factory's height)
        if (h.kind == Built::shed && area > 160) h.height = (std::max)(h.height, 5.2 + 1.6 * vary(h.seed, 30));
        h.tint = colour_said(tag(*a.tags, "building:colour"));
        if (!kPlain.count(kind)) high_front(h, a.tags, area, photos);
        if (h.tint.r < 0) h.tint = usual_wall(city, h.seed);
        // (a row under one outline, a slab of an estate: the same bay over and over)
        if (kind == "terrace" && !city.row) h.uniform = true;
        else if (h.floors >= 4 && kind == "apartments" && (city.id == "poland" || city.id == "hungary" || city.flats_hi > 10))
            if (const Twin t = twin_of(h.poly); t.wide > 24 && t.deep < 18 && t.area > 0.8 * t.wide * t.deep) h.uniform = true;
        const bool may_sell = h.kind == Built::house && untold;
        Lot l;
        l.h = std::move(h), l.c = c, l.may_sell = may_sell, l.yard = said.yard, l.counted = !usual;
        if (said.skinned > 0.7 * area) l.skins = said.skins; // (they are all of it)
        compose(l, ai);
        tell("house", a.p);
        keep(std::move(l));
    }
    if (n_back) log::info("routegen: houses: " + std::to_string(n_back) + " with a wall drawn back from the street");
    if (n_road || n_road_back || n_yard)
        log::info("routegen: houses: " + std::to_string(n_road + n_road_back) + " stood on a carriageway (" + std::to_string(n_road_back) + " drawn back, " + std::to_string(n_road) + " left out); " + std::to_string(n_yard) + " in the yard of a bus station left out");
    make_small_stations();
    if (!opt.fill_houses) return;
    const bool own_stock = !mine[static_cast<std::size_t>(ObjectKind::house)].empty();

    // Where nobody has drawn the houses: the stretches of a street's side with nothing on them, side by side with the
    // houses that are there, wherever the photo has roofs.
    struct Taken {
        std::vector<V2d> q;
        V2d c;
        int stock;
    };
    std::vector<Taken> taken;
    std::vector<std::vector<V2d>> stock_at(stock.size()); // where each of the game's stands already
    std::map<std::pair<int, int>, std::vector<int>> taken_at; // by cells of 40 m
    std::map<std::pair<int, int>, std::vector<V2d>> tree_at;  // the mapped trees stay outside
    std::map<TileKey, int> stock_in;
    for (const auto& q : small_stations) {
        const V2d c = (q[0] + q[2]) * 0.5;
        taken_at[cell(c)].push_back(static_cast<int>(taken.size()));
        taken.push_back({q, c, -1});
    }
    for (const auto& [id, n] : osm.nodes)
        if (!n.tags.empty() && tag(n.tags, "natural") == "tree") {
            const V2d p = fr.to_plane(n.lat, n.lon);
            tree_at[cell(p)].push_back(p);
        }
    std::map<std::pair<int, int>, std::vector<V2d>> track_at; // by 40 m: no house on a railway
    for (const auto& t : surface())
        if (!t.e.pieces.empty())
            for (double s = 0; s <= t.e.length; s += 2) {
                const V2d p = spot(t.e, s).p;
                track_at[cell(p)].push_back(p);
            }
    auto built = [&](V2d p) { // a mapped building that is there, or a park, water, a wood...
        const auto near_ = cell(p);
        for (int x = -1; x <= 1; ++x)
            for (int y = -1; y <= 1; ++y)
                if (const auto it = track_at.find({near_.first + x, near_.second + y}); it != track_at.end())
                    for (const V2d q : it->second)
                        if (len(q - p) < 2.5) return true;
        if (in_yard(p)) return true;
        const auto it = area_grid.find(cell(p, 100));
        if (it == area_grid.end()) return false;
        for (const int i : it->second) {
            const auto& a = areas[static_cast<std::size_t>(i)];
            if (a.kind == 7 || area_out[static_cast<std::size_t>(i)] == 1 || p.x < a.lo.x || p.y < a.lo.y || p.x > a.hi.x || p.y > a.hi.y) continue;
            bool in = false;
            for (std::size_t k = 0, j = a.p.size() - 1; k < a.p.size(); j = k++)
                if ((a.p[k].y > p.y) != (a.p[j].y > p.y) && p.x < (a.p[j].x - a.p[k].x) * (p.y - a.p[k].y) / (a.p[j].y - a.p[k].y) + a.p[k].x) in = !in;
            if (in) return true;
        }
        return false;
    };
    // room for a lot (front left, front right, back right, back left) of the street ei?
    auto clear = [&](const std::vector<V2d>& q, int ei) {
        const V2d u = q[1] - q[0], v = q[3] - q[0];
        const int nu = (std::max)(2, static_cast<int>(std::ceil(len(u) / 2.0))), nv = (std::max)(2, static_cast<int>(std::ceil(len(v) / 2.0)));
        const V2d iu = norm(u) * 0.25, iv = norm(v) * 0.25; // (walls may touch)
        for (int j = 0; j <= nv; ++j)
            for (int i = 0; i <= nu; ++i) {
                const V2d p = q[0] + iu + iv + (u - iu * 2) * (static_cast<double>(i) / nu) + (v - iv * 2) * (static_cast<double>(j) / nv);
                if (built(p) || road_gap(p, ei) < 0.3 || (j > 0 && road_gap(p) < 0)) return false;
            }
        const V2d c = (q[0] + q[2]) * 0.5;
        const auto at = cell(c);
        for (int a = -1; a <= 1; ++a)
            for (int b = -1; b <= 1; ++b) {
                if (const auto it = taken_at.find({at.first + a, at.second + b}); it != taken_at.end())
                    for (const int i : it->second)
                        if (quads_meet(taken[static_cast<std::size_t>(i)].q, q, 0.15)) return false;
                if (const auto it = tree_at.find({at.first + a, at.second + b}); it != tree_at.end())
                    for (const V2d& t : it->second)
                        if (const double x = dot(t - q[0], norm(u)), y = dot(t - q[0], norm(v)); x > 0 && y > 0 && x < len(u) && y < len(v)) return false;
            }
        return true;
    };
    std::vector<int> order;
    for (int r = 1; r >= 0; --r) // (the line's own streets have the first pick)
        for (std::size_t i = 0; i < net.edges.size(); ++i)
            if (net.edges[i].on_route == (r == 1)) order.push_back(static_cast<int>(i));
    // Where the outlines are whole a gap between houses is a gap: a lot is made up only where none is drawn on that side
    // of the street for some way. (Not where they are guessed from photos: they miss a house in three there, and the houses
    // stand wall to wall. What the photo has a roof on and no outline is one of those.)
    const bool whole = prints_ok && !latin();
    const auto drawn_by = [&](V2d front, V2d out) {
        if (!whole) return false;
        // (and where OpenStreetMap has the houses round about, what it leaves open is open: a bus station, a building site,
        // the strip beside the railway. Round Budapest's Kelenföld station a hundred houses stood in them)
        const auto far_at = cell(front, 100);
        int round_ = 0;
        for (int x = -2; x <= 2; ++x)
            for (int y = -2; y <= 2; ++y)
                if (const auto it = drawn_near.find({far_at.first + x, far_at.second + y}); it != drawn_near.end()) round_ += it->second;
        if (round_ >= 12) return true;
        const V2d c = front + out * 6.0;
        const auto at = cell(c);
        for (int x = -1; x <= 1; ++x)
            for (int y = -1; y <= 1; ++y)
                if (const auto it = mapped_at.find({at.first + x, at.second + y}); it != mapped_at.end())
                    for (const V2d p : it->second)
                        if (dot(p - front, out) > 0 && len(p - c) < 32) return true;
        return false;
    };
    // Out of town there is nothing to make up: rows of houses stood along the road 56 through the woods by Szekszárd. A town is
    // where the map has a few houses, a street people live in, or built-up land.
    std::set<std::pair<int, int>> lived; // by 100 m
    std::vector<std::vector<V2d>> towns;
    for (const auto& [id, w] : osm.ways) {
        const auto &h = tag(w.tags, "highway"), &l = tag(w.tags, "landuse");
        const bool street = h == "residential" || h == "living_street", land = l == "residential" || l == "commercial" || l == "retail" || l == "industrial";
        if (!street && !land) continue;
        std::vector<V2d> line;
        for (const auto n : w.nodes)
            if (const auto it = osm.nodes.find(n); it != osm.nodes.end()) line.push_back(fr.to_plane(it->second.lat, it->second.lon));
        if (street)
            for (std::size_t i = 0; i < line.size(); ++i) {
                lived.insert(cell(line[i], 100));
                if (i)
                    for (double s = 50, l2 = len(line[i] - line[i - 1]); s < l2; s += 50) lived.insert(cell(line[i - 1] + norm(line[i] - line[i - 1]) * s, 100));
            }
        else if (line.size() > 3 && w.nodes.front() == w.nodes.back()) towns.push_back(std::move(line));
    }
    std::map<std::pair<int, int>, bool> town_at;
    const auto in_town = [&](V2d p) {
        const auto at = cell(p, 50);
        if (const auto it = town_at.find(at); it != town_at.end()) return it->second;
        bool yes = false;
        const auto c = cell(p, 100);
        for (int x = -1; x <= 1; ++x)
            for (int y = -1; y <= 1; ++y) yes = yes || lived.count({c.first + x, c.second + y}) > 0;
        int homes = 0;
        const auto m = cell(p);
        for (int x = -4; x <= 4 && !yes; ++x)
            for (int y = -4; y <= 4; ++y)
                if (const auto it = mapped_at.find({m.first + x, m.second + y}); it != mapped_at.end()) homes += static_cast<int>(it->second.size());
        yes = yes || homes >= 20; // (four houses: each has its corners there)
        for (std::size_t i = 0; i < towns.size() && !yes; ++i)
            for (const V2d q : {p, p + V2d{30, 0}, p + V2d{-30, 0}, p + V2d{0, 30}, p + V2d{0, -30}}) yes = yes || in_ring(towns[i], q);
        return town_at[at] = yes;
    };
    for (const int ei : order) {
        const auto& e = net.edges[static_cast<std::size_t>(ei)];
        if (e.inner || e.pieces.empty() || e.cls.side_dm() == 0 || e.cls.rank >= 3 || e.length < 12 || tag(e.tags, "bridge") == "yes") continue;
        if (limit_of(e).kmh > 65 || tag(e.tags, "maxspeed:type").find("rural") != std::string::npos || tag(e.tags, "source:maxspeed").find("rural") != std::string::npos) continue;
        const Rgb tone = street_tone(e);
        for (int side = -1; side <= 1; side += 2) {
            if ((side < 0 ? e.cls.side_l_dm : e.cls.side_r_dm) < 20) continue; // (a median)
            const auto front = [&](double s) {
                const Spot o = spot(e, s);
                return o.p + right_of(o.d) * (side * (e.cls.half_at(side) + 0.05));
            };
            const auto quad = [&](double s0, double s1, double depth, double set) {
                V2d a = front(s0), b = front(s1);
                if (side > 0) std::swap(a, b); // (counter-clockwise, seen from the street: left, right)
                const V2d out = right_of(norm(b - a)) * -1.0;
                // (on the outer side of a bend the straight wall would cut into the sidewalk)
                const double off = set + (std::max)(0.0, dot(front((s0 + s1) * 0.5) - (a + b) * 0.5, out));
                a = a + out * off, b = b + out * off;
                return std::vector<V2d>{a, b, b + out * depth, a + out * depth};
            };
            // metre by metre: is there anything?
            const int n = static_cast<int>(e.length);
            std::vector<char> open(static_cast<std::size_t>(n + 1), 0);
            for (int i = 0; i < n; ++i) {
                const Spot o = spot(e, i + 0.5);
                if (o.kind) continue; // (a bridge, a ramp or a cutting has no doors on it)
                if (!in_town(o.p)) continue;
                const V2d out = right_of(o.d) * side, f = o.p + out * (e.cls.half_at(side) + 0.05);
                bool ok = true;
                for (const double d : {0.4, 2.5, 5.0, 6.5}) ok = ok && road_gap(f + out * d, ei) >= 0.3 && !built(f + out * d);
                open[static_cast<std::size_t>(i)] = ok;
            }
            int last = -1;
            for (int i = 0; i < n;) {
                if (!open[static_cast<std::size_t>(i)]) {
                    ++i;
                    continue;
                }
                int to = i;
                while (open[static_cast<std::size_t>(to)]) ++to;
                double s = i;
                i = to;
                while (to - s >= 5.0) {
                    const double left = to - s;
                    const unsigned h0 = hash_of(e.way * 4 + side, static_cast<std::int64_t>(s * 10) + ei * 100000ll);
                    // as high as the houses round it
                    const V2d at = front(s);
                    if (const double mid = s + (std::min)(left, 9.0) * 0.5; drawn_by(front(mid), right_of(spot(e, mid).d) * static_cast<double>(side))) {
                        s += 3;
                        continue;
                    }
                    const int whose = city_at(at);
                    const CityLook& city = all_looks()[static_cast<std::size_t>(whose)];
                    const bool photos = faced.count(whose) > 0, local_fronts = photos && city.row;
                    double sum = 0;
                    int cnt = 0;
                    const auto dc = cell(at, 60);
                    for (int x = -1; x <= 1; ++x)
                        for (int y = -1; y <= 1; ++y)
                            if (const auto it = storeys.find({dc.first + x, dc.second + y}); it != storeys.end()) sum += it->second.first, cnt += it->second.second;
                    const unsigned f = (h0 >> 16) % 12;
                    int want = e.cls.rank >= 2 ? (f < 4 ? 1 : f < 8 ? 2 : f < 10 ? 3 : 6) : e.cls.rank == 1 ? (f < 6 ? 1 : f < 10 ? 2 : 3) : (f < 8 ? 1 : 2);
                    if (city.storeys_lo >= 3 || city.low_m2 > 0 || (!local_fronts && e.cls.rank < 2)) want = city.storeys_lo + static_cast<int>(f % static_cast<unsigned>((std::max)(1, city.storeys_hi - city.storeys_lo + 1)));
                    if (cnt >= 4) want = (std::clamp)(static_cast<int>(sum / cnt + (f < 3 ? -0.6 : f < 8 ? 0.4 : f < 10 ? 1.4 : e.cls.rank >= 1 ? 4.4 : 1.4)), 1, 16);
                    // one of the game's own
                    TileKey tk;
                    fr.tile_of(at, tk.first, tk.second);
                    const double k = fr.scale(tk.second);
                    bool put_one = false;
                    if (!stock.empty() && left > (own_stock ? 3 : 8) && (h0 >> 5) % 100 < (own_stock ? 100u : photos ? (city.id == "germany" || city.id == "poland" || (opt.textures > 0 && !city.row && !city.low_m2) ? 25u : 0u) : e.cls.rank >= 2 ? 65u : e.cls.rank == 1 ? 55u : 45u)) {
                        const std::size_t ns = stock.size();
                        for (std::size_t j = 0; j < ns && !put_one; ++j) {
                            const int si = static_cast<int>(((h0 >> 9) + j * 7) % ns);
                            const Stock& b = stock[static_cast<std::size_t>(si)];
                            const double w = b.width / k + 0.1, fl = b.height / 3.1;
                            if (own_stock ? w > left || (si == last && ns > 2)
                                          : si == last || w > left || (left - w > 0.8 && left - w < 5.0) || std::fabs(fl - want) > (std::max)(3.0, want * 0.45)) continue;
                            const auto q = quad(s, s + w, b.depth / k + 0.1, 0);
                            const V2d c = (q[0] + q[2]) * 0.5;
                            if (const auto& had = stock_at[static_cast<std::size_t>(si)]; std::any_of(had.begin(), had.end(), [&](V2d q0) { return len(q0 - c) < (own_stock ? 0.5 : 120.0); })) continue;
                            TileKey ck;
                            fr.tile_of(c, ck.first, ck.second);
                            if (stock_in[ck] >= (own_stock ? 250 : 60)) continue; // (each is an object of its own)
                            if (len(q[1] - q[0]) < b.width / k || !may_build(q) || !clear(q, ei)) continue;
                            double lo = 1e9, hi = -1e9;
                            for (const auto& p : q) lo = (std::min)(lo, natural(p)), hi = (std::max)(hi, natural(p));
                            if (hi - lo > 1.6 || (has_aerial(c) && !roofs_there(q, tone))) continue;
                            Lot l;
                            l.h.poly = q;
                            l.h.seed = h0;
                            l.h.floors = (std::max)(1, static_cast<int>(fl));
                            l.h.roof = 0;
                            l.c = c;
                            l.out = norm(q[3] - q[0]);
                            l.stock = si;
                            taken_at[cell(c)].push_back(static_cast<int>(taken.size()));
                            taken.push_back({q, c, si});
                            stock_at[static_cast<std::size_t>(si)].push_back(c);
                            ++stock_in[ck];
                            keep(std::move(l));
                            last = si;
                            s += w;
                            put_one = true;
                        }
                    }
                    if (put_one) continue;
                    const double plot = (std::clamp)(static_cast<double>(city.plot), 5.2, 14.0);
                    double w = plot * (0.97 + 0.0115 * (h0 % 32));
                    if (left <= plot * 1.44) w = left;
                    else if (left - w < plot * 0.63) w = left * 0.5;
                    // (a shop is on the bigger street, or where the map has one)
                    bool sells = (h0 >> 24) % 100 < (e.cls.rank >= 2 ? 50u : e.cls.rank == 1 ? 28u : 7u);
                    const double set = want <= 3 && !sells ? yard_of(ei, side < 0, whose) : 0.0;
                    std::vector<V2d> q;
                    double depth = 11.0 + 0.1 * ((h0 >> 6) % 70);
                    bool ok = false;
                    for (; depth >= 5.5 && !ok; depth *= 0.8) ok = clear(q = quad(s, s + w, depth, set), ei);
                    if (!ok && w > 6.5) // (something in half of it)
                        for (w = 5.5, depth = 11; depth >= 5.5 && !ok; depth *= 0.8) ok = clear(q = quad(s, s + w, depth, 0), ei);
                    if (!ok) {
                        s += 1.5;
                        continue;
                    }
                    const V2d c = (q[0] + q[2]) * 0.5;
                    if (!may_build(q) || (has_aerial(c) && !roofs_there(q, tone))) {
                        s += w * 0.5;
                        continue;
                    }
                    Lot l;
                    House& h = l.h;
                    h.poly = q;
                    h.seed = h0;
                    h.floors = want;
                    h.height = local_fronts ? h.floors * 2.95 + 0.1 + 0.4 * vary(h0, 4) : h.floors * 3.0 + 0.5;
                    h.facade = static_cast<int>((h0 >> 20) % kFacades);
                    h.roof = has_aerial(c) ? nearest_roof(color(c, 2)) : static_cast<int>(h0 % 6);
                    if (const auto it = shop_at.find(cell(c)); it != shop_at.end())
                        for (const V2d& p : it->second) sells |= len(p - c) < 7;
                    h.city = whose, h.tint = usual_wall(city, h0);
                    l.yard = set;
                    h.kind = !photos ? Built::drawn : want >= 4 || (want == 3 && (h0 >> 25) % 2) ? Built::flats : sells ? Built::shop : Built::house;
                    if (want >= 5) high_front(h, nullptr, len(q[1] - q[0]) * len(q[2] - q[1]), photos);
                    h.plain_mask = (1 << 1) | (1 << 3); // plain party walls (0 the front, 1 and 3 the sides)
                    l.c = c;
                    l.out = norm(q[3] - q[0]);
                    taken_at[cell(c)].push_back(static_cast<int>(taken.size()));
                    taken.push_back({q, c, -1});
                    keep(std::move(l));
                    last = -1;
                    s += w;
                }
            }
        }
    }
    log::info("routegen: houses: " + std::to_string(n_map) + " mapped (" + std::to_string(n_far) + " out of sight, " + std::to_string(n_across) + " right across a street left out), filled in " + std::to_string(n_own) +
              " of our own and " + std::to_string(n_stock) + " of the game's");
}

// What lies round a house, in the coordinates of its cell's mesh: its middle c, k metres of the tile to one of the plane.
Around Gen::around_of(const Lot& l, V2d c, double k, double z0) const {
    Around a;
    const auto back = [c, k](V2d q) { return c + q * (1.0 / k); };
    a.street = [this, back, z0](V2d q) {
        const Beside b = beside(back(q));
        Around::Street s;
        s.gap = b.gap, s.walk = b.walk ? b.side - b.gap : 0.0, s.z = b.z + 0.25 - z0, s.plain = b.walk && b.edge >= 0;
        if (b.gap > 1e8) s.z = terrain(back(q)) - z0; // (no street near: as high as the ground there)
        return s;
    };
    a.ground = [this, back, z0](V2d q) { return terrain(back(q)) - z0; };
    std::vector<const Lot*> near_;
    const auto at = cell(l.c);
    for (int x = -1; x <= 1; ++x)
        for (int y = -1; y <= 1; ++y)
            if (const auto it = lot_at.find({at.first + x, at.second + y}); it != lot_at.end())
                for (const Lot* o : it->second)
                    if (o != &l && o->h.poly.size() >= 3) near_.push_back(o);
    for (const Lot* o : near_)
        for (std::size_t i = 0; i < o->h.poly.size() && i < o->h.sides.size(); ++i) {
            const V2d p = o->h.poly[i], q = o->h.poly[(i + 1) % o->h.poly.size()];
            if (o->h.sides[i] == Wall::front && len((p + q) * 0.5 - l.c) < 30) a.fronts.push_back({(p - c) * k, (q - c) * k});
        }
    a.taken = [near_ = std::move(near_), back](V2d q) {
        const V2d p = back(q);
        return std::any_of(near_.begin(), near_.end(), [&](const Lot* o) { return in_ring(o->h.poly, p); });
    };
    return a;
}

// What the licence of Open3Dhk asks for.
constexpr const char* kHkCredit = "Source: Government of the Hong Kong Special Administrative Region, Lands Department, Open3Dhk (https://3d.map.gov.hk/).";

bool Gen::prepare_hk_buildings(const std::vector<Box>& boxes) {
    struct KeyWiper {
        std::string& value;
        ~KeyWiper() { clear_hk_api_key(value); }
    } key_wiper{opt.hk_3d_api_key};
#ifndef _WIN32 // (it runs Python with the program's own script: on Windows only; sheets that are ready are used everywhere)
    (void)boxes;
    return false;
#else
    const fs::path script_name = fs::path("tools") / "hk_3d_buildings" / "hk_3d_import.py";
    // Only the one that came with the program: never one that happens to lie in the folder it was opened from, which would be run.
    std::array<wchar_t, 32768> module_path{};
    const DWORD module_length = GetModuleFileNameW(nullptr, module_path.data(), static_cast<DWORD>(module_path.size()));
    const fs::path script = module_length != 0 && module_length < module_path.size() ? fs::path(module_path.data()).parent_path() / script_name : fs::path{};
    if (std::error_code none; script.empty() || !fs::is_regular_file(script, none)) {
        job.note(tr_lit("Edificios 3D de Hong Kong: falta tools/hk_3d_buildings/hk_3d_import.py junto al programa."));
        return false;
    }

    const fs::path index_path = hk_cache_root / "sheet_index.csv";
    std::error_code ec;
    if (!fs::is_regular_file(index_path, ec)) {
        job.note(tr_lit("Edificios 3D de Hong Kong: falta el índice de hojas en esta PC."));
        return false;
    }

    const auto find_python = [](const wchar_t* name) {
        std::array<wchar_t, MAX_PATH> path{};
        std::array<wchar_t, 32768> where{}; // (given no list of its own, SearchPathW looks in the folder it was opened from too)
        const DWORD listed = GetEnvironmentVariableW(L"PATH", where.data(), static_cast<DWORD>(where.size()));
        if (listed == 0 || listed >= where.size()) return std::wstring{};
        const DWORD length = SearchPathW(where.data(), name, nullptr, static_cast<DWORD>(path.size()), path.data(), nullptr);
        if (length == 0 || length >= path.size()) return std::wstring{};
        std::wstring result(path.data(), length);
        std::wstring lower = result;
        std::transform(lower.begin(), lower.end(), lower.begin(), [](wchar_t c) { return static_cast<wchar_t>(std::towlower(c)); });
        if (lower.find(L"\\windowsapps\\") != std::wstring::npos) return std::wstring{};
        return result;
    };
    std::wstring python = find_python(L"py.exe");
    const bool py_launcher = !python.empty();
    if (python.empty()) python = find_python(L"python.exe");
    if (python.empty()) {
        job.note(tr_lit("Edificios 3D de Hong Kong: no se encontró Python (py.exe o python.exe) en el PATH."));
        return false;
    }

    double south = 90, west = 180, north = -90, east = -180;
    for (const auto& box : boxes) {
        south = (std::min)(south, box.s);
        west = (std::min)(west, box.w);
        north = (std::max)(north, box.n);
        east = (std::max)(east, box.e);
    }
    if (!(west < east && south < north)) {
        job.note(tr_lit("Edificios 3D de Hong Kong: los límites del recorrido no son válidos."));
        return false;
    }

    std::ostringstream bbox;
    bbox.imbue(std::locale::classic());
    bbox << std::setprecision(15) << west << ' ' << south << ' ' << east << ' ' << north;
    const std::string bbox_text = bbox.str();
    std::array<wchar_t, MAX_PATH> temp_directory{}, progress_name{};
    const DWORD temp_length = GetTempPathW(static_cast<DWORD>(temp_directory.size()), temp_directory.data());
    if (temp_length == 0 || temp_length >= temp_directory.size() ||
        GetTempFileNameW(temp_directory.data(), L"fhk", 0, progress_name.data()) == 0) {
        job.note(tr_lit("Edificios 3D de Hong Kong: no se pudo crear el archivo de avance."));
        return false;
    }
    const fs::path progress_file(progress_name.data());
    struct ProgressFileCleanup {
        fs::path path;
        ~ProgressFileCleanup() {
            std::error_code ec;
            fs::remove(path, ec);
            path += ".tmp";
            fs::remove(path, ec);
        }
    } progress_file_cleanup{progress_file};
    const auto quote = [](const fs::path& path) { return L"\"" + path.wstring() + L"\""; };
    std::wstring command = quote(fs::path(python));
    if (py_launcher) command += L" -3";
    command += L" " + quote(script) + L" prepare --index " + quote(index_path) + L" --bbox ";
    command.append(bbox_text.begin(), bbox_text.end());
    command += L" --origin 836694.05 819069.80 0 --source-axes auto --cache " + quote(hk_cache_root) +
               L" --output " + quote(hk_cache_root / "converted" / "fbx") + L" --progress-file " + quote(progress_file);

    std::vector<std::wstring> environment_entries;
    std::vector<wchar_t> environment_block;
    struct EnvironmentWiper {
        std::vector<std::wstring>& entries;
        std::vector<wchar_t>& block;
        ~EnvironmentWiper() {
            for (auto& entry : entries)
                if (!entry.empty()) SecureZeroMemory(entry.data(), entry.size() * sizeof(wchar_t));
            if (!block.empty()) SecureZeroMemory(block.data(), block.size() * sizeof(wchar_t));
        }
    } environment_wiper{environment_entries, environment_block};
    LPVOID child_environment = nullptr;
    DWORD creation_flags = CREATE_NEW_CONSOLE;
    if (!opt.hk_3d_api_key.empty()) {
        if (opt.hk_3d_api_key.size() > static_cast<std::size_t>(INT_MAX)) {
            job.note(tr_lit("La clave de la API de Hong Kong es demasiado larga."));
            return false;
        }
        const int wide_length = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, opt.hk_3d_api_key.data(),
                                                     static_cast<int>(opt.hk_3d_api_key.size()), nullptr, 0);
        if (wide_length <= 0) {
            job.note(tr_lit("La clave de la API de Hong Kong tiene caracteres que no valen."));
            return false;
        }
        std::wstring wide_key(static_cast<std::size_t>(wide_length), L'\0');
        struct WideKeyWiper {
            std::wstring& value;
            ~WideKeyWiper() {
                if (!value.empty()) SecureZeroMemory(value.data(), value.size() * sizeof(wchar_t));
            }
        } wide_key_wiper{wide_key};
        if (MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, opt.hk_3d_api_key.data(),
                                static_cast<int>(opt.hk_3d_api_key.size()), wide_key.data(), wide_length) != wide_length) {
            job.note(tr_lit("La clave de la API de Hong Kong no se pudo pasar a Python."));
            return false;
        }
        LPWCH inherited = GetEnvironmentStringsW();
        if (!inherited) {
            job.note(tr_lit("Edificios 3D de Hong Kong: no se pudo pasar la clave de la API."));
            return false;
        }
        struct InheritedEnvironmentWiper {
            LPWCH value;
            ~InheritedEnvironmentWiper() {
                if (value) FreeEnvironmentStringsW(value);
            }
        } inherited_wiper{inherited};
        for (const wchar_t* entry = inherited; *entry; entry += std::wcslen(entry) + 1) {
            if (_wcsnicmp(entry, L"HK_MAP_API_KEY=", 15) == 0) continue;
            environment_entries.emplace_back(entry);
        }
        environment_entries.push_back(L"HK_MAP_API_KEY=" + wide_key);
        std::sort(environment_entries.begin(), environment_entries.end(),
                  [](const std::wstring& left, const std::wstring& right) { return _wcsicmp(left.c_str(), right.c_str()) < 0; });
        for (const auto& entry : environment_entries) {
            environment_block.insert(environment_block.end(), entry.begin(), entry.end());
            environment_block.push_back(L'\0');
        }
        environment_block.push_back(L'\0');
        child_environment = environment_block.data();
        creation_flags |= CREATE_UNICODE_ENVIRONMENT;
    }

    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    startup.dwFlags = STARTF_USESHOWWINDOW;
    startup.wShowWindow = SW_SHOWNORMAL;
    wchar_t console_title[] = L"Feditor - Hong Kong 3D building fetch";
    startup.lpTitle = console_title;
    PROCESS_INFORMATION process{};
    std::vector<wchar_t> command_line(command.begin(), command.end());
    command_line.push_back(L'\0');
    job.set(tr_lit("Preparando con Python las hojas 3D de Hong Kong que faltan..."));
    const BOOL created = CreateProcessW(nullptr, command_line.data(), nullptr, nullptr, FALSE, creation_flags, child_environment,
                                        script.parent_path().c_str(), &startup, &process);
    for (auto& entry : environment_entries)
        if (!entry.empty()) SecureZeroMemory(entry.data(), entry.size() * sizeof(wchar_t));
    if (!environment_block.empty()) SecureZeroMemory(environment_block.data(), environment_block.size() * sizeof(wchar_t));
    environment_entries.clear();
    environment_block.clear();
    if (!created) {
        job.note(tr_lit("Edificios 3D de Hong Kong: no se pudo abrir Python."));
        return false;
    }

    std::string import_error;
    const auto read_progress = [&] {
        std::ifstream progress(progress_file, std::ios::binary);
        std::string line, last_line;
        if (!progress) return;
        while (std::getline(progress, line)) {
            if (progress.eof()) break;
            last_line = line;
        }
        if (last_line.empty()) return;
        line = std::move(last_line);
        if (!line.empty() && line.back() == '\r') line.pop_back();
        constexpr char marker[] = "FEDITOR_HK_PROGRESS\t";
        if (line.compare(0, sizeof(marker) - 1, marker) == 0) {
            const std::size_t total_end = line.find('\t', sizeof(marker) - 1);
            const std::size_t progress_end =
                total_end == std::string::npos ? std::string::npos : line.find('\t', total_end + 1);
            if (total_end == std::string::npos || progress_end == std::string::npos) return;
            int total = 0, permille = 0;
            const auto total_text = line.substr(sizeof(marker) - 1, total_end - (sizeof(marker) - 1));
            const auto progress_text = line.substr(total_end + 1, progress_end - total_end - 1);
            const auto total_result = std::from_chars(total_text.data(), total_text.data() + total_text.size(), total);
            const auto progress_result =
                std::from_chars(progress_text.data(), progress_text.data() + progress_text.size(), permille);
            if (total_result.ec != std::errc{} || total_result.ptr != total_text.data() + total_text.size() ||
                progress_result.ec != std::errc{} || progress_result.ptr != progress_text.data() + progress_text.size() ||
                total <= 0)
                return;
            const std::string stage = line.substr(progress_end + 1);
            job.edit([&](Snapshot& snapshot) {
                snapshot.hk_import_total = total;
                snapshot.hk_import_progress = static_cast<float>((std::clamp)(permille, 0, 1000)) / 1000.f;
                snapshot.hk_import_stage = stage;
            });
        } else if (line.compare(0, sizeof("FEDITOR_HK_ERROR\t") - 1, "FEDITOR_HK_ERROR\t") == 0) {
            import_error = line.substr(sizeof("FEDITOR_HK_ERROR\t") - 1);
        }
    };
    bool finished = false;
    while (!finished) {
        read_progress();
        if (job.cancelled()) {
            TerminateProcess(process.hProcess, ERROR_CANCELLED);
            WaitForSingleObject(process.hProcess, INFINITE);
            finished = true;
            break;
        }
        const DWORD wait = WaitForSingleObject(process.hProcess, 50);
        if (wait == WAIT_OBJECT_0) {
            finished = true;
        } else if (wait == WAIT_FAILED) {
            TerminateProcess(process.hProcess, ERROR_GEN_FAILURE);
            WaitForSingleObject(process.hProcess, INFINITE);
            finished = true;
        }
    }
    read_progress();
    DWORD exit_code = 1;
    GetExitCodeProcess(process.hProcess, &exit_code);
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    job.edit([](Snapshot& snapshot) {
        snapshot.hk_import_total = 0;
        snapshot.hk_import_progress = 0.f;
        snapshot.hk_import_stage.clear();
    });
    if (job.cancelled()) return false;
    if (exit_code != 0) {
        const std::string reason = import_error.empty() ? std::string() : ": " + import_error;
        job.note(std::string(tr_lit("Edificios 3D de Hong Kong: la preparación falló")) + reason);
        log::warn("routegen: automatic HK 3D preparation failed with exit code " + std::to_string(exit_code));
        return false;
    }
    return true;
#endif
}

void Gen::load_hk_buildings(const std::vector<Box>& boxes, bool allow_auto_prepare) {
    hk_sheets.clear();
    hk_buildings.clear();
    std::array<wchar_t, 32768> local_app_data{};
    const DWORD length = GetEnvironmentVariableW(L"LOCALAPPDATA", local_app_data.data(), static_cast<DWORD>(local_app_data.size()));
    if (length == 0 || length >= local_app_data.size()) {
        job.note(tr_lit("No se pudo encontrar la caché local de edificios 3D de Hong Kong; se usarán edificios procedurales"));
        return;
    }
    hk_cache_root = fs::path(local_app_data.data()) / "Feditor" / "HK3DBuildings";
    const fs::path index_path = hk_cache_root / "sheet_index.csv";
    std::ifstream index(index_path);
    if (!index) {
        job.note(tr_lit("Falta el índice local de hojas 3D de Hong Kong; se usarán edificios procedurales"));
        return;
    }
    double south = 90, west = 180, north = -90, east = -180;
    for (const auto& box : boxes) {
        south = (std::min)(south, box.s);
        west = (std::min)(west, box.w);
        north = (std::max)(north, box.n);
        east = (std::max)(east, box.e);
    }
    std::set<std::string> seen;
    std::string line;
    std::getline(index, line);
    while (std::getline(index, line)) {
        const auto fields = hk_csv_fields(line);
        if (fields.size() < 9 || !hk_sheet_name(fields[0]) || seen.count(fields[0])) continue;
        double sheet_west = 0, sheet_south = 0, sheet_east = 0, sheet_north = 0;
        if (!hk_number(fields[5], sheet_west) || !hk_number(fields[6], sheet_south) || !hk_number(fields[7], sheet_east) ||
            !hk_number(fields[8], sheet_north) || sheet_west > sheet_east || sheet_south > sheet_north) continue;
        if (sheet_east < west || sheet_west > east || sheet_north < south || sheet_south > north) continue;
        const fs::path sheet_name = hk_path(fields[0]);
        fs::path sheet_dir;
        const fs::path sheet_candidates[] = {
            hk_cache_root / "converted" / "fbx" / "obj" / sheet_name,
            hk_cache_root / "converted" / "fbx0" / "obj" / sheet_name,
            hk_cache_root / "converted" / "obj" / sheet_name,
        };
        for (const auto& candidate : sheet_candidates) {
            std::error_code candidate_ec;
            if (fs::is_regular_file(candidate / "feditor_hk_objects.csv", candidate_ec)) {
                sheet_dir = candidate;
                break;
            }
        }
        if (sheet_dir.empty()) continue;
        std::ifstream objects(sheet_dir / "feditor_hk_objects.csv");
        if (!objects) {
            continue;
        }
        std::getline(objects, line);
        std::size_t loaded = 0;
        while (std::getline(objects, line)) {
            const auto row = hk_csv_fields(line);
            if (row.size() < 3) continue;
            double lat = 0, lon = 0;
            if (!hk_number(row[1], lat) || !hk_number(row[2], lon) || lat < -90 || lat > 90 || lon < -180 || lon > 180) continue;
            const fs::path relative = hk_path(row[0]);
            if (relative.empty() || relative.is_absolute() ||
                std::any_of(relative.begin(), relative.end(), [](const fs::path& part) { return part == ".."; }) ||
                !hk_building_obj_path(relative)) continue;
            const fs::path obj_path = (sheet_dir / relative).lexically_normal();
            std::error_code ec;
            if (!hk_within(sheet_dir.lexically_normal(), obj_path) || !fs::is_regular_file(obj_path, ec)) continue;
            hk_buildings.push_back({fields[0], sheet_dir, obj_path, lat, lon});
            ++loaded;
        }
        if (loaded != 0) {
            hk_sheets.push_back({fields[0], sheet_south, sheet_west, sheet_north, sheet_east});
            seen.insert(fields[0]);
        }
    }
    if (allow_auto_prepare && opt.hk_3d_auto_prepare) {
        (void)prepare_hk_buildings(boxes);
        if (job.cancelled()) return;
        load_hk_buildings(boxes, false);
        return;
    }
    if (hk_buildings.empty()) {
        job.note(tr_lit("No hay hojas 3D de Hong Kong preparadas para este recorrido: se usan edificios generados. Para bajarlas, tildá la preparación automática."));
    } else {
        std::error_code ec;
        fs::create_directories(sco_dir / "texture", ec);
        std::error_code directory_ec;
        if (ec && !fs::is_directory(sco_dir / "texture", directory_ec)) {
            log::warn("routegen: could not create the HK building texture folder");
            job.note(tr_lit("No se pudo crear la carpeta de texturas de edificios HK; se usarán edificios procedurales"));
            hk_sheets.clear();
            hk_buildings.clear();
            return;
        }
        std::ofstream attribution(sco_dir / "feditor_hk_attribution.txt", std::ios::binary | std::ios::trunc);
        attribution << kHkCredit << "\r\n";
        attribution.flush();
        if (!attribution) {
            log::warn("routegen: could not write HK 3D building attribution");
            job.note(tr_lit("No se pudo guardar la atribución de los edificios HK; se usarán edificios procedurales"));
            hk_sheets.clear();
            hk_buildings.clear();
            return;
        }
        job.note(std::string(tr_lit("Edificios 3D de Hong Kong en caché: ")) + std::to_string(hk_buildings.size()) +
                 std::string(tr_lit(" modelos en ")) + std::to_string(hk_sheets.size()) + std::string(tr_lit(" hojas")));
    }
}

bool Gen::hk_buildings_cover(V2d p) const {
    double lat = 0, lon = 0;
    fr.to_latlon(p, lat, lon);
    return std::any_of(hk_sheets.begin(), hk_sheets.end(), [&](const HkSheet& sheet) {
        return lon >= sheet.west && lon <= sheet.east && lat >= sheet.south && lat <= sheet.north;
    });
}

void Gen::add_hk_buildings(map::MapTileData& t) {
    const TileKey tile{t.grid_x, t.grid_y};
    int placed = 0;
    for (const auto& building : hk_buildings) {
        const V2d place = fr.to_plane(building.lat, building.lon);
        TileKey owner;
        fr.tile_of(place, owner.first, owner.second);
        if (owner != tile) continue;
        const std::string stem = "hk_" + building.sheet_id + "_" + path_utf8(building.obj_path.stem());
        const fs::path sco = sco_dir / hk_path(stem + ".sco");
        if (!write_hk_obj_sco(building.sheet_dir, building.obj_path, sco_dir, stem, place,
                              [this](V2d p) { return beside(p).gap < 0; })) {
            job.note(std::string(tr_lit("No se pudo convertir un edificio 3D de Hong Kong: ")) + path_utf8(building.obj_path.filename()));
            continue;
        }
        {
            std::lock_guard<std::mutex> lk(abs_mu);
            sco_abs[path_utf8(sco)] = true;
        }
        put(t, sco, place, terrain(place), 0, {}, 0, true);
        ++placed;
    }
    if (placed != 0) { // (in the map's own folder: a packed map takes that one whole, and of the objects' only what they name)
        std::lock_guard<std::mutex> lk(abs_mu);
        const fs::path credit = map_dir / "feditor_hk_attribution.txt";
        if (std::error_code none; !fs::exists(credit, none)) std::ofstream(credit, std::ios::binary) << kHkCredit << "\r\n";
    }
    if (placed != 0) job.edit([&](Snapshot& snapshot) { snapshot.houses += placed; });
}

void Gen::settle_houses() {
    std::call_once(lots_once, [&] {
        plan_houses();
        std::future<bool> high = settle_high();
        dress_houses();
        hide_walls();
        fetch_skins();
        if (!high.get())
            for (auto& [k, v] : lots)
                for (auto& l : v) l.h.tall = -1; // (as they were drawn before)
        plan_shops();
    });
}

void Gen::add_houses(map::MapTileData& t) {
    settle_houses();
    const TileKey tk{t.grid_x, t.grid_y};
    const auto mine = lots.find(tk);
    if (mine == lots.end()) return;
    const V2d org = fr.tile_origin(tk.first, tk.second);
    const double k = fr.scale(tk.second);
    // The houses of a cell are one object, some 100 m wide: with 64 m a dense tile was 61 objects and 480 draw calls of the
    // same few textures over and over, now 25 and 240. (Not larger: what lies behind the camera is left out by the object.)
    const int across = (std::max)(1, static_cast<int>(std::lround(fr.tile_span() / 100.0)));
    const double wide = fr.tile_span() / across;
    std::map<std::pair<int, int>, std::vector<const Lot*>> cells;
    std::size_t procedural_count = 0;
    for (const auto& l : mine->second) {
        if (hk_buildings_cover(l.c)) continue;
        ++procedural_count;
        cells[{(std::clamp)(static_cast<int>((l.c.x - org.x) / wide), 0, across - 1), (std::clamp)(static_cast<int>((l.c.y - org.y) / wide), 0, across - 1)}].push_back(&l);
    }
    for (const auto& [ck, v] : cells) {
        const V2d c{org.x + (ck.first + 0.5) * wide, org.y + (ck.second + 0.5) * wide};
        const double z0 = terrain(c);
        o3d::WritableMesh m;
        house_materials(m);
        int part_no = 0;
        const auto finish = [&] {
            const std::string stem = "casas_" + std::to_string(tk.first) + "_" + std::to_string(tk.second) + "_" + std::to_string(ck.first) + "_" + std::to_string(ck.second) +
                                     (part_no ? "_" + std::to_string(part_no) : std::string());
            ++part_no;
            if (m.triangles.empty() || !write_house_sco(sco_dir, stem, std::move(m), true)) return;
            {
                std::lock_guard<std::mutex> lk(abs_mu);
                sco_abs[path_utf8(sco_dir / (stem + ".sco"))] = true;
            }
            put(t, sco_dir / (stem + ".sco"), c, z0, 0, {}, 0, true); // (at a height of its own: the ground's grid is too coarse to stand on)
        };
        std::vector<const Lot*> skinned;
        for (const Lot* l : v)
            if (!l->skins.empty()) skinned.push_back(l);
        if (!skinned.empty()) add_skins(t, skinned, c, z0, k, "fotos_" + std::to_string(tk.first) + "_" + std::to_string(tk.second) + "_" + std::to_string(ck.first) + "_" + std::to_string(ck.second));
        for (const Lot* l : v) {
            if (!l->skins.empty()) continue;
            if (m.vertices.size() > 50000) finish(), m = {}, house_materials(m); // (up to 65535 its triangles take 16 bit numbers)
            House h = l->h;
            double lo = 1e9;
            const double door = door_level(h.poly);
            for (std::size_t i = 0; i < h.poly.size(); ++i) { // (the lowest ground all along its walls)
                const V2d a = h.poly[i], b = h.poly[(i + 1) % h.poly.size()];
                const int n = (std::max)(1, static_cast<int>(len(b - a) / 4.0));
                for (int q = 0; q < n; ++q) lo = (std::min)(lo, terrain(a + (b - a) * (static_cast<double>(q) / n)));
            }
            h.base = door - z0;
            h.deep = (std::max)(1.0, door - lo + 0.5); // (the slope across it: its walls go down to the ground everywhere)
            if (l->stock >= 0) {
                // the game's building has no plinth: it stands on a slab of ours that goes down to the ground
                const Stock& b = stock[static_cast<std::size_t>(l->stock)];
                const V2d f = l->out * -1.0;
                const V2d y = b.front == 0 ? V2d{-f.y, f.x} : b.front == 1 ? f : b.front == 2 ? V2d{f.y, -f.x} : l->out, x = right_of(y);
                put(t, b.sco, l->c - (x * b.mid.x + y * b.mid.y) * (1.0 / k), door, std::atan2(y.x, y.y) * 180.0 / kPi, {}, 0, true);
                for (auto& p : h.poly) p = l->c + (p - l->c) * 0.985;
                h.base -= 0.06;
                h.height = 0.06;
                h.floors = 1;
                h.plain_mask = 0xf;
            }
            else h.roofed = !opt.slim_houses || opt.keep_roofs; // (the slab under a game's building keeps its paving)
            for (auto& p : h.poly) p = (p - c) * k;
            if (l->stock < 0 && add_pierced(m, h, c, z0, k)) continue;
            add_shops(m, *l, c, k, z0);
            if (!l->more.empty()) {
                add_pieces(m, *l, h, c, k);
                continue;
            }
            const CityLook* city = l->stock < 0 ? look_of_house(h) : nullptr;
            const bool roofed = h.roofed;
            if (city && l->shape.mine) h.roofed = false; // (add_shape makes it)
            add_house(m, h);
            h.roofed = roofed;
            if (!city) continue;
            Around a = around_of(*l, c, k, z0);
            for (const auto& o : openings_of(h))
                if (!shop_over(*l, o.wall, o.s0, o.s1, k)) a.openings.push_back({o.kind == FrontOpening::door ? Around::Opening::door : o.kind == FrontOpening::bay ? Around::Opening::bay : Around::Opening::garage, static_cast<int>(o.wall), o.s0, o.s1});
            if (std::any_of(l->shops.begin(), l->shops.end(), [](const ShopAt& s) { return s.back; })) a.street = {}; // (one walks up to it)
            a.skin = skin_of(m, h);
            a.fittings = opt.decor > 0;
            a.green = [this, c, k, &h](V2d q) { const int g = grows(c + q * (1.0 / k)); return g == Greenery::lawn || (g == Greenery::crown && h.floors > 3); }; // (over a low house: the tree beside it)
            double lon = 0;
            fr.to_latlon(l->c, a.lat, lon);
            a.wall = yard_wall(*l, tk, c, k, z0); // (route_map_gen_edges.inc.cpp draws it)
            add_shape(m, h, *city, l->shape, a);
        }
        finish();
    }
    const int count = static_cast<int>(procedural_count);
    job.edit([&](Snapshot& s) { s.houses += count; });
}
