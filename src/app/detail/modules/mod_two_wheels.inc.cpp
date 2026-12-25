    // ===== Motorbikes and bicycles of the AI traffic =========================================================
    // (openOMSI ai_traffic/two_wheels.rs rides them, ffi two_wheels.rs picks them; this is included by
    // mod_ai_traffic.inc.cpp before the lanes are handed over)
    // The editor's own models, assets/two_wheels: they go into the game's Vehicles/Feditor_DosRuedas before the
    // traffic is made ("" when the folder is not there).
    const auto two_wheels_assets = []() -> std::string {
        namespace fs = std::filesystem;
        std::error_code ec;
        wchar_t exe[1024]{};
        GetModuleFileNameW(nullptr, exe, 1023);
        for (const fs::path& d : {fs::path(exe).parent_path() / "assets" / "two_wheels", fs::path(OMSI_F4_SOURCE_DIR) / "assets" / "two_wheels"})
            if (fs::is_directory(d, ec)) {
                const auto u8 = d.u8string();
                return std::string(u8.begin(), u8.end());
            }
        return {};
    };
    // The bike lane painted beside lane `ap` of a generated street, driven forwards or backwards: its two edges from
    // the lane's middle, + to the right of the way it goes (both 0: none). It has no path of its own; its width is in
    // the .sli's name, calle_<f>_<b>_w<lane>_e<parkL>_<parkR>_..._bici<L>_<R>, in dm (routegen/art.cpp lanes_of).
    const auto two_wheels_strip = [](const map::SplineInst& sp, const AiPath& ap, bool rev) -> std::array<float, 2> {
        const std::string s = omsi::path_text(sp.sli_path.stem());
        const char* const at = std::strstr(s.c_str(), "_bici");
        const char* const name = at ? std::strstr(s.c_str(), "calle_") : nullptr;
        int l = 0, r = 0, f = 0, b = 0, w = 0, pl = 0, pr = 0;
        if (!name || std::sscanf(at, "_bici%d_%d", &l, &r) != 2 || std::sscanf(name, "calle_%d_%d_w%d_e%d_%d", &f, &b, &w, &pl, &pr) != 5) return {};
        const float half = 0.05f * static_cast<float>((f + b) * w + pl + pr + l + r); // the roadway's (RoadClass::road_half)
        const float mid = sp.mirror ? -ap.offset : ap.offset;                          // the lane's, in the .sli
        const float lane = 0.1f * static_cast<float>(w), left = -half + 0.1f * static_cast<float>(l + pl), right = half - 0.1f * static_cast<float>(r + pr);
        const bool on_left = l > 0 && std::fabs(mid - (left + lane * 0.5f)) < 0.3f, on_right = r > 0 && std::fabs(mid - (right - lane * 0.5f)) < 0.3f;
        if (!on_left && !on_right) return {};
        // (one lane with one on either side of it: the one to its right)
        const bool flip = sp.mirror != rev;
        const bool take_left = on_left && (!on_right || flip);
        const float a = (take_left ? -half : half - 0.1f * static_cast<float>(r)) - mid, z = a + 0.1f * static_cast<float>(take_left ? l : r);
        return flip ? std::array<float, 2>{-z, -a} : std::array<float, 2>{a, z};
    };
