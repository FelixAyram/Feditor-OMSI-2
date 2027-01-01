// Included by map_editor_imgui_panel.cpp, in omsi::ui, after texture_preview.
// ---- the picture of a vehicle for the phone: taken once from its own model in the paint it wears, by the 3D preview's
// software renderer, on its thread and one at a time; kept as a small TGA in the thumbnails' folder from then on.
namespace {
constexpr int kPhotoW = 400, kPhotoH = 225;
struct VehiclePhotos {
    struct Shot {
        std::filesystem::path tga;
        Preview3DItem item;
        int state = 0; // 0 to be taken, 1 there, 2 it cannot be
        int asked = 0; // the frame it was last wanted in
    };
    Preview3DRenderer r;
    std::unordered_map<std::uint64_t, Shot> all;
    std::uint64_t now = 0; // the one being taken
    double since = 0.0;
    std::vector<std::uint32_t> px;
    P3DInfo info;
};
VehiclePhotos g_photos;

// The next one of those on the screen, or the one being taken a step on. Once a frame
void vehicle_photos_step(const std::filesystem::path& root) {
    static int s_frame = -1;
    const int fr = ImGui::GetFrameCount();
    if (s_frame == fr) return;
    s_frame = fr;
    auto& g = g_photos;
    if (!g.now) {
        int best = fr - 3; // (one scrolled past meanwhile is not taken)
        for (auto& [k, s] : g.all)
            if (s.state == 0 && s.asked > best) best = s.asked, g.now = k;
        if (!g.now) return;
        g.since = ImGui::GetTime();
    }
    const auto it = g.all.find(g.now);
    if (it == g.all.end()) {
        g.now = 0;
        return;
    }
    auto& s = it->second;
    P3DView v;
    v.yaw = 0.92f, v.pitch = 0.17f, v.studio = 1.f; // (from its right front corner, a little above)
    v.aspect = static_cast<float>(kPhotoW) / static_cast<float>(kPhotoH);
    v.w = kPhotoW, v.h = kPhotoH;
    g.r.request({s.item}, root, g.now);
    g.r.view(v);
    int w = 0, h = 0;
    const bool fresh = g.r.fetch(g.px, w, h, g.info);
    if (fresh && g.info.done_key == g.now && g.info.shown_key == g.now && w == kPhotoW * 2 && h == kPhotoH * 2) {
        if (g.info.ntris < 12) {
            s.state = 2;
        } else {
            std::vector<ImU32> out(static_cast<std::size_t>(kPhotoW) * kPhotoH);
            for (int y = 0; y < kPhotoH; ++y)
                for (int x = 0; x < kPhotoW; ++x) {
                    const std::uint32_t* p = g.px.data() + (static_cast<std::size_t>(y) * 2) * w + static_cast<std::size_t>(x) * 2;
                    std::uint32_t c = 0;
                    for (int k = 0; k < 3; ++k) {
                        const auto one = [&](std::uint32_t q) { return (q >> (k * 8)) & 0xFFu; };
                        c |= ((one(p[0]) + one(p[1]) + one(p[w]) + one(p[w + 1]) + 2u) / 4u) << (k * 8);
                    }
                    out[static_cast<std::size_t>(y) * kPhotoW + x] = c | 0xFF000000u;
                }
            s.state = write_tga_wh(s.tga, out, kPhotoW, kPhotoH) ? 1 : 2;
        }
        g.now = 0;
    } else if (ImGui::GetTime() - g.since > 45.0) {
        s.state = 2; // (a vehicle that does not load: not asked for again this time)
        g.now = 0;
    }
}
void vehicle_photos_stop() {
    g_photos.r.stop();
    g_photos.now = 0;
}
} // namespace

TexturePreview vehicle_photo(const std::filesystem::path& file, const std::filesystem::path& omsi_root) {
    TexturePreview out;
    out.w = kPhotoW, out.h = kPhotoH;
    if (file.empty()) {
        out.failed = true;
        return out;
    }
    auto& g = g_photos;
    std::uint64_t key = 1469598103934665603ull;
    for (const wchar_t c : file.native()) key = (key ^ static_cast<std::uint64_t>(towlower(c == L'/' ? L'\\' : c))) * 1099511628211ull;
    if (!key) key = 1;
    const auto [it, first] = g.all.try_emplace(key);
    auto& s = it->second;
    if (first) {
        // (the file's date in the name: one that was changed gets a new picture)
        std::error_code ec;
        const auto t = std::filesystem::last_write_time(file, ec);
        const std::uint64_t when = ec ? 0 : static_cast<std::uint64_t>(t.time_since_epoch().count());
        char b[64];
        std::snprintf(b, sizeof(b), "veh1_%016llx.tga", static_cast<unsigned long long>((key ^ when) * 1099511628211ull));
        s.tga = catalog_thumbs_dir() / b;
        s.item.path = file;
        s.item.bus = true;
        if (std::filesystem::is_regular_file(s.tga, ec)) s.state = 1;
        else if (!std::filesystem::is_regular_file(file, ec)) s.state = 2;
    }
    s.asked = ImGui::GetFrameCount();
    out.failed = s.state == 2;
    if (s.state == 1 && g_thumb_tex_provider) out.id = g_thumb_tex_provider(s.tga);
    vehicle_photos_step(omsi_root);
    return out;
}

// One of the pictures of the phone's jobs that come with the editor (assets/ui/trabajos)
TexturePreview job_photo(const char* name) {
    static std::unordered_map<std::string, std::filesystem::path> s_found;
    auto it = s_found.find(name);
    if (it == s_found.end()) {
        wchar_t exe[MAX_PATH]{};
        GetModuleFileNameW(nullptr, exe, MAX_PATH);
        auto p = std::filesystem::path(exe).parent_path() / L"assets" / L"ui" / L"trabajos" / (std::string(name) + ".jpg");
        std::error_code ec;
        if (!std::filesystem::is_regular_file(p, ec)) p.clear();
        it = s_found.emplace(name, std::move(p)).first;
    }
    if (it->second.empty()) {
        TexturePreview out;
        out.failed = true;
        return out;
    }
    return texture_preview(it->second, 400);
}
