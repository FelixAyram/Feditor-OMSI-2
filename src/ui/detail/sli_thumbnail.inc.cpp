// A street's catalogue picture: a short slab of it cut out, seen from above at an angle, on nothing. All of them at
// the same scale (a lane is narrower than an avenue), only the ones too big for the picture are shrunk. An arrow on
// each car lane says which way it goes. Something that is not a street (track, pavement, cycle way, lawn) also gets a
// corner in its own colour with who uses it. Kept on disk like the others; made within the frame's budget.
struct SlabInfo {
    ImU32 avg = IM_COL32(110, 110, 110, 255);
    int who = 0; // 0 a street, 1 pedestrians, 2 rails, 3 bicycles, 4 buses, 5 nobody (grass, kerbs)
};
std::unordered_map<std::string, SlabInfo> g_slab_info;

bool load_slab_tga(const std::filesystem::path& src, int k, int view, std::vector<ImU32>& px) {
    const auto tga = catalog_thumb_tga(src, view);
    std::error_code ec;
    if (!std::filesystem::is_regular_file(tga, ec)) return false;
    const auto st = std::filesystem::last_write_time(src, ec), tt = std::filesystem::last_write_time(tga, ec);
    if (!ec && st > tt) return false;
    const auto img = omsi::gfx::dx12::load_image_cpu_rgba(tga);
    if (!img || static_cast<int>(img->width) != k || static_cast<int>(img->height) != k) return false;
    px.resize(static_cast<std::size_t>(k * k));
    for (std::size_t i = 0; i < px.size(); ++i)
        px[i] = IM_COL32(img->rgba[i * 4], img->rgba[i * 4 + 1], img->rgba[i * 4 + 2], img->rgba[i * 4 + 3]);
    return true;
}

SlabInfo slab_info(const std::filesystem::path& sli, const std::vector<ImU32>& px) {
    SlabInfo in;
    unsigned long long r = 0, g = 0, b = 0, n = 0;
    for (const ImU32 c : px)
        if ((c >> IM_COL32_A_SHIFT & 255) > 200) r += c >> IM_COL32_R_SHIFT & 255, g += c >> IM_COL32_G_SHIFT & 255, b += c >> IM_COL32_B_SHIFT & 255, ++n;
    if (n) in.avg = IM_COL32(static_cast<int>(r / n), static_cast<int>(g / n), static_cast<int>(b / n), 255);
    const auto def = spline::load_sli_shared(sli);
    if (!def) return in;
    int cars = 0, peds = 0, rails = 0;
    for (const auto& p : def->paths) (p.typ == 0 ? cars : p.typ == 1 ? peds : rails) += 1;
    std::string nm = omsi::path_text(sli.stem());
    for (auto& c : nm) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    const auto has = [&](std::initializer_list<const char*> w) {
        for (const char* s : w)
            if (nm.find(s) != std::string::npos) return true;
        return false;
    };
    if (cars == 0 && rails > 0) in.who = 2;
    else if (cars <= 1 && has({"radweg", "fahrrad", "bike", "bici", "cycle", "ciclo"})) in.who = 3;
    else if (cars <= 2 && has({"busspur", "bus_lane", "buslane", "busway", "metrobus", "carril_bus"})) in.who = 4;
    else if (cars == 0 && peds > 0) in.who = 1;
    else if (cars == 0) in.who = 5;
    return in;
}

std::vector<ImU32> render_sli_slab(const std::filesystem::path& sli, const std::filesystem::path& omsi_root, int size) {
    constexpr int kSs = 3; // (each pixel from 3 x 3)
    constexpr float kLen = 9.f, kC = 0.70710678f, kSinP = 0.6157f, kCosP = 0.7880f; // (38 degrees down)
    const int N = size * kSs;
    std::vector<ImU32> out(static_cast<std::size_t>(size * size), 0);
    const auto def = spline::load_sli(sli);
    if (!def) return out;
    map::SplineInst sp{};
    sp.sli_path = sli;
    sp.length = kLen;
    const auto meshes = spline::build_spline_meshes(sp, *def, omsi_root, 0.f);
    struct V {
        float x, y, z, u, v; // (x right, y along, z up)
    };
    struct P {
        float x, y, d; // (on the picture, up; nearer = greater d)
    };
    const auto view = [&](float x, float y, float z) { return P{(y + x) * kC, (y - x) * kC * kSinP + z * kCosP, (x - y) * kC * kCosP + z * kSinP}; };
    float zmin = 1e9f, xmin = 1e9f, xmax = -1e9f;
    for (const auto& pr : def->profiles)
        for (const auto& pp : pr) zmin = (std::min)(zmin, pp.z), xmin = (std::min)(xmin, pp.x), xmax = (std::max)(xmax, pp.x);
    const bool seen = !meshes.empty() && xmin < xmax;
    if (!seen) // (only paths, nothing to see in the game: they are shown as bands)
        for (const auto& p : def->paths)
            zmin = (std::min)(zmin, p.height), xmin = (std::min)(xmin, p.lateral - 0.5f * p.width), xmax = (std::max)(xmax, p.lateral + 0.5f * p.width);
    if (xmin >= xmax) return out;
    const float base = zmin - 0.35f;
    float bx0 = 1e9f, bx1 = -1e9f, by0 = 1e9f, by1 = -1e9f;
    const auto grow = [&](const P& p) { bx0 = (std::min)(bx0, p.x), bx1 = (std::max)(bx1, p.x), by0 = (std::min)(by0, p.y), by1 = (std::max)(by1, p.y); };
    for (const float x : {xmin, xmax})
        for (const float y : {0.f, kLen}) grow(view(x, y, base)), grow(view(x, y, zmin));
    for (const auto& m : meshes)
        for (const auto& v : m.vertices) grow(view(v.position[0], v.position[1], v.position[2]));
    const float room = static_cast<float>(size - 4);
    const float sc = (std::min)({3.1f * static_cast<float>(size) / 56.f, room / (std::max)(bx1 - bx0, 0.1f), room / (std::max)(by1 - by0, 0.1f)}) * kSs;
    const float ox = 0.5f * static_cast<float>(N) - 0.5f * (bx0 + bx1) * sc, oy = 0.5f * static_cast<float>(N) + 0.5f * (by0 + by1) * sc;
    std::vector<float> zb(static_cast<std::size_t>(N * N), -1e9f);
    std::vector<ImU32> big(static_cast<std::size_t>(N * N), 0);
    const auto tri = [&](const V& a, const V& b, const V& c, const gfx::dx12::CpuRgbaImage* tex, ImU32 flat, float shade, float lift) {
        const P q[3] = {view(a.x, a.y, a.z), view(b.x, b.y, b.z), view(c.x, c.y, c.z)};
        float X[3], Y[3];
        for (int i = 0; i < 3; ++i) X[i] = ox + q[i].x * sc, Y[i] = oy - q[i].y * sc;
        const float area = (X[1] - X[0]) * (Y[2] - Y[0]) - (X[2] - X[0]) * (Y[1] - Y[0]);
        if (std::fabs(area) < 1e-3f) return;
        const int x0 = (std::max)(0, static_cast<int>((std::min)({X[0], X[1], X[2]}))), x1 = (std::min)(N - 1, static_cast<int>((std::max)({X[0], X[1], X[2]})) + 1);
        const int y0 = (std::max)(0, static_cast<int>((std::min)({Y[0], Y[1], Y[2]}))), y1 = (std::min)(N - 1, static_cast<int>((std::max)({Y[0], Y[1], Y[2]})) + 1);
        for (int y = y0; y <= y1; ++y)
            for (int x = x0; x <= x1; ++x) {
                const float fx = static_cast<float>(x) + 0.5f, fy = static_cast<float>(y) + 0.5f;
                const float w0 = ((X[1] - fx) * (Y[2] - fy) - (X[2] - fx) * (Y[1] - fy)) / area;
                const float w1 = ((X[2] - fx) * (Y[0] - fy) - (X[0] - fx) * (Y[2] - fy)) / area;
                const float w2 = 1.f - w0 - w1;
                if (w0 < -0.001f || w1 < -0.001f || w2 < -0.001f) continue;
                const float d = w0 * q[0].d + w1 * q[1].d + w2 * q[2].d + lift;
                const auto i = static_cast<std::size_t>(y * N + x);
                if (d < zb[i]) continue;
                int r = flat >> IM_COL32_R_SHIFT & 255, g = flat >> IM_COL32_G_SHIFT & 255, bl = flat >> IM_COL32_B_SHIFT & 255;
                if (tex && tex->width && tex->height && !tex->rgba.empty()) {
                    float u = w0 * a.u + w1 * b.u + w2 * c.u, v = w0 * a.v + w1 * b.v + w2 * c.v;
                    u -= std::floor(u), v -= std::floor(v);
                    const auto tx = (std::min)(static_cast<std::uint32_t>(u * static_cast<float>(tex->width)), tex->width - 1);
                    const auto ty = (std::min)(static_cast<std::uint32_t>(v * static_cast<float>(tex->height)), tex->height - 1);
                    const auto t = (static_cast<std::size_t>(ty) * tex->width + tx) * 4;
                    if (tex->rgba[t + 3] < 60) continue;
                    r = tex->rgba[t], g = tex->rgba[t + 1], bl = tex->rgba[t + 2];
                }
                zb[i] = d;
                const auto lit = [&](int c8) { return (std::clamp)(static_cast<int>(static_cast<float>(c8) * shade + 6.f), 0, 255); };
                big[i] = IM_COL32(lit(r), lit(g), lit(bl), 255);
            }
    };
    for (const auto& m : meshes) {
        const auto* tex = m.texture_path.empty() ? nullptr : thumb_load_tex(sli, omsi::path_text(m.texture_path), sli, omsi_root);
        if (!tex && !m.texture_path.empty()) tex = thumb_load_tex(sli, omsi::path_text(m.texture_path.filename()), sli, omsi_root);
        for (std::size_t t = 0; t + 2 < m.indices.size(); t += 3) {
            V v[3];
            for (int i = 0; i < 3; ++i) {
                const auto& s = m.vertices[m.indices[t + static_cast<std::size_t>(i)]];
                v[i] = {s.position[0], s.position[1], s.position[2], s.uv[0], s.uv[1]};
            }
            const float ax = v[1].x - v[0].x, ay = v[1].y - v[0].y, az = v[1].z - v[0].z, bx = v[2].x - v[0].x, by = v[2].y - v[0].y, bz = v[2].z - v[0].z;
            float nx = ay * bz - az * by, ny = az * bx - ax * bz, nz = ax * by - ay * bx;
            const float nl = (std::max)(std::sqrt(nx * nx + ny * ny + nz * nz), 1e-9f);
            if (nz < 0.f) nx = -nx, ny = -ny, nz = -nz;
            const float light = (std::max)(0.f, (-0.45f * nx - 0.25f * ny + 0.857f * nz) / nl);
            tri(v[0], v[1], v[2], tex, IM_COL32(112, 112, 112, 255), 0.62f + 0.55f * light, 0.f);
        }
    }
    if (!seen)
        for (const auto& p : def->paths) {
            const ImU32 c = p.typ == 0 ? IM_COL32(90, 120, 170, 255) : p.typ == 1 ? IM_COL32(170, 150, 90, 255) : IM_COL32(150, 95, 95, 255);
            const float l = p.lateral - 0.46f * p.width, r = p.lateral + 0.46f * p.width;
            const V a{l, 0.f, p.height, 0, 0}, b{r, 0.f, p.height, 0, 0}, d{r, kLen, p.height, 0, 0}, e{l, kLen, p.height, 0, 0};
            tri(a, b, d, nullptr, c, 1.f, 0.f), tri(a, d, e, nullptr, c, 1.f, 0.f);
        }
    // the cut: earth under what lies on the ground, at the near end and along the right edge
    else {
        const ImU32 earth = IM_COL32(118, 98, 80, 255);
        float edge = zmin;
        for (const auto& pr : def->profiles)
            for (std::size_t i = 0; i < pr.size(); ++i) {
                if (std::fabs(pr[i].x - xmax) < 0.02f && pr[i].z < zmin + 0.8f) edge = (std::max)(edge, static_cast<float>(pr[i].z));
                if (i == 0) continue;
                const float xa = pr[i - 1].x, xb = pr[i].x, za = pr[i - 1].z, zz = pr[i].z;
                if ((std::max)(za, zz) > zmin + 0.8f || std::fabs(xb - xa) < 1e-3f) continue;
                const V a{xa, 0.f, za, 0, 0}, b{xb, 0.f, zz, 0, 0}, c{xb, 0.f, base, 0, 0}, d{xa, 0.f, base, 0, 0};
                tri(a, b, c, nullptr, earth, 0.95f, -0.01f), tri(a, c, d, nullptr, earth, 0.95f, -0.01f);
            }
        const V a{xmax, 0.f, edge, 0, 0}, b{xmax, kLen, edge, 0, 0}, c{xmax, kLen, base, 0, 0}, d{xmax, 0.f, base, 0, 0};
        tri(a, b, c, nullptr, earth, 0.66f, -0.01f), tri(a, c, d, nullptr, earth, 0.66f, -0.01f);
    }
    // the lanes' arrows (0 onwards, 1 back, 2 both ways)
    for (const auto& p : def->paths) {
        if (p.typ != 0) continue;
        const float x = p.lateral, z = p.height + 0.03f, hw = (std::min)(0.62f, 0.3f * (std::max)(p.width, 1.f));
        const bool fwd = p.direction != 1, back = p.direction != 0;
        const float y0 = 2.5f, y1 = 6.5f, hl = 1.4f, sh = 0.17f;
        const ImU32 c = IM_COL32(245, 245, 240, 255);
        const float s0 = back ? y0 + hl : y0, s1 = fwd ? y1 - hl : y1;
        tri({x - sh, s0, z, 0, 0}, {x + sh, s0, z, 0, 0}, {x + sh, s1, z, 0, 0}, nullptr, c, 1.f, 0.12f);
        tri({x - sh, s0, z, 0, 0}, {x + sh, s1, z, 0, 0}, {x - sh, s1, z, 0, 0}, nullptr, c, 1.f, 0.12f);
        if (fwd) tri({x - hw, s1, z, 0, 0}, {x + hw, s1, z, 0, 0}, {x, y1, z, 0, 0}, nullptr, c, 1.f, 0.12f);
        if (back) tri({x - hw, s0, z, 0, 0}, {x + hw, s0, z, 0, 0}, {x, y0, z, 0, 0}, nullptr, c, 1.f, 0.12f);
    }
    for (int y = 0; y < size; ++y)
        for (int x = 0; x < size; ++x) {
            int r = 0, g = 0, b = 0, n = 0;
            for (int j = 0; j < kSs; ++j)
                for (int i = 0; i < kSs; ++i)
                    if (const ImU32 c = big[static_cast<std::size_t>((y * kSs + j) * N + x * kSs + i)]; c != 0)
                        r += c >> IM_COL32_R_SHIFT & 255, g += c >> IM_COL32_G_SHIFT & 255, b += c >> IM_COL32_B_SHIFT & 255, ++n;
            if (n) out[static_cast<std::size_t>(y * size + x)] = IM_COL32(r / n, g / n, b / n, 255 * n / (kSs * kSs));
        }
    return out;
}

// who uses it, small, on a corner of the surface's colour
void draw_slab_badge(ImDrawList* dl, ImVec2 p0, float k, const SlabInfo& in) {
    if (in.who == 0) return;
    const float t = k * 0.42f;
    dl->AddTriangleFilled(p0, ImVec2(p0.x + t, p0.y), ImVec2(p0.x, p0.y + t), in.avg);
    dl->AddLine(ImVec2(p0.x + t, p0.y), ImVec2(p0.x, p0.y + t), IM_COL32(255, 255, 255, 110), 1.f);
    const int lum = (static_cast<int>(in.avg >> IM_COL32_R_SHIFT & 255) * 3 + static_cast<int>(in.avg >> IM_COL32_G_SHIFT & 255) * 6 + static_cast<int>(in.avg >> IM_COL32_B_SHIFT & 255)) / 10;
    const ImU32 c = lum > 140 ? IM_COL32(20, 20, 20, 255) : IM_COL32(250, 250, 250, 255);
    const float u = k / 56.f;
    const auto at = [&](float x, float y) { return ImVec2(p0.x + x * u, p0.y + y * u); };
    const float w = 1.3f * u;
    switch (in.who) {
    case 1: // somebody walking
        dl->AddCircleFilled(at(7.f, 3.f), 1.5f * u, c);
        dl->AddLine(at(7.f, 5.f), at(7.f, 8.5f), c, w);
        dl->AddLine(at(7.f, 8.5f), at(5.f, 12.f), c, w);
        dl->AddLine(at(7.f, 8.5f), at(9.f, 12.f), c, w);
        dl->AddLine(at(4.8f, 7.f), at(9.2f, 7.f), c, w);
        break;
    case 2: // rails on their sleepers
        dl->AddLine(at(5.f, 2.f), at(5.f, 12.f), c, w);
        dl->AddLine(at(9.f, 2.f), at(9.f, 12.f), c, w);
        for (const float y : {3.5f, 6.5f, 9.5f}) dl->AddLine(at(3.f, y), at(11.f, y), c, u);
        break;
    case 3: // a bicycle
        dl->AddCircle(at(4.f, 9.f), 2.6f * u, c, 0, u);
        dl->AddCircle(at(11.f, 9.f), 2.6f * u, c, 0, u);
        dl->AddLine(at(4.f, 9.f), at(6.f, 5.f), c, u);
        dl->AddLine(at(6.f, 5.f), at(10.f, 5.f), c, u);
        dl->AddLine(at(10.f, 5.f), at(11.f, 9.f), c, u);
        break;
    case 4: // a bus
        dl->AddRectFilled(at(2.5f, 3.f), at(12.f, 9.5f), c, u);
        dl->AddRectFilled(at(3.7f, 4.2f), at(10.8f, 6.4f), in.avg);
        dl->AddCircleFilled(at(4.8f, 10.f), 1.3f * u, c);
        dl->AddCircleFilled(at(9.7f, 10.f), 1.3f * u, c);
        break;
    default: // nobody: grass
        dl->AddLine(at(5.f, 11.f), at(3.f, 5.f), c, w);
        dl->AddLine(at(6.5f, 11.f), at(6.8f, 3.5f), c, w);
        dl->AddLine(at(8.f, 11.f), at(10.5f, 5.f), c, w);
        break;
    }
}

void draw_sli_slab(const std::filesystem::path& sli, bool missing, const std::filesystem::path& omsi_root, int size) {
    const float k = static_cast<float>(size);
    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImGui::Dummy(ImVec2(k, k));
    if (missing || sli.empty()) {
        dl->AddLine(ImVec2(p0.x + 8.f, p0.y + 8.f), ImVec2(p0.x + k - 8.f, p0.y + k - 8.f), IM_COL32(220, 70, 70, 255), 2.f);
        dl->AddLine(ImVec2(p0.x + k - 8.f, p0.y + 8.f), ImVec2(p0.x + 8.f, p0.y + k - 8.f), IM_COL32(220, 70, 70, 255), 2.f);
        return;
    }
    const std::string key = "slab|" + omsi::path_text(sli.lexically_normal()) + "|" + std::to_string(size);
    auto it = g_thumb_pix.find(key);
    if (it == g_thumb_pix.end()) {
        if (!thumb_budget_ok()) return; // (next frame)
        const int view = size > 56 ? 8 : 7;
        std::vector<ImU32> px;
        if (!load_slab_tga(sli, size, view, px)) {
            px = render_sli_slab(sli, omsi_root, size);
            write_tga_wh(catalog_thumb_tga(sli, view), px, size, size);
        }
        if (g_thumb_pix.size() > 2048) g_thumb_pix.clear();
        g_slab_info[key] = slab_info(sli, px);
        it = g_thumb_pix.emplace(key, std::move(px)).first;
    }
    if (!blit_thumb_gpu(dl, p0, it->second, size, size)) {
        // (no pictures from the renderer: point by point, leaving out what is empty)
        for (int y = 0; y < size; ++y)
            for (int x = 0; x < size; ++x)
                if (const ImU32 c = it->second[static_cast<std::size_t>(y * size + x)]; (c >> IM_COL32_A_SHIFT & 255) > 8)
                    dl->AddRectFilled(ImVec2(p0.x + static_cast<float>(x), p0.y + static_cast<float>(y)), ImVec2(p0.x + static_cast<float>(x) + 1.f, p0.y + static_cast<float>(y) + 1.f), c);
    }
    if (const auto in = g_slab_info.find(key); in != g_slab_info.end()) draw_slab_badge(dl, p0, k, in->second);
}
